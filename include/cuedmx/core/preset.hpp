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
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "cuedmx/core/fixture_profile.hpp"

namespace cuedmx::core {

enum class PresetType : uint8_t { Intensity, Position, Color, Beam, All };

[[nodiscard]] PresetType attribute_family(AttributeType type) noexcept;
[[nodiscard]] std::string_view preset_type_name(PresetType type) noexcept;
[[nodiscard]] std::optional<PresetType> preset_type_from_name(std::string_view name) noexcept;

struct Preset {
    uint32_t id = 0;
    std::string name{};
    PresetType type = PresetType::All;
    uint32_t color = 0; // color identificador del pool, 0xRRGGBBAA (0: sin color; la GUI usa el RGB de sus valores si lo hay)
    std::unordered_map<uint32_t, std::unordered_map<AttributeType, float>> values{};

    [[nodiscard]] std::optional<float> value(uint32_t fixture_id, AttributeType type) const noexcept;
    [[nodiscard]] std::size_t value_count() const noexcept;
};

class PresetManager {
public:
    bool store(Preset preset);  // false si el ID ya existe
    bool update(Preset preset); // false si el ID no existe
    void store_or_update(Preset preset);
    bool remove(uint32_t id);
    // Cambio de ID de fixture: remapea los valores de todos los presets.
    void remap_fixture(uint32_t from, uint32_t to);
    // Sustituye todo el contenido (carga de show); invalida referencias previas vía revision().
    void replace_all(PresetManager&& other);
    void restore(std::map<uint32_t, Preset> presets); // deshacer

    [[nodiscard]] const Preset* get(uint32_t id) const noexcept;
    [[nodiscard]] const std::map<uint32_t, Preset>& presets() const noexcept { return presets_; }
    // Primer ID libre después del mayor existente (1 si no hay presets).
    [[nodiscard]] uint32_t next_free_id() const noexcept;

    // Valor actual del preset para (fixture, atributo); nullopt si el preset o el valor no existen.
    [[nodiscard]] std::optional<float> resolve(uint32_t preset_id, uint32_t fixture_id,
                                               AttributeType type) const noexcept;

    // Se incrementa en cada modificación: permite a los consumidores re-evaluar referencias.
    [[nodiscard]] uint64_t revision() const noexcept { return revision_; }

private:
    std::map<uint32_t, Preset> presets_;
    uint64_t revision_ = 0;
};

} // namespace cuedmx::core
