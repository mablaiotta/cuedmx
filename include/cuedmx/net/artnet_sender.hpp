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
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cuedmx::net {

inline constexpr uint16_t kArtNetPort = 6454;
inline constexpr std::size_t kArtDmxHeaderSize = 18;
inline constexpr std::size_t kArtDmxMaxData = 512;
inline constexpr std::size_t kArtNetRoutedUniverses = 256; // universos del motor (Port-Address 0..255)

// Nodo de salida Art-Net: destino unicast o broadcast y universos que recibe.
struct ArtNetNode {
    std::string name{};
    std::string ip{};
    uint16_t port = kArtNetPort;
    std::vector<uint16_t> universes{}; // 0..255; vacío = todos
    bool enabled = true;

    bool operator==(const ArtNetNode&) const = default;
};

// Emisor Art-Net 4 (OpDmx) sobre socket UDP nativo con enrutado por nodos.
// send_dmx() se llama desde un único hilo emisor; set_nodes()/nodes() son seguros desde cualquier hilo y
// sustituyen la tabla de enrutado en caliente (el hilo emisor solo copia un puntero bajo el mutex).
class ArtNetSender {
public:
    ArtNetSender(); // sin nodos
    // Un nodo que recibe todos los universos. Lanza std::invalid_argument si la IP no es válida.
    explicit ArtNetSender(const std::string& ip, uint16_t port = kArtNetPort);
    ~ArtNetSender();

    ArtNetSender(const ArtNetSender&) = delete;
    ArtNetSender& operator=(const ArtNetSender&) = delete;

    // Valida todos los nodos (IP IPv4, universos 0..255) y solo entonces los aplica.
    bool set_nodes(std::vector<ArtNetNode> nodes, std::string* error = nullptr);
    [[nodiscard]] std::vector<ArtNetNode> nodes() const;
    // Destinos activos que reciben `port_address`.
    [[nodiscard]] std::size_t destination_count(uint16_t port_address) const;

    // Envía un ArtDmx al Port-Address de 15 bits (Net:7 | SubNet:4 | Universe:4) a cada nodo que lo tenga
    // asignado. `data` se trunca a 512 y se rellena a longitud par (2..512).
    // Devuelve false si algún sendto falla (sin destinos no es un error).
    bool send_dmx(uint16_t port_address, std::span<const uint8_t> data, uint8_t physical = 0) noexcept;

    // Desactivado: send_dmx() no emite nada (modo "solo sACN"). Activado por defecto.
    void set_enabled(bool enabled) noexcept { enabled_.store(enabled, std::memory_order_relaxed); }
    [[nodiscard]] bool enabled() const noexcept { return enabled_.load(std::memory_order_relaxed); }

    void close() noexcept;
    [[nodiscard]] bool is_open() const noexcept;

private:
#ifdef _WIN32
    using socket_t = std::uintptr_t;
#else
    using socket_t = int;
#endif
    struct Routing;

    [[nodiscard]] std::shared_ptr<const Routing> routing() const;

    socket_t sock_;
    std::atomic<bool> enabled_{true};
    std::array<uint8_t, kArtDmxHeaderSize + kArtDmxMaxData> packet_{};
    std::array<uint8_t, 32768> sequence_{}; // secuencia por Port-Address (1..255; 0 = deshabilitado)

    mutable std::mutex mutex_; // protege nodes_ y routing_
    std::vector<ArtNetNode> nodes_;
    std::shared_ptr<const Routing> routing_;
};

// "1-2, 5" -> {0, 1, 4} (entrada en base 1, salida en base 0). false si el texto no es válido (no toca `out`).
// Cadena vacía -> lista vacía (= todos los universos).
[[nodiscard]] bool parse_universe_list(std::string_view text, std::vector<uint16_t>& out);
// Inverso de parse_universe_list: {0, 1, 4} -> "1-2, 5".
[[nodiscard]] std::string format_universe_list(const std::vector<uint16_t>& universes);

} // namespace cuedmx::net
