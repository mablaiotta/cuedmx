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

#include "cuedmx/net/web_server.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace cuedmx::net {

namespace {

// ------------------------------------------------------------------ plataforma

#ifdef _WIN32
using sock_t = SOCKET;
constexpr sock_t kInvalid = INVALID_SOCKET;
using pollfd_t = WSAPOLLFD;
int poll_sockets(pollfd_t* fds, std::size_t n, int timeout_ms) {
    return WSAPoll(fds, static_cast<ULONG>(n), timeout_ms);
}
void close_socket(sock_t s) { closesocket(s); }
bool would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }
bool set_nonblocking(sock_t s) {
    u_long mode = 1;
    return ioctlsocket(s, FIONBIO, &mode) == 0;
}
constexpr int kSendFlags = 0;
#else
using sock_t = int;
constexpr sock_t kInvalid = -1;
using pollfd_t = pollfd;
int poll_sockets(pollfd_t* fds, std::size_t n, int timeout_ms) {
    return ::poll(fds, static_cast<nfds_t>(n), timeout_ms);
}
void close_socket(sock_t s) { ::close(s); }
bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
bool set_nonblocking(sock_t s) {
    const int flags = fcntl(s, F_GETFL, 0);
    return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
#endif

struct NetInit {
    NetInit() {
#ifdef _WIN32
        WSADATA wsa{};
        ok = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
    }
    ~NetInit() {
#ifdef _WIN32
        if (ok) WSACleanup();
#endif
    }
    NetInit(const NetInit&) = delete;
    NetInit& operator=(const NetInit&) = delete;
    bool ok = true;
};

// ------------------------------------------------------------------ SHA-1 / Base64

std::array<uint8_t, 20> sha1(std::string_view data) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::vector<uint8_t> msg(data.begin(), data.end());
    const uint64_t bit_len = static_cast<uint64_t>(msg.size()) * 8;
    msg.push_back(0x80);
    while (msg.size() % 64 != 56) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>(bit_len >> (i * 8)));

    auto rol = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    for (std::size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = &msg[chunk + static_cast<std::size_t>(i) * 4];
            w[i] = (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) | (uint32_t{p[2]} << 8) | uint32_t{p[3]};
        }
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) {
                f = (b & c) | (~b & d);
                k = 0x5A827999;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDC;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6;
            }
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = t;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    std::array<uint8_t, 20> out{};
    for (int i = 0; i < 20; ++i) out[static_cast<std::size_t>(i)] = static_cast<uint8_t>(h[i / 4] >> (24 - (i % 4) * 8));
    return out;
}

std::string base64(const uint8_t* data, std::size_t len) {
    static constexpr char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out{};
    out.reserve((len + 2) / 3 * 4);
    for (std::size_t i = 0; i < len; i += 3) {
        const uint32_t n = (uint32_t{data[i]} << 16) | (i + 1 < len ? uint32_t{data[i + 1]} << 8 : 0) |
                           (i + 2 < len ? uint32_t{data[i + 2]} : 0);
        out.push_back(kTable[(n >> 18) & 63]);
        out.push_back(kTable[(n >> 12) & 63]);
        out.push_back(i + 1 < len ? kTable[(n >> 6) & 63] : '=');
        out.push_back(i + 2 < len ? kTable[n & 63] : '=');
    }
    return out;
}

// ------------------------------------------------------------------ HTTP / WebSocket

constexpr std::size_t kMaxClients = 32;
constexpr std::size_t kMaxRequestHeader = 16 * 1024;
constexpr std::size_t kMaxFramePayload = 64 * 1024;
constexpr std::size_t kMaxOutBuffer = 1024 * 1024;
constexpr std::size_t kSlowClientThreshold = 256 * 1024; // no se encolan difusiones por encima

enum Opcode : uint8_t { kContinuation = 0x0, kText = 0x1, kBinary = 0x2, kClose = 0x8, kPing = 0x9, kPong = 0xA };

struct Client {
    sock_t fd = kInvalid;
    std::string in{};
    std::string out{};
    std::string fragment{};
    uint8_t fragment_opcode = 0;
    bool websocket = false;
    bool close_after_flush = false;
    bool dead = false;
};

std::string to_lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

void append_frame(std::string& out, uint8_t opcode, std::string_view payload) {
    out.push_back(static_cast<char>(0x80 | opcode));
    const std::size_t len = payload.size();
    if (len < 126) {
        out.push_back(static_cast<char>(len));
    } else if (len <= 0xFFFF) {
        out.push_back(static_cast<char>(126));
        out.push_back(static_cast<char>((len >> 8) & 0xFF));
        out.push_back(static_cast<char>(len & 0xFF));
    } else {
        out.push_back(static_cast<char>(127));
        for (int i = 7; i >= 0; --i) out.push_back(static_cast<char>((static_cast<uint64_t>(len) >> (i * 8)) & 0xFF));
    }
    out.append(payload);
}

void append_http(std::string& out, std::string_view status, std::string_view content_type, std::string_view body) {
    out += "HTTP/1.1 ";
    out += status;
    out += "\r\nContent-Type: ";
    out += content_type;
    out += "\r\nContent-Length: ";
    out += std::to_string(body.size());
    out += "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    out += body;
}

// Origin permitido: ausente (cliente no navegador) o mismo host que la cabecera Host.
bool origin_allowed(std::string_view origin, std::string_view host) {
    if (origin.empty()) return true;
    const auto scheme = origin.find("://");
    if (scheme == std::string_view::npos) return false;
    return to_lower(origin.substr(scheme + 3)) == to_lower(host);
}

} // namespace

// ------------------------------------------------------------------ WebServer

struct WebServer::Impl {
    NetInit net;
    sock_t listener = kInvalid;
    std::vector<Client> clients;
    std::string last_status;
    std::string last_model;
};

WebServer::WebServer(uint16_t port, std::chrono::milliseconds broadcast_interval)
    : port_(port), broadcast_interval_(broadcast_interval), impl_(std::make_unique<Impl>()) {}

WebServer::~WebServer() { stop(); }

std::string WebServer::websocket_accept_key(std::string_view client_key) {
    std::string input(trim(client_key));
    input += "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    const auto digest = sha1(input);
    return base64(digest.data(), digest.size());
}

bool WebServer::start(std::string* error) {
    if (running()) return true;
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        if (impl_->listener != kInvalid) close_socket(impl_->listener);
        impl_->listener = kInvalid;
        return false;
    };
    if (!impl_->net.ok) return fail("no se pudo inicializar la pila de red");

    impl_->listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (impl_->listener == kInvalid) return fail("no se pudo crear el socket TCP");
    int enable = 1;
    ::setsockopt(impl_->listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&enable), sizeof(enable));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port_);
    if (::bind(impl_->listener, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        return fail("no se pudo enlazar el puerto (¿en uso?)");
    }
    if (::listen(impl_->listener, 16) != 0) return fail("listen() falló");
    if (!set_nonblocking(impl_->listener)) return fail("no se pudo configurar el socket como no bloqueante");

    thread_ = std::jthread([this](std::stop_token token) { run(token); });
    return true;
}

void WebServer::stop() noexcept {
    if (thread_.joinable()) {
        thread_.request_stop();
        thread_.join();
    }
    for (auto& c : impl_->clients) close_socket(c.fd);
    impl_->clients.clear();
    if (impl_->listener != kInvalid) close_socket(impl_->listener);
    impl_->listener = kInvalid;
    ws_clients_.store(0, std::memory_order_relaxed);
}

void WebServer::run(std::stop_token token) noexcept {
    auto& clients = impl_->clients;
    std::vector<pollfd_t> fds;
    auto next_broadcast = std::chrono::steady_clock::now();
    auto next_model = next_broadcast;

    auto handle_http = [&](Client& c) {
        const auto end = c.in.find("\r\n\r\n");
        if (end == std::string::npos) {
            if (c.in.size() > kMaxRequestHeader) {
                append_http(c.out, "431 Request Header Fields Too Large", "text/plain", "Cabeceras demasiado grandes\n");
                c.close_after_flush = true;
            }
            return;
        }
        const std::string_view head(c.in.data(), end);
        const auto line_end = head.find("\r\n");
        const std::string_view request_line = head.substr(0, line_end);
        std::string upgrade, key, origin, host, version;
        for (std::size_t pos = line_end; pos != std::string_view::npos && pos < head.size();) {
            const std::size_t start = pos + 2;
            const std::size_t next = head.find("\r\n", start);
            const std::string_view line = head.substr(start, next == std::string_view::npos ? head.size() - start : next - start);
            const auto colon = line.find(':');
            if (colon != std::string_view::npos) {
                const std::string name = to_lower(trim(line.substr(0, colon)));
                const std::string_view value = trim(line.substr(colon + 1));
                if (name == "upgrade") upgrade = to_lower(value);
                else if (name == "sec-websocket-key") key = value;
                else if (name == "sec-websocket-version") version = value;
                else if (name == "origin") origin = value;
                else if (name == "host") host = value;
            }
            pos = next;
        }

        const auto sp1 = request_line.find(' ');
        const auto sp2 = request_line.find(' ', sp1 == std::string_view::npos ? sp1 : sp1 + 1);
        const std::string method(request_line.substr(0, sp1));
        std::string path(sp1 == std::string_view::npos ? std::string_view{} : request_line.substr(sp1 + 1, sp2 - sp1 - 1));
        if (const auto q = path.find('?'); q != std::string::npos) path.resize(q);
        c.in.erase(0, end + 4); // `head` y `request_line` dejan de ser válidos

        if (method != "GET") {
            append_http(c.out, "405 Method Not Allowed", "text/plain", "Solo GET\n");
        } else if (path == "/" || path == "/index.html") {
            append_http(c.out, "200 OK", "text/html; charset=utf-8", index_html_);
        } else if (path == "/api/status") {
            append_http(c.out, "200 OK", "application/json", status_ ? status_() : "{}");
        } else if (path == "/ws") {
            if (upgrade != "websocket" || key.empty() || version != "13") {
                append_http(c.out, "400 Bad Request", "text/plain", "Se esperaba un handshake WebSocket v13\n");
            } else if (!origin_allowed(origin, host)) {
                append_http(c.out, "403 Forbidden", "text/plain", "Origen no permitido\n");
            } else {
                c.out += "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                         "Sec-WebSocket-Accept: ";
                c.out += websocket_accept_key(key);
                c.out += "\r\n\r\n";
                c.websocket = true;
                if (model_) append_frame(c.out, kText, model_()); // modelo y estado iniciales inmediatos
                if (status_) append_frame(c.out, kText, status_());
                return;
            }
        } else {
            append_http(c.out, "404 Not Found", "text/plain", "No encontrado\n");
        }
        c.close_after_flush = true;
    };

    auto dispatch = [&](Client& c, uint8_t opcode, std::string_view payload) {
        if (opcode != kText || !command_) return;
        const std::string reply = command_(payload);
        if (!reply.empty()) append_frame(c.out, kText, reply);
    };

    auto handle_ws = [&](Client& c) {
        while (!c.close_after_flush) {
            if (c.in.size() < 2) return;
            const auto b0 = static_cast<uint8_t>(c.in[0]);
            const auto b1 = static_cast<uint8_t>(c.in[1]);
            const bool fin = b0 & 0x80;
            const uint8_t opcode = b0 & 0x0F;
            uint64_t len = b1 & 0x7F;
            std::size_t header = 2;
            if (len == 126) {
                if (c.in.size() < 4) return;
                len = (uint64_t{static_cast<uint8_t>(c.in[2])} << 8) | static_cast<uint8_t>(c.in[3]);
                header = 4;
            } else if (len == 127) {
                if (c.in.size() < 10) return;
                len = 0;
                for (int i = 0; i < 8; ++i) len = (len << 8) | static_cast<uint8_t>(c.in[2 + static_cast<std::size_t>(i)]);
                header = 10;
            }
            if (!(b1 & 0x80) || len > kMaxFramePayload) { // los clientes deben enmascarar
                append_frame(c.out, kClose, len > kMaxFramePayload ? "\x03\xF1" : "\x03\xEA");
                c.close_after_flush = true;
                return;
            }
            const std::size_t total = header + 4 + static_cast<std::size_t>(len);
            if (c.in.size() < total) return;

            std::string payload = c.in.substr(header + 4, static_cast<std::size_t>(len));
            for (std::size_t i = 0; i < payload.size(); ++i) payload[i] ^= c.in[header + (i % 4)];
            c.in.erase(0, total);

            switch (opcode) {
            case kContinuation:
                if (c.fragment.size() + payload.size() > kMaxFramePayload) {
                    c.dead = true;
                    return;
                }
                c.fragment += payload;
                if (fin) {
                    dispatch(c, c.fragment_opcode, c.fragment);
                    c.fragment.clear();
                }
                break;
            case kText:
            case kBinary:
                if (fin) {
                    dispatch(c, opcode, payload);
                } else {
                    c.fragment_opcode = opcode;
                    c.fragment = std::move(payload);
                }
                break;
            case kClose:
                append_frame(c.out, kClose, payload.substr(0, 2));
                c.close_after_flush = true;
                return;
            case kPing:
                append_frame(c.out, kPong, payload);
                break;
            default:
                break; // pong u opcodes reservados
            }
        }
    };

    while (!token.stop_requested()) {
        fds.clear();
        fds.push_back({});
        fds.back().fd = impl_->listener;
        fds.back().events = POLLIN;
        for (const auto& c : clients) {
            fds.push_back({});
            fds.back().fd = c.fd;
            fds.back().events = static_cast<short>(POLLIN | (c.out.empty() ? 0 : POLLOUT));
        }

        const auto now = std::chrono::steady_clock::now();
        const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(next_broadcast - now).count();
        const int timeout = static_cast<int>(std::clamp<long long>(wait, 0, 50));
        if (poll_sockets(fds.data(), fds.size(), timeout) < 0) continue;

        // Nuevas conexiones.
        if (fds[0].revents & POLLIN) {
            while (true) {
                const sock_t fd = ::accept(impl_->listener, nullptr, nullptr);
                if (fd == kInvalid) break;
                if (clients.size() >= kMaxClients || !set_nonblocking(fd)) {
                    close_socket(fd);
                    continue;
                }
                int one = 1;
                ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
#ifdef SO_NOSIGPIPE
                ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
                clients.push_back({.fd = fd});
            }
        }

        // E/S de clientes existentes (los aceptados en esta vuelta no tienen entrada en fds).
        for (std::size_t i = 0; i + 1 < fds.size() && i < clients.size(); ++i) {
            Client& c = clients[i];
            const short re = fds[i + 1].revents;
            if (re & (POLLERR | POLLHUP | POLLNVAL)) c.dead = true;
            if (!c.dead && (re & POLLIN)) {
                char buf[4096];
                while (true) {
                    const auto n = ::recv(c.fd, buf, sizeof(buf), 0);
                    if (n > 0) {
                        c.in.append(buf, static_cast<std::size_t>(n));
                        if (c.in.size() > kMaxOutBuffer) {
                            c.dead = true;
                            break;
                        }
                        continue;
                    }
                    if (n == 0 || !would_block()) c.dead = true;
                    break;
                }
                if (!c.dead && !c.close_after_flush) {
                    if (c.websocket) {
                        handle_ws(c);
                    } else {
                        handle_http(c);
                        if (c.websocket) handle_ws(c); // datos encadenados tras el handshake
                    }
                }
            }
        }

        // Difusión periódica del estado (solo si cambió).
        if (std::chrono::steady_clock::now() >= next_broadcast) {
            next_broadcast = std::chrono::steady_clock::now() + broadcast_interval_;
            const bool any_ws = std::any_of(clients.begin(), clients.end(), [](const Client& c) { return c.websocket; });
            if (any_ws && status_) {
                std::string status = status_();
                if (status != impl_->last_status) {
                    for (auto& c : clients) {
                        if (c.websocket && !c.close_after_flush && c.out.size() < kSlowClientThreshold) {
                            append_frame(c.out, kText, status);
                        }
                    }
                    impl_->last_status = std::move(status);
                }
            }
        }

        // Modelo estable (show, patch, layouts, cues, ejecutores): menos frecuente y solo si cambió.
        if (std::chrono::steady_clock::now() >= next_model) {
            next_model = std::chrono::steady_clock::now() + kModelInterval;
            const bool any_ws = std::any_of(clients.begin(), clients.end(), [](const Client& c) { return c.websocket; });
            if (any_ws && model_) {
                std::string model = model_();
                if (model != impl_->last_model) {
                    for (auto& c : clients) {
                        if (c.websocket && !c.close_after_flush && c.out.size() < kSlowClientThreshold) append_frame(c.out, kText, model);
                    }
                    impl_->last_model = std::move(model);
                }
            }
        }

        // Envío.
        std::size_t ws_count = 0;
        for (auto& c : clients) {
            while (!c.dead && !c.out.empty()) {
                const auto n = ::send(c.fd, c.out.data(), static_cast<int>(std::min<std::size_t>(c.out.size(), 1 << 20)),
                                      kSendFlags);
                if (n > 0) {
                    c.out.erase(0, static_cast<std::size_t>(n));
                    continue;
                }
                if (!would_block()) c.dead = true;
                break;
            }
            if (c.out.size() > kMaxOutBuffer) c.dead = true;
            if (c.close_after_flush && c.out.empty()) c.dead = true;
            if (c.websocket && !c.dead) ++ws_count;
        }

        std::erase_if(clients, [](const Client& c) {
            if (c.dead) close_socket(c.fd);
            return c.dead;
        });
        ws_clients_.store(ws_count, std::memory_order_relaxed);
        // Un cliente nuevo obtiene el estado completo aunque no haya cambiado.
        if (ws_count == 0) {
            impl_->last_status.clear();
            impl_->last_model.clear();
        }
    }
}

std::string local_ipv4() {
    NetInit net;
    if (!net.ok) return "127.0.0.1";
    std::string result = "127.0.0.1";
    const sock_t s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == kInvalid) return result;
    // connect() en UDP no envía tráfico: solo selecciona la interfaz de salida.
    sockaddr_in remote{};
    remote.sin_family = AF_INET;
    remote.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &remote.sin_addr);
    if (::connect(s, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote)) == 0) {
        sockaddr_in local{};
        socklen_t len = sizeof(local);
        if (::getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0) {
            char buf[INET_ADDRSTRLEN] = {};
            if (inet_ntop(AF_INET, &local.sin_addr, buf, sizeof(buf))) result = buf;
        }
    }
    close_socket(s);
    return result;
}

} // namespace cuedmx::net
