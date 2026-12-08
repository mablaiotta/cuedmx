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


#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "cuedmx/engine.hpp"
#include "cuedmx/net/artnet_sender.hpp"
#include "cuedmx/net/sacn_sender.hpp"

using namespace cuedmx::net;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
uint32_t be32(const uint8_t* p) { return (static_cast<uint32_t>(be16(p)) << 16) | be16(p + 2); }

void test_packet() {
    SacnCid cid{};
    for (std::size_t i = 0; i < cid.size(); ++i) cid[i] = static_cast<uint8_t>(0xA0 + i);
    std::vector<uint8_t> dmx(512);
    for (std::size_t i = 0; i < dmx.size(); ++i) dmx[i] = static_cast<uint8_t>(i);
    std::array<uint8_t, kSacnMaxPacket> buf{};

    const std::size_t n = sacn_build_packet(buf, cid, 0x0102, 7, dmx);
    CHECK(n == 638);
    const uint8_t* p = buf.data();
    // Root
    CHECK(be16(p) == 0x0010 && be16(p + 2) == 0);
    CHECK(std::memcmp(p + 4, "ASC-E1.17\0\0\0", 12) == 0);
    CHECK(be16(p + 16) == (0x7000 | 622));
    CHECK(be32(p + 18) == 4);
    CHECK(std::memcmp(p + 22, cid.data(), 16) == 0);
    // Framing
    CHECK(be16(p + 38) == (0x7000 | 600));
    CHECK(be32(p + 40) == 2);
    CHECK(std::strcmp(reinterpret_cast<const char*>(p + 44), "CueDMX") == 0);
    CHECK(p[108] == 100 && be16(p + 109) == 0 && p[111] == 7 && p[112] == 0);
    CHECK(be16(p + 113) == 0x0102);
    // DMP
    CHECK(be16(p + 115) == (0x7000 | 523));
    CHECK(p[117] == 0x02 && p[118] == 0xA1 && be16(p + 119) == 0 && be16(p + 121) == 1);
    CHECK(be16(p + 123) == 513);
    CHECK(p[125] == 0x00);
    CHECK(std::memcmp(p + 126, dmx.data(), 512) == 0);

    // Datos cortos y truncado a 512.
    const std::array<uint8_t, 3> few{9, 8, 7};
    CHECK(sacn_build_packet(buf, cid, 1, 0, few) == kSacnHeaderSize + 3);
    CHECK(be16(buf.data() + 123) == 4 && be16(buf.data() + 16) == (0x7000 | (129 - 16)));
    const std::vector<uint8_t> big(600, 1);
    CHECK(sacn_build_packet(buf, cid, 1, 0, big) == kSacnMaxPacket);
    // Universos inválidos.
    CHECK(sacn_build_packet(buf, cid, 0, 0, few) == 0);
    CHECK(sacn_build_packet(buf, cid, 64000, 0, few) == 0);
    CHECK(sacn_build_packet(buf, cid, 63999, 0, few) != 0);
}

void test_multicast() {
    CHECK(sacn_multicast_address(1) == 0xEFFF0001);     // 239.255.0.1
    CHECK(sacn_multicast_address(256) == 0xEFFF0100);   // 239.255.1.0
    CHECK(sacn_multicast_address(63999) == 0xEFFFF9FF); // 239.255.249.255
}

void test_universe_filter_and_modes() {
    SacnSender sender;
    CHECK(!sender.enabled() && sender.universe_allowed(1) && sender.universe_allowed(256)); // sin filtro: todos
    const std::array<uint16_t, 3> some{0, 1, 4}; // sACN 1, 2 y 5
    sender.set_universe_filter(some);
    CHECK(sender.universe_allowed(1) && sender.universe_allowed(2) && sender.universe_allowed(5));
    CHECK(!sender.universe_allowed(3) && !sender.universe_allowed(0) && !sender.universe_allowed(257));
    sender.set_universe_filter({});
    CHECK(sender.universe_allowed(3));

    ArtNetSender artnet;
    CHECK(artnet.enabled());
    artnet.set_enabled(false);
    const std::array<uint8_t, 4> data{1, 2, 3, 4};
    CHECK(!artnet.enabled() && artnet.send_dmx(0, data)); // desactivado: sin efecto

    using cuedmx::NetworkOutputMode;
    NetworkOutputMode mode{};
    CHECK(cuedmx::network_mode_from_name("sacn", mode) && mode == NetworkOutputMode::SacnOnly);
    CHECK(cuedmx::network_mode_from_name("both", mode) && mode == NetworkOutputMode::Both);
    CHECK(cuedmx::network_mode_from_name("artnet", mode) && mode == NetworkOutputMode::ArtnetOnly);
    CHECK(!cuedmx::network_mode_from_name("otro", mode) && cuedmx::network_mode_name(NetworkOutputMode::Both) == "both");

    cuedmx::EngineConfig config;
    config.enable_web = false;
    config.demo_patch = false;
    auto engine = std::make_unique<cuedmx::Engine>(config);
    CHECK(!engine->set_network_mode(NetworkOutputMode::Both)); // motor sin iniciar
    std::string error;
    CHECK(engine->start(&error));
    CHECK(engine->network_mode() == NetworkOutputMode::ArtnetOnly);
    CHECK(engine->set_network_mode(NetworkOutputMode::SacnOnly) && engine->network_mode() == NetworkOutputMode::SacnOnly);
    CHECK(engine->set_sacn_universes("1-4", &error) && engine->sacn_universes() == "1-4");
    CHECK(engine->set_sacn_universes("1, 2") && engine->set_sacn_universes(""));
    CHECK(!engine->set_sacn_universes("0", &error) && !error.empty() && engine->sacn_universes().empty());
    CHECK(!engine->set_sacn_universes("1-x") && !engine->set_sacn_universes("300"));
    engine->stop();
}

} // namespace

int main() {
    test_packet();
    test_multicast();
    test_universe_filter_and_modes();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_sacn: OK");
    return EXIT_SUCCESS;
}
