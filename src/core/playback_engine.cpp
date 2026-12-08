// CueDMX - Lighting Control System
// Copyright (C) 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#include "cuedmx/core/playback_engine.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"

namespace cuedmx::core {

namespace {

// Tolerancia frente al error acumulado de sumar dt de 25 ms en float.
constexpr float kTimeEpsilon = 1e-4f;

constexpr float smoothstep(float p) noexcept { return p * p * (3.0f - 2.0f * p); }

float fade_progress(float elapsed, float delay, float time) noexcept {
    const float t = elapsed - delay;
    if (t < -kTimeEpsilon) return 0.0f;
    if (t < 0.0f) return time <= 0.0f ? 1.0f : 0.0f;
    if (time <= 0.0f) return 1.0f;
    return t + kTimeEpsilon >= time ? 1.0f : t / time;
}

uint32_t next_fx_owner() noexcept {
    static std::atomic<uint32_t> counter{1};
    return counter.fetch_add(1, std::memory_order_relaxed);
}

} // namespace

PlaybackEngine::PlaybackEngine(Cuelist& cuelist, const PresetManager& presets, PatchManager& patch,
                               Programmer& programmer) noexcept
    : cuelist_(cuelist), presets_(presets), patch_(patch), programmer_(programmer), fx_owner_(next_fx_owner()) {}

bool PlaybackEngine::go() {
    manual_active_ = false;
    if (state_ == TransportState::Paused) {
        state_ = TransportState::Playing;
        return true;
    }
    const Cue* next = cuelist_.next_after(current_);
    if (!next) {
        // Último cue: el primer Go solo avisa (fin de lista); el segundo, explícito, reinicia en el primero.
        next = cuelist_.next_cyclic(current_);
        if (!next) return false;
        if (!awaiting_restart()) {
            awaiting_restart_ = true;
            return true;
        }
    }
    auto_follow_ = true;
    start_transition(*next);
    return true;
}

bool PlaybackEngine::awaiting_restart() const noexcept {
    return awaiting_restart_ && current_ && !cuelist_.next_after(current_); // un cue nuevo al final la anula
}

bool PlaybackEngine::back() {
    if (!current_) return false;
    if (awaiting_restart()) {
        awaiting_restart_ = false; // se queda en el último cue
        return true;
    }
    const Cue* prev = cuelist_.previous_before(*current_);
    if (!prev) return false;
    manual_active_ = false;
    auto_follow_ = false; // volver atrás no relanza la secuencia automática
    start_transition(*prev);
    cue_commands_.clear(); // el CMD del cue solo se ejecuta al disparar hacia adelante
    return true;
}

bool PlaybackEngine::goto_cue(float number, std::optional<float> fade_time) {
    const Cue* cue = cuelist_.find(number);
    if (!cue) return false;
    manual_active_ = false;
    auto_follow_ = true;
    goto_time_ = fade_time ? std::optional<float>(std::max(*fade_time, 0.0f)) : std::nullopt;
    start_transition(*cue);
    goto_time_.reset();
    return true;
}

std::optional<AttributeState> PlaybackEngine::preview_cue(float cue_number) const {
    if (!cuelist_.find(cue_number)) return std::nullopt;
    return cuelist_.get_playback_state(cue_number, presets_);
}

bool PlaybackEngine::pause() {
    const bool cancelled = awaiting_restart();
    awaiting_restart_ = false;
    if (state_ != TransportState::Playing || !fading_) return cancelled;
    state_ = TransportState::Paused;
    return true;
}

void PlaybackEngine::stop() {
    ++output_revision_;
    programmer_.fx().finish_fades();
    programmer_.fx().remove_cue_effects(fx_owner_); // los efectos de los cues no sobreviven a la cuelist
    state_ = TransportState::Stopped;
    current_.reset();
    previous_.reset();
    channels_.clear();
    mib_channels_.clear();
    output_.clear();
    target_.clear();
    fading_ = false;
    elapsed_ = 0.0f;
    cue_elapsed_ = 0.0f;
    auto_follow_ = false;
    awaiting_restart_ = false;
    manual_active_ = false;
}

void PlaybackEngine::set_manual_crossfade(bool enabled, float position) noexcept {
    manual_ = enabled;
    manual_active_ = false; // desactivada a mitad: el fade sigue por tiempo desde elapsed_
    manual_position_ = manual_rest_ = std::clamp(position, 0.0f, 1.0f);
}

float PlaybackEngine::manual_stroke() const noexcept {
    if (!manual_active_) return 0.0f;
    // Desde el extremo en reposo hacia el opuesto (si el reposo quedó a mitad, hacia el más lejano).
    const float target = manual_rest_ < 0.5f ? 1.0f : 0.0f;
    return std::clamp(std::abs(manual_position_ - manual_rest_) / std::abs(target - manual_rest_), 0.0f, 1.0f);
}

bool PlaybackEngine::set_manual_position(float position) {
    if (!manual_) return false;
    manual_position_ = std::clamp(position, 0.0f, 1.0f);
    if (!manual_active_) {
        if (manual_position_ == manual_rest_) return true;
        const Cue* next = cuelist_.next_after(current_);
        if (!next) {
            manual_rest_ = manual_position_; // sin cue siguiente: el fader se mueve en vacío
            return false;
        }
        manual_active_ = true;
        auto_follow_ = false;
        start_transition(*next);
        return true;
    }
    if (state_ == TransportState::Playing && fading_) {
        elapsed_ = manual_stroke() * duration_;
        apply_fade();
    }
    return true;
}

void PlaybackEngine::remap_cues(const std::vector<std::pair<float, float>>& mapping) noexcept {
    // Se compara contra los números originales: una cadena (2->3, 3->4) no debe aplicarse dos veces.
    const auto cur = current_;
    const auto prev = previous_;
    for (const auto& [from, to] : mapping) {
        if (cur && same_cue_number(*cur, from)) current_ = to;
        if (prev && same_cue_number(*prev, from)) previous_ = to;
    }
    // Evitar que la nueva revisión de la cuelist se interprete como cambio de contenido.
    seen_cuelist_revision_ = cuelist_.revision();
}

float PlaybackEngine::progress() const noexcept {
    if (!fading_ || duration_ <= 0.0f) return 1.0f;
    return std::clamp(elapsed_ / duration_, 0.0f, 1.0f);
}

std::optional<float> PlaybackEngine::output_value(uint32_t fixture_id, AttributeType type) const noexcept {
    const auto it = output_.find(attribute_key(fixture_id, type));
    if (it == output_.end()) return std::nullopt;
    return it->second;
}

float PlaybackEngine::base_value(uint64_t key) const noexcept {
    const Fixture* f = patch_.get_fixture(key_fixture(key));
    return f ? f->get_attribute(key_attribute(key), static_cast<uint16_t>(target_instance(key_fixture(key)))) : 0.0f;
}

void PlaybackEngine::sync_revisions() noexcept {
    seen_preset_revision_ = presets_.revision();
    seen_cuelist_revision_ = cuelist_.revision();
}

void PlaybackEngine::apply_cue_fx(const Cue& cue, bool sequential) {
    FxEngine& fx = programmer_.fx();
    const auto apply = [&](const Cue& c) {
        for (const StompCommand& s : c.stomps) fx.stomp(std::span<const uint32_t>(&s.target, 1), s.scope, fx_owner_);
        for (const ActiveEffect& e : c.effects) {
            ActiveEffect copy = e;
            copy.cue_owner = fx_owner_;
            fx.add_effect(std::move(copy)); // reemplaza lo que ya modulaba esos atributos en esos fixtures
        }
    };
    if (!cuelist_.tracking()) {
        // Cue Only: solo corren los efectos y frenos del cue entrante.
        fx.remove_cue_effects(fx_owner_);
        apply(cue);
        return;
    }
    if (sequential) {
        apply(cue);
        return;
    }
    fx.remove_cue_effects(fx_owner_);
    for (const Cue& c : cuelist_.cues()) {
        if (c.number > cue.number && !same_cue_number(c.number, cue.number)) break;
        apply(c);
    }
}

void PlaybackEngine::start_transition(const Cue& cue, bool follow_trigger) {
    ++output_revision_;
    const bool sequential = current_ && state_ != TransportState::Stopped && cuelist_.next_after(current_) == &cue;
    programmer_.fx().finish_fades();
    programmer_.fx().set_fade_mode(true); // los efectos del cue entran y salen según el progreso del fade
    apply_cue_fx(cue, sequential);
    programmer_.fx().set_fade_mode(false);
    target_ = cuelist_.get_playback_state(cue.number, presets_);
    channels_.clear();
    mib_channels_.clear(); // lo ya reposicionado queda en output_: el fade arranca desde ahí
    channels_.reserve(target_.size() + output_.size());

    // El origen es la salida actual (permite Go encadenados en mitad de un fade).
    for (const auto& [k, to] : target_) {
        auto [it, inserted] = output_.try_emplace(k, 0.0f);
        if (inserted) it->second = base_value(k);
        const bool dimmer = key_attribute(k) == AttributeType::Dimmer;
        channels_.push_back({k, it->second, to, &it->second, dimmer, false});
    }
    for (auto& [k, value] : output_) {
        if (target_.contains(k)) continue;
        const bool dimmer = key_attribute(k) == AttributeType::Dimmer;
        channels_.push_back({k, value, base_value(k), &value, dimmer, true});
    }

    previous_ = current_;
    current_ = cue.number;
    if (!cue.cmd.empty() && cue_commands_.size() < 16) cue_commands_.push_back(cue.cmd);
    awaiting_restart_ = false;
    const std::optional<float> forced = goto_time_ ? goto_time_ : time_override_;
    fade_in_ = forced.value_or(cue.fade_in);
    fade_out_ = forced.value_or(cue.fade_out);
    delay_ = follow_trigger || goto_time_ ? 0.0f : cue.delay; // en Follow, el delay ya se esperó antes de disparar
    duration_ = delay_ + std::max(fade_in_, fade_out_);
    if (manual_active_ && duration_ <= 0.0f) {
        // Cue sin tiempo bajo la mano: cruce lineal en todo el recorrido.
        fade_in_ = fade_out_ = duration_ = 1.0f;
        delay_ = 0.0f;
    }
    elapsed_ = 0.0f;
    cue_elapsed_ = 0.0f;
    fading_ = true;
    state_ = TransportState::Playing;
    sync_revisions();
    tick(0.0f); // aplica inmediatamente los fades de tiempo 0
}

void PlaybackEngine::finish_transition() {
    ++output_revision_;
    for (const auto& ch : channels_) {
        if (ch.release) output_.erase(ch.key);
    }
    channels_.clear();
    for (const auto& [k, v] : target_) output_[k] = v;
    fading_ = false;
    if (manual_active_) {
        manual_active_ = false;
        manual_rest_ = manual_position_; // el próximo recorrido arranca desde este extremo
    }
    start_mib();
}

void PlaybackEngine::start_mib() {
    ++output_revision_;
    mib_channels_.clear();
    mib_elapsed_ = 0.0f;
    if (!current_) return;
    const Cue* next = cuelist_.next_cyclic(current_); // el que dispararía Go
    if (!next || !cuelist_.mib_applies(*next)) return;
    const AttributeState upcoming = cuelist_.get_playback_state(next->number, presets_);
    const auto value_now = [&](uint64_t k) {
        const auto it = output_.find(k);
        return it != output_.end() ? it->second : base_value(k);
    };
    for (const auto& [k, to] : upcoming) {
        const AttributeType type = key_attribute(k);
        if (type == AttributeType::Dimmer) continue;
        // Solo luminarias con Dimmer, a oscuras ahora y encendidas en el cue siguiente.
        const uint32_t id = key_fixture(k);
        const Fixture* f = patch_.get_fixture(id);
        if (!f || !f->has_attribute(AttributeType::Dimmer, static_cast<uint16_t>(target_instance(id)))) continue;
        const uint64_t dimmer = attribute_key(id, AttributeType::Dimmer);
        const auto lit = upcoming.find(dimmer);
        if (value_now(dimmer) > 1e-3f || lit == upcoming.end() || lit->second <= 0.0f) continue;
        const float from = value_now(k);
        if (std::fabs(from - to) < 1e-5f) continue;
        auto [it, inserted] = output_.try_emplace(k, from);
        mib_channels_.push_back({k, from, to, &it->second, false, false});
    }
    mib_duration_ = cuelist_.mib_time_for(*next);
    if (!mib_channels_.empty()) advance_mib(0.0f); // tiempo 0: reposiciona al instante
}

void PlaybackEngine::advance_mib(float dt_seconds) {
    if (mib_channels_.empty()) return;
    ++output_revision_;
    mib_elapsed_ += std::max(dt_seconds, 0.0f);
    const float p = smoothstep(fade_progress(mib_elapsed_, 0.0f, mib_duration_));
    for (const auto& ch : mib_channels_) *ch.out = ch.from + (ch.to - ch.from) * p;
    if (p >= 1.0f) mib_channels_.clear();
}

void PlaybackEngine::check_auto_trigger() {
    if (!auto_follow_ || in_trigger_ || !current_) return;
    const Cue* next = cuelist_.next_after(current_);
    if (!next) return;
    bool fire = false;
    switch (next->trigger_type) {
    case TriggerType::Go: break;
    case TriggerType::Follow: fire = !fading_ && cue_elapsed_ - duration_ + kTimeEpsilon >= next->delay; break;
    case TriggerType::Time: fire = cue_elapsed_ + kTimeEpsilon >= next->trigger_time; break;
    }
    if (!fire) return;
    // Un solo salto por tick: el tick(0) interno de start_transition no vuelve a disparar.
    in_trigger_ = true;
    start_transition(*next, next->trigger_type == TriggerType::Follow);
    in_trigger_ = false;
}

void PlaybackEngine::tick(float dt_seconds) {
    if (state_ != TransportState::Playing) return;
    cue_elapsed_ += std::max(dt_seconds, 0.0f);
    if (fading_ && manual_active_) {
        elapsed_ = manual_stroke() * duration_;
        apply_fade();
    } else if (fading_) {
        advance_fade(dt_seconds);
    } else {
        refresh_on_revision();
        advance_mib(dt_seconds);
    }
    check_auto_trigger();
}

// Presets o cues modificados: re-evaluar el estado trackeado del cue activo (fuera de un fade).
void PlaybackEngine::refresh_on_revision() {
    if (!current_ || (presets_.revision() == seen_preset_revision_ && cuelist_.revision() == seen_cuelist_revision_)) return;
    ++output_revision_;
    const uint64_t fx_revision = seen_cuelist_revision_;
    sync_revisions();
    if (!cuelist_.find(*current_)) return;
    mib_channels_.clear(); // sus punteros pueden quedar fuera de output_
    if (cuelist_.revision() != fx_revision) apply_cue_fx(*cuelist_.find(*current_), false); // cue editado en vivo
    target_ = cuelist_.get_playback_state(*current_, presets_);
    std::erase_if(output_, [&](const auto& kv) { return !target_.contains(kv.first); });
    for (const auto& [k, v] : target_) output_[k] = v;
    start_mib(); // el cue siguiente pudo cambiar
}

void PlaybackEngine::advance_fade(float dt_seconds) {
    elapsed_ += std::max(dt_seconds, 0.0f);
    apply_fade();
}

void PlaybackEngine::apply_fade() {
    ++output_revision_;
    for (const auto& ch : channels_) {
        float p;
        if (ch.is_dimmer) {
            p = fade_progress(elapsed_, delay_, ch.to >= ch.from ? fade_in_ : fade_out_);
        } else {
            p = smoothstep(fade_progress(elapsed_, delay_, fade_in_));
        }
        *ch.out = ch.from + (ch.to - ch.from) * p;
    }
    if (programmer_.fx().fading()) {
        programmer_.fx().set_fade_progress(smoothstep(fade_progress(elapsed_, delay_, fade_in_)),
                                           smoothstep(fade_progress(elapsed_, delay_, std::max(fade_in_, fade_out_))));
    }
    if (elapsed_ + kTimeEpsilon >= duration_) finish_transition();
}

void PlaybackEngine::update(float dt_seconds, UniverseBuffer& buffer) {
    tick(dt_seconds);
    programmer_.apply(buffer, state_ == TransportState::Stopped ? nullptr : &output_);
}

} // namespace cuedmx::core
