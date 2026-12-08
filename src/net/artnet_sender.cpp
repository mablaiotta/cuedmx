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

#include "cuedmx/net/artnet_sender.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace cuedmx::net {

namespace {

#ifdef _WIN32
constexpr std::uintptr_t kInvalidSocket = INVALID_SOCKET;
#else
constexpr int kInvalidSocket = -1;
#endif

constexpr uint16_t kOpDmx = 0x5000;
constexpr uint16_t kProtocolVersion = 14;

// Reporta a stderr el código de error nativo de la plataforma (WSAGetLastError en Windows, errno en POSIX).
void log_socket_error(const char* what) {
#ifdef _WIN32
    std::fprintf(stderr, "ArtNetSender: %s (WSAGetLastError=%d)\n", what, WSAGetLastError());
#else
    std::fprintf(stderr, "ArtNetSender: %s (errno=%d: %s)\n", what, errno, std::strerror(errno));
#endif
}

} // namespace

// Tabla inmutable: destinos por universo. Se reemplaza entera al cambiar los nodos.
struct ArtNetSender::Routing {
    std::array<std::vector<sockaddr_in>, kArtNetRoutedUniverses> destinations;
};

ArtNetSender::ArtNetSender() : sock_(kInvalidSocket), routing_(std::make_shared<const Routing>()) {
#ifdef _WIN32
    WSADATA wsa{};
    if (const int wsa_err = WSAStartup(MAKEWORD(2, 2), &wsa); wsa_err != 0) {
        std::fprintf(stderr, "ArtNetSender: WSAStartup falló (código=%d)\n", wsa_err);
        throw std::runtime_error("WSAStartup falló");
    }
#endif
    sock_ = static_cast<socket_t>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    if (sock_ == kInvalidSocket) {
        log_socket_error("no se pudo crear el socket UDP");
#ifdef _WIN32
        WSACleanup();
#endif
        throw std::runtime_error("No se pudo crear el socket UDP");
    }
    // Siempre habilitado: cualquier nodo puede ser una dirección de broadcast.
    int enable = 1;
    if (::setsockopt(sock_, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&enable), sizeof(enable)) != 0) {
        log_socket_error("no se pudo habilitar SO_BROADCAST");
        close();
        throw std::runtime_error("No se pudo habilitar SO_BROADCAST");
    }

    // Cabecera fija ArtDmx.
    constexpr char kId[8] = {'A', 'r', 't', '-', 'N', 'e', 't', '\0'};
    std::memcpy(packet_.data(), kId, sizeof(kId));
    packet_[8] = static_cast<uint8_t>(kOpDmx & 0xFF); // OpCode little-endian
    packet_[9] = static_cast<uint8_t>(kOpDmx >> 8);
    packet_[10] = static_cast<uint8_t>(kProtocolVersion >> 8); // ProtVer big-endian
    packet_[11] = static_cast<uint8_t>(kProtocolVersion & 0xFF);
}

ArtNetSender::ArtNetSender(const std::string& ip, uint16_t port) : ArtNetSender() {
    std::string error;
    if (!set_nodes({ArtNetNode{.name = "Nodo 1", .ip = ip, .port = port}}, &error)) throw std::invalid_argument(error);
}

ArtNetSender::~ArtNetSender() { close(); }

bool ArtNetSender::set_nodes(std::vector<ArtNetNode> nodes, std::string* error) {
    auto routing = std::make_shared<Routing>();
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const auto& node = nodes[i];
        const std::string label = node.name.empty() ? "Nodo " + std::to_string(i + 1) : node.name;
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(node.port);
        if (inet_pton(AF_INET, node.ip.c_str(), &addr.sin_addr) != 1) {
            if (error) *error = label + ": dirección IPv4 inválida '" + node.ip + "'";
            return false;
        }
        if (node.port == 0) {
            if (error) *error = label + ": puerto inválido";
            return false;
        }
        for (const uint16_t u : node.universes) {
            if (u >= kArtNetRoutedUniverses) {
                if (error) *error = label + ": universo fuera de rango (" + std::to_string(u + 1) + ")";
                return false;
            }
        }
        if (!node.enabled) continue;
        if (node.universes.empty()) {
            for (auto& dests : routing->destinations) dests.push_back(addr);
        } else {
            for (const uint16_t u : node.universes) {
                auto& dests = routing->destinations[u];
                const bool duplicate = std::any_of(dests.begin(), dests.end(), [&](const sockaddr_in& d) {
                    return d.sin_addr.s_addr == addr.sin_addr.s_addr && d.sin_port == addr.sin_port;
                });
                if (!duplicate) dests.push_back(addr);
            }
        }
    }
    std::lock_guard lock(mutex_);
    nodes_ = std::move(nodes);
    routing_ = std::move(routing);
    return true;
}

std::vector<ArtNetNode> ArtNetSender::nodes() const {
    std::lock_guard lock(mutex_);
    return nodes_;
}

std::shared_ptr<const ArtNetSender::Routing> ArtNetSender::routing() const {
    std::lock_guard lock(mutex_);
    return routing_;
}

std::size_t ArtNetSender::destination_count(uint16_t port_address) const {
    if (port_address >= kArtNetRoutedUniverses) return 0;
    return routing()->destinations[port_address].size();
}

bool ArtNetSender::send_dmx(uint16_t port_address, std::span<const uint8_t> data, uint8_t physical) noexcept {
    if (!enabled()) return true;
    if (sock_ == kInvalidSocket) return false;
    port_address &= 0x7FFF;
    if (port_address >= kArtNetRoutedUniverses) return true;
    const auto table = routing(); // mantiene viva la tabla aunque se reemplace durante el envío
    const auto& dests = table->destinations[port_address];
    if (dests.empty()) return true;

    const std::size_t copy_len = std::min(data.size(), kArtDmxMaxData);
    const std::size_t length = std::max<std::size_t>(copy_len + (copy_len & 1U), 2);

    uint8_t& seq = sequence_[port_address];
    seq = static_cast<uint8_t>(seq == 255 ? 1 : seq + 1);

    packet_[12] = seq;
    packet_[13] = physical;
    packet_[14] = static_cast<uint8_t>(port_address & 0xFF); // SubUni: SubNet(4) | Universe(4)
    packet_[15] = static_cast<uint8_t>(port_address >> 8);   // Net (7 bits)
    packet_[16] = static_cast<uint8_t>(length >> 8);          // Length big-endian
    packet_[17] = static_cast<uint8_t>(length & 0xFF);

    uint8_t* payload = packet_.data() + kArtDmxHeaderSize;
    if (copy_len > 0) std::memcpy(payload, data.data(), copy_len);
    if (length > copy_len) std::memset(payload + copy_len, 0, length - copy_len);

    const auto total = kArtDmxHeaderSize + length;
    bool ok = true;
    for (const auto& addr : dests) {
#ifdef _WIN32
        const int sent = ::sendto(sock_, reinterpret_cast<const char*>(packet_.data()), static_cast<int>(total), 0,
                                  reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
        if (sent != static_cast<int>(total)) {
            log_socket_error("sendto falló");
            ok = false;
        }
#else
        const ssize_t sent = ::sendto(sock_, packet_.data(), total, 0, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
        if (sent != static_cast<ssize_t>(total)) {
            log_socket_error("sendto falló");
            ok = false;
        }
#endif
    }
    return ok;
}

void ArtNetSender::close() noexcept {
    if (sock_ == kInvalidSocket) return;
#ifdef _WIN32
    ::closesocket(sock_);
    WSACleanup();
#else
    ::close(sock_);
#endif
    sock_ = kInvalidSocket;
}

bool ArtNetSender::is_open() const noexcept { return sock_ != kInvalidSocket; }

bool parse_universe_list(std::string_view text, std::vector<uint16_t>& out) {
    std::vector<uint16_t> result;
    auto parse_int = [](std::string_view s, int& v) {
        while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
        while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
        const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
        return !s.empty() && ec == std::errc{} && ptr == s.data() + s.size();
    };
    while (!text.empty()) {
        const auto comma = text.find(',');
        const std::string_view item = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        if (item.find_first_not_of(' ') == std::string_view::npos) continue;
        int from = 0, to = 0;
        if (const auto dash = item.find('-'); dash != std::string_view::npos) {
            if (!parse_int(item.substr(0, dash), from) || !parse_int(item.substr(dash + 1), to)) return false;
        } else {
            if (!parse_int(item, from)) return false;
            to = from;
        }
        if (from > to) std::swap(from, to);
        if (from < 1 || to > static_cast<int>(kArtNetRoutedUniverses)) return false;
        for (int u = from; u <= to; ++u) result.push_back(static_cast<uint16_t>(u - 1));
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    out = std::move(result);
    return true;
}

std::string format_universe_list(const std::vector<uint16_t>& universes) {
    std::vector<uint16_t> u = universes;
    std::sort(u.begin(), u.end());
    u.erase(std::unique(u.begin(), u.end()), u.end());
    std::string out;
    for (std::size_t i = 0; i < u.size();) {
        std::size_t j = i;
        while (j + 1 < u.size() && u[j + 1] == u[j] + 1) ++j;
        if (!out.empty()) out += ", ";
        out += std::to_string(u[i] + 1);
        if (j > i) out += "-" + std::to_string(u[j] + 1);
        i = j + 1;
    }
    return out;
}

} // namespace cuedmx::net
