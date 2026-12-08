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

#include "cuedmx/core/universe_buffer.hpp"

namespace cuedmx::core {

namespace {

constexpr bool in_range(uint16_t universe, uint16_t channel) noexcept {
    return universe < kUniverseCount && channel < kChannelsPerUniverse;
}

constexpr std::size_t index_of(uint16_t universe, uint16_t channel) noexcept {
    return static_cast<std::size_t>(universe) * kChannelsPerUniverse + channel;
}

} // namespace

UniverseBuffer::UniverseBuffer() noexcept {
    for (auto& word : active_) word.store(0, std::memory_order_relaxed);
}

void UniverseBuffer::set_channel(uint16_t universe, uint16_t channel, uint8_t value) noexcept {
    if (!in_range(universe, channel)) return;
    std::atomic_ref<uint8_t>(data_[index_of(universe, channel)]).store(value, std::memory_order_relaxed);
    // El bit de actividad casi siempre ya está puesto: se evita la operación atómica de lectura-modificación-escritura.
    const uint64_t bit = uint64_t{1} << (universe % 64);
    auto& word = active_[universe / 64];
    if (!(word.load(std::memory_order_relaxed) & bit)) word.fetch_or(bit, std::memory_order_release);
}

uint8_t UniverseBuffer::get_channel(uint16_t universe, uint16_t channel) const noexcept {
    if (!in_range(universe, channel)) return 0;
    auto& cell = const_cast<uint8_t&>(data_[index_of(universe, channel)]);
    return std::atomic_ref<uint8_t>(cell).load(std::memory_order_relaxed);
}

std::span<const uint8_t> UniverseBuffer::get_universe_data(uint16_t universe) const noexcept {
    if (universe >= kUniverseCount) return {};
    return {data_.data() + index_of(universe, 0), kChannelsPerUniverse};
}

void UniverseBuffer::copy_universe(uint16_t universe, std::span<uint8_t, kChannelsPerUniverse> out) const noexcept {
    if (universe >= kUniverseCount) return;
    auto* base = const_cast<uint8_t*>(data_.data() + index_of(universe, 0));
    for (std::size_t i = 0; i < kChannelsPerUniverse; ++i) {
        out[i] = std::atomic_ref<uint8_t>(base[i]).load(std::memory_order_relaxed);
    }
}

void UniverseBuffer::clear() noexcept {
    for (auto& cell : data_) std::atomic_ref<uint8_t>(cell).store(0, std::memory_order_relaxed);
}

void UniverseBuffer::set_active(uint16_t universe, bool active) noexcept {
    if (universe >= kUniverseCount) return;
    const uint64_t bit = uint64_t{1} << (universe % 64);
    if (active) {
        active_[universe / 64].fetch_or(bit, std::memory_order_release);
    } else {
        active_[universe / 64].fetch_and(~bit, std::memory_order_release);
    }
}

bool UniverseBuffer::is_active(uint16_t universe) const noexcept {
    if (universe >= kUniverseCount) return false;
    return (active_[universe / 64].load(std::memory_order_acquire) >> (universe % 64)) & 1U;
}

} // namespace cuedmx::core
