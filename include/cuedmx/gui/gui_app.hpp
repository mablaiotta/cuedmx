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

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cuedmx {
class Engine;
}

namespace cuedmx::gui {

enum class Mode : uint8_t {
    Pro,    // paneles acoplables: Fixture Sheet, Playback, Command Line
    Simple, // docencia: faders de grupo y transporte directo
};

struct GuiOptions {
    Mode mode = Mode::Pro;
    bool mode_explicit = false; // --simple / --pro: si no, la vista inicial sale de config_local.json
    int max_frames = 0;          // > 0: cierra tras N frames (prueba automatizada)
    std::string screenshot_path; // con max_frames: guarda el último frame como PPM
    bool viewports = true;       // paneles arrastrables fuera de la ventana (multi-monitor)
    bool force_x11 = false;      // Linux/Wayland: usar XWayland para tener viewports múltiples (opcional)
    bool open_editor = false;    // ventanas abiertas al iniciar
    bool open_patch = false;
    bool open_network = false;
    bool open_pin = false;
    bool open_manual = false;
    std::string open_dialog; // "record", "change_pin", "save", "load", "new_show" o "preferences" (pruebas)
    bool open_cue_monitor = false; // Monitor de Lista de Cues (ventana flotante)
    bool open_fx = false;          // Ventana de Efectos (FX Engine)
    std::vector<std::string> startup_commands; // se ejecutan como si se escribieran en la línea de comandos
    std::string focus_window;    // ventana a traer al frente al iniciar (p. ej. "Color Picker")
    bool welcome = false;        // arranque sin argumentos: diálogo de inicio (o la elección recordada)
};

// Aplicación de escritorio (Dear ImGui + GLFW + OpenGL3). Corre en el hilo principal y solo accede al
// estado del motor mediante copias breves bajo Engine::with_state(), sin bloquear el hilo de 40 Hz.
class GuiApp {
public:
    GuiApp(Engine& engine, GuiOptions options);
    ~GuiApp();

    GuiApp(const GuiApp&) = delete;
    GuiApp& operator=(const GuiApp&) = delete;

    int run(); // bucle principal; devuelve el código de salida

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cuedmx::gui
