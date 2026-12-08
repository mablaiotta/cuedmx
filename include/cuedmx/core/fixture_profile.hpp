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

#include <cstdint>
#include <optional>
#include <string>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cuedmx::core {

enum class AttributeType : uint8_t {
    Dimmer,
    Pan,
    Tilt,
    Red,
    Green,
    Blue,
    White,
    Amber,
    UV,
    Cyan,
    Magenta,
    Yellow,
    ColorWheel,
    Shutter,
    Gobo,
    GoboRotation,
    Prism,
    Focus,
    Zoom,
    Iris,
    Frost,
    Speed,
    Control,
    WarmWhite, // nuevos siempre al final: el valor numérico forma parte de attribute_key()
    ColdWhite,
    PanFine,       // Pan/Tilt de 16 bits en dos canales de 8: el Fine sale del valor de Pan/Tilt
    TiltFine,
    Gobo2,
    Gobo2Rotation,
    PrismRotation,
    Dummy, // relleno: reserva el slot DMX con su valor por defecto fijo (no lo tocan programador, cues ni Clear)
};

inline constexpr int kAttributeTypeCount = static_cast<int>(AttributeType::Dummy) + 1;

// Familias de atributos  para las pestañas del programador.
enum class AttributeFamily : uint8_t { Dimmer, Position, Gobo, Color, Beam, Control };
inline constexpr int kAttributeFamilyCount = static_cast<int>(AttributeFamily::Control) + 1;

[[nodiscard]] AttributeFamily attribute_group(AttributeType type) noexcept;
[[nodiscard]] std::string_view attribute_family_label(AttributeFamily family) noexcept; // "Dimmer", "Position"...
// false para atributos que no se programan directamente: Pan/Tilt Fine (derivados) y Dummy (fijo).
[[nodiscard]] constexpr bool is_programmable(AttributeType type) noexcept {
    return type != AttributeType::PanFine && type != AttributeType::TiltFine && type != AttributeType::Dummy;
}

enum class Resolution : uint8_t {
    Bit8,  // un canal
    Bit16, // Coarse en `offset`, Fine en `fine_offset` (Big-Endian)
};

// Tramo con nombre de un canal indexado (rueda de color, rueda de gobos): rango normalizado [from, to] (0..1).
struct ChannelSlot {
    std::string name;    // "Rojo", "Congo Blue", "Gobo 3"...
    float from = 0.0f;
    float to = 0.0f;
    uint32_t color = 0;  // 0xRRGGBBAA del filtro; 0 = sin color declarado (gobos o rueda sin datos)

    bool operator==(const ChannelSlot&) const = default;
};

struct ChannelDefinition {
    AttributeType attribute;
    uint16_t offset = 0;                   // relativo a la dirección base
    Resolution resolution = Resolution::Bit8;
    float default_value = 0.0f;            // valor Clear/apagado (0..1)
    float highlight_value = 1.0f;          // valor de Highlight (0..1)
    uint16_t fine_offset = static_cast<uint16_t>(offset + 1); // solo con Bit16; por defecto el canal siguiente al Coarse
    std::vector<ChannelSlot> slots{};      // tramos con nombre, ordenados por `from` (vacío: sin datos del perfil)
    std::string name{};                    // etiqueta opcional del canal ("Reset / Lámpara", "Macro FX"); vacío: la del atributo
    uint16_t instance = 0;                 // 0 = Master / Main (atributos globales); 1..N = celda / píxel (ver sub_fixture.hpp)
};

struct FixtureProfile {
    std::string manufacturer;
    std::string model;
    uint16_t footprint = 0; // huella total en canales DMX
    std::vector<ChannelDefinition> channels;

    // Número de celdas (instancias 1..N). 0: aparato simple, solo Master.
    [[nodiscard]] int instance_count() const noexcept {
        int n = 0;
        for (const auto& ch : channels) n = ch.instance > n ? ch.instance : n;
        return n;
    }
};

// Agrega `count` celdas repetidas. `cell` describe una celda con offsets relativos a su inicio (los de 16 bits traen su
// fine_offset relativo); la celda k (1..count) queda en base_offset + (k - 1) * stride, con instance = k. `stride` 0: celdas
// contiguas (el ancho de la celda). Los canales del Master (instance 0) no se tocan; la huella se ajusta. Las celdas son
// contiguas, así que el aparato se parchea de una sola vez sin fragmentar.
void add_cells(FixtureProfile& profile, std::span<const ChannelDefinition> cell, int count, uint16_t base_offset, uint16_t stride = 0);

// Nombre para mostrar de un perfil: el modelo ("Sharpy Beam 230W"); la marca solo como detalle secundario
// ("Sharpy Beam 230W · Clay Paky" con `with_manufacturer`). Sin modelo, la marca; sin ninguno, "Sin nombre".
[[nodiscard]] std::string profile_display_name(const FixtureProfile& profile, bool with_manufacturer = false);

// Nombre base de las luminarias que se parchean con este perfil ("Dimmer" -> "Dimmer 1", "Dimmer 2"...): el modelo,
// sin espacios sobrantes. Nunca el fabricante; sin modelo, "Fixture".
[[nodiscard]] std::string default_fixture_name(const FixtureProfile& profile);

// Nombres canónicos en minúsculas (CLI y showfile).
[[nodiscard]] std::optional<AttributeType> attribute_from_name(std::string_view name) noexcept;
[[nodiscard]] std::string_view attribute_name(AttributeType type) noexcept;
// Etiqueta en español para la interfaz ("Obturador", "Ámbar"...).
[[nodiscard]] std::string_view attribute_label(AttributeType type) noexcept;
// Etiqueta de un canal: su `name` si lo tiene; si no, la del atributo.
[[nodiscard]] std::string channel_display_name(const ChannelDefinition& channel);

// Errores de coherencia del perfil (vacío = válido): huella fuera de 1..512, canales fuera de la huella,
// Fine igual al Coarse o slots DMX solapados entre canales.
[[nodiscard]] std::vector<std::string> validate_profile(const FixtureProfile& profile);
// Huella mínima que cubre todos los slots usados (Coarse y Fine).
[[nodiscard]] uint16_t required_footprint(const FixtureProfile& profile) noexcept;
// Reasigna offsets consecutivos en el orden de la lista (16 bits: Coarse y Fine contiguos) y ajusta la huella.
void auto_assign_offsets(FixtureProfile& profile) noexcept;

// Clave compacta (fixture_id, atributo) para mapas planos de estado.
[[nodiscard]] constexpr uint64_t attribute_key(uint32_t fixture_id, AttributeType type) noexcept {
    return (static_cast<uint64_t>(fixture_id) << 8) | static_cast<uint8_t>(type);
}
[[nodiscard]] constexpr uint32_t key_fixture(uint64_t key) noexcept { return static_cast<uint32_t>(key >> 8); }
[[nodiscard]] constexpr AttributeType key_attribute(uint64_t key) noexcept {
    return static_cast<AttributeType>(key & 0xFF);
}

// Estado normalizado (0..1) indexado por attribute_key().
using AttributeState = std::unordered_map<uint64_t, float>;

} // namespace cuedmx::core
