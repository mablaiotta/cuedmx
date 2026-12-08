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
#include <string_view>

namespace cuedmx::net {

inline constexpr uint16_t kSacnPort = 5568;
inline constexpr std::size_t kSacnMaxSlots = 512;
inline constexpr std::size_t kSacnHeaderSize = 126; // Root (38) + Framing (77) + DMP hasta el START code incluido
inline constexpr std::size_t kSacnMaxPacket = kSacnHeaderSize + kSacnMaxSlots;
inline constexpr uint16_t kSacnMinUniverse = 1;
inline constexpr uint16_t kSacnMaxUniverse = 63999;
inline constexpr uint8_t kSacnDefaultPriority = 100;
inline constexpr std::string_view kSacnSourceName = "CueDMX";

using SacnCid = std::array<uint8_t, 16>;

// Serializa un paquete E1.31 (Data Packet: Root + Framing + DMP, START code 0x00) en `out`. `data` se trunca a
// 512 slots. Devuelve el tamaño total, o 0 si el universo está fuera de 1..63999.
[[nodiscard]] std::size_t sacn_build_packet(std::span<uint8_t, kSacnMaxPacket> out, const SacnCid& cid, uint16_t universe,
                                            uint8_t sequence, std::span<const uint8_t> data,
                                            uint8_t priority = kSacnDefaultPriority) noexcept;

// Dirección multicast E1.31 del universo: 239.255.<alto>.<bajo> (host order).
[[nodiscard]] constexpr uint32_t sacn_multicast_address(uint16_t universe) noexcept {
    return (239u << 24) | (255u << 16) | (static_cast<uint32_t>(universe >> 8) << 8) | (universe & 0xFFu);
}

// Emisor sACN (ANSI E1.31) multicast sobre UDP nativo. send_dmx() se llama desde un único hilo emisor;
// set_enabled() es seguro desde cualquier hilo. Nace desactivado.
class SacnSender {
public:
    SacnSender(); // lanza std::runtime_error si no se puede crear el socket
    ~SacnSender();

    SacnSender(const SacnSender&) = delete;
    SacnSender& operator=(const SacnSender&) = delete;

    void set_enabled(bool enabled) noexcept { enabled_.store(enabled, std::memory_order_relaxed); }
    [[nodiscard]] bool enabled() const noexcept { return enabled_.load(std::memory_order_relaxed); }

    // Universos sACN que se emiten (base 0: universo del motor = universo sACN - 1); vacío = todos.
    void set_universe_filter(std::span<const uint16_t> universes) noexcept;
    [[nodiscard]] bool universe_allowed(uint16_t universe) const noexcept;

    // Emite el universo sACN `universe` (1..63999). Sin efecto (true) si está desactivado.
    bool send_dmx(uint16_t universe, std::span<const uint8_t> data) noexcept;

    void close() noexcept;
    [[nodiscard]] bool is_open() const noexcept;

private:
#ifdef _WIN32
    using socket_t = std::uintptr_t;
#else
    using socket_t = int;
#endif
    socket_t sock_;
    std::atomic<bool> enabled_{false};
    std::atomic<bool> all_universes_{true};
    std::array<std::atomic<uint64_t>, 4> universe_mask_{}; // universos del motor 0..255
    SacnCid cid_{};
    std::array<uint8_t, kSacnMaxPacket> packet_{};
    std::array<uint8_t, 256> sequence_{}; // por universo del motor (1..256)
};

} // namespace cuedmx::net
