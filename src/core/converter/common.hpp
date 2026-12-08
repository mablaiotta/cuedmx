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


#pragma once

// Interno del conversor: utilidades compartidas y funciones por formato.

#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/converter/converter.hpp"
#include "cuedmx/core/fixture_profile.hpp"

namespace cuedmx::converter {

[[nodiscard]] std::string to_lower(std::string_view s);
[[nodiscard]] std::string trim(std::string_view s);
[[nodiscard]] std::string sanitize_filename(std::string_view s);
[[nodiscard]] int to_dmx8(float normalized) noexcept;   // 0..1 -> 0..255
[[nodiscard]] float from_dmx8(double value) noexcept;   // 0..255 -> 0..1
[[nodiscard]] std::string color_to_hex(uint32_t rgba);  // 0xRRGGBBAA -> "#RRGGBB" ("" si 0)
[[nodiscard]] uint32_t hex_to_color(std::string_view hex) noexcept; // "#RRGGBB" -> 0xRRGGBBAA (0 si no es válido)

// Nombre de canal -> atributo (heurística en español e inglés). `fine` se activa si el nombre indica byte fino.
[[nodiscard]] core::AttributeType attr_from_text(std::string_view text, bool* fine = nullptr);

// Canal tal como lo declaran los formatos de texto, antes de convertirse en ChannelDefinition.
struct RawChannel {
    int offset = 0; // 0-based
    core::AttributeType attr = core::AttributeType::Dummy;
    bool fine = false; // byte fino del último canal grueso del mismo atributo
    std::string name;
    float default_value = 0.0f;
    float highlight = -1.0f; // <0: Dimmer 1.0, resto = default
    std::vector<core::ChannelSlot> slots;
};
// Construye el modo: ordena por offset, une los canales Fine a su canal grueso (16 bits) y fija huella y avisos.
void build_mode(ModelMode& mode, std::vector<RawChannel> raw, const std::string& manufacturer, const std::string& model);

// Para exportar: PanFine/TiltFine pasan a ser el byte fino (Bit16) de Pan/Tilt.
[[nodiscard]] core::FixtureProfile normalized_for_export(const core::FixtureProfile& profile);
// Etiqueta única y legible de un canal ("Pan", "Rojo 2" para la celda 2...).
[[nodiscard]] std::string export_channel_name(const core::ChannelDefinition& channel);

// Por formato (ver format_*.cpp).
bool parse_qlc(std::string_view xml, Model& out, std::string* error);
bool serialize_qlc(const Model& model, std::vector<OutputFile>& out);
bool parse_ma2(std::string_view xml, Model& out, std::string* error);
bool serialize_ma2(const Model& model, std::vector<OutputFile>& out);
bool serialize_gdtf(const Model& model, std::vector<OutputFile>& out);
bool parse_freestyler(std::string_view text, Model& out, std::string* error);
bool serialize_freestyler(const Model& model, std::vector<OutputFile>& out);

} // namespace cuedmx::converter
