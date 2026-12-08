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

#include "cuedmx/core/sub_fixture.hpp"
#include "cuedmx/core/executor.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <bit>
#include <utility>

#include "cuedmx/core/programmer.hpp"

namespace cuedmx::core {

std::string format_executor_id(int id) {
    const int page = executor_page(id), label = executor_label(id);
    return page <= 1 ? std::to_string(label) : std::to_string(page) + "." + std::to_string(label);
}

std::optional<int> parse_executor_ref(std::string_view text) noexcept {
    const auto number = [](std::string_view t, int& out) {
        if (t.empty() || t.size() > 4) return false;
        const auto [ptr, ec] = std::from_chars(t.data(), t.data() + t.size(), out);
        return ec == std::errc{} && ptr == t.data() + t.size();
    };
    int page = 1, label = 0;
    if (const std::size_t dot = text.find('.'); dot != std::string_view::npos) {
        if (!number(text.substr(0, dot), page) || !number(text.substr(dot + 1), label)) return std::nullopt;
    } else if (!number(text, label)) {
        return std::nullopt;
    }
    if (page < 1 || page > kMaxPages || !executor_label_valid(label)) return std::nullopt;
    return executor_id(page, label);
}

namespace {
const std::string kEmpty;
} // namespace

const char* button_mode_name(ButtonMode mode) noexcept {
    switch (mode) {
    case ButtonMode::Toggle: return "Toggle";
    case ButtonMode::Flash: return "Flash";
    case ButtonMode::Temp: return "Temp";
    case ButtonMode::Go: return "Go";
    }
    return "Toggle";
}

std::optional<ButtonMode> button_mode_from_name(std::string_view name) noexcept {
    for (const auto m : {ButtonMode::Toggle, ButtonMode::Flash, ButtonMode::Temp, ButtonMode::Go}) {
        if (name == button_mode_name(m)) return m;
    }
    return std::nullopt;
}

const char* button_target_name(ButtonTarget target) noexcept {
    switch (target) {
    case ButtonTarget::Cuelist: return "Cuelist";
    case ButtonTarget::Cue: return "Cue";
    case ButtonTarget::Macro: return "Macro";
    }
    return "Cuelist";
}

std::optional<ButtonTarget> button_target_from_name(std::string_view name) noexcept {
    for (const auto t : {ButtonTarget::Cuelist, ButtonTarget::Cue, ButtonTarget::Macro}) {
        if (name == button_target_name(t)) return t;
    }
    return std::nullopt;
}

const char* dimmer_mix_mode_name(DimmerMixMode mode) noexcept {
    return mode == DimmerMixMode::LTP_Override ? "LTP_Override" : "HTP";
}

std::optional<DimmerMixMode> dimmer_mix_mode_from_name(std::string_view name) noexcept {
    for (const auto m : {DimmerMixMode::HTP, DimmerMixMode::LTP_Override}) {
        if (name == dimmer_mix_mode_name(m)) return m;
    }
    return std::nullopt;
}

std::string format_color_hex(uint32_t rgba) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out = "#";
    for (int shift = 28; shift >= 0; shift -= 4) out.push_back(kHex[(rgba >> shift) & 0xF]);
    return out;
}

std::optional<uint32_t> parse_color_hex(std::string_view text) noexcept {
    if (text.empty() || text.front() != '#' || (text.size() != 7 && text.size() != 9)) return std::nullopt;
    uint32_t value = 0;
    for (const char c : text.substr(1)) {
        uint32_t digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<uint32_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<uint32_t>(c - 'A' + 10);
        } else {
            return std::nullopt;
        }
        value = (value << 4) | digit;
    }
    return text.size() == 7 ? (value << 8) | 0xFFu : value;
}

std::string ExecutorPool::default_name(int exec) {
    if (exec == 1) return "Main";
    return is_button_slot(exec) ? "Sin asignar" : "Exec " + format_executor_id(exec);
}

ExecutorPool::ExecutorPool(Cuelist& main_cuelist, PlaybackEngine& main_playback, const PresetManager& presets,
                           PatchManager& patch, Programmer& programmer)
    : programmer_(programmer), main_cuelist_(main_cuelist), main_playback_(main_playback), presets_(presets), patch_(patch) {
    slots_.resize(static_cast<std::size_t>(kMaxExecId));
    ids_.reserve(static_cast<std::size_t>(kMaxExecId));
    order_.reserve(static_cast<std::size_t>(kMaxExecId));
    active_.reserve(static_cast<std::size_t>(kMaxExecId));
    apply_layout({static_cast<uint8_t>(kDefaultButtonBlocks)});
}

void ExecutorPool::enable_slot(int exec) {
    std::unique_ptr<Slot>& entry = slots_[static_cast<std::size_t>(exec - 1)];
    if (entry) return;
    entry = std::make_unique<Slot>();
    Slot& s = *entry;
    s.name = default_name(exec);
    if (exec == 1) {
        s.cuelist = &main_cuelist_;
        s.playback = &main_playback_;
    } else {
        s.own_cuelist = std::make_unique<Cuelist>();
        s.own_playback = std::make_unique<PlaybackEngine>(*s.own_cuelist, presets_, patch_, programmer_);
        s.cuelist = s.own_cuelist.get();
        s.playback = s.own_playback.get();
    }
}

void ExecutorPool::disable_slot(int exec) {
    std::unique_ptr<Slot>& entry = slots_[static_cast<std::size_t>(exec - 1)];
    if (!entry) return;
    entry->playback->stop();
    programmer_.fx().set_owner_speed_link(entry->playback->fx_owner(), 0);
    if (selected_ == exec) selected_ = 1;
    entry.reset();
    mix_valid_ = false;
}

// Habilita (o libera) todos los ejecutores del esquema: 99 faders por página y, por bloque, 99 botones.
void ExecutorPool::apply_layout(const std::array<uint8_t, kMaxPages>& blocks) {
    blocks_ = blocks;
    for (int page = 1; page <= kMaxPages; ++page) {
        const int enabled_blocks = blocks_[static_cast<std::size_t>(page - 1)];
        for (int label = 1; label <= 999; ++label) {
            if (!executor_label_valid(label)) continue;
            const int exec = executor_id(page, label);
            const bool wanted = enabled_blocks > 0 && (label <= kFadersPerPage || label / 100 <= enabled_blocks);
            if (wanted) enable_slot(exec);
            else disable_slot(exec);
        }
    }
    ids_.clear();
    for (int exec = 1; exec <= kMaxExecId; ++exec) {
        if (slots_[static_cast<std::size_t>(exec - 1)]) ids_.push_back(exec);
    }
    mix_valid_ = false;
}

int ExecutorPool::page_count() const noexcept {
    return static_cast<int>(std::count_if(blocks_.begin(), blocks_.end(), [](uint8_t b) { return b > 0; }));
}

int ExecutorPool::button_blocks(int page) const noexcept {
    return page >= 1 && page <= kMaxPages ? blocks_[static_cast<std::size_t>(page - 1)] : 0;
}

bool ExecutorPool::add_page() {
    const int pages = page_count();
    if (pages >= kMaxPages) return false;
    std::array<uint8_t, kMaxPages> next = blocks_;
    next[static_cast<std::size_t>(pages)] = kDefaultButtonBlocks;
    apply_layout(next);
    return true;
}

bool ExecutorPool::add_button_block(int page) {
    if (button_blocks(page) < 1 || button_blocks(page) >= kMaxButtonBlocks) return false;
    std::array<uint8_t, kMaxPages> next = blocks_;
    ++next[static_cast<std::size_t>(page - 1)];
    apply_layout(next);
    return true;
}

bool ExecutorPool::set_layout(const std::vector<uint8_t>& blocks_per_page) {
    if (blocks_per_page.empty() || blocks_per_page.size() > static_cast<std::size_t>(kMaxPages)) return false;
    std::array<uint8_t, kMaxPages> next{};
    for (std::size_t i = 0; i < blocks_per_page.size(); ++i) {
        if (blocks_per_page[i] < 1 || blocks_per_page[i] > kMaxButtonBlocks) return false;
        next[i] = blocks_per_page[i];
    }
    apply_layout(next);
    return true;
}

std::vector<uint8_t> ExecutorPool::layout() const {
    return std::vector<uint8_t>(blocks_.begin(), blocks_.begin() + page_count());
}

Cuelist* ExecutorPool::cuelist(int exec) noexcept { return valid(exec) ? slot(exec).cuelist : nullptr; }
const Cuelist* ExecutorPool::cuelist(int exec) const noexcept { return valid(exec) ? slot(exec).cuelist : nullptr; }
PlaybackEngine* ExecutorPool::playback(int exec) noexcept { return valid(exec) ? slot(exec).playback : nullptr; }
const PlaybackEngine* ExecutorPool::playback(int exec) const noexcept { return valid(exec) ? slot(exec).playback : nullptr; }

bool ExecutorPool::select(int exec) noexcept {
    if (!valid(exec)) return false;
    selected_ = exec;
    return true;
}

const std::string& ExecutorPool::name(int exec) const noexcept { return valid(exec) ? slot(exec).name : kEmpty; }

void ExecutorPool::set_name(int exec, std::string name) {
    if (valid(exec)) slot(exec).name = std::move(name);
}

float ExecutorPool::level(int exec) const noexcept { return valid(exec) ? slot(exec).level : 0.0f; }

namespace {
constexpr std::array<ExecutorMode, 8> kAllModes{ExecutorMode::Playback,   ExecutorMode::Velocidad1, ExecutorMode::Velocidad2,
                                                ExecutorMode::Velocidad3, ExecutorMode::Velocidad4, ExecutorMode::RateMaster,
                                                ExecutorMode::ExecTime,   ExecutorMode::ProgTime};
}

const char* executor_mode_name(ExecutorMode mode) noexcept {
    switch (mode) {
    case ExecutorMode::Playback: return "Playback";
    case ExecutorMode::Velocidad1: return "Velocidad1";
    case ExecutorMode::Velocidad2: return "Velocidad2";
    case ExecutorMode::Velocidad3: return "Velocidad3";
    case ExecutorMode::Velocidad4: return "Velocidad4";
    case ExecutorMode::RateMaster: return "RateMaster";
    case ExecutorMode::ExecTime: return "ExecTime";
    case ExecutorMode::ProgTime: return "ProgTime";
    }
    return "Playback";
}

std::optional<ExecutorMode> executor_mode_from_name(std::string_view name) noexcept {
    if (name == "SpeedMaster") return ExecutorMode::Velocidad1; // nombre previo a los cuatro masters
    for (const ExecutorMode m : kAllModes) {
        if (name == executor_mode_name(m)) return m;
    }
    return std::nullopt;
}

float speed_bpm_from_fader(float fader) noexcept {
    const float f = std::isfinite(fader) ? std::clamp(fader, 0.0f, 1.0f) : 0.0f;
    return kSpeedMasterMinBpm + f * (kSpeedMasterMaxBpm - kSpeedMasterMinBpm);
}

float rate_from_fader(float fader) noexcept {
    const float f = std::isfinite(fader) ? std::clamp(fader, 0.0f, 1.0f) : 0.5f;
    return kRateMasterMin * std::pow(kRateMasterMax / kRateMasterMin, f); // 0.25x .. 4x, 0.5 -> 1.0x
}

float exec_time_from_fader(float fader) noexcept {
    const float f = std::isfinite(fader) ? std::clamp(fader, 0.0f, 1.0f) : 0.0f;
    return f * kExecTimeMaxSeconds;
}

float prog_time_from_fader(float fader) noexcept {
    const float f = std::isfinite(fader) ? std::clamp(fader, 0.0f, 1.0f) : 0.0f;
    return f * kProgTimeMaxSeconds;
}

ExecutorMode ExecutorPool::mode(int exec) const noexcept { return valid(exec) ? slot(exec).mode : ExecutorMode::Playback; }

void ExecutorPool::set_mode(int exec, ExecutorMode mode) noexcept {
    if (!valid(exec)) return;
    Slot& s = slot(exec);
    if (s.mode == mode) return;
    const ExecutorMode previous = s.mode;
    s.mode = mode;
    if (mode != ExecutorMode::Playback) {
        s.playback->stop(); // un master no mantiene su cuelist en marcha
        s.flash = false;
        s.flash_started = false;
    }
    apply_mode_masters();
    const bool other = std::any_of(ids_.begin(), ids_.end(), [&](int id) { return slot(id).mode == previous; });
    if (!other) release_mode_master(previous);
}

// Nadie gobierna ya ese master: vuelve a su estado manual (los de velocidad conservan su último BPM).
void ExecutorPool::release_mode_master(ExecutorMode previous) noexcept {
    if (previous == ExecutorMode::ExecTime) set_exec_time(false, 0.0f);
    if (previous == ExecutorMode::ProgTime) programmer_.set_program_time(false, 0.0f);
}

float ExecutorPool::mode_value(int exec) const noexcept {
    if (!valid(exec)) return 0.0f;
    const Slot& s = slot(exec);
    switch (s.mode) {
    case ExecutorMode::Velocidad1: case ExecutorMode::Velocidad2: case ExecutorMode::Velocidad3: case ExecutorMode::Velocidad4:
        return speed_bpm_from_fader(s.level);
    case ExecutorMode::RateMaster: return rate_from_fader(s.level);
    case ExecutorMode::ExecTime: return exec_time_from_fader(s.level);
    case ExecutorMode::ProgTime: return prog_time_from_fader(s.level);
    case ExecutorMode::Playback: break;
    }
    return s.level;
}

// Aplica los faders de modo a los masters del motor. Un master sin ejecutor asignado no se toca (Exec Time vuelve a su
// estado manual solo si lo gobernaba un ejecutor).
void ExecutorPool::apply_mode_masters() noexcept {
    float rate = 1.0f;
    for (const int exec : ids_) {
        const Slot& s = slot(exec);
        switch (s.mode) {
        case ExecutorMode::Velocidad1: case ExecutorMode::Velocidad2: case ExecutorMode::Velocidad3: case ExecutorMode::Velocidad4:
            programmer_.fx().speed(static_cast<std::size_t>(speed_master_index(s.mode))).set_bpm(speed_bpm_from_fader(s.level));
            break;
        case ExecutorMode::ProgTime: programmer_.set_program_time(true, prog_time_from_fader(s.level)); break;
        case ExecutorMode::RateMaster: rate = rate_from_fader(s.level); break;
        case ExecutorMode::ExecTime:
            exec_time_enabled_ = true;
            exec_time_ = exec_time_from_fader(s.level);
            break;
        case ExecutorMode::Playback: break;
        }
    }
    rate_master_ = rate;
}

uint8_t ExecutorPool::get_speed_master_link(int exec) const noexcept { return valid(exec) ? slot(exec).speed_link : uint8_t{0}; }

void ExecutorPool::set_speed_master_link(int exec, uint8_t link) {
    if (!valid(exec)) return;
    Slot& s = slot(exec);
    s.speed_link = link > FxEngine::kSpeedMasterCount ? uint8_t{0} : link;
    programmer_.fx().set_owner_speed_link(s.playback->fx_owner(), s.speed_link);
    // El efecto de botón (no es de un cue) sigue el mismo master mientras haya vínculo.
    if (const ExecutorFx* assigned = fx(exec); assigned && s.speed_link > 0) {
        for (const EffectInstance& e : programmer_.fx().effects()) {
            if (e.preset != assigned->preset || e.fixtures.empty() || e.fixtures.front() != assigned->fixtures.front()) continue;
            if (EffectInstance* live = programmer_.fx().find(e.id)) {
                live->follow_master = true;
                live->speed_master = static_cast<uint8_t>(s.speed_link - 1);
            }
        }
    }
}

void ExecutorPool::sync_engine_masters() {
    for (const int exec : ids_) programmer_.fx().set_owner_speed_link(slot(exec).playback->fx_owner(), slot(exec).speed_link);
    apply_mode_masters();
}

void ExecutorPool::set_level(int exec, float level) noexcept {
    if (!valid(exec)) return;
    slot(exec).level = std::clamp(level, 0.0f, 1.0f);
    if (slot(exec).mode != ExecutorMode::Playback) apply_mode_masters();
}

bool ExecutorPool::flash(int exec) const noexcept { return valid(exec) && slot(exec).flash; }

void ExecutorPool::set_flash(int exec, bool pressed) {
    if (!valid(exec)) return;
    Slot& s = slot(exec);
    if (pressed == s.flash || (pressed && s.mode != ExecutorMode::Playback)) return;
    s.flash = pressed;
    if (pressed && s.playback->state() == TransportState::Stopped) {
        apply_time_override(s);
        s.flash_started = s.playback->go();
    } else if (!pressed && s.flash_started) {
        s.playback->stop();
        s.flash_started = false;
    }
}

uint32_t ExecutorPool::color(int exec) const noexcept { return valid(exec) ? slot(exec).color : kNoExecutorColor; }

void ExecutorPool::set_color(int exec, uint32_t rgba) noexcept {
    if (valid(exec)) slot(exec).color = rgba;
}

ButtonMode ExecutorPool::button_mode(int exec) const noexcept {
    return valid(exec) ? slot(exec).button_mode : ButtonMode::Toggle;
}

void ExecutorPool::set_button_mode(int exec, ButtonMode mode) noexcept {
    if (valid(exec)) slot(exec).button_mode = mode;
}

bool ExecutorPool::assign_fx(int exec, FxPreset preset, std::vector<uint32_t> fixtures) {
    if (!valid(exec) || fixtures.empty() || preset == FxPreset::Custom) return false;
    slot(exec).fx = ExecutorFx{preset, std::move(fixtures)};
    return true;
}

void ExecutorPool::clear_fx(int exec) {
    if (!valid(exec) || !slot(exec).fx) return;
    set_fx_running(exec, false);
    slot(exec).fx.reset();
}

const ExecutorFx* ExecutorPool::fx(int exec) const noexcept {
    return valid(exec) && slot(exec).fx ? &*slot(exec).fx : nullptr;
}

bool ExecutorPool::fx_running(int exec) const noexcept {
    const ExecutorFx* assigned = fx(exec);
    if (!assigned) return false;
    return std::any_of(programmer_.fx().effects().begin(), programmer_.fx().effects().end(), [&](const EffectInstance& e) {
        return e.preset == assigned->preset &&
               std::find(e.fixtures.begin(), e.fixtures.end(), assigned->fixtures.front()) != e.fixtures.end();
    });
}

void ExecutorPool::set_fx_running(int exec, bool on) {
    const ExecutorFx* assigned = fx(exec);
    if (!assigned || on == fx_running(exec)) return;
    if (on) {
        programmer_.fx().add_preset(assigned->preset, assigned->fixtures);
        if (slot(exec).speed_link > 0) set_speed_master_link(exec, slot(exec).speed_link); // el efecto nuevo sigue el master
    } else {
        programmer_.fx().stomp(assigned->fixtures, fx_preset_scope(assigned->preset)); // sin marcar el programador
    }
}

bool ExecutorPool::set_button_target(int exec, ButtonTarget target, float cue, std::string macro) {
    if (!valid(exec)) return false;
    if (target == ButtonTarget::Cue && !(cue > 0.0f)) return false;
    if (target == ButtonTarget::Macro && (macro.empty() || macro.size() > kMaxMacroLength)) return false;
    Slot& s = slot(exec);
    s.button_target = target;
    s.button_cue = target == ButtonTarget::Cue ? cue : 0.0f;
    s.button_macro = target == ButtonTarget::Macro ? std::move(macro) : std::string{};
    return true;
}

ButtonTarget ExecutorPool::button_target(int exec) const noexcept { return valid(exec) ? slot(exec).button_target : ButtonTarget::Cuelist; }
float ExecutorPool::button_cue(int exec) const noexcept { return valid(exec) ? slot(exec).button_cue : 0.0f; }
const std::string& ExecutorPool::button_macro(int exec) const noexcept { return valid(exec) ? slot(exec).button_macro : kEmpty; }

std::vector<std::string> ExecutorPool::take_macros() { return std::exchange(pending_macros_, {}); }

void ExecutorPool::press_button(int exec, bool pressed) {
    if (!valid(exec)) return;
    Slot& s = slot(exec);
    if (s.mode != ExecutorMode::Playback) { // botón de un master: TAP / 1.0x / OFF
        if (!pressed) return;
        if (const int vi = speed_master_index(s.mode); vi >= 0) {
            const float bpm = programmer_.fx().speed(static_cast<std::size_t>(vi)).tap_tempo();
            if (bpm > 0.0f) s.level = std::clamp((bpm - kSpeedMasterMinBpm) / (kSpeedMasterMaxBpm - kSpeedMasterMinBpm), 0.0f, 1.0f);
        } else {
            s.level = s.mode == ExecutorMode::RateMaster ? 0.5f : 0.0f;
        }
        apply_mode_masters();
        return;
    }
    if (s.button_target == ButtonTarget::Macro) {
        if (pressed && pending_macros_.size() < 32) pending_macros_.push_back(s.button_macro);
        return;
    }
    if (s.button_target == ButtonTarget::Cue && !s.fx) {
        // Salto a un cue concreto: Go/Toggle actúan al pulsar (Toggle apaga si ya está en ese cue); Flash/Temp, mientras se mantiene.
        const auto fire = [&] {
            apply_time_override(s);
            s.release_left = -1.0f;
            return s.playback->goto_cue(s.button_cue);
        };
        switch (s.button_mode) {
        case ButtonMode::Go:
            if (pressed) fire();
            return;
        case ButtonMode::Toggle:
            if (!pressed) return;
            if (running(exec) && s.playback->current_cue() && same_cue_number(*s.playback->current_cue(), s.button_cue)) {
                off(exec);
            } else {
                fire();
            }
            return;
        case ButtonMode::Flash:
        case ButtonMode::Temp:
            if (pressed && s.playback->state() == TransportState::Stopped) {
                s.flash_started = fire();
            } else if (!pressed && s.flash_started) {
                s.playback->stop();
                s.flash_started = false;
            }
            return;
        }
    }
    if (s.fx) {
        if (s.button_mode == ButtonMode::Toggle) {
            if (pressed) set_fx_running(exec, !fx_running(exec));
        } else {
            set_fx_running(exec, pressed);
        }
    }
    switch (s.button_mode) {
    case ButtonMode::Toggle:
        if (!pressed) return;
        if (running(exec)) {
            off(exec);
        } else {
            go(exec);
        }
        return;
    case ButtonMode::Flash:
        set_flash(exec, pressed);
        return;
    case ButtonMode::Go:
        if (pressed) go(exec);
        return;
    case ButtonMode::Temp:
        if (pressed && s.playback->state() == TransportState::Stopped) {
            s.flash_started = go(exec);
        } else if (!pressed && s.flash_started) {
            s.playback->stop();
            s.flash_started = false;
        }
        return;
    }
}

bool ExecutorPool::uses_exec_time(int exec) const noexcept { return valid(exec) && slot(exec).use_exec_time; }

void ExecutorPool::set_uses_exec_time(int exec, bool enabled) noexcept {
    if (!valid(exec)) return;
    slot(exec).use_exec_time = enabled;
    apply_time_override(slot(exec));
}

bool ExecutorPool::tracking(int exec) const noexcept { return !valid(exec) || slot(exec).cuelist->tracking(); }

void ExecutorPool::set_tracking(int exec, bool enabled) noexcept {
    if (valid(exec)) slot(exec).cuelist->set_tracking(enabled);
}

void ExecutorPool::set_exec_time(bool enabled, float seconds) noexcept {
    exec_time_enabled_ = enabled;
    exec_time_ = std::max(seconds, 0.0f);
    for (const int exec : ids_) apply_time_override(slot(exec));
}

void ExecutorPool::apply_time_override(Slot& s) noexcept {
    s.playback->set_time_override(exec_time_enabled_ && s.use_exec_time ? std::optional<float>(exec_time_) : std::nullopt);
}

DimmerMixMode ExecutorPool::dimmer_mix_mode(int exec) const noexcept { return valid(exec) ? slot(exec).mix_mode : DimmerMixMode::HTP; }
void ExecutorPool::set_dimmer_mix_mode(int exec, DimmerMixMode mode) noexcept {
    if (valid(exec)) slot(exec).mix_mode = mode;
}
bool ExecutorPool::auto_off_on_overwritten(int exec) const noexcept { return valid(exec) && slot(exec).auto_off; }
void ExecutorPool::set_auto_off_on_overwritten(int exec, bool enabled) noexcept {
    if (valid(exec)) slot(exec).auto_off = enabled;
}

void ExecutorPool::set_grand_master(float level) noexcept { grand_master_ = std::clamp(level, 0.0f, 1.0f); }

bool ExecutorPool::go(int exec) {
    if (!valid(exec) || slot(exec).mode != ExecutorMode::Playback) return false;
    apply_time_override(slot(exec));
    slot(exec).release_left = -1.0f; // volver a disparar cancela un apagado automático en curso
    return slot(exec).playback->go();
}

bool ExecutorPool::pause(int exec) { return valid(exec) && slot(exec).playback->pause(); }

void ExecutorPool::off(int exec) {
    if (!valid(exec)) return;
    slot(exec).release_left = -1.0f;
    slot(exec).playback->stop();
}

bool ExecutorPool::running(int exec) const noexcept {
    return valid(exec) && slot(exec).playback->state() != TransportState::Stopped;
}

bool ExecutorPool::assign(int exec, Cuelist&& cuelist, std::string name, float level) {
    mix_valid_ = false;
    if (!valid(exec) || exec == 1) return false;
    Slot& s = slot(exec);
    s.playback->stop();
    s.cuelist->replace_all(std::move(cuelist));
    s.name = std::move(name);
    s.level = std::clamp(level, 0.0f, 1.0f);
    return true;
}

void ExecutorPool::remap_fixture(uint32_t from, uint32_t to) {
    mix_valid_ = false;
    for (const int exec : ids_) {
        Slot& s = slot(exec);
        if (s.fx) {
            for (uint32_t& f : s.fx->fixtures) f = remap_target(f, from, to);
        }
        s.cuelist->remap_fixture(from, to);
    }
}

bool ExecutorPool::clear(int exec) {
    mix_valid_ = false;
    if (!valid(exec)) return false;
    Slot& s = slot(exec);
    s.playback->stop();
    s.flash = s.flash_started = false;
    s.release_left = -1.0f;
    s.fx.reset();
    set_speed_master_link(exec, 0);
    s.button_target = ButtonTarget::Cuelist;
    s.button_cue = 0.0f;
    s.button_macro.clear();
    s.cuelist->replace_all(Cuelist{});
    if (exec > 1) s.name = default_name(exec);
    return true;
}

void ExecutorPool::reset() {
    mix_valid_ = false;
    release_mode_master(ExecutorMode::ProgTime);
    pending_macros_.clear();
    for (const int exec : ids_) {
        Slot& s = slot(exec);
        s.playback->stop();
        s.flash = s.flash_started = false;
        s.level = 1.0f;
        s.mode = ExecutorMode::Playback;
        s.speed_link = 0;
        programmer_.fx().set_owner_speed_link(s.playback->fx_owner(), 0);
        s.button_mode = ButtonMode::Toggle;
        s.button_target = ButtonTarget::Cuelist;
        s.button_cue = 0.0f;
        s.button_macro.clear();
        s.color = kNoExecutorColor;
        s.use_exec_time = false;
        s.cuelist->set_tracking(true);
        s.mix_mode = DimmerMixMode::HTP;
        s.auto_off = false;
        s.release_left = -1.0f;
        s.fx.reset();
        s.name.clear(); // sin restos de nombres anteriores (también el ejecutor 1)
        if (exec > 1) s.cuelist->replace_all(Cuelist{});
        s.name = default_name(exec); // "Main" / "Exec N" / "Sin asignar": el estado vacío que muestra la GUI
    }
    apply_layout({static_cast<uint8_t>(kDefaultButtonBlocks)}); // un show nuevo vuelve a la página base con sus dos bloques
    selected_ = 1;
    rate_master_ = 1.0f;
    set_exec_time(false, 0.0f);
    grand_master_ = 1.0f;
    blackout_ = false;
}

namespace {

// Luminarias (destinos) con salida en un playback.
std::vector<uint32_t> output_fixtures(const PlaybackEngine& playback) {
    std::vector<uint32_t> ids;
    for (const auto& [k, v] : playback.output()) ids.push_back(key_fixture(k));
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

} // namespace

// `winner` (en Pisar) acaba de activarse: los ejecutores con auto-off cuyas luminarias cubre por completo se apagan.
void ExecutorPool::auto_off_overwritten(const Slot& winner) {
    const std::vector<uint32_t> covered = output_fixtures(*winner.playback);
    if (covered.empty()) return;
    for (const int exec : ids_) {
        Slot& other = slot(exec);
        if (&other == &winner || !other.auto_off || other.release_left >= 0.0f) continue;
        if (other.playback->state() == TransportState::Stopped || other.playback == winner.playback) continue;
        const std::vector<uint32_t> theirs = output_fixtures(*other.playback);
        if (!theirs.empty() && std::includes(covered.begin(), covered.end(), theirs.begin(), theirs.end())) {
            other.release_left = kAutoOffFadeSeconds;
        }
    }
}

void ExecutorPool::update(float dt_seconds, UniverseBuffer& buffer) {
    // Avanzar y detectar activaciones (cambio de cue o arranque) para la prioridad LTP.
    std::vector<Slot*>& order = order_; // reservado al inicio: clear() no libera y push_back no asigna
    order.clear();
    for (const int exec : ids_) {
        Slot& s = slot(exec);
        apply_time_override(s);
        s.playback->tick(dt_seconds * rate_master_);
        for (std::string& line : s.playback->take_cue_commands()) queue_macro(std::move(line)); // CMD de los cues disparados
        const auto state = s.playback->state();
        const auto cue = s.playback->current_cue();
        if (state != TransportState::Stopped && (state != s.last_state || cue != s.last_cue)) {
            s.activation = ++activation_counter_;
            if (s.mix_mode == DimmerMixMode::LTP_Override && s.release_left < 0.0f) auto_off_overwritten(s);
        }
        s.last_state = state;
        s.last_cue = cue;
        order.push_back(&s);
    }
    std::sort(order.begin(), order.end(), [](const Slot* a, const Slot* b) { return a->activation < b->activation; });

    // Primera pasada: niveles efectivos (con el apagado automático) y una firma de todo lo que determina la mezcla. Mientras
    // los ejecutores en marcha no cambien de salida, nivel ni modo, la mezcla del ciclo anterior sigue siendo válida.
    std::vector<ActiveEntry>& active = active_;
    active.clear();
    uint64_t signature = 0x9E3779B97F4A7C15ull;
    const auto fold = [&signature](uint64_t v) { signature = (signature ^ v) * 0x100000001B3ull; signature ^= signature >> 29; };
    for (Slot* s : order) {
        if (s->playback->state() == TransportState::Stopped) {
            s->release_left = -1.0f;
            continue;
        }
        float level = s->flash ? 1.0f : s->level;
        if (s->release_left >= 0.0f) { // apagado automático: el nivel baja linealmente y al llegar a 0 se libera
            s->release_left -= std::max(dt_seconds, 0.0f);
            if (s->release_left <= 0.0f) {
                s->release_left = -1.0f;
                s->playback->stop();
                continue;
            }
            level *= s->release_left / kAutoOffFadeSeconds;
        }
        active.push_back({s, level});
        fold(reinterpret_cast<uintptr_t>(s->playback));
        fold(s->playback->output_revision());
        fold(std::bit_cast<uint32_t>(level));
        fold(static_cast<uint64_t>(s->mix_mode));
    }
    if (!mix_valid_ || signature != mix_signature_) {
        mix_valid_ = true;
        mix_signature_ = signature;
        mix_.begin_frame();
        for (const ActiveEntry& entry : active) {
            const Slot* s = entry.slot;
            const float level = entry.level;
            const bool override_dimmer = s->mix_mode == DimmerMixMode::LTP_Override;
            for (const auto& [k, v] : s->playback->output()) {
                if (key_attribute(k) == AttributeType::Dimmer) {
                    const float scaled = v * level;
                    bool fresh = false;
                    float& mixed = mix_.slot(k, scaled, fresh);
                    if (!fresh) mixed = override_dimmer ? scaled : std::max(mixed, scaled);
                } else if (level > 0.0f) {
                    mix_.put(k, v); // LTP: el activado más tarde sobrescribe
                }
            }
        }
    }
    programmer_.advance(dt_seconds);
    programmer_.apply(buffer, mix_, blackout_ ? 0.0f : grand_master_);
}

} // namespace cuedmx::core
