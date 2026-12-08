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


#include "cuedmx/net/sacn_sender.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <stdexcept>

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

constexpr int kMulticastTtl = 20;

void put16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>(v >> 8);
    p[1] = static_cast<uint8_t>(v & 0xFF);
}
void put32(uint8_t* p, uint32_t v) noexcept {
    put16(p, static_cast<uint16_t>(v >> 16));
    put16(p + 2, static_cast<uint16_t>(v & 0xFFFF));
}

} // namespace

std::size_t sacn_build_packet(std::span<uint8_t, kSacnMaxPacket> out, const SacnCid& cid, uint16_t universe, uint8_t sequence,
                              std::span<const uint8_t> data, uint8_t priority) noexcept {
    if (universe < kSacnMinUniverse || universe > kSacnMaxUniverse) return 0;
    const std::size_t slots = std::min(data.size(), kSacnMaxSlots);
    const std::size_t total = kSacnHeaderSize + slots;
    uint8_t* p = out.data();
    std::memset(p, 0, kSacnHeaderSize);

    // Root Layer
    put16(p + 0, 0x0010); // tamaño del preámbulo
    put16(p + 2, 0x0000); // postamble
    constexpr char kAcnId[12] = {'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', '\0', '\0', '\0'};
    std::memcpy(p + 4, kAcnId, sizeof(kAcnId));
    put16(p + 16, static_cast<uint16_t>(0x7000 | (total - 16)));
    put32(p + 18, 0x00000004); // VECTOR_ROOT_E131_DATA
    std::memcpy(p + 22, cid.data(), cid.size());

    // Framing Layer
    put16(p + 38, static_cast<uint16_t>(0x7000 | (total - 38)));
    put32(p + 40, 0x00000002); // VECTOR_E131_DATA_PACKET
    std::memcpy(p + 44, kSacnSourceName.data(), std::min<std::size_t>(kSacnSourceName.size(), 63)); // 64 B, terminado en 0
    p[108] = priority;
    put16(p + 109, 0); // dirección de sincronización: ninguna
    p[111] = sequence;
    p[112] = 0; // opciones
    put16(p + 113, universe);

    // DMP Layer
    put16(p + 115, static_cast<uint16_t>(0x7000 | (total - 115)));
    p[117] = 0x02;  // VECTOR_DMP_SET_PROPERTY
    p[118] = 0xA1;  // tipo de dirección y de dato
    put16(p + 119, 0x0000); // primera dirección
    put16(p + 121, 0x0001); // incremento
    put16(p + 123, static_cast<uint16_t>(slots + 1)); // cuenta de propiedades (START code + slots)
    p[125] = 0x00;  // START code
    if (slots > 0) std::memcpy(p + kSacnHeaderSize, data.data(), slots);
    return total;
}

SacnSender::SacnSender() : sock_(kInvalidSocket) {
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) throw std::runtime_error("WSAStartup falló");
#endif
    sock_ = static_cast<socket_t>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    if (sock_ == kInvalidSocket) {
#ifdef _WIN32
        WSACleanup();
#endif
        throw std::runtime_error("No se pudo crear el socket UDP sACN");
    }
    const int ttl = kMulticastTtl;
    if (::setsockopt(sock_, IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*>(&ttl), sizeof(ttl)) != 0) {
        std::fprintf(stderr, "SacnSender: no se pudo fijar IP_MULTICAST_TTL\n");
    }
    // CID: UUID v4 aleatorio por instancia.
    std::random_device rd;
    for (auto& b : cid_) b = static_cast<uint8_t>(rd());
    cid_[6] = static_cast<uint8_t>((cid_[6] & 0x0F) | 0x40);
    cid_[8] = static_cast<uint8_t>((cid_[8] & 0x3F) | 0x80);
}

SacnSender::~SacnSender() { close(); }

void SacnSender::set_universe_filter(std::span<const uint16_t> universes) noexcept {
    std::array<uint64_t, 4> mask{};
    for (const uint16_t u : universes) {
        if (u < 256) mask[u >> 6] |= uint64_t{1} << (u & 63);
    }
    all_universes_.store(true, std::memory_order_relaxed); // sin filtro mientras se reescribe la máscara
    for (std::size_t i = 0; i < mask.size(); ++i) universe_mask_[i].store(mask[i], std::memory_order_relaxed);
    all_universes_.store(universes.empty(), std::memory_order_relaxed);
}

bool SacnSender::universe_allowed(uint16_t universe) const noexcept {
    if (all_universes_.load(std::memory_order_relaxed)) return true;
    if (universe < 1 || universe > 256) return false;
    const uint16_t u = static_cast<uint16_t>(universe - 1);
    return (universe_mask_[u >> 6].load(std::memory_order_relaxed) >> (u & 63)) & 1U;
}

bool SacnSender::send_dmx(uint16_t universe, std::span<const uint8_t> data) noexcept {
    if (!enabled() || sock_ == kInvalidSocket || !universe_allowed(universe)) return true;
    uint8_t& seq = sequence_[universe & 0xFF];
    seq = static_cast<uint8_t>(seq + 1);
    const std::size_t total = sacn_build_packet(std::span<uint8_t, kSacnMaxPacket>(packet_), cid_, universe, seq, data);
    if (total == 0) return true;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kSacnPort);
    addr.sin_addr.s_addr = htonl(sacn_multicast_address(universe));
#ifdef _WIN32
    return ::sendto(sock_, reinterpret_cast<const char*>(packet_.data()), static_cast<int>(total), 0,
                    reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == static_cast<int>(total);
#else
    return ::sendto(sock_, packet_.data(), total, 0, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) ==
           static_cast<ssize_t>(total);
#endif
}

void SacnSender::close() noexcept {
    if (sock_ == kInvalidSocket) return;
#ifdef _WIN32
    ::closesocket(sock_);
    WSACleanup();
#else
    ::close(sock_);
#endif
    sock_ = kInvalidSocket;
}

bool SacnSender::is_open() const noexcept { return sock_ != kInvalidSocket; }

} // namespace cuedmx::net
