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

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "cuedmx/engine.hpp"
#include "cuedmx/net/artnet_sender.hpp"
#include "cuedmx/net/web_server.hpp"

namespace {

std::atomic<bool> g_running{true};

extern "C" void on_signal(int) { g_running.store(false, std::memory_order_relaxed); }

std::string to_lower_trimmed(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    std::string out = s.substr(b, e - b + 1);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

void print_stats(const cuedmx::EngineStats& stats) {
    const auto& s = stats.ticker;
    const double n = s.ticks ? static_cast<double>(s.ticks) : 1.0;
    std::printf("[stats] ticks=%llu retraso_medio=%.1f us retraso_max=%.1f us envio_medio=%.1f us overruns=%llu "
                "errores=%llu render_omitidos=%llu\n",
                static_cast<unsigned long long>(s.ticks), static_cast<double>(s.lateness_sum_ns) / n / 1000.0,
                static_cast<double>(s.lateness_max_ns) / 1000.0, static_cast<double>(s.work_sum_ns) / n / 1000.0,
                static_cast<unsigned long long>(s.overruns), static_cast<unsigned long long>(s.send_errors),
                static_cast<unsigned long long>(stats.render_skips));
}

void print_dmx(const cuedmx::core::UniverseBuffer& buffer) {
    std::printf("U0 1..18:");
    for (uint16_t ch = 0; ch < 18; ++ch) std::printf(" %3u", static_cast<unsigned>(buffer.get_channel(0, ch)));
    std::printf("\n");
}

struct FadeSnapshot {
    bool playing = false;
    bool fading = false;
    float progress = 0.0f;
    std::optional<float> cue;
};

} // namespace

// Uso: cuedmx-engine [ip=127.0.0.1] [puerto_http=8080] [--no-discovery] [--no-mdns]
int main(int argc, char** argv) {
    using namespace cuedmx;
    using clock = std::chrono::steady_clock;

    EngineConfig config;
    int positional = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--no-discovery") config.enable_discovery = false;
        else if (arg == "--no-mdns") config.discovery_mdns = false;
        else if (++positional == 1) config.artnet_ip = argv[i];
        else if (positional == 2) config.http_port = static_cast<uint16_t>(std::atoi(argv[i]));
    }

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    auto engine = std::make_unique<Engine>(config);
    std::string error;
    if (!engine->start(&error)) {
        std::fprintf(stderr, "Error: %s\n", error.c_str());
        return EXIT_FAILURE;
    }

    const auto fixture_count = engine->with_state([](Engine::State& s) { return s.patch.fixtures().size(); });
    std::printf("CueDMX: %zu fixture(s) -> %s:%u @ 40 Hz.\n"
                "Comandos: Fixture 1 At 30 | Record Cue 1 Fade 3 | Record Preset 1 Rojo | Fixture 2 Preset 1 |\n"
                "          Go | Pause | Back | Goto Cue 2 | List Cues | Save Show demo | Load Show demo |\n"
                "          Clear | Highlight On | dmx | stats | exit\n",
                fixture_count, config.artnet_ip.c_str(), static_cast<unsigned>(net::kArtNetPort));
    if (engine->web_running()) {
        std::printf("CueDMX Remote disponible en http://%s:%u\n", net::local_ipv4().c_str(),
                    static_cast<unsigned>(config.http_port));
        if (engine->discovery_running()) std::printf("Anuncio en la red local: %s\n", engine->discovery_summary().c_str());
    } else if (config.enable_web) {
        std::printf("Aviso: CueDMX Remote no disponible en el puerto %u: %s\n", static_cast<unsigned>(config.http_port),
                    engine->web_error().c_str());
    }

    // Hilo de entrada: parsea y aplica comandos; el render ocurre en el hilo de 40 Hz.
    std::atomic<bool> input_done{false};
    std::thread input_thread([&] {
        std::string line;
        while (g_running.load(std::memory_order_relaxed)) {
            std::fputs("cuedmx> ", stdout);
            std::fflush(stdout);
            if (!std::getline(std::cin, line)) break;

            const std::string lower = to_lower_trimmed(line);
            if (lower == "exit" || lower == "quit") break;
            if (lower == "stats") {
                print_stats(engine->stats());
                continue;
            }
            if (lower == "dmx") {
                print_dmx(engine->buffer());
                continue;
            }
            const auto result = engine->execute(line);
            if (!result.text.empty()) std::printf("%s\n", result.text.c_str());
        }
        g_running.store(false, std::memory_order_relaxed);
        input_done.store(true, std::memory_order_release);
    });

    // Monitor de crossfades en consola (fuera del hilo de tiempo real).
    bool was_fading = false;
    auto next_print = clock::now();
    while (g_running.load(std::memory_order_relaxed)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const auto snap = engine->with_state([](Engine::State& s) {
            FadeSnapshot f;
            f.playing = s.playback.state() == core::TransportState::Playing;
            f.fading = s.playback.fading() && f.playing;
            f.progress = s.playback.progress();
            f.cue = s.playback.current_cue();
            return f;
        });
        const double number = snap.cue ? static_cast<double>(*snap.cue) : 0.0;
        if (snap.fading && clock::now() >= next_print) {
            std::printf("\r[fade] Cue %g: %3d%%\n", number, static_cast<int>(snap.progress * 100.0f));
            std::fflush(stdout);
            next_print = clock::now() + std::chrono::milliseconds(500);
        } else if (was_fading && !snap.fading && snap.playing) {
            std::printf("\r[fade] Cue %g completo\ncuedmx> ", number);
            std::fflush(stdout);
        }
        was_fading = snap.fading;
    }

    std::puts("\nDeteniendo...");
    engine->stop();
    print_stats(engine->stats());

    // Tras Ctrl+C el hilo de entrada sigue bloqueado en getline: no se puede unir de forma portable.
    if (input_done.load(std::memory_order_acquire)) {
        input_thread.join();
        return EXIT_SUCCESS;
    }
    input_thread.detach();
    std::fflush(nullptr);
    std::_Exit(EXIT_SUCCESS);
}
