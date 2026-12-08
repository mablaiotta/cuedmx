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
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cuedmx::net {

inline constexpr uint16_t kOscDefaultPort = 9000;
inline constexpr std::string_view kOscActiveAddress = "/cuedmx/active";

// Mensaje OSC 1.0 con un único argumento string (",s"): dirección y argumento terminados en NUL y rellenos a 4 bytes.
[[nodiscard]] std::vector<uint8_t> encode_osc_string_message(std::string_view address, std::string_view argument);

// Número de cue como texto OSC: siempre con decimal, sin ceros sobrantes ("2.0", "12.5", "3.25").
[[nodiscard]] std::string format_osc_cue(float number);

// Emisor OSC por UDP (por defecto bucle local). send_active_cue() no bloquea ni reserva en el socket; solo falla en silencio.
class OscSender {
public:
    OscSender();
    ~OscSender();
    OscSender(const OscSender&) = delete;
    OscSender& operator=(const OscSender&) = delete;

    // Destino IPv4. false si la IP o el puerto no son válidos (se conserva el anterior).
    bool set_target(const std::string& ip, uint16_t port);
    // Emite `/cuedmx/active "<cue>"`.
    bool send_active_cue(float cue) noexcept;
    [[nodiscard]] bool is_open() const noexcept;

private:
#ifdef _WIN32
    using socket_t = std::uintptr_t;
#else
    using socket_t = int;
#endif
    socket_t sock_;
    std::atomic<uint32_t> addr_{0}; // IPv4 en orden de red
    std::atomic<uint16_t> port_{kOscDefaultPort};
};

} // namespace cuedmx::net
