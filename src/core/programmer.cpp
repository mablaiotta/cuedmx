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

#include "cuedmx/core/programmer.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/universe_buffer.hpp"

namespace cuedmx::core {

namespace {

constexpr bool is_additive_color(AttributeType type) noexcept {
    switch (type) {
    case AttributeType::Red:
    case AttributeType::Green:
    case AttributeType::Blue:
    case AttributeType::White:
    case AttributeType::WarmWhite:
    case AttributeType::ColdWhite:
    case AttributeType::Amber:
    case AttributeType::UV:
        return true;
    default:
        return false;
    }
}

// Peso del ALIGN para la posición t (0..1) dentro de la selección. `signed_fan`: Pan/Tilt (-1..1).
float align_weight(AlignMode mode, float t, bool signed_fan) noexcept {
    switch (mode) {
    case AlignMode::Off: return 1.0f;
    case AlignMode::Left: return signed_fan ? 2.0f * t - 1.0f : t;
    case AlignMode::Right: return signed_fan ? 1.0f - 2.0f * t : 1.0f - t;
    case AlignMode::Out: return std::fabs(2.0f * t - 1.0f);
    case AlignMode::In: return 1.0f - std::fabs(2.0f * t - 1.0f);
    }
    return 1.0f;
}

} // namespace

const char* align_mode_name(AlignMode mode) noexcept {
    switch (mode) {
    case AlignMode::Off: return "Off";
    case AlignMode::Left: return "<";
    case AlignMode::Right: return ">";
    case AlignMode::Out: return "><";
    case AlignMode::In: return "<>";
    }
    return "Off";
}

std::optional<AlignMode> align_mode_from_name(std::string_view name) noexcept {
    if (name == "off") return AlignMode::Off;
    for (const auto m : {AlignMode::Left, AlignMode::Right, AlignMode::Out, AlignMode::In}) {
        if (name == align_mode_name(m)) return m;
    }
    return std::nullopt;
}

AlignMode Programmer::cycle_align() noexcept {
    align_ = static_cast<AlignMode>((static_cast<int>(align_) + 1) % 5);
    return align_;
}

void Programmer::write_value(uint64_t key, const ProgrammerValue& value) {
    if (program_time_enabled_ && program_time_ > 0.0f) {
        // Crossfade desde lo que muestra ahora el programador (o la salida subyacente si es un valor nuevo).
        float from = std::numeric_limits<float>::quiet_NaN();
        if (const auto it = values_.find(key); it != values_.end()) {
            from = it->second.value;
            if (const auto f = fades_.find(key); f != fades_.end() && !std::isnan(f->second.from)) {
                from = f->second.from + (f->second.to - f->second.from) * std::min(1.0f, f->second.elapsed / f->second.duration);
            }
        }
        fades_[key] = ProgramFade{from, value.value, 0.0f, program_time_};
    } else {
        fades_.erase(key);
    }
    values_[key] = value;
}

void Programmer::set_blind(bool enable) {
    if (blind_ && !enable) {
        if (program_time_enabled_ && program_time_ > 0.0f) {
            // from = NaN: el fundido arranca desde la salida subyacente (patch + playback) en apply.
            for (const auto& [k, v] : values_) {
                fades_[k] = ProgramFade{std::numeric_limits<float>::quiet_NaN(), v.value, 0.0f, program_time_};
            }
        } else {
            fades_.clear();
        }
    }
    blind_ = enable;
}

void Programmer::set_program_time(bool enabled, float seconds) noexcept {
    program_time_enabled_ = enabled;
    program_time_ = std::max(seconds, 0.0f);
    if (!enabled || program_time_ <= 0.0f) fades_.clear();
}

void Programmer::advance(float dt_seconds) {
    fx_.update(dt_seconds);
    for (auto it = fades_.begin(); it != fades_.end();) {
        it->second.elapsed += std::max(dt_seconds, 0.0f);
        if (it->second.elapsed >= it->second.duration) {
            if (std::isnan(it->second.to)) values_.erase(it->first); // liberación terminada
            it = fades_.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<uint32_t> Programmer::fx_targets(FxPreset preset) const {
    // Atributo principal del efecto: los fixtures que no lo tienen no participan.
    const AttributeType attribute = preset == FxPreset::PanTiltCircle || preset == FxPreset::PanTiltBallyhoo || preset == FxPreset::PanWave
                                        ? AttributeType::Pan
                                    : preset == FxPreset::TiltSweep ? AttributeType::Tilt
                                    : preset == FxPreset::RgbRainbow || preset == FxPreset::ColorChase ? AttributeType::Red
                                                                                                         : AttributeType::Dimmer;
    std::vector<uint32_t> targets;
    for (const uint32_t id : selected_fixtures_) {
        const Fixture* f = patch_.get_fixture(id);
        if (f && f->has_attribute(attribute, static_cast<uint16_t>(target_instance(id)))) targets.push_back(id);
    }
    return targets;
}

std::size_t Programmer::apply_fx_preset_to_selected(FxPreset preset) {
    const std::vector<uint32_t> targets = fx_targets(preset);
    if (targets.empty() || fx_.add_preset(preset, targets) == 0) return 0;
    std::erase_if(stomped_, [&](const auto& kv) {
        return std::find(targets.begin(), targets.end(), key_fixture(kv.first)) != targets.end() &&
               fx_scope_contains(fx_preset_scope(preset), key_attribute(kv.first));
    });
    return targets.size();
}

std::size_t Programmer::apply_custom_fx_to_selected(uint32_t def_id) {
    const CustomEffectDef* def = fx_.find_custom_def(def_id);
    if (!def) return 0;
    const AttributeType attribute = def->target == FxTarget::Tilt ? AttributeType::Tilt
                                    : def->target == FxTarget::Pan || def->target == FxTarget::PanTilt ? AttributeType::Pan
                                    : def->target == FxTarget::ColorRgb ? AttributeType::Red
                                                                        : AttributeType::Dimmer;
    std::vector<uint32_t> targets;
    for (const uint32_t id : selected_fixtures_) {
        const Fixture* f = patch_.get_fixture(id);
        if (f && f->has_attribute(attribute, static_cast<uint16_t>(target_instance(id)))) targets.push_back(id);
    }
    if (targets.empty() || fx_.apply_custom(def_id, targets) == 0) return 0;
    const FxStompScope scope = attribute == AttributeType::Dimmer ? FxStompScope::Dimmer
                               : attribute == AttributeType::Red  ? FxStompScope::Color
                                                                  : FxStompScope::Position;
    std::erase_if(stomped_, [&](const auto& kv) {
        return std::find(targets.begin(), targets.end(), key_fixture(kv.first)) != targets.end() &&
               fx_scope_contains(scope, key_attribute(kv.first));
    });
    return targets.size();
}

void Programmer::clear_effects() {
    std::vector<uint32_t> tracked;
    for (const EffectInstance& e : fx_.effects()) {
        if (e.cue_owner == 0 || e.fade < 0) continue;
        tracked.insert(tracked.end(), e.fixtures.begin(), e.fixtures.end());
    }
    stomped_.clear();
    if (!tracked.empty()) stomp_fixtures(tracked, FxStompScope::All);
    fx_.clear();
}

void Programmer::remap_fixture(uint32_t from, uint32_t to) {
    const auto rekey = [&](auto& map) {
        std::remove_reference_t<decltype(map)> out;
        for (auto& [k, v] : map) out.emplace(attribute_key(remap_target(key_fixture(k), from, to), key_attribute(k)), std::move(v));
        map = std::move(out);
    };
    rekey(values_);
    rekey(stomped_);
    rekey(fades_);
    for (uint32_t& f : selected_fixtures_) f = remap_target(f, from, to);
    selected_set_ = {selected_fixtures_.begin(), selected_fixtures_.end()};
    for (uint32_t& f : focus_) f = remap_target(f, from, to);
    if (const auto it = parked_.find(from); from != to && it != parked_.end()) {
        parked_.erase(to);
        parked_.emplace(to, std::move(it->second));
        parked_.erase(from);
    }
    fx_.remap_fixture(from, to);
}

bool Programmer::remove_effect(uint32_t id) {
    const EffectInstance* e = fx_.find(id);
    if (!e) return false;
    if (e->cue_owner == 0) return fx_.remove_effect(id);
    const std::vector<uint32_t> fixtures = e->fixtures;
    return stomp_fixtures(fixtures, FxStompScope::All) != 0;
}

bool Programmer::has_recordable() const noexcept {
    if (!values_.empty() || !stomped_.empty()) return true;
    for (const EffectInstance& e : fx_.effects()) {
        if (e.cue_owner != 0 || e.fade < 0) continue;
        for (const uint32_t f : e.fixtures) {
            if (std::find(selected_fixtures_.begin(), selected_fixtures_.end(), f) != selected_fixtures_.end()) return true;
        }
    }
    return false;
}

std::size_t Programmer::stomp_selected(FxStompScope scope) { return stomp_fixtures(selected_fixtures_, scope); }

std::size_t Programmer::stomp_fixtures(std::span<const uint32_t> fixtures, FxStompScope scope) {
    const auto stomped = fx_.stomp(fixtures, scope);
    for (const auto& s : stomped) stomped_[s.key] = s.base;
    return stomped.size();
}

ProgrammerSnapshot Programmer::snapshot() const {
    return {selected_fixtures_, values_, highlight_, solo_, blind_, align_, editing_cue_};
}

void Programmer::restore(const ProgrammerSnapshot& s) {
    selected_fixtures_ = s.selection;
    selected_set_ = {s.selection.begin(), s.selection.end()};
    values_ = s.values;
    fades_.clear();
    highlight_ = s.highlight;
    solo_ = s.solo;
    blind_ = s.blind;
    align_ = s.align;
    editing_cue_ = s.editing_cue;
}

Programmer::Programmer(PatchManager& patch) noexcept : patch_(patch) {}

bool Programmer::select_target(uint32_t target) {
    if (!patch_.has_target(target)) return false;
    if (selected_set_.insert(target).second) selected_fixtures_.push_back(target);
    return true;
}

bool Programmer::select_fixture(uint32_t id) {
    if (target_instance(id) != 0) return select_target(id); // destino concreto (celda)
    const Fixture* f = patch_.get_fixture(id);
    if (!f) return false;
    select_target(id); // Master
    const int cells = f->profile ? f->profile->instance_count() : 0;
    for (int k = 1; k <= cells; ++k) select_target(target_id(id, static_cast<uint32_t>(k)));
    return true;
}

std::size_t Programmer::select_range(uint32_t from, uint32_t to) {
    if (from > to) std::swap(from, to);
    std::size_t count = 0;
    for (const auto& f : patch_.fixtures()) {
        if (f.id < from) continue;
        if (f.id > to) break; // fixtures ordenados por ID
        select_fixture(f.id);
        ++count;
    }
    return count;
}

std::size_t Programmer::select_instances(uint32_t fixture, int from, int to) {
    if (from > to) std::swap(from, to);
    std::size_t count = 0;
    for (int k = std::max(from, 0); k <= to && k <= kMaxInstances; ++k) {
        if (select_target(target_id(fixture, static_cast<uint32_t>(k)))) ++count;
    }
    return count;
}

void Programmer::deselect_fixture(uint32_t id) {
    if (target_instance(id) != 0) { // destino concreto
        if (selected_set_.erase(id) != 0) std::erase(selected_fixtures_, id);
        return;
    }
    std::erase_if(selected_fixtures_, [&](uint32_t t) {
        if (target_fixture(t) != id) return false;
        selected_set_.erase(t);
        return true;
    });
}

void Programmer::deselect_range(uint32_t from, uint32_t to) {
    if (from > to) std::swap(from, to);
    std::erase_if(selected_fixtures_, [&](uint32_t t) {
        const uint32_t fixture = target_fixture(t);
        if (fixture < from || fixture > to) return false;
        selected_set_.erase(t);
        return true;
    });
}

void Programmer::deselect_instances(uint32_t fixture, int from, int to) {
    if (from > to) std::swap(from, to);
    std::erase_if(selected_fixtures_, [&](uint32_t t) {
        if (target_fixture(t) != fixture) return false;
        const int k = static_cast<int>(target_instance(t));
        if (k < from || k > to) return false;
        selected_set_.erase(t);
        return true;
    });
}

void Programmer::deselect_all() noexcept {
    selected_fixtures_.clear();
    selected_set_.clear();
}

bool Programmer::is_selected(uint32_t id) const noexcept { return selected_set_.contains(id); }

bool Programmer::is_fixture_selected(uint32_t fixture) const noexcept {
    if (selected_set_.empty()) return false;
    if (selected_set_.contains(fixture)) return true;
    const Fixture* f = patch_.get_fixture(fixture);
    const int cells = f && f->profile ? f->profile->instance_count() : 0;
    for (int k = 1; k <= cells; ++k) {
        if (selected_set_.contains(target_id(fixture, static_cast<uint32_t>(k)))) return true;
    }
    return false;
}

std::size_t Programmer::set_attribute_for_selected(AttributeType type, float value) {
    if (!is_programmable(type)) return 0;
    const float v = std::clamp(value, 0.0f, 1.0f);
    std::vector<uint32_t> targets;
    for (const uint32_t id : selected_fixtures_) {
        const Fixture* f = patch_.get_fixture(id);
        if (f && f->has_attribute(type, static_cast<uint16_t>(target_instance(id)))) targets.push_back(id);
    }
    // Con ALIGN, cada fixture recibe una fracción según su posición en la selección.
    const bool signed_fan = type == AttributeType::Pan || type == AttributeType::Tilt;
    const float origin = signed_fan ? 0.5f : 0.0f;
    const std::size_t n = targets.size();
    for (std::size_t i = 0; i < n; ++i) {
        float out = v;
        if (align_ != AlignMode::Off && n > 1) {
            const float t = static_cast<float>(i) / static_cast<float>(n - 1);
            out = std::clamp(origin + (v - origin) * align_weight(align_, t, signed_fan), 0.0f, 1.0f);
        }
        write_value(attribute_key(targets[i], type), ProgrammerValue{out});
    }
    return n;
}

bool Programmer::set_attribute(uint32_t id, AttributeType type, float value) {
    const Fixture* f = patch_.get_fixture(id);
    if (!f || !f->has_attribute(type, static_cast<uint16_t>(target_instance(id))) || !is_programmable(type)) return false;
    write_value(attribute_key(id, type), ProgrammerValue{std::clamp(value, 0.0f, 1.0f)});
    return true;
}

bool Programmer::set_value(uint32_t id, AttributeType type, const ProgrammerValue& value) {
    const Fixture* f = patch_.get_fixture(id);
    if (!f || !f->has_attribute(type, static_cast<uint16_t>(target_instance(id))) || !is_programmable(type)) return false;
    ProgrammerValue v = value;
    v.value = std::clamp(v.value, 0.0f, 1.0f);
    write_value(attribute_key(id, type), v);
    return true;
}

std::optional<float> Programmer::get_value(uint32_t id, AttributeType type) const noexcept {
    const auto it = values_.find(attribute_key(id, type));
    if (it == values_.end()) return std::nullopt;
    return it->second.value;
}

std::size_t Programmer::apply_preset_to_selected(const Preset& preset) {
    std::size_t count = 0;
    for (const uint32_t id : selected_fixtures_) {
        const auto pf = preset.values.find(id);
        const Fixture* f = patch_.get_fixture(id);
        if (pf == preset.values.end() || !f) continue;
        for (const auto& [type, value] : pf->second) {
            if (!f->has_attribute(type, static_cast<uint16_t>(target_instance(id))) || !is_programmable(type)) continue;
            write_value(attribute_key(id, type), ProgrammerValue{value, true, preset.id});
            ++count;
        }
    }
    return count;
}

Preset Programmer::to_preset(uint32_t id, std::string name) const {
    Preset preset{.id = id, .name = std::move(name)};
    std::optional<PresetType> family;
    bool mixed = false;
    for (const auto& [k, v] : values_) {
        const AttributeType type = key_attribute(k);
        preset.values[key_fixture(k)][type] = v.value;
        const PresetType fam = attribute_family(type);
        if (family && *family != fam) mixed = true;
        family = fam;
    }
    preset.type = (family && !mixed) ? *family : PresetType::All;
    return preset;
}

void Programmer::set_focus(uint32_t id, bool enable) {
    const auto it = std::find(focus_.begin(), focus_.end(), id);
    if (enable && it == focus_.end()) focus_.push_back(id);
    if (!enable && it != focus_.end()) focus_.erase(it);
}

bool Programmer::focused(uint32_t id) const noexcept { return std::find(focus_.begin(), focus_.end(), id) != focus_.end(); }

namespace {

// Valor de Foco por atributo: blanco pleno con obturador abierto; posición, zoom, etc. no se tocan.
std::optional<float> focus_value(AttributeType type) noexcept {
    switch (type) {
    case AttributeType::Dimmer:
    case AttributeType::Shutter:
    case AttributeType::Red:
    case AttributeType::Green:
    case AttributeType::Blue:
    case AttributeType::White:
    case AttributeType::WarmWhite:
    case AttributeType::ColdWhite: return 1.0f;
    case AttributeType::Amber:
    case AttributeType::UV:
    case AttributeType::Cyan:
    case AttributeType::Magenta:
    case AttributeType::Yellow:
    case AttributeType::ColorWheel:
    case AttributeType::Gobo:
    case AttributeType::GoboRotation:
    case AttributeType::Gobo2:
    case AttributeType::Gobo2Rotation:
    case AttributeType::Prism:
    case AttributeType::PrismRotation:
    case AttributeType::Frost: return 0.0f;
    default: return std::nullopt;
    }
}

} // namespace

void Programmer::clear_values_faded(bool immediate) {
    if (immediate || !program_time_enabled_ || program_time_ <= 0.0f || values_.empty()) {
        clear_values();
        return;
    }
    for (const auto& [k, v] : values_) {
        float from = v.value;
        if (const auto f = fades_.find(k); f != fades_.end()) {
            if (std::isnan(f->second.to)) continue; // ya se está liberando
            if (!std::isnan(f->second.from)) {
                from = f->second.from + (f->second.to - f->second.from) * std::min(1.0f, f->second.elapsed / f->second.duration);
            }
        }
        fades_[k] = ProgramFade{from, std::numeric_limits<float>::quiet_NaN(), 0.0f, program_time_};
    }
    stomped_.clear();
    editing_cue_.reset();
}

Programmer::ClearStep Programmer::clear(bool immediate) {
    if (!selected_fixtures_.empty()) {
        deselect_all();
        return ClearStep::Deselected;
    }
    if (!values_.empty()) {
        clear_values_faded(immediate);
        return ClearStep::ValuesCleared;
    }
    highlight_ = false;
    solo_ = false;
    patch_.reset_all();
    return ClearStep::Reset;
}

void Programmer::clear_all(bool immediate) {
    deselect_all();
    clear_values_faded(immediate);
    clear_effects(); // detiene todos los osciladores (también los de cues en curso sobre esta selección)
    highlight_ = false;
    solo_ = false;
    patch_.reset_all();
}

std::size_t Programmer::clear_selected_values() {
    std::size_t removed = 0;
    const auto is_sel = [&](uint64_t k) { return selected_set_.contains(key_fixture(k)); };
    for (auto it = values_.begin(); it != values_.end();) {
        if (is_sel(it->first)) {
            ++removed;
            it = values_.erase(it);
        } else {
            ++it;
        }
    }
    std::erase_if(fades_, [&](const auto& kv) { return is_sel(kv.first); });
    std::erase_if(stomped_, [&](const auto& kv) { return is_sel(kv.first); });
    return removed;
}

std::size_t Programmer::keep_every(std::size_t step, std::size_t offset) {
    if (step == 0) return selected_fixtures_.size();
    std::vector<uint32_t> kept;
    for (std::size_t i = 0; i < selected_fixtures_.size(); ++i) {
        if (i % step == offset) kept.push_back(selected_fixtures_[i]);
    }
    selected_fixtures_ = std::move(kept);
    selected_set_.clear();
    selected_set_.insert(selected_fixtures_.begin(), selected_fixtures_.end());
    return selected_fixtures_.size();
}

std::size_t Programmer::invert_selected(AttributeType type) {
    std::size_t changed = 0;
    const std::vector<uint32_t> targets(selected_fixtures_.begin(), selected_fixtures_.end());
    for (const uint32_t t : targets) {
        const Fixture* f = patch_.get_fixture(target_fixture(t));
        if (!f || !f->has_attribute(type, static_cast<uint16_t>(target_instance(t)))) continue;
        std::optional<float> current = get_value(t, type);
        if (!current) {
            for (std::size_t i = 0; i < f->profile->channels.size(); ++i) {
                const auto& ch = f->profile->channels[i];
                if (ch.attribute == type && ch.instance == target_instance(t)) current = f->values()[i];
            }
        }
        if (current && set_attribute(t, type, 1.0f - *current)) ++changed;
    }
    return changed;
}

std::size_t Programmer::park_selected() {
    std::size_t n = 0;
    for (const uint32_t t : selected_fixtures_) {
        const uint32_t id = target_fixture(t);
        const Fixture* f = patch_.get_fixture(id);
        if (!f || parked_.contains(id)) continue;
        Parked p;
        p.values.assign(f->profile->channels.size(), 0.0f); // reservado aquí: apply() no asigna memoria
        parked_.emplace(id, std::move(p));
        ++n;
    }
    return n;
}

std::size_t Programmer::unpark_selected() {
    std::size_t n = 0;
    for (const uint32_t t : selected_fixtures_) n += parked_.erase(target_fixture(t));
    return n;
}

std::size_t Programmer::unpark_all() noexcept {
    const std::size_t n = parked_.size();
    parked_.clear();
    return n;
}

namespace {

// Capas de playback para apply_impl: `operator()` busca el valor de una clave y `prefetch` adelanta su casilla en memoria.
struct MapLookup {
    const AttributeState& map;
    const float* operator()(uint64_t key) const noexcept {
        const auto it = map.find(key);
        return it != map.end() ? &it->second : nullptr;
    }
    void prefetch(uint64_t) const noexcept {}
};

struct MixLookup {
    const AttributeMix& mix;
    const float* operator()(uint64_t key) const noexcept { return mix.find(key); }
    void prefetch(uint64_t key) const noexcept { mix.prefetch(key); }
};

} // namespace

void Programmer::apply(UniverseBuffer& buffer, const AttributeState* playback, float grand_master) {
    static const AttributeState kNone;
    apply_impl(buffer, playback != nullptr, MapLookup{playback ? *playback : kNone}, grand_master);
}

void Programmer::apply(UniverseBuffer& buffer, const AttributeMix& playback, float grand_master) {
    const bool valid = !playback_cache_.empty() && playback_cache_mix_ == &playback && playback_cache_mix_rev_ == playback.revision() &&
                       playback_cache_patch_rev_ == patch_.revision();
    if (!valid) {
        std::size_t channels = 0;
        for (const Fixture& f : patch_.fixtures()) channels += f.profile->channels.size();
        playback_cache_.resize(channels); // solo reserva al crecer el patch
        playback_cache_mix_ = &playback;
        playback_cache_mix_rev_ = playback.revision();
        playback_cache_patch_rev_ = patch_.revision();
    }
    apply_impl(buffer, true, MixLookup{playback}, grand_master, playback_cache_.empty() ? nullptr : playback_cache_.data(), valid);
}

template <typename Lookup>
void Programmer::apply_impl(UniverseBuffer& buffer, bool has_playback, Lookup&& lookup, float grand_master, float* cache,
                            bool cache_valid) {
    const bool live = !blind_; // en Blind solo sale patch + playback
    const bool solo_active = live && solo_ && !selected_fixtures_.empty();
    const bool fx_active = live && fx_.active();
    const bool has_values = !values_.empty();

    // Con Grand Master al máximo y sin Solo, los datos de dimmer del aparato no intervienen: se evita recorrer sus canales.
    const bool need_dimmer_info = solo_active || grand_master < 1.0f;
    const auto fixtures = patch_.fixtures();
    std::size_t channel_base = 0; // índice del primer canal del aparato en el recorrido completo del patch
    constexpr std::size_t kPrefetchAhead = 12; // aparatos por delante: oculta la latencia de la tabla de playback
    for (std::size_t n = 0; n < fixtures.size(); ++n) {
        if (has_playback && n + kPrefetchAhead < fixtures.size()) {
            const Fixture& ahead = fixtures[n + kPrefetchAhead];
            for (const auto& ch : ahead.profile->channels) lookup.prefetch(attribute_key(target_id(ahead.id, ch.instance), ch.attribute));
        }
        const Fixture& f = fixtures[n];
        const auto base = f.values();
        scratch_.assign(base.begin(), base.end());
        const std::size_t first_channel = channel_base;
        channel_base += scratch_.size();

        // Un aparato multicelda cuenta como seleccionado si lo está el Master o cualquiera de sus celdas.
        const bool selected = is_fixture_selected(f.id);
        const bool muted = solo_active && !selected;
        const bool has_dimmer = need_dimmer_info && f.has_attribute(AttributeType::Dimmer);
        const bool master_dimmer = need_dimmer_info && f.has_attribute(AttributeType::Dimmer, 0);
        const bool focus = !focus_.empty() && focused(f.id);
        const bool fx_here = fx_active && fx_.touches(f.id);

        for (std::size_t i = 0; i < scratch_.size(); ++i) {
            const auto& ch = f.profile->channels[i];
            float& out = scratch_[i];
            if (ch.attribute == AttributeType::Dummy) {
                out = ch.default_value; // relleno fijo: ni playback, ni programador, ni maestros
                continue;
            }

            const bool is_dimmer = ch.attribute == AttributeType::Dimmer;
            const uint32_t target = target_id(f.id, ch.instance);
            const uint64_t k = attribute_key(target, ch.attribute);
            if (has_playback) {
                float pv;
                if (cache && cache_valid) {
                    pv = cache[first_channel + i];
                } else {
                    const float* found = lookup(k);
                    pv = found ? *found : std::numeric_limits<float>::quiet_NaN();
                    if (cache) cache[first_channel + i] = pv;
                }
                if (!std::isnan(pv)) out = is_dimmer ? std::max(out, pv) : pv;
            }
            if (live && has_values) {
                if (const auto it = values_.find(k); it != values_.end()) {
                    float value = it->second.value;
                    if (const auto fade = fades_.find(k); fade != fades_.end()) {
                        ProgramFade& pf = fade->second;
                        if (std::isnan(pf.from)) pf.from = out; // arranca desde la salida subyacente
                        value = pf.from + ((std::isnan(pf.to) ? out : pf.to) - pf.from) * std::min(1.0f, pf.elapsed / pf.duration);
                    }
                    out = value; // jerarquía estricta: el programador manda sobre el playback (también el Dimmer)
                }
            }
            if (fx_here) fx_.modulate(target, ch.attribute, out); // el efecto manda sobre el valor base
            // Highlight: los canales del Master se abren si cualquier celda está seleccionada (si no, no se vería nada).
            if (live && highlight_ && (ch.instance == 0 ? selected : is_selected(target))) out = ch.highlight_value;
            if (muted && (ch.attribute == AttributeType::Dimmer || (!has_dimmer && is_additive_color(ch.attribute)))) {
                out = 0.0f;
            }
            // El Grand Master escala el Master Dimmer; sin él, los dimmers de las celdas (o su color si no hay dimmer):
            // nunca ambos, o la intensidad se multiplicaría dos veces.
            const bool scaled = is_dimmer ? (ch.instance == 0 || !master_dimmer) : (!has_dimmer && is_additive_color(ch.attribute));
            if (grand_master < 1.0f && scaled) out *= grand_master;
            if (focus) {
                if (const auto v = focus_value(ch.attribute)) out = *v;
            }
        }
        if (!parked_.empty()) {
            if (const auto it = parked_.find(f.id); it != parked_.end()) {
                Parked& p = it->second;
                if (p.values.size() != scratch_.size()) {
                    parked_.erase(it); // el perfil cambió (Fixture Swap): se libera
                } else if (!p.captured) {
                    std::copy(scratch_.begin(), scratch_.end(), p.values.begin());
                    p.captured = true;
                } else {
                    std::copy(p.values.begin(), p.values.end(), scratch_.begin());
                }
            }
        }
        f.render(buffer, scratch_);
    }
}

} // namespace cuedmx::core
