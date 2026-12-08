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
#include <string_view>

// Sub-fixtures (multi-instancia): un aparato con un Master y N celdas / píxeles ("Fixture 1.1 Thru 1.12").
//
// El motor direcciona todo por un "destino" de 32 bits: el ID del fixture en los 20 bits bajos y la instancia en los 12
// altos. La instancia 0 es el Master / Main y su destino es el propio ID del fixture; así programador, cues, presets,
// efectos y reproducción siguen indexando por (destino, atributo) sin cambios, y un aparato sin celdas se comporta igual
// que siempre.
namespace cuedmx::core {

inline constexpr unsigned kInstanceShift = 20;
inline constexpr uint32_t kMaxFixtureId = (1u << kInstanceShift) - 1; // 1.048.575
inline constexpr int kMaxInstances = 4095;                          // celdas por aparato (12 bits)

struct SubFixtureId {
    int fixture_id{0};
    int instance_id{0}; // 0 = Master/Main, 1..N = Sub-instancias (Celdas/Pixels)
    bool operator==(const SubFixtureId& o) const = default;
    bool operator<(const SubFixtureId& o) const {
        return fixture_id < o.fixture_id || (fixture_id == o.fixture_id && instance_id < o.instance_id);
    }
};

[[nodiscard]] constexpr uint32_t target_id(uint32_t fixture, uint32_t instance) noexcept { return fixture | (instance << kInstanceShift); }
[[nodiscard]] constexpr uint32_t target_fixture(uint32_t target) noexcept { return target & kMaxFixtureId; }
[[nodiscard]] constexpr uint32_t target_instance(uint32_t target) noexcept { return target >> kInstanceShift; }
// Cambio de ID de aparato: el destino `target` del aparato `from` pasa a `to` conservando su instancia; los demás no cambian.
[[nodiscard]] constexpr uint32_t remap_target(uint32_t target, uint32_t from, uint32_t to) noexcept {
    return target_fixture(target) == from ? target_id(to, target_instance(target)) : target;
}
[[nodiscard]] constexpr uint32_t to_target(SubFixtureId id) noexcept {
    return target_id(static_cast<uint32_t>(id.fixture_id), static_cast<uint32_t>(id.instance_id));
}
[[nodiscard]] constexpr SubFixtureId from_target(uint32_t target) noexcept {
    return {static_cast<int>(target_fixture(target)), static_cast<int>(target_instance(target))};
}

// "1" (Master), "1.3" (celda 3). Sin ceros a la izquierda ni espacios.
[[nodiscard]] std::string format_sub_fixture(SubFixtureId id);
// "1" / "1.0" / "1.MAIN" (Master, sin distinguir mayúsculas), "1.3" (celda). Rechaza texto mal formado o fuera de rango.
[[nodiscard]] std::optional<SubFixtureId> parse_sub_fixture(std::string_view text) noexcept;

} // namespace cuedmx::core
