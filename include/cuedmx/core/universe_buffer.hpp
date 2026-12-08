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

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace cuedmx::core {

inline constexpr std::size_t kUniverseCount = 256;
inline constexpr std::size_t kChannelsPerUniverse = 512;
inline constexpr std::size_t kTotalChannels = kUniverseCount * kChannelsPerUniverse;

// Buffer plano y contiguo de 256 universos x 512 canales (128 KiB).
// Canales indexados en base 0 (0..511). Accesos por canal lock-free vía std::atomic_ref.
class UniverseBuffer {
public:
    UniverseBuffer() noexcept;

    void set_channel(uint16_t universe, uint16_t channel, uint8_t value) noexcept;
    [[nodiscard]] uint8_t get_channel(uint16_t universe, uint16_t channel) const noexcept;

    // Vista directa sin sincronizar: válida para lectura cuando no hay escrituras concurrentes.
    [[nodiscard]] std::span<const uint8_t> get_universe_data(uint16_t universe) const noexcept;

    // Copia thread-safe (byte a byte atómico) de un universo hacia `out`.
    void copy_universe(uint16_t universe, std::span<uint8_t, kChannelsPerUniverse> out) const noexcept;

    // Pone todos los canales a 0. Los universos activos siguen activos (blackout transmitido).
    void clear() noexcept;

    // Un universo pasa a activo al escribir cualquier canal en él.
    void set_active(uint16_t universe, bool active) noexcept;
    [[nodiscard]] bool is_active(uint16_t universe) const noexcept;

private:
    alignas(64) std::array<uint8_t, kTotalChannels> data_{};
    std::array<std::atomic<uint64_t>, kUniverseCount / 64> active_{};
};

} // namespace cuedmx::core
