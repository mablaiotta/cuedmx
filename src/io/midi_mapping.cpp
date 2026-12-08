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


#include "cuedmx/io/midi_mapping.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/playback_engine.hpp"

namespace cuedmx::io {

namespace {

struct TargetInfo {
    MidiTarget target;
    std::string_view name;
    std::string_view label;
};

constexpr std::array<TargetInfo, kMidiTargetCount> kTargets{{
    {MidiTarget::GrandMaster, "grand_master", "Grand Master"},
    {MidiTarget::Blackout, "blackout", "Blackout"},
    {MidiTarget::ExecFader, "exec_fader", "Fader de ejecutor"},
    {MidiTarget::ExecGo, "exec_go", "Go de ejecutor"},
    {MidiTarget::ExecPause, "exec_pause", "Pausa de ejecutor"},
    {MidiTarget::ExecBack, "exec_back", "Atrás de ejecutor"},
    {MidiTarget::ExecFlash, "exec_flash", "Flash de ejecutor"},
    {MidiTarget::ExecButton, "exec_button", "Botón de ejecutor"},
    {MidiTarget::ExecOff, "exec_off", "Off de ejecutor"},
    {MidiTarget::CueGo, "cue_go", "Cue: Go"},
    {MidiTarget::CuePause, "cue_pause", "Cue: Pausa"},
    {MidiTarget::CueBack, "cue_back", "Cue: Atrás"},
    {MidiTarget::CueOff, "cue_off", "Cue: Off"},
}};

const TargetInfo& info(MidiTarget target) noexcept { return kTargets[static_cast<std::size_t>(target)]; }

constexpr std::string_view source_name(MidiSource s) noexcept {
    return s == MidiSource::Note ? "note" : s == MidiSource::ControlChange ? "cc" : "pitchbend";
}

bool matches(const MidiBinding& b, const MidiMessage& m) noexcept {
    if (b.channel != 0 && b.channel != m.channel) return false;
    switch (b.source) {
    case MidiSource::Note: return (m.type == MidiType::NoteOn || m.type == MidiType::NoteOff) && m.number == b.number;
    case MidiSource::ControlChange: return m.type == MidiType::ControlChange && m.number == b.number;
    case MidiSource::PitchBend: return m.type == MidiType::PitchBend;
    }
    return false;
}

std::optional<MidiSource> source_of(const MidiMessage& m) noexcept {
    switch (m.type) {
    case MidiType::NoteOn:
    case MidiType::NoteOff: return MidiSource::Note;
    case MidiType::ControlChange: return MidiSource::ControlChange;
    case MidiType::PitchBend: return MidiSource::PitchBend;
    }
    return std::nullopt;
}

// Mensaje aceptable para aprender un destino: continuos -> CC / Pitch Bend; botones -> Note On / CC.
bool learnable(MidiTarget target, const MidiMessage& m) noexcept {
    if (midi_target_is_continuous(target)) return m.type == MidiType::ControlChange || m.type == MidiType::PitchBend;
    return m.type == MidiType::NoteOn || m.type == MidiType::ControlChange;
}

} // namespace

std::string_view midi_target_name(MidiTarget target) noexcept { return info(target).name; }
std::string_view midi_target_label(MidiTarget target) noexcept { return info(target).label; }

std::optional<MidiTarget> midi_target_from_name(std::string_view name) noexcept {
    for (const auto& t : kTargets) {
        if (t.name == name) return t.target;
    }
    return std::nullopt;
}

bool midi_target_uses_exec(MidiTarget target) noexcept {
    return target >= MidiTarget::ExecFader && target <= MidiTarget::ExecOff;
}

bool midi_target_is_continuous(MidiTarget target) noexcept {
    return target == MidiTarget::GrandMaster || target == MidiTarget::ExecFader;
}

std::string describe_midi_source(const MidiBinding& b) {
    std::string out = b.channel == 0 ? "Cualquier canal" : "Canal " + std::to_string(b.channel);
    switch (b.source) {
    case MidiSource::Note: return out + " · Nota " + std::to_string(b.number);
    case MidiSource::ControlChange: return out + " · CC " + std::to_string(b.number);
    case MidiSource::PitchBend: return out + " · Pitch Bend";
    }
    return out;
}

core::json::Value midi_bindings_to_json(const std::vector<MidiBinding>& bindings) {
    core::json::Value arr = core::json::Value::array();
    for (const auto& b : bindings) {
        core::json::Value o = core::json::Value::object();
        o.set("target", midi_target_name(b.target));
        if (midi_target_uses_exec(b.target)) o.set("exec", b.exec);
        o.set("source", source_name(b.source));
        o.set("channel", b.channel);
        o.set("number", b.number);
        arr.push_back(std::move(o));
    }
    return arr;
}

bool midi_bindings_from_json(const core::json::Value& value, std::vector<MidiBinding>& out) {
    if (!value.is_array()) return false;
    std::vector<MidiBinding> result;
    for (const auto& item : value.as_array()) {
        if (!item.is_object()) continue;
        const auto* target = item.find("target");
        const auto* source = item.find("source");
        const auto* channel = item.find("channel");
        const auto* number = item.find("number");
        if (!target || !target->is_string() || !source || !source->is_string() || !channel || !channel->is_number() || !number ||
            !number->is_number()) {
            continue;
        }
        const auto t = midi_target_from_name(target->as_string());
        if (!t) continue;
        MidiBinding b;
        b.target = *t;
        if (source->as_string() == "note") b.source = MidiSource::Note;
        else if (source->as_string() == "cc") b.source = MidiSource::ControlChange;
        else if (source->as_string() == "pitchbend") b.source = MidiSource::PitchBend;
        else continue;
        const double ch = channel->as_number(), nr = number->as_number();
        if (ch < 0 || ch > 16 || nr < 0 || nr > 127) continue;
        b.channel = static_cast<uint8_t>(ch);
        b.number = static_cast<uint8_t>(nr);
        if (midi_target_uses_exec(b.target)) {
            const auto* exec = item.find("exec");
            const int e = exec && exec->is_number() ? static_cast<int>(exec->as_number()) : 0;
            if (e < 1 || e > core::kMaxExecId) continue; // la existencia del ejecutor se comprueba al despachar (y las asignaciones antiguas se migran)
            b.exec = e;
        }
        if (midi_target_is_continuous(b.target) && b.source == MidiSource::Note) continue;
        result.push_back(b);
    }
    out = std::move(result);
    return true;
}

void MidiMapper::set_binding_locked(const MidiBinding& binding) {
    const bool by_exec = midi_target_uses_exec(binding.target);
    const auto it = std::find_if(bindings_.begin(), bindings_.end(), [&](const Entry& e) {
        return e.binding.target == binding.target && (!by_exec || e.binding.exec == binding.exec);
    });
    if (it != bindings_.end()) {
        *it = Entry{binding, false};
    } else {
        bindings_.push_back(Entry{binding, false});
    }
    ++revision_;
}

void MidiMapper::set_binding(const MidiBinding& binding) {
    std::lock_guard lock(mutex_);
    set_binding_locked(binding);
}

void MidiMapper::remove_binding(MidiTarget target, int exec) {
    std::lock_guard lock(mutex_);
    const bool by_exec = midi_target_uses_exec(target);
    const auto removed = std::remove_if(bindings_.begin(), bindings_.end(), [&](const Entry& e) {
        return e.binding.target == target && (!by_exec || e.binding.exec == exec);
    });
    if (removed != bindings_.end()) {
        bindings_.erase(removed, bindings_.end());
        ++revision_;
    }
}

void MidiMapper::set_bindings(std::vector<MidiBinding> bindings) {
    std::lock_guard lock(mutex_);
    bindings_.clear();
    for (const auto& b : bindings) set_binding_locked(b);
    ++revision_;
}

void MidiMapper::clear() {
    std::lock_guard lock(mutex_);
    bindings_.clear();
    learn_.reset();
    ++revision_;
}

std::vector<MidiBinding> MidiMapper::bindings() const {
    std::lock_guard lock(mutex_);
    std::vector<MidiBinding> out;
    out.reserve(bindings_.size());
    for (const auto& e : bindings_) out.push_back(e.binding);
    return out;
}

void MidiMapper::start_learn(MidiTarget target, int exec) {
    std::lock_guard lock(mutex_);
    MidiBinding b;
    b.target = target;
    b.exec = core::ExecutorPool::valid_id(exec) ? exec : 1;
    learn_ = b;
}

void MidiMapper::cancel_learn() {
    std::lock_guard lock(mutex_);
    learn_.reset();
}

std::optional<MidiBinding> MidiMapper::learning() const {
    std::lock_guard lock(mutex_);
    return learn_;
}

std::optional<MidiMessage> MidiMapper::last_message() const {
    std::lock_guard lock(mutex_);
    return last_;
}

uint64_t MidiMapper::message_count() const {
    std::lock_guard lock(mutex_);
    return count_;
}

uint64_t MidiMapper::revision() const {
    std::lock_guard lock(mutex_);
    return revision_;
}

void MidiMapper::set_exec_offset(int offset) {
    std::lock_guard lock(mutex_);
    exec_offset_ = std::clamp(offset, 0, core::kMaxExecId - 1);
}

int MidiMapper::exec_offset() const {
    std::lock_guard lock(mutex_);
    return exec_offset_;
}

bool MidiMapper::dispatch(const MidiMessage& message, core::ExecutorPool& pool) {
    std::lock_guard lock(mutex_);
    return dispatch_locked(message, pool);
}

std::size_t MidiMapper::dispatch_pending(MidiQueue& queue, core::ExecutorPool& pool) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return 0;
    std::size_t n = 0;
    MidiMessage message;
    while (queue.pop(message)) {
        dispatch_locked(message, pool);
        ++n;
    }
    return n;
}

bool MidiMapper::dispatch_locked(const MidiMessage& m, core::ExecutorPool& pool) {
    last_ = m;
    ++count_;

    if (learn_) {
        if (!learnable(learn_->target, m)) return false;
        MidiBinding b = *learn_;
        b.source = *source_of(m);
        b.channel = m.channel;
        b.number = m.type == MidiType::PitchBend ? 0 : m.number;
        learn_.reset();
        set_binding_locked(b);
        return true;
    }

    bool acted = false;
    for (auto& entry : bindings_) {
        const MidiBinding& b = entry.binding;
        if (!matches(b, m)) continue;

        if (midi_target_is_continuous(b.target)) {
            if (m.type == MidiType::NoteOn || m.type == MidiType::NoteOff) continue;
            if (b.target == MidiTarget::GrandMaster) pool.set_grand_master(m.normalized());
            else if (const int exec = exec_of(b); pool.valid(exec)) pool.set_level(exec, m.normalized());
            acted = true;
            continue;
        }

        // Botones: Note On / Note Off, o CC (>= 64 pulsado, < 64 suelto; actúa solo en el flanco).
        bool pressed = false, released = false;
        if (m.type == MidiType::NoteOn) {
            pressed = true;
        } else if (m.type == MidiType::NoteOff) {
            released = true;
        } else if (m.type == MidiType::ControlChange) {
            const bool now_down = m.value >= 64;
            pressed = now_down && !entry.down;
            released = !now_down && entry.down;
            entry.down = now_down;
        } else {
            continue;
        }
        if (!pressed && !released) continue;

        const int exec = exec_of(b);
        switch (b.target) {
        case MidiTarget::Blackout:
            if (m.type == MidiType::ControlChange) pool.set_blackout(pressed);
            else if (pressed) pool.set_blackout(!pool.blackout());
            else continue;
            break;
        case MidiTarget::ExecFlash:
            if (pool.valid(exec)) pool.set_flash(exec, pressed);
            break;
        case MidiTarget::ExecButton:
            if (!pool.valid(exec)) continue;
            pool.press_button(exec, pressed);
            break;
        case MidiTarget::ExecOff:
        case MidiTarget::CueOff:
            if (pressed) pool.off(exec);
            else continue;
            break;
        case MidiTarget::ExecGo:
        case MidiTarget::CueGo:
            if (pressed) pool.go(exec);
            else continue;
            break;
        case MidiTarget::ExecPause:
        case MidiTarget::CuePause:
            if (pressed) pool.pause(exec);
            else continue;
            break;
        case MidiTarget::ExecBack:
        case MidiTarget::CueBack:
            if (!pressed) continue;
            if (auto* playback = pool.playback(exec)) playback->back();
            break;
        default: continue;
        }
        acted = true;
    }
    return acted;
}

std::vector<MidiMessage> MidiFeedback::collect(const std::vector<MidiBinding>& bindings, int exec_offset, const core::ExecutorPool& pool) {
    if (bindings.size() != count_ || exec_offset != offset_) { // nuevas asignaciones o cambio de página: reenviar todo
        last_.assign(bindings.size(), -1);
        count_ = bindings.size();
        offset_ = exec_offset;
    }
    std::vector<MidiMessage> out;
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const MidiBinding& b = bindings[i];
        const int exec = midi_target_uses_exec(b.target) ? midi_shifted_exec(b.exec, exec_offset) : 1;
        if (midi_target_uses_exec(b.target) && !pool.valid(exec)) continue;
        const uint8_t channel = b.channel == 0 ? 1 : b.channel;

        if (midi_target_is_continuous(b.target)) { // fader motorizado: posición del nivel
            if (b.source == MidiSource::Note) continue;
            const float level = b.target == MidiTarget::GrandMaster ? pool.grand_master() : pool.level(exec);
            const int value = b.source == MidiSource::PitchBend ? static_cast<int>(level * 16383.0f + 0.5f) : static_cast<int>(level * 127.0f + 0.5f);
            if (last_[i] == value) continue;
            last_[i] = value;
            out.push_back({b.source == MidiSource::PitchBend ? MidiType::PitchBend : MidiType::ControlChange, channel,
                           b.source == MidiSource::PitchBend ? uint8_t{0} : b.number, static_cast<uint16_t>(value)});
            continue;
        }

        // Botones: el LED refleja si el ejecutor corre (Go / Botón / Off), está en flash, en pausa o el blackout activo.
        bool lit = false;
        bool paused_level = false; // botones de transporte/ejecutor: pausa = brillo medio (64)
        switch (b.target) {
        case MidiTarget::Blackout: lit = pool.blackout(); break;
        case MidiTarget::ExecFlash: lit = pool.flash(exec); break;
        case MidiTarget::ExecPause:
        case MidiTarget::CuePause: lit = pool.playback(exec) && pool.playback(exec)->state() == core::TransportState::Paused; break;
        case MidiTarget::ExecBack:
        case MidiTarget::CueBack: continue;
        default:
            paused_level = pool.playback(exec) && pool.playback(exec)->state() == core::TransportState::Paused;
            lit = pool.running(exec) && !paused_level;
            break;
        }
        if (b.source == MidiSource::PitchBend) continue;
        const int value = lit ? 127 : paused_level ? 64 : 0; // 127 activo, 64 pausa, 0 detenido
        if (last_[i] == value) continue;
        last_[i] = value;
        if (b.source == MidiSource::Note) {
            out.push_back({lit || paused_level ? MidiType::NoteOn : MidiType::NoteOff, channel, b.number, static_cast<uint16_t>(value)});
        } else {
            out.push_back({MidiType::ControlChange, channel, b.number, static_cast<uint16_t>(value)});
        }
    }
    return out;
}

} // namespace cuedmx::io
