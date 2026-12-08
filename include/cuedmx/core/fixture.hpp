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
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"

namespace cuedmx::core {

class UniverseBuffer;

// Luminaria parcheada: estado normalizado (0..1) por ChannelDefinition del perfil.
class Fixture {
public:
    Fixture(uint32_t id, std::string name, std::shared_ptr<const FixtureProfile> profile, uint16_t universe,
            uint16_t dmx_address);

    // Asigna el valor (saturado a 0..1) a todos los canales del perfil con ese atributo.
    void set_attribute(AttributeType type, float value) noexcept;
    [[nodiscard]] float get_attribute(AttributeType type) const noexcept;
    [[nodiscard]] bool has_attribute(AttributeType type) const noexcept;
    // Por instancia (0 = Master, 1..N = celda): solo los canales de esa instancia.
    void set_attribute(AttributeType type, uint16_t instance, float value) noexcept;
    [[nodiscard]] float get_attribute(AttributeType type, uint16_t instance) const noexcept;
    [[nodiscard]] bool has_attribute(AttributeType type, uint16_t instance) const noexcept;
    [[nodiscard]] std::span<const float> values() const noexcept { return values_; }

    void reset_to_defaults() noexcept;
    void highlight() noexcept;

    void render(UniverseBuffer& buffer) const noexcept { render(buffer, values_); }
    // Renderiza valores externos paralelos a profile->channels (p.ej. mezcla del programador).
    void render(UniverseBuffer& buffer, std::span<const float> values) const noexcept;

    uint32_t id;
    std::string name;
    std::shared_ptr<const FixtureProfile> profile;
    uint16_t universe;
    uint16_t dmx_address; // base 0
    float layout_x = -1.0f; // posición en la Layout View (fracción del lienzo; libre, puede ser < 0 o > 1)
    float layout_y = -1.0f;
    bool layout_placed = false; // false = sin colocar (la GUI propone una posición)
    uint32_t layout_color = 0; // color identificador en la Layout View, 0xRRGGBBAA (0 = sin color); no afecta al DMX

private:
    std::vector<float> values_; // paralelo a profile->channels
    // Paralelo a profile->channels: en Pan/Tilt de 8 bits con canal PanFine/TiltFine aparte, índice del canal
    // pareja (Coarse <-> Fine) para emitir los dos bytes del mismo valor de 16 bits; -1 si no tiene.
    std::vector<int16_t> fine_pair_;
};

// Conversión normalizada -> DMX.
[[nodiscard]] uint8_t to_dmx8(float value) noexcept;
[[nodiscard]] uint16_t to_dmx16(float value) noexcept;

} // namespace cuedmx::core
