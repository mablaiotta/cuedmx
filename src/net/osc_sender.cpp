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


#include "cuedmx/net/osc_sender.hpp"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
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

void append_padded(std::vector<uint8_t>& out, std::string_view text) {
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0);
    while (out.size() % 4 != 0) out.push_back(0);
}

} // namespace

std::vector<uint8_t> encode_osc_string_message(std::string_view address, std::string_view argument) {
    std::vector<uint8_t> out;
    out.reserve(address.size() + argument.size() + 12);
    append_padded(out, address);
    append_padded(out, ",s");
    append_padded(out, argument);
    return out;
}

std::string format_osc_cue(float number) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3f", static_cast<double>(number));
    std::string text = buf;
    while (text.size() > 2 && text.back() == '0' && text[text.size() - 2] != '.') text.pop_back();
    return text;
}

OscSender::OscSender() : sock_(kInvalidSocket) {
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
#endif
    sock_ = static_cast<socket_t>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    in_addr loopback{};
    inet_pton(AF_INET, "127.0.0.1", &loopback);
    addr_.store(loopback.s_addr);
}

OscSender::~OscSender() {
    if (sock_ == kInvalidSocket) return;
#ifdef _WIN32
    closesocket(sock_);
    WSACleanup();
#else
    ::close(sock_);
#endif
}

bool OscSender::set_target(const std::string& ip, uint16_t port) {
    in_addr a{};
    if (port == 0 || inet_pton(AF_INET, ip.c_str(), &a) != 1) return false;
    addr_.store(a.s_addr);
    port_.store(port);
    return true;
}

bool OscSender::is_open() const noexcept { return sock_ != kInvalidSocket; }

bool OscSender::send_active_cue(float cue) noexcept {
    if (sock_ == kInvalidSocket) return false;
    try {
        const auto packet = encode_osc_string_message(kOscActiveAddress, format_osc_cue(cue));
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = addr_.load();
        to.sin_port = htons(port_.load());
        return ::sendto(sock_, reinterpret_cast<const char*>(packet.data()), static_cast<int>(packet.size()), 0,
                        reinterpret_cast<const sockaddr*>(&to), sizeof to) == static_cast<long>(packet.size());
    } catch (...) {
        return false;
    }
}

} // namespace cuedmx::net
