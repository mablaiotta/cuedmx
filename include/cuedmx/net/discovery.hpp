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

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace cuedmx::net {

// Anuncio de presencia de CueDMX en la red local para CueRemote y el resto de la Suite Cue (esquema v1 en
// cueremote/docs/PROTOCOLO.md): baliza/consulta UDP (puerto 47800) y mDNS/DNS-SD (_cuesuite._tcp).
//
// Aislamiento de tiempo real: todo vive en un hilo propio con sockets no bloqueantes. El hilo de 40 Hz nunca lo
// llama ni lo espera; el motor solo le entrega copias livianas (nombre del show) bajo un mutex propio que ningún
// hilo de tiempo real toma.

inline constexpr uint16_t kDiscoveryPort = 47800;
inline constexpr std::string_view kDiscoveryProto = "cuesuite-discovery";
inline constexpr int kDiscoveryVersion = 1;
inline constexpr std::string_view kDiscoveryRole = "cuedmx";
inline constexpr std::string_view kMdnsServiceType = "_cuesuite._tcp"; // + ".local"
inline constexpr uint16_t kMdnsPort = 5353;

// Datos que se publican de este equipo.
struct PeerInfo {
    std::string name = "CueDMX";
    std::string show;          // show cargado ("" = ninguno)
    std::string version;       // CUEDMX_VERSION
    uint16_t http_port = 8080; // CueDMX Remote (HTTP + WebSocket)
    uint16_t osc_port = 0;     // entrada OSC activa; 0 = no hay (CueDMX hoy solo emite OSC) y no se publica
};

// Interfaz IPv4 utilizable para anunciar (activa, no loopback, con multicast y no punto a punto).
struct Ipv4Interface {
    std::string name;
    uint32_t address = 0;   // orden de host
    uint32_t netmask = 0;   // orden de host
    uint32_t broadcast = 0; // dirección de difusión dirigida (orden de host)
    bool broadcast_capable = false; // máscara con al menos 2 bits de host
};

[[nodiscard]] std::vector<Ipv4Interface> list_ipv4_interfaces();
[[nodiscard]] std::string format_ipv4(uint32_t host_order);
[[nodiscard]] bool parse_ipv4(std::string_view text, uint32_t& host_order);

// ----------------------------------------------------------------------------------------------------- UDP

// Baliza JSON de una línea. `host` es la IP de la interfaz por la que se anuncia (multi-NIC).
[[nodiscard]] std::string format_beacon(const PeerInfo& info, std::string_view host);
// true si el datagrama es una consulta {"proto":"cuesuite-discovery","v":1,"query":true}.
[[nodiscard]] bool is_discovery_query(std::string_view datagram);

// ----------------------------------------------------------------------------------------------------- mDNS

struct MdnsService {
    std::string instance;                // etiqueta de instancia: "CueDMX (equipo)"
    std::string host;                    // etiqueta de host (sin ".local"): "cuedmx-equipo"
    std::vector<uint32_t> addresses;     // IPv4 de este equipo (orden de host)
    PeerInfo info;
};

// Qué registros pide una consulta mDNS dirigida a nuestro servicio.
struct MdnsMatch {
    bool ptr = false;         // _cuesuite._tcp.local
    bool srv = false;
    bool txt = false;
    bool a = false;
    bool enumeration = false; // _services._dns-sd._udp.local
    bool unicast = false;     // bit QU: responder por unicast
    [[nodiscard]] bool any() const noexcept { return ptr || srv || txt || a || enumeration; }
};

[[nodiscard]] MdnsMatch mdns_match_query(const uint8_t* data, std::size_t size, const MdnsService& service);
// Respuesta mDNS con los registros pedidos (más los relacionados como adicionales). `ttl_zero`: despedida.
[[nodiscard]] std::vector<uint8_t> mdns_build_response(const MdnsService& service, const MdnsMatch& match, bool ttl_zero = false);
// Anuncio espontáneo completo (PTR + SRV + TXT + A).
[[nodiscard]] std::vector<uint8_t> mdns_build_announcement(const MdnsService& service, bool ttl_zero = false);
// Etiqueta DNS válida a partir del nombre del equipo (minúsculas, [a-z0-9-], máx. 40).
[[nodiscard]] std::string mdns_host_label(std::string_view hostname);

// ------------------------------------------------------------------------------------------------ anunciador

class DiscoveryAnnouncer {
public:
    struct Options {
        bool udp = true;
        bool mdns = true;
        uint16_t udp_port = kDiscoveryPort;
        uint16_t mdns_port = kMdnsPort;
        std::string mdns_group = "224.0.0.251";
        std::chrono::milliseconds beacon_interval{3000};
        // Destinos UDP unicast adicionales para la baliza (hosts conocidos o pruebas); host IPv4 y puerto.
        std::vector<std::pair<std::string, uint16_t>> extra_targets;
        bool broadcast = true; // difusión dirigida por interfaz; desactivable en pruebas de un solo equipo
    };

    explicit DiscoveryAnnouncer(PeerInfo info);
    DiscoveryAnnouncer(PeerInfo info, Options options);
    ~DiscoveryAnnouncer();
    DiscoveryAnnouncer(const DiscoveryAnnouncer&) = delete;
    DiscoveryAnnouncer& operator=(const DiscoveryAnnouncer&) = delete;

    // Arranca el hilo. false (con motivo) si no se pudo abrir NINGÚN canal; si falla solo uno, sigue con el otro.
    bool start(std::string* error = nullptr);
    void stop() noexcept; // envía la despedida mDNS (TTL 0) y detiene el hilo; idempotente
    [[nodiscard]] bool running() const noexcept { return thread_.joinable(); }

    // Cambios de estado desde cualquier hilo (copia liviana, sin sockets): se reflejan en la siguiente baliza.
    void set_show_name(std::string show);
    void set_osc_port(uint16_t port);

    struct Stats {
        bool udp_active = false;
        bool mdns_active = false;
        std::size_t interfaces = 0;
        uint64_t beacons_sent = 0;
        uint64_t probes_answered = 0;
        uint64_t mdns_answered = 0;
    };
    [[nodiscard]] Stats stats() const noexcept;
    [[nodiscard]] uint16_t udp_port() const noexcept { return bound_udp_port_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint16_t mdns_port() const noexcept { return bound_mdns_port_.load(std::memory_order_relaxed); }

private:
    struct Impl;
    void run(std::stop_token token) noexcept;
    [[nodiscard]] PeerInfo snapshot() const;

    Options options_;
    mutable std::mutex info_mutex_; // propio: ningún hilo de tiempo real lo toma
    PeerInfo info_;
    std::atomic<bool> info_dirty_{false};
    std::unique_ptr<Impl> impl_;
    std::atomic<bool> udp_active_{false};
    std::atomic<bool> mdns_active_{false};
    std::atomic<std::size_t> interfaces_{0};
    std::atomic<uint64_t> beacons_{0};
    std::atomic<uint64_t> probes_{0};
    std::atomic<uint64_t> mdns_answers_{0};
    std::atomic<uint16_t> bound_udp_port_{0};
    std::atomic<uint16_t> bound_mdns_port_{0};
    std::jthread thread_;
};

} // namespace cuedmx::net
