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

#include <algorithm>
#include <cstdint>

namespace cuedmx::core {

inline constexpr uint32_t kPoolMinPageSize = 8;
inline constexpr uint32_t kPoolMaxPageSize = 64;

// Paginación de un pool: las páginas son contiguas (página p, de tamaño n, cubre los slots (p-1)*n+1 .. p*n) y no hay
// tope fijo de slots; `max_slot` (p. ej. kMaxGroupId o kExecutorCount) solo acota hasta dónde se puede avanzar.
struct PoolPager {
    uint32_t page = 1;      // 1..page_count(max_slot)
    uint32_t page_size = 32; // kPoolMinPageSize..kPoolMaxPageSize

    [[nodiscard]] constexpr uint32_t first_slot() const noexcept { return (page - 1) * page_size + 1; }
    [[nodiscard]] constexpr uint32_t last_slot() const noexcept { return page * page_size; }
    [[nodiscard]] constexpr uint32_t page_of(uint32_t slot) const noexcept { return slot == 0 ? 1 : (slot - 1) / page_size + 1; }
    [[nodiscard]] constexpr uint32_t page_count(uint32_t max_slot) const noexcept {
        return std::max<uint32_t>(1, (max_slot + page_size - 1) / page_size);
    }
    // Slots visibles de la página actual dentro de 1..max_slot (la última página puede ser parcial).
    [[nodiscard]] constexpr uint32_t visible(uint32_t max_slot) const noexcept {
        return first_slot() > max_slot ? 0 : std::min(last_slot(), max_slot) - first_slot() + 1;
    }

    constexpr void clamp(uint32_t max_slot) noexcept {
        page_size = std::clamp(page_size, kPoolMinPageSize, kPoolMaxPageSize);
        page = std::clamp<uint32_t>(page, 1, page_count(max_slot));
    }
    constexpr bool next(uint32_t max_slot) noexcept {
        if (page >= page_count(max_slot)) return false;
        ++page;
        return true;
    }
    constexpr bool prev() noexcept {
        if (page <= 1) return false;
        --page;
        return true;
    }
    constexpr void go_to_slot(uint32_t slot, uint32_t max_slot) noexcept {
        page = page_of(slot);
        clamp(max_slot);
    }
};

} // namespace cuedmx::core
