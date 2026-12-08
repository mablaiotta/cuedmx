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
#include "cuedmx/core/cuelist.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"

namespace cuedmx::core {

namespace {

constexpr float kCueEpsilon = 1e-4f;

bool effects_overlap(const EffectInstance& a, const EffectInstance& b) {
    for (std::size_t i = 0; i < a.component_count; ++i) {
        for (std::size_t j = 0; j < b.component_count; ++j) {
            if (a.components[i].attribute == b.components[j].attribute) return true;
        }
    }
    return false;
}

// Familia de efectos a la que pertenece un atributo (la que frena STOMP).
FxStompScope stomp_scope_of(AttributeType type) noexcept {
    for (const auto scope : {FxStompScope::Dimmer, FxStompScope::Position, FxStompScope::Color}) {
        if (fx_scope_contains(scope, type)) return scope;
    }
    return FxStompScope::All;
}

} // namespace

const char* trigger_type_name(TriggerType type) noexcept {
    switch (type) {
    case TriggerType::Go: return "Go";
    case TriggerType::Follow: return "Follow";
    case TriggerType::Time: return "Time";
    }
    return "Go";
}

std::optional<TriggerType> trigger_type_from_name(std::string_view name) noexcept {
    auto equals = [&](std::string_view other) {
        return name.size() == other.size() &&
               std::equal(name.begin(), name.end(), other.begin(), [](char a, char b) {
                   return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
               });
    };
    for (const auto t : {TriggerType::Go, TriggerType::Follow, TriggerType::Time}) {
        if (equals(trigger_type_name(t))) return t;
    }
    return std::nullopt;
}

const char* mib_mode_name(MibMode mode) noexcept {
    switch (mode) {
    case MibMode::Auto: return "Auto";
    case MibMode::Enabled: return "On";
    case MibMode::Disabled: return "Off";
    }
    return "Auto";
}

std::optional<MibMode> mib_mode_from_name(std::string_view name) noexcept {
    auto equals = [&](std::string_view other) {
        return name.size() == other.size() &&
               std::equal(name.begin(), name.end(), other.begin(), [](char a, char b) {
                   return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
               });
    };
    for (const auto m : {MibMode::Auto, MibMode::Enabled, MibMode::Disabled}) {
        if (equals(mib_mode_name(m))) return m;
    }
    return std::nullopt;
}

bool same_cue_number(float a, float b) noexcept { return std::fabs(a - b) < kCueEpsilon; }

float CueChannelValue::resolve(const PresetManager& presets, uint32_t fixture_id, AttributeType type) const noexcept {
    if (is_referenced) {
        if (const auto v = presets.resolve(preset_id, fixture_id, type)) return *v;
    }
    return raw_value;
}

std::size_t Cue::value_count() const noexcept {
    std::size_t n = 0;
    for (const auto& [id, attrs] : values) n += attrs.size();
    return n;
}

std::size_t Cuelist::count_cues_referencing(uint32_t preset_id) const noexcept {
    return static_cast<std::size_t>(std::count_if(cues_.begin(), cues_.end(), [&](const Cue& cue) {
        for (const auto& [id, attrs] : cue.values) {
            for (const auto& [type, v] : attrs) {
                if (v.is_referenced && v.preset_id == preset_id) return true;
            }
        }
        return false;
    }));
}

const Cue* Cuelist::record_cue(float number, const Programmer& programmer, float fade_in, float fade_out, float delay,
                               bool cue_only, RecordMode mode) {
    if (!(number > 0.0f)) return nullptr;

    // Estado trackeado en `number` antes del cambio (si el cue no existe, el del cue anterior): es lo que hoy
    // hereda el cue siguiente y lo que se le fija con cue only. En una lista Cue Only no hay herencia que proteger.
    const bool protect_next = cue_only && tracking_;
    const auto previous = protect_next ? tracked_values(number, true) : std::unordered_map<uint64_t, CueChannelValue>{};

    auto it = std::lower_bound(cues_.begin(), cues_.end(), number,
                               [](const Cue& c, float n) { return c.number < n && !same_cue_number(c.number, n); });
    if (it == cues_.end() || !same_cue_number(it->number, number)) {
        char label[32];
        std::snprintf(label, sizeof(label), "Cue %g", static_cast<double>(number));
        it = cues_.insert(it, Cue{.number = number, .name = label});
    }
    Cue& cue = *it;
    cue.fade_in = std::max(fade_in, 0.0f);
    cue.fade_out = std::max(fade_out, 0.0f);
    cue.delay = std::max(delay, 0.0f);

    // Claves cuyo valor en este cue cambia (con Overwrite también las que desaparecen).
    std::vector<uint64_t> touched;
    if (mode == RecordMode::Overwrite) {
        for (const auto& [id, attrs] : cue.values) {
            for (const auto& [type, v] : attrs) touched.push_back(attribute_key(id, type));
        }
        cue.values.clear();
        cue.effects.clear();
        cue.stomps.clear();
    }
    for (const auto& [k, v] : programmer.values()) {
        cue.values[key_fixture(k)][key_attribute(k)] = CueChannelValue{v.value, v.is_referenced, v.preset_id};
        touched.push_back(k);
    }
    // Atributos frenados con STOMP: el cue los fija con su valor estático, interrumpiendo el tracking del efecto.
    for (const auto& [k, base] : programmer.stomped()) {
        // Con un valor explícito del programador sobre el atributo frenado, el cue conserva ese valor; el STOMP se graba igual
        // (si no, el efecto del cue anterior seguiría corriendo por tracking sobre el valor nuevo).
        if (!programmer.values().contains(k)) {
            cue.values[key_fixture(k)][key_attribute(k)] = CueChannelValue{base, false, 0};
            touched.push_back(k);
        }
        const StompCommand stomp{key_fixture(k), stomp_scope_of(key_attribute(k))};
        if (std::find(cue.stomps.begin(), cue.stomps.end(), stomp) == cue.stomps.end()) cue.stomps.push_back(stomp);
    }
    // Efectos del programador sobre la selección (los que lanzó la reproducción de un cue ya los trackea el cue origen).
    const auto selection = programmer.selection();
    for (const EffectInstance& e : programmer.fx().effects()) {
        if (e.cue_owner != 0 || e.fade < 0) continue;
        EffectInstance copy = e;
        copy.fixtures.clear();
        for (const uint32_t f : e.fixtures) {
            if (std::find(selection.begin(), selection.end(), f) != selection.end()) copy.fixtures.push_back(f);
        }
        if (copy.fixtures.empty()) continue;
        copy.id = 0;
        copy.cycle = 0.0f;
        // Un fixture no tiene dos efectos sobre el mismo atributo en un mismo cue: el nuevo reemplaza al anterior.
        for (auto& old : cue.effects) {
            if (!effects_overlap(old, copy)) continue;
            std::erase_if(old.fixtures, [&](uint32_t f) { return std::find(copy.fixtures.begin(), copy.fixtures.end(), f) != copy.fixtures.end(); });
        }
        std::erase_if(cue.effects, [](const EffectInstance& old) { return old.fixtures.empty(); });
        cue.effects.push_back(std::move(copy));
    }

    const auto index = static_cast<std::size_t>(it - cues_.begin());
    if (protect_next && index + 1 < cues_.size()) {
        Cue& next = cues_[index + 1];
        for (const uint64_t k : touched) {
            auto& attrs = next.values[key_fixture(k)];
            if (attrs.contains(key_attribute(k))) continue;
            if (const auto prev = previous.find(k); prev != previous.end()) attrs[key_attribute(k)] = prev->second;
            if (attrs.empty()) next.values.erase(key_fixture(k));
        }
    }
    ++revision_;
    return &cues_[index];
}

void Cuelist::remap_fixture(uint32_t from, uint32_t to) {
    for (Cue& cue : cues_) {
        std::map<uint32_t, std::map<AttributeType, CueChannelValue>> values;
        for (auto& [target, attrs] : cue.values) values.emplace(remap_target(target, from, to), std::move(attrs));
        cue.values = std::move(values);
        for (EffectInstance& e : cue.effects) {
            for (uint32_t& f : e.fixtures) f = remap_target(f, from, to);
        }
        for (StompCommand& s : cue.stomps) s.target = remap_target(s.target, from, to);
    }
    ++revision_;
}

bool Cuelist::remove_cue(float number) {
    const auto n = std::erase_if(cues_, [&](const Cue& c) { return same_cue_number(c.number, number); });
    if (n) ++revision_;
    return n != 0;
}

bool Cuelist::insert_cue(Cue cue) {
    if (!(cue.number > 0.0f)) return false;
    auto it = std::lower_bound(cues_.begin(), cues_.end(), cue.number,
                               [](const Cue& c, float n) { return c.number < n && !same_cue_number(c.number, n); });
    if (it != cues_.end() && same_cue_number(it->number, cue.number)) {
        *it = std::move(cue);
    } else {
        cues_.insert(it, std::move(cue));
    }
    ++revision_;
    return true;
}

void Cuelist::restore_cues(std::vector<Cue> cues) {
    cues_ = std::move(cues);
    ++revision_;
}

void Cuelist::replace_all(Cuelist&& other) {
    cues_ = std::move(other.cues_);
    other.cues_.clear();
    mib_enabled_ = other.mib_enabled_;
    mib_time_ = other.mib_time_;
    ++revision_;
}

void Cuelist::set_mib(bool enabled, float seconds) noexcept {
    mib_enabled_ = enabled;
    mib_time_ = std::max(seconds, 0.0f);
    ++revision_;
}

bool Cuelist::mib_applies(const Cue& cue) const noexcept {
    switch (cue.mib_mode) {
    case MibMode::Auto: return mib_enabled_;
    case MibMode::Enabled: return true;
    case MibMode::Disabled: return false;
    }
    return mib_enabled_;
}

Cue* Cuelist::find_mutable(float number) noexcept {
    for (auto& c : cues_) {
        if (same_cue_number(c.number, number)) return &c;
    }
    return nullptr;
}

std::vector<std::pair<float, float>> Cuelist::renumber(float start, float step) {
    std::vector<std::pair<float, float>> mapping;
    if (!(start > 0.0f) || !(step > 0.0f)) return mapping;
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        // Redondeo a 3 decimales para que 0.1 * n no acumule error de coma flotante.
        const float number = std::round((start + step * static_cast<float>(i)) * 1000.0f) / 1000.0f;
        mapping.emplace_back(cues_[i].number, number);
        cues_[i].number = number;
    }
    ++revision_;
    return mapping;
}

bool Cuelist::renumber_cues(float from_cue, float to_cue, float start_cue, float step,
                            std::vector<std::pair<float, float>>* mapping, float* collision) {
    if (!(start_cue > 0.0f) || !(step > 0.0f) || from_cue > to_cue) return false;
    std::vector<std::size_t> selected;
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        const float n = cues_[i].number;
        if ((n > from_cue || same_cue_number(n, from_cue)) && (n < to_cue || same_cue_number(n, to_cue))) selected.push_back(i);
    }
    if (selected.empty()) return false;
    std::vector<float> numbers;
    for (std::size_t k = 0; k < selected.size(); ++k) {
        // Redondeo a 3 decimales (como renumber) para no acumular error de coma flotante.
        numbers.push_back(std::round((start_cue + step * static_cast<float>(k)) * 1000.0f) / 1000.0f);
    }
    // Validación previa: ningún número nuevo puede coincidir con un cue que no se mueve.
    std::size_t next = 0;
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        if (next < selected.size() && selected[next] == i) {
            ++next;
            continue;
        }
        for (const float n : numbers) {
            if (same_cue_number(cues_[i].number, n)) {
                if (collision) *collision = cues_[i].number;
                return false;
            }
        }
    }
    std::vector<std::pair<float, float>> pairs;
    for (std::size_t k = 0; k < selected.size(); ++k) {
        pairs.emplace_back(cues_[selected[k]].number, numbers[k]);
        cues_[selected[k]].number = numbers[k]; // los demás campos (tiempos, triggers, valores) no se tocan
    }
    std::stable_sort(cues_.begin(), cues_.end(), [](const Cue& a, const Cue& b) { return a.number < b.number; });
    ++revision_;
    if (mapping) *mapping = std::move(pairs);
    return true;
}

bool Cuelist::set_cue_name(float number, std::string name) {
    Cue* cue = find_mutable(number);
    if (!cue) return false;
    cue->name = std::move(name);
    ++revision_;
    return true;
}

bool Cuelist::set_cue_notes(float number, std::string notes) {
    Cue* cue = find_mutable(number);
    if (!cue) return false;
    cue->notes = std::move(notes);
    ++revision_;
    return true;
}

bool Cuelist::set_cue_prompt(float number, std::string prompt_text) {
    Cue* cue = find_mutable(number);
    if (!cue) return false;
    cue->prompt_text = clamp_note(std::move(prompt_text), kMaxPromptTextLength);
    ++revision_;
    return true;
}

bool Cuelist::set_cue_cmd(float number, std::string cmd) {
    Cue* cue = find_mutable(number);
    if (!cue || cmd.size() > kMaxCueCmdLength) return false;
    cue->cmd = std::move(cmd);
    ++revision_;
    return true;
}

bool Cuelist::set_cue_times(float number, float fade_in, float fade_out, float delay) {
    Cue* cue = find_mutable(number);
    if (!cue || !(fade_in >= 0.0f) || !(fade_out >= 0.0f) || !(delay >= 0.0f)) return false;
    cue->fade_in = fade_in;
    cue->fade_out = fade_out;
    cue->delay = delay;
    ++revision_;
    return true;
}

bool Cuelist::set_cue_trigger(float number, TriggerType type, float trigger_time) {
    Cue* cue = find_mutable(number);
    if (!cue || !(trigger_time >= 0.0f)) return false;
    cue->trigger_type = type;
    cue->trigger_time = trigger_time;
    ++revision_;
    return true;
}

bool Cuelist::set_cue_mib(float number, MibMode mode, std::optional<float> fade_time) {
    Cue* cue = find_mutable(number);
    if (!cue || (fade_time && !(*fade_time >= 0.0f))) return false;
    cue->mib_mode = mode;
    cue->mib_fade_time = fade_time;
    ++revision_;
    return true;
}

const Cue* Cuelist::find(float number) const noexcept {
    for (const auto& c : cues_) {
        if (same_cue_number(c.number, number)) return &c;
    }
    return nullptr;
}

const Cue* Cuelist::next_after(std::optional<float> number) const noexcept {
    for (const auto& c : cues_) {
        if (!number || (c.number > *number && !same_cue_number(c.number, *number))) return &c;
    }
    return nullptr;
}

const Cue* Cuelist::next_cyclic(std::optional<float> number) const noexcept {
    if (const Cue* next = next_after(number)) return next;
    // Tras el último vuelve al primero (una lista de un solo cue no tiene a dónde avanzar).
    if (cues_.empty() || (number && same_cue_number(cues_.front().number, *number))) return nullptr;
    return &cues_.front();
}

const Cue* Cuelist::previous_before(float number) const noexcept {
    const Cue* found = nullptr;
    for (const auto& c : cues_) {
        if (c.number < number && !same_cue_number(c.number, number)) found = &c;
    }
    return found;
}

std::unordered_map<uint64_t, CueChannelValue> Cuelist::tracked_values(float target_cue, bool inclusive) const {
    std::unordered_map<uint64_t, CueChannelValue> state;
    for (const auto& cue : cues_) {
        const bool same = same_cue_number(cue.number, target_cue);
        if (cue.number > target_cue && !same) break;
        if (same && !inclusive) break;
        for (const auto& [id, attrs] : cue.values) {
            for (const auto& [type, v] : attrs) state[attribute_key(id, type)] = v;
        }
    }
    return state;
}

AttributeState Cuelist::get_tracked_state(float target_cue, const PresetManager& presets) const {
    AttributeState out;
    for (const auto& [k, v] : tracked_values(target_cue, true)) {
        out.emplace(k, v.resolve(presets, key_fixture(k), key_attribute(k)));
    }
    return out;
}

std::unordered_map<uint64_t, CueChannelValue> Cuelist::playback_look(float target_cue) const {
    if (tracking_) return tracked_values(target_cue, true);
    std::unordered_map<uint64_t, CueChannelValue> state;
    if (const Cue* cue = find(target_cue)) {
        for (const auto& [id, attrs] : cue->values) {
            for (const auto& [type, v] : attrs) state.emplace(attribute_key(id, type), v);
        }
    }
    return state;
}

AttributeState Cuelist::get_cue_state(float target_cue, const PresetManager& presets) const {
    AttributeState out;
    if (const Cue* cue = find(target_cue)) {
        for (const auto& [id, attrs] : cue->values) {
            for (const auto& [type, v] : attrs) out.emplace(attribute_key(id, type), v.resolve(presets, id, type));
        }
    }
    return out;
}

} // namespace cuedmx::core
