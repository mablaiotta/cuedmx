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
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

namespace cuedmx::net {

inline constexpr uint16_t kWebPort = 8080;
inline constexpr std::chrono::milliseconds kModelInterval{400};

// Servidor HTTP/1.1 + WebSocket (RFC 6455) mínimo sobre sockets nativos, en un único hilo con poll().
//   GET /            -> página índice
//   GET /api/status  -> JSON del proveedor de estado
//   GET /ws          -> WebSocket: difunde el estado a `broadcast_interval` (solo si cambia), el modelo estable
//                       (set_model_provider, cada kModelInterval, solo si cambia) y entrega cada mensaje de texto al
//                       manejador de comandos.
// Los callbacks se invocan en el hilo del servidor.
class WebServer {
public:
    using StatusProvider = std::function<std::string()>;
    using CommandHandler = std::function<std::string(std::string_view message)>; // respuesta ("" = sin respuesta)

    explicit WebServer(uint16_t port = kWebPort,
                       std::chrono::milliseconds broadcast_interval = std::chrono::milliseconds(66));
    ~WebServer();

    WebServer(const WebServer&) = delete;
    WebServer& operator=(const WebServer&) = delete;

    // Configuración: antes de start().
    void set_index_html(std::string_view html) { index_html_ = html; }
    void set_status_provider(StatusProvider provider) { status_ = std::move(provider); }
    void set_model_provider(StatusProvider provider) { model_ = std::move(provider); }
    void set_command_handler(CommandHandler handler) { command_ = std::move(handler); }

    bool start(std::string* error = nullptr);
    void stop() noexcept;
    [[nodiscard]] bool running() const noexcept { return thread_.joinable(); }
    [[nodiscard]] uint16_t port() const noexcept { return port_; }
    [[nodiscard]] std::size_t websocket_clients() const noexcept { return ws_clients_.load(std::memory_order_relaxed); }

    // Sec-WebSocket-Accept = base64(SHA-1(key + GUID)).
    [[nodiscard]] static std::string websocket_accept_key(std::string_view client_key);

private:
    struct Impl;

    void run(std::stop_token token) noexcept;

    uint16_t port_;
    std::chrono::milliseconds broadcast_interval_;
    std::string_view index_html_;
    StatusProvider status_;
    StatusProvider model_;
    CommandHandler command_;
    std::unique_ptr<Impl> impl_;
    std::atomic<std::size_t> ws_clients_{0};
    std::jthread thread_;
};

// IPv4 local preferente (interfaz de la ruta por defecto); "127.0.0.1" si no se puede determinar.
[[nodiscard]] std::string local_ipv4();

} // namespace cuedmx::net
