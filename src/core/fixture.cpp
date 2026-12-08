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

#include "cuedmx/core/fixture.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "cuedmx/core/universe_buffer.hpp"

namespace cuedmx::core {

uint8_t to_dmx8(float value) noexcept {
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

uint16_t to_dmx16(float value) noexcept {
    return static_cast<uint16_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 65535.0f));
}

Fixture::Fixture(uint32_t id_, std::string name_, std::shared_ptr<const FixtureProfile> profile_, uint16_t universe_,
                 uint16_t dmx_address_)
    : id(id_), name(std::move(name_)), profile(std::move(profile_)), universe(universe_), dmx_address(dmx_address_) {
    values_.resize(profile ? profile->channels.size() : 0);
    fine_pair_.assign(values_.size(), -1);
    const auto pair = [&](AttributeType coarse, AttributeType fine) {
        int c = -1, f = -1;
        for (std::size_t i = 0; i < values_.size(); ++i) {
            const auto& ch = profile->channels[i];
            if (ch.attribute == coarse && ch.resolution == Resolution::Bit8 && c < 0) c = static_cast<int>(i);
            if (ch.attribute == fine && f < 0) f = static_cast<int>(i);
        }
        if (c < 0 || f < 0) return;
        fine_pair_[static_cast<std::size_t>(c)] = static_cast<int16_t>(f);
        fine_pair_[static_cast<std::size_t>(f)] = static_cast<int16_t>(c);
    };
    pair(AttributeType::Pan, AttributeType::PanFine);
    pair(AttributeType::Tilt, AttributeType::TiltFine);
    reset_to_defaults();
}

void Fixture::set_attribute(AttributeType type, float value) noexcept {
    const float v = std::clamp(value, 0.0f, 1.0f);
    for (std::size_t i = 0; i < values_.size(); ++i) {
        if (profile->channels[i].attribute == type) values_[i] = v;
    }
}

float Fixture::get_attribute(AttributeType type) const noexcept {
    for (std::size_t i = 0; i < values_.size(); ++i) {
        if (profile->channels[i].attribute == type) return values_[i];
    }
    return 0.0f;
}

bool Fixture::has_attribute(AttributeType type) const noexcept {
    for (const auto& ch : profile->channels) {
        if (ch.attribute == type) return true;
    }
    return false;
}

void Fixture::set_attribute(AttributeType type, uint16_t instance, float value) noexcept {
    const float v = std::clamp(value, 0.0f, 1.0f);
    for (std::size_t i = 0; i < values_.size(); ++i) {
        const auto& ch = profile->channels[i];
        if (ch.attribute == type && ch.instance == instance) values_[i] = v;
    }
}

float Fixture::get_attribute(AttributeType type, uint16_t instance) const noexcept {
    for (std::size_t i = 0; i < values_.size(); ++i) {
        const auto& ch = profile->channels[i];
        if (ch.attribute == type && ch.instance == instance) return values_[i];
    }
    return 0.0f;
}

bool Fixture::has_attribute(AttributeType type, uint16_t instance) const noexcept {
    for (const auto& ch : profile->channels) {
        if (ch.attribute == type && ch.instance == instance) return true;
    }
    return false;
}

void Fixture::reset_to_defaults() noexcept {
    for (std::size_t i = 0; i < values_.size(); ++i) values_[i] = profile->channels[i].default_value;
}

void Fixture::highlight() noexcept {
    for (std::size_t i = 0; i < values_.size(); ++i) values_[i] = profile->channels[i].highlight_value;
}

void Fixture::render(UniverseBuffer& buffer, std::span<const float> values) const noexcept {
    const std::size_t count = std::min(values.size(), profile->channels.size());
    for (std::size_t i = 0; i < count; ++i) {
        const auto& ch = profile->channels[i];
        const auto coarse = static_cast<uint16_t>(dmx_address + ch.offset);
        if (const int pair = fine_pair_[i]; pair >= 0) {
            // Pan/Tilt + Fine en canales separados: el Fine es el byte bajo del valor del Coarse.
            const bool is_fine = ch.attribute == AttributeType::PanFine || ch.attribute == AttributeType::TiltFine;
            const uint16_t v = to_dmx16(values[is_fine ? static_cast<std::size_t>(pair) : i]);
            buffer.set_channel(universe, coarse, static_cast<uint8_t>(is_fine ? v & 0xFF : v >> 8));
        } else if (ch.resolution == Resolution::Bit16) {
            const uint16_t v = to_dmx16(values[i]);
            buffer.set_channel(universe, coarse, static_cast<uint8_t>(v >> 8));
            buffer.set_channel(universe, static_cast<uint16_t>(dmx_address + ch.fine_offset),
                               static_cast<uint8_t>(v & 0xFF));
        } else {
            buffer.set_channel(universe, coarse, to_dmx8(values[i]));
        }
    }
}

} // namespace cuedmx::core
