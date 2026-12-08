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
#include "cuedmx/core/preset.hpp"

#include <utility>

namespace cuedmx::core {

PresetType attribute_family(AttributeType type) noexcept {
    switch (type) {
    case AttributeType::Dimmer:
        return PresetType::Intensity;
    case AttributeType::Pan:
    case AttributeType::Tilt:
    case AttributeType::PanFine:
    case AttributeType::TiltFine:
        return PresetType::Position;
    case AttributeType::Red:
    case AttributeType::Green:
    case AttributeType::Blue:
    case AttributeType::White:
    case AttributeType::WarmWhite:
    case AttributeType::ColdWhite:
    case AttributeType::Amber:
    case AttributeType::UV:
    case AttributeType::Cyan:
    case AttributeType::Magenta:
    case AttributeType::Yellow:
    case AttributeType::ColorWheel:
        return PresetType::Color;
    case AttributeType::Shutter:
    case AttributeType::Gobo:
    case AttributeType::GoboRotation:
    case AttributeType::Prism:
    case AttributeType::Focus:
    case AttributeType::Zoom:
    case AttributeType::Iris:
    case AttributeType::Frost:
    case AttributeType::Gobo2:
    case AttributeType::Gobo2Rotation:
    case AttributeType::PrismRotation:
        return PresetType::Beam;
    case AttributeType::Speed:
    case AttributeType::Control:
    case AttributeType::Dummy:
        break;
    }
    return PresetType::All;
}

std::string_view preset_type_name(PresetType type) noexcept {
    switch (type) {
    case PresetType::Intensity: return "Intensity";
    case PresetType::Position: return "Position";
    case PresetType::Color: return "Color";
    case PresetType::Beam: return "Beam";
    case PresetType::All: return "All";
    }
    return "?";
}

std::optional<PresetType> preset_type_from_name(std::string_view name) noexcept {
    for (const auto t : {PresetType::Intensity, PresetType::Position, PresetType::Color, PresetType::Beam,
                         PresetType::All}) {
        if (preset_type_name(t) == name) return t;
    }
    return std::nullopt;
}

std::optional<float> Preset::value(uint32_t fixture_id, AttributeType attribute) const noexcept {
    const auto f = values.find(fixture_id);
    if (f == values.end()) return std::nullopt;
    const auto a = f->second.find(attribute);
    if (a == f->second.end()) return std::nullopt;
    return a->second;
}

std::size_t Preset::value_count() const noexcept {
    std::size_t n = 0;
    for (const auto& [fixture, attrs] : values) n += attrs.size();
    return n;
}

bool PresetManager::store(Preset preset) {
    const uint32_t id = preset.id;
    if (!presets_.try_emplace(id, std::move(preset)).second) return false;
    ++revision_;
    return true;
}

bool PresetManager::update(Preset preset) {
    const auto it = presets_.find(preset.id);
    if (it == presets_.end()) return false;
    it->second = std::move(preset);
    ++revision_;
    return true;
}

void PresetManager::store_or_update(Preset preset) {
    const uint32_t id = preset.id;
    presets_.insert_or_assign(id, std::move(preset));
    ++revision_;
}

void PresetManager::remap_fixture(uint32_t from, uint32_t to) {
    for (auto& [id, preset] : presets_) {
        std::unordered_map<uint32_t, std::unordered_map<AttributeType, float>> values;
        for (auto& [target, attrs] : preset.values) values.emplace(remap_target(target, from, to), std::move(attrs));
        preset.values = std::move(values);
    }
    ++revision_;
}

bool PresetManager::remove(uint32_t id) {
    if (presets_.erase(id) == 0) return false;
    ++revision_;
    return true;
}

void PresetManager::replace_all(PresetManager&& other) {
    presets_ = std::move(other.presets_);
    other.presets_.clear();
    ++revision_;
}

void PresetManager::restore(std::map<uint32_t, Preset> presets) {
    presets_ = std::move(presets);
    ++revision_;
}

const Preset* PresetManager::get(uint32_t id) const noexcept {
    const auto it = presets_.find(id);
    return it != presets_.end() ? &it->second : nullptr;
}

uint32_t PresetManager::next_free_id() const noexcept {
    return presets_.empty() ? 1 : presets_.rbegin()->first + 1;
}

std::optional<float> PresetManager::resolve(uint32_t preset_id, uint32_t fixture_id,
                                            AttributeType type) const noexcept {
    const Preset* p = get(preset_id);
    return p ? p->value(fixture_id, type) : std::nullopt;
}

} // namespace cuedmx::core
