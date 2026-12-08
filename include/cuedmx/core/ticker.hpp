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
#include <thread>
#include <utility>

#include "cuedmx/core/universe_buffer.hpp"

namespace cuedmx::net {
class ArtNetSender;
class SacnSender;
class UsbDmxSender;
}

namespace cuedmx::core {

struct TickerStats {
    uint64_t ticks = 0;
    uint64_t overruns = 0;         // ciclos perdidos por exceder el periodo
    uint64_t lateness_sum_ns = 0;  // retraso acumulado del despertar respecto al deadline
    uint64_t lateness_max_ns = 0;
    uint64_t work_sum_ns = 0;      // tiempo acumulado de envío por tick
    uint64_t send_errors = 0;
};

// Hilo de tiempo real determinista: emite los universos activos cada `kPeriod` (40 Hz).
class Ticker {
public:
    static constexpr std::chrono::nanoseconds kPeriod{25'000'000};
    // Invocado en el hilo de tiempo real antes de emitir, con el tiempo real transcurrido desde el tick previo.
    using TickCallback = std::function<void(float dt_seconds)>;

    Ticker(UniverseBuffer& buffer, net::ArtNetSender& sender) noexcept;
    ~Ticker();

    Ticker(const Ticker&) = delete;
    Ticker& operator=(const Ticker&) = delete;

    // Debe fijarse antes de start().
    void set_tick_callback(TickCallback callback) { callback_ = std::move(callback); }
    // Emisor sACN opcional (se emite junto a Art-Net si está activado). Debe fijarse antes de start().
    void set_sacn(net::SacnSender* sacn) noexcept { sacn_ = sacn; }
    // Salida USB DMX opcional: transmite el universo elegido en UsbDmxSender::universe(). Antes de start().
    void set_usb(net::UsbDmxSender* usb) noexcept { usb_ = usb; }
    void start();
    void stop() noexcept;
    [[nodiscard]] bool running() const noexcept { return thread_.joinable(); }

    [[nodiscard]] TickerStats stats() const noexcept;

private:
    void run(std::stop_token token) noexcept;

    UniverseBuffer& buffer_;
    net::ArtNetSender& sender_;
    net::SacnSender* sacn_ = nullptr;
    net::UsbDmxSender* usb_ = nullptr;
    std::jthread thread_;
    TickCallback callback_;

    std::atomic<uint64_t> ticks_{0};
    std::atomic<uint64_t> overruns_{0};
    std::atomic<uint64_t> lateness_sum_ns_{0};
    std::atomic<uint64_t> lateness_max_ns_{0};
    std::atomic<uint64_t> work_sum_ns_{0};
    std::atomic<uint64_t> send_errors_{0};
};

} // namespace cuedmx::core
