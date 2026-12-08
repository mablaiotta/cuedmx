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
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

#include "cuedmx/engine.hpp"
#include "cuedmx/gui/gui_app.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

void print_usage() {
    std::puts("Uso: cuedmx-gui [--simple | --pro] [--open editor|patch|network|pin|manual|monitor|fx|preferences|record|welcome|\n"
              "                   change_pin|save|load|new_show]... [--ip <artnet_ip>]\n"
              "                   [--focus <ventana>] [--port <http>] [--no-web] [--no-discovery] [--no-mdns] [--no-viewports] [--x11]\n"
              "                   [--exec \"cmd; cmd; ...\"] [--frames <n> [--screenshot <archivo.ppm>]]");
}

#ifdef _WIN32
// El ejecutable es del subsistema gráfico (sin consola propia). Lanzado desde cmd / PowerShell se engancha a esa
// consola para que --help y los mensajes de error sigan viéndose; con doble clic no hay consola y no pasa nada.
void attach_parent_console() {
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    std::freopen("CONOUT$", "w", stdout);
    std::freopen("CONOUT$", "w", stderr);
}
#endif

} // namespace

int main(int argc, char** argv) {
    using namespace cuedmx;
#ifdef _WIN32
    attach_parent_console();
#endif

    EngineConfig config;
    config.network_defaults_file = std::string(core::kNetworkDefaultsFile); // --ip la sustituye por un único nodo
    gui::GuiOptions options;
    options.welcome = argc == 1;
    std::string startup; // comandos iniciales separados por ';'
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const bool has_value = i + 1 < argc;
        if (arg == "--simple" || arg == "--pro") {
            options.mode = arg == "--simple" ? gui::Mode::Simple : gui::Mode::Pro;
            options.mode_explicit = true;
        } else if (arg == "--editor") {
            options.open_editor = true;
        } else if (arg == "--open" && has_value) {
            const std::string_view window = argv[++i];
            options.open_editor |= window == "editor";
            options.open_patch |= window == "patch";
            options.open_network |= window == "network";
            options.open_pin |= window == "pin";
            options.open_manual |= window == "manual";
            options.open_cue_monitor |= window == "monitor";
            options.open_fx |= window == "fx";
            options.welcome |= window == "welcome"; // como el arranque sin argumentos (pruebas)
            if (window == "record" || window == "change_pin" || window == "save" || window == "load" ||
                window == "new_show" || window == "preferences") {
                options.open_dialog = window;
            }
        } else if (arg == "--no-viewports") {
            options.viewports = false;
        } else if (arg == "--x11") {
            options.force_x11 = true;
        } else if (arg == "--focus" && has_value) {
            options.focus_window = argv[++i];
        } else if (arg == "--exec" && has_value) {
            startup = argv[++i];
        } else if (arg == "--no-web") {
            config.enable_web = false;
        } else if (arg == "--no-discovery") {
            config.enable_discovery = false;
        } else if (arg == "--no-mdns") {
            config.discovery_mdns = false;
        } else if (arg == "--ip" && has_value) {
            config.artnet_ip = argv[++i];
            config.network_defaults_file.clear();
        } else if (arg == "--port" && has_value) {
            config.http_port = static_cast<uint16_t>(std::atoi(argv[++i]));
        } else if (arg == "--frames" && has_value) {
            options.max_frames = std::atoi(argv[++i]);
        } else if (arg == "--screenshot" && has_value) {
            options.screenshot_path = argv[++i];
        } else {
            print_usage();
            return arg == "--help" || arg == "-h" ? EXIT_SUCCESS : EXIT_FAILURE;
        }
    }

    // El motor corre en sus propios hilos (40 Hz + web); la GUI comparte su memoria en proceso.
    auto engine = std::make_unique<Engine>(config);
    std::string error;
    if (!engine->start(&error)) {
        std::fprintf(stderr, "Error al iniciar el motor: %s\n", error.c_str());
        return EXIT_FAILURE;
    }
    if (config.enable_web && !engine->web_running()) {
        std::fprintf(stderr, "Aviso: CueDMX Remote no disponible: %s\n", engine->web_error().c_str());
    }

    for (std::size_t pos = 0; pos <= startup.size();) {
        const auto end = std::min(startup.find(';', pos), startup.size());
        const std::string line = startup.substr(pos, end - pos);
        if (line.find_first_not_of(' ') != std::string::npos) options.startup_commands.push_back(line);
        pos = end + 1;
    }

    const int code = gui::GuiApp(*engine, options).run();
    engine->stop();

    const auto stats = engine->stats();
    const auto& t = stats.ticker;
    const double n = t.ticks ? static_cast<double>(t.ticks) : 1.0;
    std::printf("[stats] ticks=%llu retraso_medio=%.1f us retraso_max=%.1f us overruns=%llu render_omitidos=%llu\n",
                static_cast<unsigned long long>(t.ticks), static_cast<double>(t.lateness_sum_ns) / n / 1000.0,
                static_cast<double>(t.lateness_max_ns) / 1000.0, static_cast<unsigned long long>(t.overruns),
                static_cast<unsigned long long>(stats.render_skips));
    return code == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
