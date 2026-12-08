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


#include "cuedmx/net/discovery.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>

#include "cuedmx/core/json.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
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
int poll_sockets(pollfd_t* fds, std::size_t n, int timeout_ms) { return WSAPoll(fds, static_cast<ULONG>(n), timeout_ms); }
void close_socket(sock_t s) { closesocket(s); }
bool set_nonblocking(sock_t s) {
    u_long mode = 1;
    return ioctlsocket(s, FIONBIO, &mode) == 0;
}
using recv_len_t = int;
#else
using sock_t = int;
constexpr sock_t kInvalid = -1;
using pollfd_t = pollfd;
int poll_sockets(pollfd_t* fds, std::size_t n, int timeout_ms) { return ::poll(fds, static_cast<nfds_t>(n), timeout_ms); }
void close_socket(sock_t s) { ::close(s); }
bool set_nonblocking(sock_t s) {
    const int flags = fcntl(s, F_GETFL, 0);
    return flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
using recv_len_t = ssize_t;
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

template <typename T>
bool set_opt(sock_t s, int level, int name, const T& value) {
    return ::setsockopt(s, level, name, reinterpret_cast<const char*>(&value), sizeof(value)) == 0;
}

sockaddr_in make_addr(uint32_t host_order, uint16_t port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(host_order);
    return a;
}

// Socket UDP no bloqueante, con puerto compartible (varias apps de la Suite en el mismo equipo) y difusión.
sock_t open_udp(uint16_t port, uint16_t* bound) {
    const sock_t s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == kInvalid) return kInvalid;
    const int one = 1;
    (void)set_opt(s, SOL_SOCKET, SO_REUSEADDR, one);
#if defined(SO_REUSEPORT) && !defined(_WIN32)
    (void)set_opt(s, SOL_SOCKET, SO_REUSEPORT, one);
#endif
    (void)set_opt(s, SOL_SOCKET, SO_BROADCAST, one);
    const sockaddr_in any = make_addr(INADDR_ANY, port);
    if (::bind(s, reinterpret_cast<const sockaddr*>(&any), sizeof(any)) != 0 || !set_nonblocking(s)) {
        close_socket(s);
        return kInvalid;
    }
    sockaddr_in local{};
    socklen_t len = sizeof(local);
    if (bound && ::getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0) *bound = ntohs(local.sin_port);
    return s;
}

// ------------------------------------------------------------------ texto

// Recorta a `max` bytes sin partir un carácter UTF-8.
std::string truncate_utf8(std::string_view s, std::size_t max) {
    if (s.size() <= max) return std::string(s);
    std::size_t cut = max;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
    return std::string(s.substr(0, cut));
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            } else {
                out += ch;
            }
        }
    }
    return out;
}

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// ------------------------------------------------------------------ DNS

using Labels = std::vector<std::string>;

constexpr uint16_t kTypeA = 1, kTypePtr = 12, kTypeTxt = 16, kTypeSrv = 33, kTypeAny = 255;
constexpr uint16_t kClassIn = 1, kCacheFlush = 0x8000;
constexpr uint32_t kTtlHost = 120, kTtlPtr = 4500;

void put16(std::vector<uint8_t>& o, uint16_t v) {
    o.push_back(static_cast<uint8_t>(v >> 8));
    o.push_back(static_cast<uint8_t>(v));
}
void put32(std::vector<uint8_t>& o, uint32_t v) {
    put16(o, static_cast<uint16_t>(v >> 16));
    put16(o, static_cast<uint16_t>(v));
}
void put_name(std::vector<uint8_t>& o, const Labels& labels) {
    for (const std::string& l : labels) {
        const std::size_t n = std::min<std::size_t>(l.size(), 63);
        o.push_back(static_cast<uint8_t>(n));
        o.insert(o.end(), l.begin(), l.begin() + static_cast<std::ptrdiff_t>(n));
    }
    o.push_back(0);
}

Labels service_name() { return {"_cuesuite", "_tcp", "local"}; }
Labels enumeration_name() { return {"_services", "_dns-sd", "_udp", "local"}; }
Labels instance_name(const MdnsService& s) {
    std::string label = truncate_utf8(s.instance, 63);
    std::replace(label.begin(), label.end(), '.', '-'); // un punto partiría la etiqueta
    return {label, "_cuesuite", "_tcp", "local"};
}
Labels host_name(const MdnsService& s) { return {s.host, "local"}; }

// Lee un nombre (con punteros de compresión acotados). false si el paquete está mal formado.
bool read_name(const uint8_t* d, std::size_t size, std::size_t& pos, Labels& out) {
    std::size_t p = pos;
    bool jumped = false;
    int jumps = 0;
    std::size_t total = 0;
    while (true) {
        if (p >= size) return false;
        const uint8_t len = d[p];
        if (len == 0) {
            if (!jumped) pos = p + 1;
            return true;
        }
        if ((len & 0xC0) == 0xC0) {
            if (p + 1 >= size || ++jumps > 16) return false;
            const std::size_t target = (static_cast<std::size_t>(len & 0x3F) << 8) | d[p + 1];
            if (!jumped) pos = p + 2;
            jumped = true;
            p = target;
            continue;
        }
        if ((len & 0xC0) != 0 || p + 1 + len > size) return false;
        total += len + 1u;
        if (total > 255) return false;
        out.emplace_back(reinterpret_cast<const char*>(d + p + 1), len);
        p += 1u + len;
    }
}

bool labels_equal(const Labels& a, const Labels& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const std::string& x, const std::string& y) {
               return iequals(x, y);
           });
}

void put_record_header(std::vector<uint8_t>& o, const Labels& name, uint16_t type, bool flush, uint32_t ttl) {
    put_name(o, name);
    put16(o, type);
    put16(o, static_cast<uint16_t>(kClassIn | (flush ? kCacheFlush : 0)));
    put32(o, ttl);
}

// Escribe rdlength tras construir el rdata con `body`.
template <typename Fn>
void put_record(std::vector<uint8_t>& o, const Labels& name, uint16_t type, bool flush, uint32_t ttl, Fn&& body) {
    put_record_header(o, name, type, flush, ttl);
    const std::size_t len_pos = o.size();
    put16(o, 0);
    body();
    const std::size_t rdlen = o.size() - len_pos - 2;
    o[len_pos] = static_cast<uint8_t>(rdlen >> 8);
    o[len_pos + 1] = static_cast<uint8_t>(rdlen);
}

std::vector<std::string> txt_strings(const MdnsService& s) {
    const PeerInfo& i = s.info;
    std::vector<std::string> t = {"txtvers=1", "role=" + std::string(kDiscoveryRole),
                                  "name=" + truncate_utf8(i.name, 80)};
    if (!i.show.empty()) t.push_back("show=" + truncate_utf8(i.show, 120));
    if (!i.version.empty()) t.push_back("version=" + truncate_utf8(i.version, 40));
    t.push_back(i.osc_port ? "protocol=ws-json,osc" : "protocol=ws-json");
    t.push_back("http=" + std::to_string(i.http_port));
    if (i.osc_port) t.push_back("osc=" + std::to_string(i.osc_port));
    return t;
}

struct RecordSet {
    bool ptr = false, srv = false, txt = false, a = false, enumeration = false;
};

uint16_t count_records(const MdnsService& s, const RecordSet& r) {
    return static_cast<uint16_t>((r.enumeration ? 1 : 0) + (r.ptr ? 1 : 0) + (r.srv ? 1 : 0) + (r.txt ? 1 : 0) +
                                 (r.a ? s.addresses.size() : 0));
}

void emit_records(std::vector<uint8_t>& o, const MdnsService& s, const RecordSet& r, bool zero) {
    if (r.enumeration) {
        put_record(o, enumeration_name(), kTypePtr, false, zero ? 0 : kTtlPtr, [&] { put_name(o, service_name()); });
    }
    if (r.ptr) {
        put_record(o, service_name(), kTypePtr, false, zero ? 0 : kTtlPtr, [&] { put_name(o, instance_name(s)); });
    }
    if (r.srv) {
        put_record(o, instance_name(s), kTypeSrv, true, zero ? 0 : kTtlHost, [&] {
            put16(o, 0);
            put16(o, 0);
            put16(o, s.info.http_port);
            put_name(o, host_name(s));
        });
    }
    if (r.txt) {
        put_record(o, instance_name(s), kTypeTxt, true, zero ? 0 : kTtlPtr, [&] {
            for (const std::string& str : txt_strings(s)) {
                const std::size_t n = std::min<std::size_t>(str.size(), 255);
                o.push_back(static_cast<uint8_t>(n));
                o.insert(o.end(), str.begin(), str.begin() + static_cast<std::ptrdiff_t>(n));
            }
        });
    }
    if (r.a) {
        for (const uint32_t addr : s.addresses) {
            put_record(o, host_name(s), kTypeA, true, zero ? 0 : kTtlHost, [&] { put32(o, addr); });
        }
    }
}

std::vector<uint8_t> build_message(const MdnsService& s, const RecordSet& answers, const RecordSet& additional, bool zero) {
    std::vector<uint8_t> o;
    o.reserve(512);
    put16(o, 0);      // id
    put16(o, 0x8400); // respuesta autoritativa
    put16(o, 0);      // preguntas
    put16(o, count_records(s, answers));
    put16(o, 0);
    put16(o, count_records(s, additional));
    emit_records(o, s, answers, zero);
    emit_records(o, s, additional, zero);
    return o;
}

// ------------------------------------------------------------------ interfaces

uint32_t host_mask_bits(uint32_t mask) { return ~mask; }

Ipv4Interface make_iface(std::string name, uint32_t addr, uint32_t mask) {
    Ipv4Interface i;
    i.name = std::move(name);
    i.address = addr;
    i.netmask = mask;
    i.broadcast = addr | host_mask_bits(mask);
    i.broadcast_capable = mask != 0 && host_mask_bits(mask) >= 3; // al menos 2 bits de host
    return i;
}

} // namespace

// ================================================================================================= API pública

std::string format_ipv4(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%u.%u.%u.%u", (v >> 24) & 255u, (v >> 16) & 255u, (v >> 8) & 255u, v & 255u);
    return buf;
}

bool parse_ipv4(std::string_view text, uint32_t& out) {
    std::string s(text);
    in_addr a{};
    if (s.empty() || inet_pton(AF_INET, s.c_str(), &a) != 1) return false;
    out = ntohl(a.s_addr);
    return true;
}

std::vector<Ipv4Interface> list_ipv4_interfaces() {
    std::vector<Ipv4Interface> result;
#ifdef _WIN32
    ULONG size = 16 * 1024;
    std::vector<uint8_t> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buf.assign(size, 0);
        rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
    }
    if (rc != NO_ERROR) return result;
    for (auto* ad = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); ad; ad = ad->Next) {
        if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK || ad->IfType == IF_TYPE_TUNNEL) continue;
        if (ad->Flags & IP_ADAPTER_NO_MULTICAST) continue;
        for (auto* u = ad->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
            const uint32_t addr = ntohl(sin->sin_addr.s_addr);
            const unsigned prefix = std::min<unsigned>(u->OnLinkPrefixLength, 32);
            const uint32_t mask = prefix == 0 ? 0u : (0xFFFFFFFFu << (32 - prefix));
            result.push_back(make_iface(ad->AdapterName ? ad->AdapterName : "", addr, mask));
        }
    }
#else
    ifaddrs* list = nullptr;
    if (::getifaddrs(&list) != 0) return result;
    for (const ifaddrs* p = list; p; p = p->ifa_next) {
        if (!p->ifa_addr || !p->ifa_netmask || p->ifa_addr->sa_family != AF_INET) continue;
        const unsigned flags = p->ifa_flags;
        if (!(flags & IFF_UP) || !(flags & IFF_RUNNING) || (flags & IFF_LOOPBACK) || (flags & IFF_POINTOPOINT) ||
            !(flags & IFF_MULTICAST)) {
            continue;
        }
        const uint32_t addr = ntohl(reinterpret_cast<const sockaddr_in*>(p->ifa_addr)->sin_addr.s_addr);
        const uint32_t mask = ntohl(reinterpret_cast<const sockaddr_in*>(p->ifa_netmask)->sin_addr.s_addr);
        result.push_back(make_iface(p->ifa_name ? p->ifa_name : "", addr, mask));
    }
    ::freeifaddrs(list);
#endif
    return result;
}

// ------------------------------------------------------------------ UDP

std::string format_beacon(const PeerInfo& info, std::string_view host) {
    std::string s = "{\"proto\":\"" + std::string(kDiscoveryProto) + "\",\"v\":" + std::to_string(kDiscoveryVersion) +
                    ",\"role\":\"" + std::string(kDiscoveryRole) + "\",\"app\":\"CueDMX\",\"name\":\"" +
                    json_escape(truncate_utf8(info.name, 80)) + "\"";
    if (!info.show.empty()) s += ",\"show\":\"" + json_escape(truncate_utf8(info.show, 120)) + "\"";
    if (!info.version.empty()) s += ",\"version\":\"" + json_escape(truncate_utf8(info.version, 40)) + "\"";
    if (!host.empty()) s += ",\"host\":\"" + json_escape(host) + "\"";
    s += ",\"ports\":{\"ws\":" + std::to_string(info.http_port) + ",\"http\":" + std::to_string(info.http_port);
    if (info.osc_port) s += ",\"osc\":" + std::to_string(info.osc_port);
    s += "},\"protocol\":[\"ws-json\"";
    if (info.osc_port) s += ",\"osc\"";
    s += "]}";
    return s;
}

bool is_discovery_query(std::string_view datagram) {
    if (datagram.empty() || datagram.size() > 512) return false;
    const auto root = core::json::parse(datagram);
    if (!root || !root->is_object()) return false;
    const auto* proto = root->find("proto");
    const auto* query = root->find("query");
    return proto && proto->is_string() && proto->as_string() == kDiscoveryProto && query && query->is_bool() && query->as_bool();
}

// ------------------------------------------------------------------ mDNS

std::string mdns_host_label(std::string_view hostname) {
    std::string out;
    for (const char ch : hostname) {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (ok) out += c;
        else if (!out.empty() && out.back() != '-') out += '-';
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.size() > 40) out.resize(40);
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "equipo" : out;
}

MdnsMatch mdns_match_query(const uint8_t* d, std::size_t size, const MdnsService& service) {
    MdnsMatch m;
    if (!d || size < 12) return m;
    const uint16_t flags = static_cast<uint16_t>((d[2] << 8) | d[3]);
    if ((flags & 0x8000) || ((flags >> 11) & 0xF) != 0) return m; // respuesta u opcode distinto de consulta
    const unsigned questions = static_cast<unsigned>((d[4] << 8) | d[5]);
    const Labels svc = service_name(), enumer = enumeration_name(), inst = instance_name(service), host = host_name(service);
    std::size_t pos = 12;
    for (unsigned q = 0; q < questions && q < 32; ++q) {
        Labels name;
        if (!read_name(d, size, pos, name) || pos + 4 > size) return MdnsMatch{};
        const uint16_t type = static_cast<uint16_t>((d[pos] << 8) | d[pos + 1]);
        const uint16_t cls = static_cast<uint16_t>((d[pos + 2] << 8) | d[pos + 3]);
        pos += 4;
        if ((cls & 0x7FFF) != kClassIn && (cls & 0x7FFF) != 255) continue;
        const bool any = type == kTypeAny;
        if (labels_equal(name, svc) && (type == kTypePtr || any)) m.ptr = true;
        if (labels_equal(name, enumer) && (type == kTypePtr || any)) m.enumeration = true;
        if (labels_equal(name, inst)) {
            if (type == kTypeSrv || any) m.srv = true;
            if (type == kTypeTxt || any) m.txt = true;
        }
        if (labels_equal(name, host) && (type == kTypeA || any)) m.a = true;
        if (cls & kCacheFlush) m.unicast = true; // bit QU
    }
    if (!m.any()) m.unicast = false;
    return m;
}

std::vector<uint8_t> mdns_build_response(const MdnsService& s, const MdnsMatch& m, bool ttl_zero) {
    RecordSet answers{m.ptr, m.srv, m.txt, m.a, m.enumeration};
    RecordSet extra;
    if (m.ptr) { // lo habitual: junto al PTR van SRV, TXT y A como adicionales
        extra.srv = !answers.srv;
        extra.txt = !answers.txt;
        extra.a = !answers.a;
    } else if (m.srv) {
        extra.a = !answers.a;
    }
    return build_message(s, answers, extra, ttl_zero);
}

std::vector<uint8_t> mdns_build_announcement(const MdnsService& s, bool ttl_zero) {
    return build_message(s, RecordSet{true, true, true, true, false}, RecordSet{}, ttl_zero);
}

// ================================================================================================= anunciador

struct DiscoveryAnnouncer::Impl {
    NetInit net;
    sock_t udp = kInvalid;
    sock_t mdns = kInvalid;
    std::vector<Ipv4Interface> interfaces;
    std::set<uint32_t> joined; // interfaces con membresía multicast mDNS
    std::string hostname = "equipo";
    std::string host_label = "equipo";

    // Limitador de respuestas (anti-inundación): como mucho `kMaxReplies` por segundo.
    static constexpr int kMaxReplies = 20;
    std::chrono::steady_clock::time_point window{};
    int replies = 0;

    ~Impl() {
        if (udp != kInvalid) close_socket(udp);
        if (mdns != kInvalid) close_socket(mdns);
    }

    bool allow_reply(std::chrono::steady_clock::time_point now) {
        if (now - window >= std::chrono::seconds(1)) {
            window = now;
            replies = 0;
        }
        return ++replies <= kMaxReplies;
    }

    // IP de la interfaz que comparte subred con `peer` (la que ese equipo alcanza); 0 si ninguna.
    uint32_t host_for(uint32_t peer) const {
        for (const Ipv4Interface& i : interfaces) {
            if (i.netmask && (i.address & i.netmask) == (peer & i.netmask)) return i.address;
        }
        return 0;
    }

    // Reenumera interfaces y se une al grupo mDNS en las nuevas. true si cambió el conjunto de direcciones.
    bool refresh(const std::string& group) {
        auto fresh = list_ipv4_interfaces();
        auto addrs = [](const std::vector<Ipv4Interface>& v) {
            std::set<uint32_t> s;
            for (const auto& i : v) s.insert(i.address);
            return s;
        };
        const bool changed = addrs(fresh) != addrs(interfaces);
        interfaces = std::move(fresh);
        if (mdns != kInvalid) {
            uint32_t g = 0;
            if (parse_ipv4(group, g)) {
                for (const Ipv4Interface& i : interfaces) {
                    if (joined.count(i.address)) continue;
                    ip_mreq mreq{};
                    mreq.imr_multiaddr.s_addr = htonl(g);
                    mreq.imr_interface.s_addr = htonl(i.address);
                    if (set_opt(mdns, IPPROTO_IP, IP_ADD_MEMBERSHIP, mreq)) joined.insert(i.address);
                    // Si falla (interfaz sin multicast) se reintenta en la siguiente reenumeración; sin ruido.
                }
            }
        }
        return changed;
    }

    void send_to(sock_t s, const void* data, std::size_t size, uint32_t addr, uint16_t port) const {
        const sockaddr_in to = make_addr(addr, port);
        (void)::sendto(s, static_cast<const char*>(data), static_cast<int>(size), 0, reinterpret_cast<const sockaddr*>(&to), sizeof(to));
    }

    // Multicast mDNS por cada interfaz (un fallo en una no afecta a las demás).
    void send_mdns_multicast(const std::vector<uint8_t>& packet, const std::string& group, uint16_t port) const {
        uint32_t g = 0;
        if (mdns == kInvalid || !parse_ipv4(group, g)) return;
        const int ttl = 255;
        (void)set_opt(mdns, IPPROTO_IP, IP_MULTICAST_TTL, ttl);
        if (interfaces.empty()) {
            send_to(mdns, packet.data(), packet.size(), g, port);
            return;
        }
        for (const Ipv4Interface& i : interfaces) {
            in_addr out{};
            out.s_addr = htonl(i.address);
            if (!set_opt(mdns, IPPROTO_IP, IP_MULTICAST_IF, out)) continue;
            send_to(mdns, packet.data(), packet.size(), g, port);
        }
    }

    MdnsService mdns_service(const PeerInfo& info) const {
        MdnsService s;
        s.instance = info.name + " (" + hostname + ")";
        s.host = "cuedmx-" + host_label; // nombre propio: no pisa los registros A del resto del sistema (Avahi/Bonjour)
        for (const Ipv4Interface& i : interfaces) s.addresses.push_back(i.address);
        s.info = info;
        return s;
    }
};

DiscoveryAnnouncer::DiscoveryAnnouncer(PeerInfo info) : DiscoveryAnnouncer(std::move(info), Options{}) {}

DiscoveryAnnouncer::DiscoveryAnnouncer(PeerInfo info, Options options)
    : options_(std::move(options)), info_(std::move(info)) {}

DiscoveryAnnouncer::~DiscoveryAnnouncer() { stop(); }

bool DiscoveryAnnouncer::start(std::string* error) {
    if (running()) return true;
    auto impl = std::make_unique<Impl>();
    if (!impl->net.ok) {
        if (error) *error = "no se pudo inicializar la red";
        return false;
    }
    char host[256] = {};
    if (::gethostname(host, sizeof host - 1) == 0 && host[0]) {
        impl->hostname = host;
        std::replace_if(impl->hostname.begin(), impl->hostname.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == '.'; }, '-');
        impl->host_label = mdns_host_label(host);
    }
    std::string why;
    uint16_t port = 0;
    if (options_.udp) {
        impl->udp = open_udp(options_.udp_port, &port);
        if (impl->udp == kInvalid) why = "UDP " + std::to_string(options_.udp_port) + " no disponible";
        else bound_udp_port_.store(port, std::memory_order_relaxed);
    }
    if (options_.mdns) {
        port = 0;
        impl->mdns = open_udp(options_.mdns_port, &port);
        if (impl->mdns == kInvalid) why += (why.empty() ? "" : "; ") + std::string("mDNS ") + std::to_string(options_.mdns_port) + " no disponible";
        else bound_mdns_port_.store(port, std::memory_order_relaxed);
    }
    if (impl->udp == kInvalid && impl->mdns == kInvalid) {
        if (error) *error = why.empty() ? "anuncio desactivado" : why;
        return false;
    }
    if (error) *error = why; // fallo parcial: se informa, pero se sigue con el canal que sí abrió
    udp_active_.store(impl->udp != kInvalid, std::memory_order_relaxed);
    mdns_active_.store(impl->mdns != kInvalid, std::memory_order_relaxed);
    impl->refresh(options_.mdns_group);
    interfaces_.store(impl->interfaces.size(), std::memory_order_relaxed);
    impl_ = std::move(impl);
    thread_ = std::jthread([this](std::stop_token token) { run(token); });
    return true;
}

void DiscoveryAnnouncer::stop() noexcept {
    if (thread_.joinable()) {
        thread_.request_stop();
        thread_.join();
    }
    impl_.reset();
    udp_active_.store(false, std::memory_order_relaxed);
    mdns_active_.store(false, std::memory_order_relaxed);
}

void DiscoveryAnnouncer::set_show_name(std::string show) {
    {
        std::lock_guard lock(info_mutex_);
        if (info_.show == show) return;
        info_.show = std::move(show);
    }
    info_dirty_.store(true, std::memory_order_release);
}

void DiscoveryAnnouncer::set_osc_port(uint16_t port) {
    {
        std::lock_guard lock(info_mutex_);
        if (info_.osc_port == port) return;
        info_.osc_port = port;
    }
    info_dirty_.store(true, std::memory_order_release);
}

PeerInfo DiscoveryAnnouncer::snapshot() const {
    std::lock_guard lock(info_mutex_);
    return info_;
}

DiscoveryAnnouncer::Stats DiscoveryAnnouncer::stats() const noexcept {
    return {udp_active_.load(std::memory_order_relaxed), mdns_active_.load(std::memory_order_relaxed),
            interfaces_.load(std::memory_order_relaxed), beacons_.load(std::memory_order_relaxed),
            probes_.load(std::memory_order_relaxed), mdns_answers_.load(std::memory_order_relaxed)};
}

void DiscoveryAnnouncer::run(std::stop_token token) noexcept {
    using clock = std::chrono::steady_clock;
    try {
        Impl& im = *impl_;
        PeerInfo info = snapshot();
        auto next_beacon = clock::now();
        auto next_refresh = clock::now() + std::chrono::seconds(10);
        auto next_announce = clock::now(); // mDNS espontáneo: al arrancar, ante cambios y cada 60 s
        constexpr auto kPoll = std::chrono::milliseconds(200);

        auto send_beacons = [&] {
            if (im.udp == kInvalid) return;
            if (options_.broadcast) {
                for (const Ipv4Interface& i : im.interfaces) {
                    if (!i.broadcast_capable) continue;
                    const std::string b = format_beacon(info, format_ipv4(i.address));
                    im.send_to(im.udp, b.data(), b.size(), i.broadcast, options_.udp_port);
                }
            }
            for (const auto& [host, port] : options_.extra_targets) {
                uint32_t ip = 0;
                if (!parse_ipv4(host, ip)) continue;
                const uint32_t mine = im.host_for(ip);
                const std::string b = format_beacon(info, mine ? format_ipv4(mine) : std::string());
                im.send_to(im.udp, b.data(), b.size(), ip, port);
            }
            beacons_.fetch_add(1, std::memory_order_relaxed);
        };

        std::array<uint8_t, 1500> buf{};
        auto drain = [&](sock_t s, bool is_mdns) {
            for (int n = 0; n < 16; ++n) { // acotado: una inundación no monopoliza el hilo
                sockaddr_in from{};
                socklen_t flen = sizeof(from);
                const recv_len_t got = ::recvfrom(s, reinterpret_cast<char*>(buf.data()), static_cast<int>(buf.size()), 0,
                                                   reinterpret_cast<sockaddr*>(&from), &flen);
                if (got <= 0) return;
                const auto now = clock::now();
                const uint32_t src = ntohl(from.sin_addr.s_addr);
                const auto size = static_cast<std::size_t>(got);
                if (!is_mdns) {
                    if (!is_discovery_query(std::string_view(reinterpret_cast<const char*>(buf.data()), size))) continue;
                    if (!im.allow_reply(now)) continue;
                    const uint32_t mine = im.host_for(src);
                    const std::string b = format_beacon(info, mine ? format_ipv4(mine) : std::string());
                    im.send_to(s, b.data(), b.size(), src, ntohs(from.sin_port));
                    probes_.fetch_add(1, std::memory_order_relaxed);
                } else {
                    const MdnsService svc = im.mdns_service(info);
                    const MdnsMatch m = mdns_match_query(buf.data(), size, svc);
                    if (!m.any() || !im.allow_reply(now)) continue;
                    std::vector<uint8_t> reply = mdns_build_response(svc, m);
                    const uint16_t from_port = ntohs(from.sin_port);
                    if (from_port != options_.mdns_port || m.unicast) {
                        if (from_port != options_.mdns_port && size >= 2) { // resolvedor clásico: repite el id de la consulta
                            reply[0] = buf[0];
                            reply[1] = buf[1];
                        }
                        im.send_to(s, reply.data(), reply.size(), src, from_port);
                    } else {
                        im.send_mdns_multicast(reply, options_.mdns_group, options_.mdns_port);
                    }
                    mdns_answers_.fetch_add(1, std::memory_order_relaxed);
                }
            }
        };

        while (!token.stop_requested()) {
            auto now = clock::now();
            bool announce = false;
            if (now >= next_refresh) {
                next_refresh = now + std::chrono::seconds(10);
                announce = im.refresh(options_.mdns_group);
                interfaces_.store(im.interfaces.size(), std::memory_order_relaxed);
            }
            if (info_dirty_.exchange(false, std::memory_order_acquire)) {
                if (std::unique_lock lock(info_mutex_, std::try_to_lock); lock.owns_lock()) info = info_;
                else info_dirty_.store(true, std::memory_order_release); // retenido un instante: se reintenta
                next_beacon = now;
                announce = true;
            }
            if (announce) next_announce = now;
            if (now >= next_beacon) {
                send_beacons();
                next_beacon = now + options_.beacon_interval;
            }
            if (now >= next_announce && im.mdns != kInvalid) {
                im.send_mdns_multicast(mdns_build_announcement(im.mdns_service(info)), options_.mdns_group, options_.mdns_port);
                next_announce = now + std::chrono::seconds(60);
            }

            pollfd_t fds[2];
            std::size_t n = 0;
            const bool has_udp = im.udp != kInvalid, has_mdns = im.mdns != kInvalid;
            if (has_udp) fds[n++] = pollfd_t{im.udp, POLLIN, 0};
            if (has_mdns) fds[n++] = pollfd_t{im.mdns, POLLIN, 0};
            const auto until = std::min({next_beacon, next_announce, next_refresh});
            auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(until - clock::now());
            wait = std::clamp(wait, std::chrono::milliseconds(0), std::chrono::duration_cast<std::chrono::milliseconds>(kPoll));
            if (poll_sockets(fds, n, static_cast<int>(wait.count())) > 0) {
                std::size_t k = 0;
                if (has_udp) {
                    if (fds[k++].revents & POLLIN) drain(im.udp, false);
                }
                if (has_mdns) {
                    if (fds[k].revents & POLLIN) drain(im.mdns, true);
                }
            }
        }
        // Despedida mDNS (TTL 0): CueRemote y Bonjour retiran el servicio al instante.
        if (im.mdns != kInvalid) im.send_mdns_multicast(mdns_build_announcement(im.mdns_service(info), true), options_.mdns_group, options_.mdns_port);
    } catch (...) {
        // El anuncio es accesorio: cualquier fallo se traga y nunca llega al motor.
    }
}

} // namespace cuedmx::net
