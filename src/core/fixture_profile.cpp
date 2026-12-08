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

#include "cuedmx/core/fixture_profile.hpp"

#include "cuedmx/core/sub_fixture.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace cuedmx::core {

namespace {

constexpr std::array<std::pair<std::string_view, AttributeType>, kAttributeTypeCount> kAttributeNames{{
    {"dimmer", AttributeType::Dimmer},
    {"pan", AttributeType::Pan},
    {"tilt", AttributeType::Tilt},
    {"red", AttributeType::Red},
    {"green", AttributeType::Green},
    {"blue", AttributeType::Blue},
    {"white", AttributeType::White},
    {"amber", AttributeType::Amber},
    {"uv", AttributeType::UV},
    {"cyan", AttributeType::Cyan},
    {"magenta", AttributeType::Magenta},
    {"yellow", AttributeType::Yellow},
    {"colorwheel", AttributeType::ColorWheel},
    {"shutter", AttributeType::Shutter},
    {"gobo", AttributeType::Gobo},
    {"goborotation", AttributeType::GoboRotation},
    {"prism", AttributeType::Prism},
    {"focus", AttributeType::Focus},
    {"zoom", AttributeType::Zoom},
    {"iris", AttributeType::Iris},
    {"frost", AttributeType::Frost},
    {"speed", AttributeType::Speed},
    {"control", AttributeType::Control},
    {"warmwhite", AttributeType::WarmWhite},
    {"coldwhite", AttributeType::ColdWhite},
    {"pan_fine", AttributeType::PanFine},
    {"tilt_fine", AttributeType::TiltFine},
    {"gobo2", AttributeType::Gobo2},
    {"gobo2_rot", AttributeType::Gobo2Rotation},
    {"prism_rot", AttributeType::PrismRotation},
    {"dummy", AttributeType::Dummy},
}};

// Nombres alternativos aceptados al leer (estilo GDTF).
constexpr std::array<std::pair<std::string_view, AttributeType>, 7> kAttributeAliases{{
    {"color", AttributeType::ColorWheel},
    {"color1", AttributeType::ColorWheel},
    {"color_wheel", AttributeType::ColorWheel},
    {"gobo_rot", AttributeType::GoboRotation},
    {"gobo1", AttributeType::Gobo},
    {"gobo2rotation", AttributeType::Gobo2Rotation},
    {"prismrotation", AttributeType::PrismRotation},
}};

} // namespace

std::optional<AttributeType> attribute_from_name(std::string_view name) noexcept {
    for (const auto& [n, type] : kAttributeNames) {
        if (n == name) return type;
    }
    for (const auto& [n, type] : kAttributeAliases) {
        if (n == name) return type;
    }
    return std::nullopt;
}

std::string_view attribute_name(AttributeType type) noexcept {
    for (const auto& [n, t] : kAttributeNames) {
        if (t == type) return n;
    }
    return "?";
}

std::string profile_display_name(const FixtureProfile& profile, bool with_manufacturer) {
    if (profile.model.empty()) return profile.manufacturer.empty() ? std::string("Sin nombre") : profile.manufacturer;
    if (!with_manufacturer || profile.manufacturer.empty()) return profile.model;
    return profile.model + " · " + profile.manufacturer;
}

void add_cells(FixtureProfile& profile, std::span<const ChannelDefinition> cell, int count, uint16_t base_offset, uint16_t stride) {
    if (cell.empty() || count <= 0) return;
    uint16_t width = 0;
    for (const auto& ch : cell) {
        width = std::max<uint16_t>(width, static_cast<uint16_t>(ch.offset + 1));
        if (ch.resolution == Resolution::Bit16) width = std::max<uint16_t>(width, static_cast<uint16_t>(ch.fine_offset + 1));
    }
    if (stride == 0) stride = width;
    const int first = profile.instance_count() + 1; // continúa tras las celdas que ya hubiera
    for (int k = 0; k < count; ++k) {
        const auto shift = static_cast<uint16_t>(base_offset + k * stride);
        for (ChannelDefinition ch : cell) {
            ch.offset = static_cast<uint16_t>(ch.offset + shift);
            if (ch.resolution == Resolution::Bit16) ch.fine_offset = static_cast<uint16_t>(ch.fine_offset + shift);
            ch.instance = static_cast<uint16_t>(first + k);
            profile.channels.push_back(std::move(ch));
        }
    }
    profile.footprint = std::max(profile.footprint, required_footprint(profile));
}

std::string default_fixture_name(const FixtureProfile& profile) {
    const auto first = profile.model.find_first_not_of(" \t");
    if (first == std::string::npos) return "Fixture";
    return profile.model.substr(first, profile.model.find_last_not_of(" \t") - first + 1);
}

std::string_view attribute_label(AttributeType type) noexcept {
    switch (type) {
    case AttributeType::Dimmer: return "Intensidad";
    case AttributeType::Pan: return "Pan";
    case AttributeType::Tilt: return "Tilt";
    case AttributeType::Red: return "Rojo";
    case AttributeType::Green: return "Verde";
    case AttributeType::Blue: return "Azul";
    case AttributeType::White: return "Blanco";
    case AttributeType::Amber: return "Ámbar";
    case AttributeType::UV: return "UV";
    case AttributeType::Cyan: return "Cian";
    case AttributeType::Magenta: return "Magenta";
    case AttributeType::Yellow: return "Amarillo";
    case AttributeType::ColorWheel: return "Rueda de color";
    case AttributeType::Shutter: return "Obturador";
    case AttributeType::Gobo: return "Gobo";
    case AttributeType::GoboRotation: return "Rotación gobo";
    case AttributeType::Prism: return "Prisma";
    case AttributeType::Focus: return "Foco";
    case AttributeType::Zoom: return "Zoom";
    case AttributeType::Iris: return "Iris";
    case AttributeType::Frost: return "Frost";
    case AttributeType::Speed: return "Velocidad";
    case AttributeType::Control: return "Control";
    case AttributeType::WarmWhite: return "Blanco cálido";
    case AttributeType::ColdWhite: return "Blanco frío";
    case AttributeType::PanFine: return "Pan fino";
    case AttributeType::TiltFine: return "Tilt fino";
    case AttributeType::Gobo2: return "Gobo 2";
    case AttributeType::Gobo2Rotation: return "Rotación gobo 2";
    case AttributeType::PrismRotation: return "Rotación prisma";
    case AttributeType::Dummy: return "Dummy (relleno)";
    }
    return "?";
}

std::string channel_display_name(const ChannelDefinition& channel) {
    return channel.name.empty() ? std::string(attribute_label(channel.attribute)) : channel.name;
}

AttributeFamily attribute_group(AttributeType type) noexcept {
    switch (type) {
    case AttributeType::Dimmer: return AttributeFamily::Dimmer;
    case AttributeType::Pan:
    case AttributeType::Tilt:
    case AttributeType::PanFine:
    case AttributeType::TiltFine: return AttributeFamily::Position;
    case AttributeType::Gobo:
    case AttributeType::GoboRotation:
    case AttributeType::Gobo2:
    case AttributeType::Gobo2Rotation: return AttributeFamily::Gobo;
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
    case AttributeType::ColorWheel: return AttributeFamily::Color;
    case AttributeType::Focus:
    case AttributeType::Zoom:
    case AttributeType::Iris:
    case AttributeType::Frost:
    case AttributeType::Shutter:
    case AttributeType::Prism:
    case AttributeType::PrismRotation: return AttributeFamily::Beam;
    case AttributeType::Control:
    case AttributeType::Speed:
    case AttributeType::Dummy: return AttributeFamily::Control;
    }
    return AttributeFamily::Control;
}

std::string_view attribute_family_label(AttributeFamily family) noexcept {
    switch (family) {
    case AttributeFamily::Dimmer: return "Dimmer";
    case AttributeFamily::Position: return "Position";
    case AttributeFamily::Gobo: return "Gobo";
    case AttributeFamily::Color: return "Color";
    case AttributeFamily::Beam: return "Beam";
    case AttributeFamily::Control: return "Control";
    }
    return "?";
}

std::vector<std::string> validate_profile(const FixtureProfile& profile) {
    std::vector<std::string> errors;
    if (profile.footprint == 0 || profile.footprint > 512) errors.push_back("La huella debe estar entre 1 y 512 canales");
    if (profile.channels.empty()) errors.push_back("El perfil no tiene canales");

    std::array<int, 512> owner;
    owner.fill(-1);
    auto claim = [&](std::size_t index, uint16_t slot, const char* role) {
        const std::string label =
            "Canal " + std::to_string(index + 1) + " (" + std::string(attribute_name(profile.channels[index].attribute)) + ")";
        if (slot >= profile.footprint) {
            errors.push_back(label + ": " + role + " en el slot " + std::to_string(slot + 1) + " fuera de la huella");
            return;
        }
        if (owner[slot] >= 0) {
            errors.push_back(label + ": " + role + " solapa el slot " + std::to_string(slot + 1) + " con el canal " +
                             std::to_string(owner[slot] + 1));
            return;
        }
        owner[slot] = static_cast<int>(index);
    };
    for (std::size_t i = 0; i < profile.channels.size(); ++i) {
        const auto& ch = profile.channels[i];
        if (ch.instance > kMaxInstances) errors.push_back("Canal " + std::to_string(i + 1) + ": instancia fuera de rango (máx. " + std::to_string(kMaxInstances) + ")");
        claim(i, ch.offset, "Coarse");
        if (ch.resolution == Resolution::Bit16) {
            if (ch.fine_offset == ch.offset) {
                errors.push_back("Canal " + std::to_string(i + 1) + ": Fine y Coarse no pueden compartir slot");
            } else {
                claim(i, ch.fine_offset, "Fine");
            }
        }
    }
    return errors;
}

uint16_t required_footprint(const FixtureProfile& profile) noexcept {
    uint16_t max_slot = 0;
    bool any = false;
    for (const auto& ch : profile.channels) {
        max_slot = std::max(max_slot, ch.offset);
        if (ch.resolution == Resolution::Bit16) max_slot = std::max(max_slot, ch.fine_offset);
        any = true;
    }
    return any ? static_cast<uint16_t>(max_slot + 1) : 0;
}

void auto_assign_offsets(FixtureProfile& profile) noexcept {
    uint16_t next = 0;
    for (auto& ch : profile.channels) {
        ch.offset = next++;
        if (ch.resolution == Resolution::Bit16) ch.fine_offset = next++;
    }
    profile.footprint = next;
}

} // namespace cuedmx::core
