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

#include "cuedmx/core/ticker.hpp"

#include <array>

#include "cuedmx/net/artnet_sender.hpp"
#include "cuedmx/net/sacn_sender.hpp"
#include "cuedmx/net/usb_dmx_sender.hpp"

#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif

namespace cuedmx::core {

using clock = std::chrono::steady_clock;

Ticker::Ticker(UniverseBuffer& buffer, net::ArtNetSender& sender) noexcept : buffer_(buffer), sender_(sender) {}

Ticker::~Ticker() { stop(); }

void Ticker::start() {
    if (thread_.joinable()) return;
    thread_ = std::jthread([this](std::stop_token token) { run(token); });
}

void Ticker::stop() noexcept {
    if (!thread_.joinable()) return;
    thread_.request_stop();
    thread_.join();
}

TickerStats Ticker::stats() const noexcept {
    return {
        ticks_.load(std::memory_order_relaxed),
        overruns_.load(std::memory_order_relaxed),
        lateness_sum_ns_.load(std::memory_order_relaxed),
        lateness_max_ns_.load(std::memory_order_relaxed),
        work_sum_ns_.load(std::memory_order_relaxed),
        send_errors_.load(std::memory_order_relaxed),
    };
}

void Ticker::run(std::stop_token token) noexcept {
#ifdef _WIN32
    timeBeginPeriod(1); // resolución de 1 ms para sleep_until
#endif
    std::array<uint8_t, kChannelsPerUniverse> frame{};
    auto deadline = clock::now() + kPeriod;
    auto last_wake = deadline - kPeriod;

    while (!token.stop_requested()) {
        std::this_thread::sleep_until(deadline);
        if (token.stop_requested()) break;

        const auto wake = clock::now();
        const auto lateness = static_cast<uint64_t>(std::chrono::nanoseconds(wake - deadline).count());

        if (callback_) callback_(std::chrono::duration<float>(wake - last_wake).count());
        last_wake = wake;

        uint64_t errors = 0;
        for (uint16_t u = 0; u < kUniverseCount; ++u) {
            if (!buffer_.is_active(u)) continue;
            buffer_.copy_universe(u, frame);
            if (!sender_.send_dmx(u, frame)) ++errors;
            if (sacn_ && !sacn_->send_dmx(static_cast<uint16_t>(u + 1), frame)) ++errors; // sACN: universos en base 1
            if (usb_ && u == usb_->universe() && !usb_->send_dmx(frame)) ++errors;
        }
        const auto work = static_cast<uint64_t>(std::chrono::nanoseconds(clock::now() - wake).count());

        ticks_.fetch_add(1, std::memory_order_relaxed);
        lateness_sum_ns_.fetch_add(lateness, std::memory_order_relaxed);
        work_sum_ns_.fetch_add(work, std::memory_order_relaxed);
        if (errors) send_errors_.fetch_add(errors, std::memory_order_relaxed);
        if (lateness > lateness_max_ns_.load(std::memory_order_relaxed)) {
            lateness_max_ns_.store(lateness, std::memory_order_relaxed);
        }

        // Deadline absoluto: sin deriva acumulada. Si nos pasamos de ciclo, saltar los perdidos.
        deadline += kPeriod;
        const auto now = clock::now();
        if (now >= deadline) {
            const auto missed = (now - deadline) / kPeriod + 1;
            overruns_.fetch_add(static_cast<uint64_t>(missed), std::memory_order_relaxed);
            deadline += kPeriod * missed;
        }
    }
#ifdef _WIN32
    timeEndPeriod(1);
#endif
}

} // namespace cuedmx::core
