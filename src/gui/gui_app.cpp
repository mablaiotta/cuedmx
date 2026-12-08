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

#include "cuedmx/gui/gui_app.hpp"
#include "cuedmx/gui/look.hpp"

#include <algorithm>
#include <cstdarg>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h> // DockBuilder
#include <imgui_stdlib.h>

#include <GLFW/glfw3.h>

#include "cuedmx/core/macro_manager.hpp"
#include "cuedmx/converter/converter.hpp"
#include "cuedmx/core/shortcuts_manager.hpp"
#include "cuedmx/version.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/layout_tools.hpp"
#include "cuedmx/core/time_format.hpp"
#include "cuedmx/core/pool_page.hpp"
#include "cuedmx/engine.hpp"
#include "cuedmx/gui/app_icon.hpp"
#include "cuedmx/gui/converter_panel.hpp"
#include "cuedmx/gui/script_window.hpp"
#include "cuedmx/gui/fixture_editor.hpp"
#include "cuedmx/gui/manual_text.hpp"
#include "cuedmx/net/web_server.hpp"
#include "res/font_patch.hpp"

namespace cuedmx::gui {

namespace {

using clock = std::chrono::steady_clock;

const ImVec4 kGo{0.063f, 0.725f, 0.506f, 1.0f}; // #10B981 esmeralda
ImVec4 kAccent{0.961f, 0.620f, 0.043f, 1.0f}; // acento del tema activo (por omisión #F59E0B ámbar teatral)
constexpr const char* kRestartTitle = "REINICIAR SHOW";
constexpr const char* kRestartHint = "(Pulsar GO de nuevo)";
const ImVec4 kError{0.937f, 0.267f, 0.267f, 1.0f}; // #EF4444 carmesí
const ImVec4 kDim{0.631f, 0.631f, 0.667f, 1.0f}; // #A1A1AA texto secundario
const ImVec4 kNote{0.72f, 0.74f, 0.78f, 1.0f}; // notas de cue: secundarias pero legibles
const ImVec4 kDmxOn{0.063f, 0.725f, 0.506f, 1.0f}; // #10B981: el motor transmite
const ImVec4 kDmxOff{0.937f, 0.267f, 0.267f, 1.0f}; // #EF4444: hilo detenido o sin salida
constexpr const char* kFixtureSheet = "Hoja de Luminarias";
constexpr const char* kPlayback = "Lista de Cues";
constexpr const char* kCommandLine = "Línea de Comandos";
constexpr const char* kCommandKeys = "Teclas de Comando";
constexpr const char* kPresets = "Presets";
constexpr const char* kColorPicker = "Selector de Color";
constexpr const char* kClock = "Reloj y Cronómetro";
constexpr const char* kLayoutView = "Vista de Escenario";
constexpr const char* kIntensity = "Intensidad / Obturador";
constexpr const char* kExecutors = "Ejecutores";
constexpr const char* kCuelistPayload = "CUEDMX_CUELIST";
constexpr const char* kButtonExecutors = "Botones de Ejecutores";
constexpr const char* kSpecialMasters = "Masters Especiales";
constexpr const char* kProgrammerSheet = "Hoja del Programador";
constexpr const char* kTrackingSheet = "Hoja de Tracking";
constexpr const char* kPatchManager = "Asignación de Luces (Parcheo)";
constexpr const char* kNetwork = "Red y Nodos";
constexpr const char* kMidi = "Entradas Físicas (MIDI)";
constexpr const char* kFx = "Efectos (FX Engine)";
constexpr const char* kGroups = "Grupos";
constexpr const char* kPoolDimmer = "Pool Dimmer";
constexpr const char* kPoolPosition = "Pool Posición";
constexpr const char* kPoolColor = "Pool Color";
constexpr const char* kPoolBeam = "Pool Gobo y Beam";
constexpr const char* kPoolFx = "Pool de Efectos";
constexpr const char* kPoolMacros = "Pool de Macros";
constexpr const char* kManual = "Manual de Usuario";
constexpr const char* kAbout = "Acerca de CueDMX";
constexpr const char* kCueMonitor = "Monitor de Lista de Cues";
constexpr const char* kAttributeFamilies = "Atributos por Familia";
constexpr const char* kPreferences = "Preferencias Generales";
constexpr const char* kLocalConfigFile = "config_local.json"; // preferencias de este equipo (no viajan con el show)
constexpr const char* kVersion = cuedmx::kVersionString;
constexpr const char* kLicenseSummary =
    "CueDMX es software libre: podes redistribuirlo y/o modificarlo bajo los\n"
    "terminos de la GNU Affero General Public License v3 (AGPLv3), publicada por la\n"
    "Free Software Foundation, ya sea la version 3 o (a tu eleccion) cualquier\n"
    "version posterior.\n"
    "\n"
    "Si modificas el programa y ofreces su servidor web remoto (CueDMX Remote,\n"
    "puerto 8080) a otros usuarios por la red, debes ofrecerles tambien el codigo\n"
    "fuente de tu version modificada.\n"
    "\n"
    "Se distribuye con la esperanza de que sea util, pero SIN NINGUNA GARANTIA; ni\n"
    "siquiera la garantia implicita de COMERCIABILIDAD o IDONEIDAD PARA UN FIN\n"
    "DETERMINADO. Para mas detalles, consulta la Licencia Publica General Affero GNU.\n"
    "\n"
    "Deberias haber recibido una copia de la Licencia Publica General Affero GNU junto\n"
    "con este programa, en el archivo LICENSE del repositorio. Si no es asi,\n"
    "consulta https://www.gnu.org/licenses/.";
const ImVec4 kTracked{0.85f, 0.35f, 0.85f, 1.0f};    // magenta: valor heredado por tracking
const ImVec4 kDecreasing{0.40f, 0.85f, 0.45f, 1.0f}; // verde: intensidad que baja
const ImVec4 kBlindWarning{1.0f, 0.702f, 0.0f, 1.0f}; // #FFB300: Blind activo
const ImVec4 kBlind{0.30f, 0.85f, 0.95f, 1.0f}; // valores editados a ciegas
constexpr auto kSnapshotInterval = std::chrono::milliseconds(33);

constexpr std::array<float, core::kAttributeTypeCount> unset_attributes() {
    std::array<float, core::kAttributeTypeCount> a{};
    a.fill(-1.0f);
    return a;
}

// Colores teatrales clásicos para identificar ejecutores (0xRRGGBBAA).
struct NamedColor {
    const char* name;
    uint32_t rgba;
};
constexpr NamedColor kTheatreColors[] = {
    {"Rojo", 0xD7263DFFu},    {"Ámbar", 0xF29E1FFFu},   {"Amarillo", 0xF2D43DFFu}, {"Verde", 0x2FA84FFFu},
    {"Cian", 0x1FB5C9FFu},    {"Azul", 0x2D5BD8FFu},    {"Lavanda", 0x9B7BE0FFu},  {"Magenta", 0xC2369EFFu},
    {"Rosa", 0xF07AA6FFu},    {"Blanco cálido", 0xF3E2C0FFu},
};

ImVec4 rgba_to_vec(uint32_t rgba) {
    return ImVec4(static_cast<float>((rgba >> 24) & 0xFF) / 255.0f, static_cast<float>((rgba >> 16) & 0xFF) / 255.0f,
                  static_cast<float>((rgba >> 8) & 0xFF) / 255.0f, static_cast<float>(rgba & 0xFF) / 255.0f);
}

uint32_t vec_to_rgba(const ImVec4& c) {
    const auto byte = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    return (byte(c.x) << 24) | (byte(c.y) << 16) | (byte(c.z) << 8) | byte(c.w);
}

// Color opaco atenuado (k < 1) o realzado (k > 1).
ImVec4 shade(const ImVec4& c, float k) {
    return ImVec4(std::min(1.0f, c.x * k), std::min(1.0f, c.y * k), std::min(1.0f, c.z * k), 1.0f);
}

bool is_bright(const ImVec4& c) { return 0.3f * c.x + 0.59f * c.y + 0.11f * c.z > 0.6f; }

// Preferencias de este equipo (config_local.json).
struct LocalPrefs {
    bool start_simple = false; // vista al iniciar
    int autosave_minutes = 5;  // 0 = desactivado; 2, 5 o 10
    std::string start_action = "ask"; // arranque sin argumentos: "ask" (diálogo), "last", "new" o "demo"
    bool discovery_enabled = true;    // anuncio de presencia en la LAN (UDP + mDNS) para CueRemote
    std::string network_mode = "artnet"; // protocolos de red: "artnet" | "sacn" | "both"
    std::string sacn_universes;       // universos sACN en base 1 ("1-2, 5"); vacío = todos
    std::string output_mode = "auto"; // selector de salida: "auto" | "usb" (nodo USB) | "network" (Art-Net / sACN)
    bool usb_enabled = false;         // salida USB DMX (Enttec Pro / Open DMX)
    std::string usb_protocol = "pro"; // "pro" | "open"
    std::string usb_port;             // "COM3", "/dev/ttyUSB0"...
    int usb_universe = 1;             // universo del motor (base 1) que sale por USB
    std::string midi_device;          // controladora MIDI USB (nombre del puerto); vacío = ninguna
    std::string midi_out_device;      // puerto de salida MIDI (feedback de LEDs y faders motorizados); vacío = ninguno
    int midi_page = 1;                // página de las superficies MIDI (desplaza los ejecutores asignados)
    int midi_page_size = 8;           // ejecutores por página de la superficie (típicamente sus faders físicos)
    std::vector<io::MidiBinding> midi_bindings;
    std::string attribute_view = "faders"; // paneles de atributos: "knobs" (encoders 360°) | "faders" (deslizadores táctiles)
    // Apariencia (Configuración > Apariencia): tema, escala de la interfaz y densidad. Valores de fábrica = tema actual.
    std::string theme = "suite";   // "suite" | "theatre" | "cyan" | "slate" | "oled"
    std::string ui_scale = "standard"; // "compact" 85 % | "standard" 100 % | "large" 115 % | "xlarge" 130 %
    std::string density = "desktop"; // "desktop" (compacta) | "touch" (táctil)
    std::string terminology = "es";  // etiquetas: "es" (español escolar) | "foh" (jerga técnica de consola)
};

constexpr const char* kStartActions[] = {"ask", "last", "new", "demo"};
constexpr const char* kStartActionLabels[] = {"Preguntar (diálogo de inicio)", "Continuar el último show", "Nuevo show limpio",
                                              "Show Demo Escolar"};

LocalPrefs load_local_prefs() {
    LocalPrefs prefs;
    const auto root = core::read_json_file(kLocalConfigFile);
    if (!root || !root->is_object()) return prefs;
    if (const auto* view = root->find("start_view"); view && view->is_string()) prefs.start_simple = view->as_string() == "simple";
    if (const auto* minutes = root->find("autosave_minutes"); minutes && minutes->is_number()) {
        const int m = static_cast<int>(minutes->as_number());
        if (m == 0 || m == 2 || m == 5 || m == 10) prefs.autosave_minutes = m;
    }
    if (const auto* mode = root->find("network_mode"); mode && mode->is_string()) {
        NetworkOutputMode parsed{};
        if (network_mode_from_name(mode->as_string(), parsed)) prefs.network_mode = mode->as_string();
    } else if (const auto* sacn = root->find("sacn_enabled"); sacn && sacn->as_bool()) {
        prefs.network_mode = "both"; // versión anterior: sACN era un añadido a Art-Net
    }
    if (const auto* disc = root->find("discovery_enabled"); disc && disc->is_bool()) prefs.discovery_enabled = disc->as_bool();
    if (const auto* universes = root->find("sacn_universes"); universes && universes->is_string()) {
        prefs.sacn_universes = universes->as_string();
    }
    if (const auto* en = root->find("usb_enabled"); en && en->is_bool()) prefs.usb_enabled = en->as_bool();
    // Configuraciones anteriores sin "output_mode": se conserva el comportamiento que tenían.
    prefs.output_mode = prefs.usb_enabled ? "usb" : "network";
    if (const auto* om = root->find("output_mode"); om && om->is_string() &&
                                                     (om->as_string() == "auto" || om->as_string() == "usb" || om->as_string() == "network")) {
        prefs.output_mode = om->as_string();
    }
    if (const auto* proto = root->find("usb_protocol"); proto && proto->is_string() && (proto->as_string() == "pro" || proto->as_string() == "open")) {
        prefs.usb_protocol = proto->as_string();
    }
    if (const auto* port = root->find("usb_port"); port && port->is_string()) prefs.usb_port = port->as_string();
    if (const auto* uni = root->find("usb_universe"); uni && uni->is_number()) {
        prefs.usb_universe = std::clamp(static_cast<int>(uni->as_number()), 1, 256);
    }
    if (const auto* dev = root->find("midi_device"); dev && dev->is_string()) prefs.midi_device = dev->as_string();
    if (const auto* out = root->find("midi_out_device"); out && out->is_string()) prefs.midi_out_device = out->as_string();
    if (const auto* page = root->find("midi_page"); page && page->is_number()) prefs.midi_page = std::clamp(static_cast<int>(page->as_number()), 1, 99);
    if (const auto* size = root->find("midi_page_size"); size && size->is_number()) prefs.midi_page_size = std::clamp(static_cast<int>(size->as_number()), 1, 32);
    if (const auto* map = root->find("midi_bindings")) (void)io::midi_bindings_from_json(*map, prefs.midi_bindings);
    // Configuraciones anteriores (sin "midi_exec_scheme"): los botones eran los ejecutores 97..192 -> 101..132, 201..232, 301..332.
    if (!root->find("midi_exec_scheme")) {
        for (io::MidiBinding& b : prefs.midi_bindings) {
            if (!io::midi_target_uses_exec(b.target) || b.exec <= 96) continue;
            if (const int migrated = core::legacy_executor_to_id(b.exec); migrated > 0) b.exec = migrated;
        }
    }
    if (const auto* view = root->find("attribute_view"); view && view->is_string() && (view->as_string() == "knobs" || view->as_string() == "faders")) {
        prefs.attribute_view = view->as_string();
    }
    const auto read_choice = [&](const char* key, std::string& target, std::initializer_list<const char*> allowed) {
        if (const auto* v = root->find(key); v && v->is_string()) {
            for (const char* a : allowed) {
                if (v->as_string() == a) target = a;
            }
        }
    };
    read_choice("theme", prefs.theme, {"suite", "theatre", "cyan", "slate", "oled"});
    read_choice("ui_scale", prefs.ui_scale, {"compact", "standard", "large", "xlarge"});
    read_choice("density", prefs.density, {"desktop", "touch"});
    read_choice("terminology", prefs.terminology, {"es", "foh"});
    if (const auto* start = root->find("start_action"); start && start->is_string()) {
        for (const char* action : kStartActions) {
            if (start->as_string() == action) prefs.start_action = action;
        }
    }
    return prefs;
}

bool save_local_prefs(const LocalPrefs& prefs, std::string* error) {
    core::json::Value root = core::json::Value::object();
    root.set("format", "candileja-config");
    root.set("version", 1);
    root.set("start_view", prefs.start_simple ? "simple" : "pro");
    root.set("autosave_minutes", prefs.autosave_minutes);
    root.set("start_action", prefs.start_action);
    root.set("network_mode", prefs.network_mode);
    root.set("sacn_universes", prefs.sacn_universes);
    root.set("discovery_enabled", prefs.discovery_enabled);
    root.set("output_mode", prefs.output_mode);
    root.set("usb_enabled", prefs.usb_enabled);
    root.set("usb_protocol", prefs.usb_protocol);
    root.set("usb_port", prefs.usb_port);
    root.set("usb_universe", prefs.usb_universe);
    root.set("midi_device", prefs.midi_device);
    root.set("midi_out_device", prefs.midi_out_device);
    root.set("midi_page", prefs.midi_page);
    root.set("midi_page_size", prefs.midi_page_size);
    root.set("midi_bindings", io::midi_bindings_to_json(prefs.midi_bindings));
    root.set("midi_exec_scheme", 2); // números de ejecutor por página (1..99, 101..999); sin esta clave son los antiguos
    root.set("attribute_view", prefs.attribute_view);
    root.set("theme", prefs.theme);
    root.set("ui_scale", prefs.ui_scale);
    root.set("density", prefs.density);
    root.set("terminology", prefs.terminology);
    return core::write_json_file(kLocalConfigFile, root, error);
}

// Muestras rápidas de color (RGB + blanco).
struct Swatch {
    const char* name;
    float r, g, b, w;
    [[nodiscard]] ImVec4 preview() const { return ImVec4(std::min(1.0f, r + w), std::min(1.0f, g + w), std::min(1.0f, b + w), 1.0f); }
};
constexpr Swatch kSwatches[] = {
    {"Rojo", 1, 0, 0, 0},     {"Ámbar", 1, 0.55f, 0, 0}, {"Amarillo", 1, 1, 0, 0}, {"Verde", 0, 1, 0, 0},
    {"Cian", 0, 1, 1, 0},     {"Azul", 0, 0, 1, 0},      {"Magenta", 1, 0, 1, 0},  {"Lavanda", 0.6f, 0.4f, 1, 0},
    {"CTO", 1, 0.7f, 0.35f, 0}, {"Blanco", 0, 0, 0, 1},
};

// Colores identificadores de la planta (0xRRGGBBAA): frontales, contras, laterales...
struct IdColor {
    const char* name;
    uint32_t rgba;
};
constexpr IdColor kIdColors[] = {
    {"Azul", 0x3C78DCFFu},  {"Naranja", 0xF08C28FFu}, {"Verde", 0x3CB45AFFu}, {"Rojo", 0xDC3C3CFFu},  {"Amarillo", 0xE6D232FFu},
    {"Violeta", 0x9B5ADCFFu}, {"Cian", 0x32C8D2FFu},  {"Rosa", 0xE65AAAFFu},  {"Blanco", 0xDCDCDCFFu},
};

constexpr float kLayoutZoomMin = 0.5f, kLayoutZoomMax = 3.0f;

// Atributos con control propio fuera de intensidad/RGB/posición (Shutter, Ámbar, UV y blancos).
constexpr core::AttributeType kExtraColors[] = {core::AttributeType::Amber, core::AttributeType::UV,
                                                core::AttributeType::WarmWhite, core::AttributeType::ColdWhite};

// Copia inmutable del estado visible: se toma bajo el mutex del motor y se dibuja sin él.
// Celda / píxel de un aparato multizona: salida DMX real y selección propias.
struct CellView {
    float dimmer = -1, red = -1, green = -1, blue = -1, white = -1; // -1: la celda no tiene el atributo
    bool selected = false;
    uint16_t offset = 0; // primer canal DMX de la celda, relativo a la dirección del aparato

    [[nodiscard]] bool has_rgb() const noexcept { return red >= 0.0f && green >= 0.0f && blue >= 0.0f; }
};

struct FixtureView {
    uint32_t id = 0;
    std::string name;
    std::string manufacturer;
    std::string model;
    uint16_t universe = 0;
    uint16_t address = 0; // base 0
    uint16_t footprint = 0;
    bool selected = false;
    bool focused = false; // FOCO activo (blanco pleno de prueba)
    bool has_dimmer = false;
    bool has_rgb = false;
    bool has_white = false;
    // Salida DMX real normalizada (-1 = el aparato no tiene el atributo).
    float dimmer = -1, red = -1, green = -1, blue = -1, white = -1, pan = -1, tilt = -1;
    // Salida real en el escenario (en Blind los campos de arriba muestran el programador).
    float prog_dimmer = -1; // valor manual del programador (-1: sin tocar)
    float stage_dimmer = -1, stage_red = -1, stage_green = -1, stage_blue = -1, stage_white = -1;
    uint8_t blind_mask = 0; // bit por atributo con valor de programador oculto (ver blind_bit)
    // Previsualización de un cue (fantasma): valores proyectados por el tracking; -1 = el aparato no tiene el atributo.
    bool ghost = false;
    float ghost_dimmer = -1, ghost_red = -1, ghost_green = -1, ghost_blue = -1, ghost_white = -1, ghost_pan = -1, ghost_tilt = -1;
    uint32_t layout_color = 0;          // color identificador en la planta (0 = sin color)
    std::shared_ptr<const core::FixtureProfile> profile{}; // tramos con nombre de las ruedas (color, gobos)
    int cell_count = 0;                 // celdas / píxeles (sub-fixtures 1..N); 0: aparato simple
    float master_dimmer = -1;           // Dimmer del Master (instancia 0); -1 si el aparato no lo tiene
    bool master_selected = false;       // el Master (instancia 0) está seleccionado
    std::vector<CellView> cells{};
    std::array<float, core::kAttributeTypeCount> attrs = unset_attributes(); // salida por atributo (-1 = no tiene)

    [[nodiscard]] bool has(core::AttributeType t) const noexcept { return attrs[static_cast<std::size_t>(t)] >= 0.0f; }
    [[nodiscard]] float attr(core::AttributeType t) const noexcept { return attrs[static_cast<std::size_t>(t)]; }
    [[nodiscard]] bool has_cmy() const noexcept {
        return has(core::AttributeType::Cyan) && has(core::AttributeType::Magenta) && has(core::AttributeType::Yellow);
    }
};

struct ExecutorView {
    int exec = 0;
    std::string name;
    float level = 1;
    bool flash = false;
    core::ButtonMode button_mode = core::ButtonMode::Toggle;
    core::ButtonTarget button_target = core::ButtonTarget::Cuelist;
    float button_cue = 0.0f;
    std::string button_macro{};
    uint32_t color = core::kNoExecutorColor;
    bool exec_time = false;
    bool tracking = true; // false: Cue Only
    core::DimmerMixMode mix_mode = core::DimmerMixMode::HTP;
    bool auto_off = false; // se apaga solo si otro ejecutor en Pisar cubre todas sus luminarias
    core::ExecutorMode mode = core::ExecutorMode::Playback;
    uint8_t speed_link = 0; // 0 = sin vínculo, 1..4 = efectos del ejecutor al BPM de Velocidad N
    float mode_value = 1.0f; // valor del master (BPM / factor / segundos) cuando mode != Playback
    bool mib = false;     // Move In Black de su cuelist
    float mib_time = core::kDefaultMibTime;
    core::TransportState state = core::TransportState::Stopped;
    std::optional<float> cue;
    std::string cue_name;
    std::size_t cue_count = 0;
    bool fading = false;
    bool awaiting_restart = false;
    float progress = 0;
    std::string fx_label; // efecto asignado al botón (vacío: ninguno)
    bool fx_on = false;   // el efecto asignado está activo
};

enum BlindBit : uint8_t { kBlindDimmer = 1, kBlindRed = 2, kBlindGreen = 4, kBlindBlue = 8, kBlindWhite = 16, kBlindPan = 32, kBlindTilt = 64 };

struct CueView {
    float number = 0;
    std::string name;
    float fade_in = 0, fade_out = 0, delay = 0;
    core::TriggerType trigger = core::TriggerType::Go;
    float trigger_time = 0;
    std::size_t values = 0;
    std::string notes;
    core::MibMode mib_mode = core::MibMode::Auto;
    std::optional<float> mib_time; // sin valor: el de la cuelist
    std::string cmd;               // línea de comandos que ejecuta el cue al dispararse
    std::string prompt_text;       // pie del guion teatral
};

struct PresetView {
    uint32_t id = 0;
    std::string name;
    core::PresetType type = core::PresetType::All;
    std::size_t values = 0;
    bool has_color = false;
    float color[3] = {0, 0, 0}; // muestra para presets con RGB
    uint32_t color_rgba = 0;    // color identificador asignado (0: ninguno)
};

struct Snapshot {
    core::TransportState transport = core::TransportState::Stopped;
    std::optional<float> current;
    std::optional<float> next;
    std::string current_name;
    std::string next_name;
    std::string current_notes;
    std::string current_prompt; // pie de guion del cue en curso
    std::string next_prompt;
    std::string next_notes;
    bool fading = false;
    bool awaiting_restart = false; // fin de lista: el próximo GO reinicia en el Cue 1
    float progress = 0;
    bool highlight = false;
    bool solo = false;
    std::vector<uint32_t> selection;
    std::vector<FixtureView> fixtures;
    std::vector<CueView> cues;
    std::vector<PresetView> presets;
    float cue_elapsed = 0;
    bool blind = false;
    std::optional<float> preview_cue; // cue en previsualización (fantasma en planta y hoja)
    std::string preview_name;
    std::optional<float> editing_cue;
    std::string align = "Off";
    std::size_t undo_depth = 0;
    std::vector<ExecutorView> executors;      // solo los ejecutores habilitados (ascendente)
    std::vector<int> exec_index;              // número interno -> posición en `executors` (-1: no existe)
    std::vector<uint8_t> exec_layout;         // bloques de botones por página (su tamaño = páginas)
    int selected_exec = 1;
    float grand_master = 1.0f;
    bool blackout = false;
    bool program_time_on = false;
    float program_time = 0.0f;
    bool exec_time_on = false;
    float exec_time = 0.0f;
    core::ShowSettings settings;
    struct ProgValue {
        uint32_t id;
        core::AttributeType type;
        float value;
        bool referenced;
        uint32_t preset;
    };
    std::vector<ProgValue> programmer; // ordenado por fixture y atributo
    bool recordable = false;           // el programador tiene algo que grabar (valores, stomps o efectos)
};

struct HistoryEntry {
    std::string text;
    enum class Kind : uint8_t { Command, Ok, Error } kind;
};

struct PatchEdit {
    int universe = 1; // base 1
    int address = 1;  // base 1
    std::shared_ptr<const core::FixtureProfile> profile{}; // Fixture Swap pendiente (null = perfil actual)
    bool dirty = false;
};

struct NodeEdit {
    std::string name;
    std::string ip;
    int port = 6454;
    std::string universes; // "1-2, 5" (base 1); vacío = todos
    bool enabled = true;
};

const char* transport_name(core::TransportState s) {
    switch (s) {
    case core::TransportState::Stopped: return "DETENIDO";
    case core::TransportState::Playing: return "EN CURSO";
    case core::TransportState::Paused: return "EN PAUSA";
    }
    return "?";
}

const char* button_mode_label(core::ButtonMode m) {
    switch (m) {
    case core::ButtonMode::Toggle: return "Alternar";
    case core::ButtonMode::Flash: return "Flash";
    case core::ButtonMode::Temp: return "Temporal";
    case core::ButtonMode::Go: return "Go";
    }
    return "?";
}

const char* preset_type_label(core::PresetType t) {
    switch (t) {
    case core::PresetType::Intensity: return "Intensidad";
    case core::PresetType::Position: return "Posición";
    case core::PresetType::Color: return "Color";
    case core::PresetType::Beam: return "Haz";
    case core::PresetType::All: return "Mixto";
    }
    return "?";
}

std::string attr_label(core::AttributeType t) { return std::string(core::attribute_label(t)); }

// GO en fin de lista: ámbar y "REINICIAR" (el próximo toque vuelve al Cue 1).
const char* go_label(bool awaiting_restart) { return awaiting_restart ? "REINICIAR" : "GO"; }
const ImVec4* go_color(bool awaiting_restart) { return awaiting_restart ? &kAccent : &kGo; }

std::string format_cue(std::optional<float> n) {
    if (!n) return "-";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(*n));
    return buf;
}

Snapshot take_snapshot(Engine& engine, std::optional<float> preview = std::nullopt) {
    const auto& buffer = engine.buffer();
    return engine.with_state([&](Engine::State& st) {
        Snapshot s;
        // La Playback Sheet sigue al ejecutor seleccionado.
        s.selected_exec = st.executors.selected();
        const core::PlaybackEngine& playback = *st.executors.playback(s.selected_exec);
        const core::Cuelist& cuelist = *st.executors.cuelist(s.selected_exec);
        s.transport = playback.state();
        s.current = playback.current_cue();
        s.fading = playback.fading();
        s.awaiting_restart = playback.awaiting_restart();
        s.progress = playback.progress();
        s.grand_master = st.executors.grand_master();
        s.blackout = st.executors.blackout();
        s.program_time_on = st.programmer.program_time_enabled();
        s.program_time = st.programmer.program_time();
        s.exec_time_on = st.executors.exec_time_enabled();
        s.exec_time = st.executors.exec_time();
        s.settings = st.settings;
        s.recordable = st.programmer.has_recordable();
        for (const auto& [k, v] : st.programmer.values()) {
            s.programmer.push_back({core::key_fixture(k), core::key_attribute(k), v.value, v.is_referenced, v.preset_id});
        }
        std::sort(s.programmer.begin(), s.programmer.end(), [](const auto& a, const auto& b) {
            return a.id != b.id ? a.id < b.id : static_cast<int>(a.type) < static_cast<int>(b.type);
        });
        s.highlight = st.programmer.highlight();
        s.solo = st.programmer.solo();
        if (s.current) {
            if (const auto* c = cuelist.find(*s.current)) {
                s.current_name = c->name;
                s.current_notes = c->notes;
                s.current_prompt = c->prompt_text;
            }
        }
        if (const auto* n = cuelist.next_after(s.current)) {
            s.next = n->number;
            s.next_name = n->name;
            s.next_notes = n->notes;
            s.next_prompt = n->prompt_text;
        }
        for (const auto& c : cuelist.cues()) {
            s.cues.push_back({c.number, c.name, c.fade_in, c.fade_out, c.delay, c.trigger_type, c.trigger_time, c.value_count(), c.notes,
                              c.mib_mode, c.mib_fade_time, c.cmd, c.prompt_text});
        }
        s.selection.assign(st.programmer.selection().begin(), st.programmer.selection().end());
        s.cue_elapsed = playback.cue_elapsed();
        s.blind = st.programmer.blind();
        s.align = core::align_mode_name(st.programmer.align());
        s.undo_depth = st.undo.size();
        s.exec_layout = st.executors.layout();
        s.exec_index.assign(static_cast<std::size_t>(core::kMaxExecId) + 1, -1);
        s.executors.reserve(st.executors.ids().size());
        for (const int exec : st.executors.ids()) {
            const auto* pb = st.executors.playback(exec);
            const auto* list = st.executors.cuelist(exec);
            ExecutorView e{.exec = exec,
                           .name = st.executors.name(exec),
                           .level = st.executors.level(exec),
                           .flash = st.executors.flash(exec),
                           .button_mode = st.executors.button_mode(exec),
                           .color = st.executors.color(exec),
                           .exec_time = st.executors.uses_exec_time(exec),
                           .tracking = st.executors.tracking(exec),
                           .mix_mode = st.executors.dimmer_mix_mode(exec),
                           .auto_off = st.executors.auto_off_on_overwritten(exec),
                           .mode = st.executors.mode(exec),
                           .speed_link = st.executors.get_speed_master_link(exec),
                           .mode_value = st.executors.mode_value(exec),
                           .mib = list->mib_enabled(),
                           .mib_time = list->mib_time(),
                           .state = pb->state(),
                           .cue = pb->current_cue(),
                           .cue_name = {},
                           .cue_count = list->cues().size(),
                           .fading = pb->fading(),
                           .awaiting_restart = pb->awaiting_restart(),
                           .progress = pb->progress(),
                           .fx_label = {},
                           .fx_on = false};
            e.button_target = st.executors.button_target(exec);
            e.button_cue = st.executors.button_cue(exec);
            e.button_macro = st.executors.button_macro(exec);
            if (const auto* fx = st.executors.fx(exec)) {
                e.fx_label = std::string(core::fx_preset_label(fx->preset));
                e.fx_on = st.executors.fx_running(exec);
            }
            if (e.cue) {
                if (const auto* c = list->find(*e.cue)) e.cue_name = c->name;
            }
            s.exec_index[static_cast<std::size_t>(exec)] = static_cast<int>(s.executors.size());
            s.executors.push_back(std::move(e));
        }
        s.editing_cue = st.programmer.editing_cue();
        for (const auto& [id, p] : st.presets.presets()) {
            PresetView pv{.id = id, .name = p.name, .type = p.type, .values = p.value_count()};
            pv.color_rgba = p.color;
            for (const auto& [fixture, attrs] : p.values) {
                const auto r = attrs.find(core::AttributeType::Red);
                const auto g = attrs.find(core::AttributeType::Green);
                const auto b = attrs.find(core::AttributeType::Blue);
                if (r == attrs.end() && g == attrs.end() && b == attrs.end()) continue;
                pv.has_color = true;
                pv.color[0] = r != attrs.end() ? r->second : 0.0f;
                pv.color[1] = g != attrs.end() ? g->second : 0.0f;
                pv.color[2] = b != attrs.end() ? b->second : 0.0f;
                break;
            }
            s.presets.push_back(std::move(pv));
        }

        std::optional<core::AttributeState> ghost_state;
        if (preview) {
            if (const auto* pb = st.executors.playback(st.executors.selected())) ghost_state = pb->preview_cue(*preview);
            if (ghost_state) {
                s.preview_cue = preview;
                if (const auto* c = st.executors.cuelist(st.executors.selected())->find(*preview)) s.preview_name = c->name;
            }
        }
        for (const auto& f : st.patch.fixtures()) {
            FixtureView v{.id = f.id,
                          .name = f.name.empty() ? "Fixture " + std::to_string(f.id) : f.name,
                          .manufacturer = f.profile ? f.profile->manufacturer : "",
                          .model = f.profile ? core::profile_display_name(*f.profile) : "Sin perfil",
                          .universe = f.universe,
                          .address = f.dmx_address,
                          .footprint = f.profile ? f.profile->footprint : uint16_t{0},
                          .selected = st.programmer.is_fixture_selected(f.id), // Master o cualquier celda
                          .focused = st.programmer.focused(f.id)};
            if (!f.profile) {
                s.fixtures.push_back(std::move(v));
                continue;
            }
            v.cell_count = f.profile->instance_count();
            v.master_selected = st.programmer.is_selected(f.id);
            v.cells.resize(static_cast<std::size_t>(v.cell_count));
            std::vector<bool> cell_offset_seen(v.cells.size(), false);
            for (int k = 1; k <= v.cell_count; ++k) {
                v.cells[static_cast<std::size_t>(k - 1)].selected = st.programmer.is_selected(core::target_id(f.id, static_cast<uint32_t>(k)));
            }
            for (const auto& ch : f.profile->channels) {
                const auto coarse = buffer.get_channel(f.universe, static_cast<uint16_t>(f.dmx_address + ch.offset));
                float value = static_cast<float>(coarse) / 255.0f;
                if (ch.resolution == core::Resolution::Bit16) {
                    const auto fine = buffer.get_channel(f.universe, static_cast<uint16_t>(f.dmx_address + ch.fine_offset));
                    value = static_cast<float>((coarse << 8) | fine) / 65535.0f;
                }
                if (ch.instance == 0 && ch.attribute == core::AttributeType::Dimmer) v.master_dimmer = value;
                if (ch.instance > 0 && ch.instance <= v.cells.size()) { // salida de la celda
                    CellView& cell = v.cells[ch.instance - 1u];
                    cell.offset = cell.offset == 0 && !cell_offset_seen[ch.instance - 1u] ? ch.offset : std::min(cell.offset, ch.offset);
                    cell_offset_seen[ch.instance - 1u] = true;
                    switch (ch.attribute) {
                    case core::AttributeType::Dimmer: cell.dimmer = value; break;
                    case core::AttributeType::Red: cell.red = value; break;
                    case core::AttributeType::Green: cell.green = value; break;
                    case core::AttributeType::Blue: cell.blue = value; break;
                    case core::AttributeType::White: cell.white = value; break;
                    default: break;
                    }
                }
                float* slot = nullptr;
                switch (ch.attribute) {
                case core::AttributeType::Dimmer: slot = &v.dimmer; break;
                case core::AttributeType::Red: slot = &v.red; break;
                case core::AttributeType::Green: slot = &v.green; break;
                case core::AttributeType::Blue: slot = &v.blue; break;
                case core::AttributeType::White: slot = &v.white; break;
                case core::AttributeType::Pan: slot = &v.pan; break;
                case core::AttributeType::Tilt: slot = &v.tilt; break;
                default: break;
                }
                if (slot && *slot < 0.0f) *slot = value;
                if (float& a = v.attrs[static_cast<std::size_t>(ch.attribute)]; a < 0.0f) a = value;
            }
            // Pan/Tilt de 8 bits con canal Fine aparte: valor de 16 bits completo.
            for (const auto& [coarse, fine] : {std::pair{core::AttributeType::Pan, core::AttributeType::PanFine},
                                              std::pair{core::AttributeType::Tilt, core::AttributeType::TiltFine}}) {
                if (!v.has(coarse) || !v.has(fine)) continue;
                float& c = v.attrs[static_cast<std::size_t>(coarse)];
                c = (std::round(c * 255.0f) * 256.0f + std::round(v.attr(fine) * 255.0f)) / 65535.0f;
                (coarse == core::AttributeType::Pan ? v.pan : v.tilt) = c;
            }
            v.has_dimmer = v.dimmer >= 0.0f;
            v.has_rgb = v.red >= 0.0f && v.green >= 0.0f && v.blue >= 0.0f;
            v.has_white = v.white >= 0.0f;
            v.layout_color = f.layout_color;
            v.profile = f.profile;
            v.stage_dimmer = v.dimmer;
            if (const auto pd = st.programmer.get_value(f.id, core::AttributeType::Dimmer)) v.prog_dimmer = *pd;
            v.stage_red = v.red;
            v.stage_green = v.green;
            v.stage_blue = v.blue;
            v.stage_white = v.white;
            if (ghost_state) {
                v.ghost = true;
                const auto at = [&](core::AttributeType t, float real, bool off_default) {
                    if (real < 0.0f) return -1.0f; // el aparato no tiene el atributo
                    const auto it = ghost_state->find(core::attribute_key(f.id, t));
                    return it != ghost_state->end() ? it->second : (off_default ? 0.0f : real);
                };
                v.ghost_dimmer = at(core::AttributeType::Dimmer, v.dimmer, true);
                v.ghost_red = at(core::AttributeType::Red, v.red, true);
                v.ghost_green = at(core::AttributeType::Green, v.green, true);
                v.ghost_blue = at(core::AttributeType::Blue, v.blue, true);
                v.ghost_white = at(core::AttributeType::White, v.white, true);
                v.ghost_pan = at(core::AttributeType::Pan, v.pan, false);
                v.ghost_tilt = at(core::AttributeType::Tilt, v.tilt, false);
            }
            if (s.blind) {
                // Blind: mostrar lo que hay en el programador (no sale al escenario).
                const std::pair<core::AttributeType, std::pair<float*, uint8_t>> fields[] = {
                    {core::AttributeType::Dimmer, {&v.dimmer, kBlindDimmer}}, {core::AttributeType::Red, {&v.red, kBlindRed}},
                    {core::AttributeType::Green, {&v.green, kBlindGreen}},    {core::AttributeType::Blue, {&v.blue, kBlindBlue}},
                    {core::AttributeType::White, {&v.white, kBlindWhite}},    {core::AttributeType::Pan, {&v.pan, kBlindPan}},
                    {core::AttributeType::Tilt, {&v.tilt, kBlindTilt}}};
                for (const auto& [type, field] : fields) {
                    if (const auto value = st.programmer.get_value(f.id, type)) {
                        *field.first = *value;
                        v.blind_mask |= field.second;
                    }
                }
            }
            s.fixtures.push_back(std::move(v));
        }
        return s;
    });
}

// Medida de diseño (px a fuente de 16 px) escalada con la fuente actual: DPI y tamaño de letra no recortan botones.
float em(float px) { return px * ImGui::GetFontSize() / 16.0f; }

// Tamaño mínimo de un panel acoplable (no se puede colapsar hasta cortar botones) y máximo = pantalla.
void min_panel_size(float w_px, float h_px) {
    ImGui::SetNextWindowSizeConstraints(ImVec2(em(w_px), em(h_px)), ImVec2(FLT_MAX, FLT_MAX));
}

// Ventana auxiliar/diálogo: ancho mínimo razonable y máximo del 90 % del área de trabajo.
void dialog_size_limits(float min_w_px) {
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(em(min_w_px), work.x * 0.9f), 0.0f), ImVec2(work.x * 0.9f, work.y * 0.9f));
}

// Ancho de columna que no recorta su cabecera: el texto más el relleno de celda, con un mínimo.
float header_width(const char* label, float min_width) {
    return std::max(min_width, ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().CellPadding.x * 2.0f);
}

// Tabla estirada al ancho disponible; por debajo de `min_width` pasa a scroll horizontal (las columnas se reparten en
// `min_width`) en lugar de recortar textos o botones. Con scroll, outer.y = 0 ocupa el resto de la ventana.
bool begin_fit_table(const char* id, int columns, ImGuiTableFlags flags, float min_width, ImVec2 outer = ImVec2(0, 0)) {
    const bool fit = min_width <= ImGui::GetContentRegionAvail().x;
    flags |= ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp | (fit ? ImGuiTableFlags_None : ImGuiTableFlags_ScrollX);
    return ImGui::BeginTable(id, columns, flags, outer, fit ? 0.0f : min_width);
}

// Primera línea de `text`, recortada con "..." si no cabe en `max_w` (sin reservar memoria; respeta UTF-8). Se dibuja
// como un grupo: devuelve true si se recortó, para que el llamador muestre el texto completo en un tooltip.
bool text_ellipsis(const char* text, float max_w) {
    const char* end = text + std::strlen(text);
    const char* line_end = std::find(text, end, '\n');
    ImGui::BeginGroup();
    const bool cut_needed = line_end != end || ImGui::CalcTextSize(text, end).x > max_w;
    if (!cut_needed) {
        ImGui::TextUnformatted(text, end);
    } else {
        const float dots = ImGui::CalcTextSize("...").x;
        const char* cut = line_end;
        while (cut > text && ImGui::CalcTextSize(text, cut).x + dots > max_w) {
            do --cut;
            while (cut > text && (static_cast<unsigned char>(*cut) & 0xC0) == 0x80);
        }
        ImGui::TextUnformatted(text, cut);
        ImGui::SameLine(0, 0);
        ImGui::TextUnformatted("...");
    }
    ImGui::EndGroup();
    return cut_needed;
}

// Maquetación fluida: se llama tras un ítem y antes del siguiente. Si el ítem (de `next_width`) entra en la fila
// actual hace SameLine; si no, no la hace y ImGui lo coloca en la fila siguiente.
bool flow_same_line(float next_item_width = 0.0f, float spacing = -1.0f) {
    const ImGuiStyle& style = ImGui::GetStyle();
    if (spacing < 0.0f) spacing = style.ItemSpacing.x;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + spacing + next_item_width > right + 0.5f) return false;
    ImGui::SameLine(0.0f, spacing);
    return true;
}

float flow_button_width(const char* label, const ImVec2& size = ImVec2(0, 0)) {
    if (size.x > 0.0f) return size.x;
    return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

// Botón que se acomoda tras el ítem anterior (misma fila si cabe, si no en la siguiente).
bool flow_button(const char* label, const ImVec2& size = ImVec2(0, 0)) {
    flow_same_line(flow_button_width(label, size));
    return ImGui::Button(label, size);
}

// Color "#RRGGBB" -> ImVec4 (con alfa opcional).
constexpr ImVec4 hex_color(unsigned rgb, float alpha = 1.0f) {
    return ImVec4(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                  static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}

// Botón con colores propios de reposo / hover / pulsado y texto blanco de alto contraste.
struct ButtonPalette {
    ImVec4 normal, hovered, active;
};
const ButtonPalette kBtnBack{hex_color(0x1D4ED8), hex_color(0x2563EB), hex_color(0x1E40AF)};   // ATRÁS: azul técnico
const ButtonPalette kBtnPause{hex_color(0xD97706), hex_color(0xF59E0B), hex_color(0xB45309)};  // PAUSA: ámbar de advertencia
const ButtonPalette kBtnPaused{hex_color(0xF59E0B), hex_color(0xFBBF24), hex_color(0xD97706)}; // PAUSA activa (en pausa)
const ButtonPalette kBtnOff{hex_color(0x374151), hex_color(0x4B5563), hex_color(0x1F2937)};    // OFF: grafito
const ButtonPalette kBtnRecord{hex_color(0xDC2626), hex_color(0xEF4444), hex_color(0xB91C1C)}; // GRABAR: carmesí

bool big_button(const char* label, ImVec2 size, const ImVec4* color = nullptr, float font_scale = 1.5f) {
    if (color) {
        ImGui::PushStyleColor(ImGuiCol_Button, *color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(color->x * 1.15f, color->y * 1.15f, color->z * 1.15f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(color->x * 0.85f, color->y * 0.85f, color->z * 0.85f, 1.0f));
    }
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * font_scale);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopFont();
    if (color) ImGui::PopStyleColor(3);
    return pressed;
}

bool big_button(const char* label, ImVec2 size, const ButtonPalette& palette, float font_scale = 1.5f) {
    ImGui::PushStyleColor(ImGuiCol_Button, palette.normal);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.hovered);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette.active);
    ImGui::PushStyleColor(ImGuiCol_Text, hex_color(0xFFFFFF));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * font_scale);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    return pressed;
}

void value_cell(float v, bool blind = false) {
    if (v < 0.0f) {
        ImGui::TextDisabled("-");
    } else if (blind) {
        ImGui::TextColored(kBlind, "%3.0f%%", static_cast<double>(v * 100.0f));
    } else {
        ImGui::Text("%3.0f%%", static_cast<double>(v * 100.0f));
    }
}

// Tema visual + escala + densidad elegidos en Configuración > Apariencia (valores de fábrica = «Teatro Oscuro»).
struct ThemePalette {
    const char* id;
    const char* label;
    unsigned window, child, popup, frame, frame_hover, frame_active, button, border, title, accent;
    unsigned text = 0xF4F4F5;
    float rounding = 1.0f; // multiplicador del redondeo (OLED: esquinas más nítidas)
    bool suite = false;    // identidad compartida de la Suite Cue: cian + ámbar, aplicada en apply_theme
};

constexpr ThemePalette kThemePalettes[] = {
    {"suite", "Suite Cue (predeterminado)", 0x0D0E12, 0x16181F, 0x16181F, 0x16181F, 0x1F232E, 0x252836, 0x1F232E, 0x252836, 0x0D0E12, 0xE5A93C, 0xF4F4F5, 1.0f, true},
    {"theatre", "Teatro Oscuro", 0x18181B, 0x1F1F23, 0x1F1F23, 0x27272A, 0x323238, 0x3F3F46, 0x2F2F35, 0x2E2E33, 0x121214, 0xF59E0B},
    {"cyan", "Cian Técnico (estilo MA3)", 0x111827, 0x182231, 0x182231, 0x1F2A3C, 0x2A374C, 0x374357, 0x243044, 0x2B3A52, 0x0B111C, 0x06B6D4},
    {"slate", "Pizarra Neutra (estilo Blender)", 0x1E293B, 0x243247, 0x243247, 0x2D3B52, 0x374863, 0x44587A, 0x334155, 0x3B4A63, 0x172033, 0x6366F1},
    {"oled", "OLED Negro Puro", 0x000000, 0x0A0A0A, 0x0A0A0A, 0x171717, 0x242424, 0x333333, 0x1C1C1C, 0x4A4A4A, 0x000000, 0xFFB020, 0xFFFFFF, 0.5f},
};

struct Appearance {
    static constexpr float kScales[] = {0.85f, 1.0f, 1.15f, 1.30f};
    static constexpr const char* kScaleIds[] = {"compact", "standard", "large", "xlarge"};
    static constexpr const char* kScaleLabels[] = {"Compacto (85 % · 13 px)", "Estándar (100 % · 15 px)", "Cómodo / Grande (115 % · 17 px)",
                                                   "Extra Grande (130 % · 19 px)"};

    const ThemePalette* theme = &kThemePalettes[0];
    float scale = 1.0f;
    bool touch = false;

    static Appearance from_prefs(const std::string& theme_id, const std::string& scale_id, const std::string& density_id) {
        Appearance a;
        for (const auto& t : kThemePalettes) {
            if (theme_id == t.id) a.theme = &t;
        }
        for (std::size_t i = 0; i < std::size(kScaleIds); ++i) {
            if (scale_id == kScaleIds[i]) a.scale = kScales[i];
        }
        a.touch = density_id == "touch";
        return a;
    }
};

// Aplica tema, densidad y escala. `dpi` = factor de pantalla (GLFW). Parte siempre de un estilo en blanco: es idempotente y
// se puede llamar en caliente. Conserva el tamaño base de fuente que fijó el arranque.
void apply_theme(float dpi, const Appearance& look) {
    ImGuiStyle& style = ImGui::GetStyle();
    const float font_base = style.FontSizeBase;
    style = ImGuiStyle();
    style.FontSizeBase = font_base;
    ImGui::StyleColorsDark();
    const ThemePalette& pal = *look.theme;
    const float r = pal.rounding;
    style.WindowRounding = 7.0f * r;
    style.ChildRounding = 6.0f * r;
    style.FrameRounding = 5.0f * r;
    style.PopupRounding = 6.0f * r;
    style.ScrollbarRounding = 9.0f * r;
    style.GrabRounding = 4.0f * r;
    style.TabRounding = 5.0f * r;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = pal.rounding < 1.0f ? 1.0f : 0.0f; // OLED: contornos nítidos en cada control
    style.TabBorderSize = 0.0f;
    style.SeparatorTextBorderSize = 1.0f;
    if (look.touch) { // Modo táctil: filas y botones más altos, asas más grandes
        style.ScrollbarSize = 20.0f;
        style.GrabMinSize = 18.0f;
        style.WindowPadding = ImVec2(12, 10);
        style.FramePadding = ImVec2(12, 10);
        style.ItemSpacing = ImVec2(10, 11);
        style.ItemInnerSpacing = ImVec2(8, 7);
        style.CellPadding = ImVec2(8, 8);
    } else {
        style.ScrollbarSize = 13.0f;
        style.GrabMinSize = 11.0f;
        style.WindowPadding = ImVec2(10, 8);
        style.FramePadding = ImVec2(9, 5);
        style.ItemSpacing = ImVec2(8, 7);
        style.ItemInnerSpacing = ImVec2(6, 5);
        style.CellPadding = ImVec2(6, 4);
    }
    kAccent = hex_color(pal.accent);
    ImVec4* c = style.Colors;
    const ImVec4 accent = kAccent;
    const auto accent_a = [&](float a) { return ImVec4(accent.x, accent.y, accent.z, a); };
    const auto lift = [](unsigned base, float k) { // aclara (k > 1) u oscurece un color de la paleta
        ImVec4 v = hex_color(base);
        return ImVec4(std::min(1.0f, v.x * k), std::min(1.0f, v.y * k), std::min(1.0f, v.z * k), 1.0f);
    };
    c[ImGuiCol_Text] = hex_color(pal.text);
    c[ImGuiCol_TextDisabled] = hex_color(0x6B6B76);
    c[ImGuiCol_WindowBg] = hex_color(pal.window);
    c[ImGuiCol_ChildBg] = hex_color(pal.child);
    c[ImGuiCol_PopupBg] = hex_color(pal.popup, 0.98f);
    c[ImGuiCol_Border] = hex_color(pal.border);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = hex_color(pal.frame);
    c[ImGuiCol_FrameBgHovered] = hex_color(pal.frame_hover);
    c[ImGuiCol_FrameBgActive] = hex_color(pal.frame_active);
    c[ImGuiCol_TitleBg] = hex_color(pal.title);
    c[ImGuiCol_TitleBgActive] = hex_color(pal.child);
    c[ImGuiCol_TitleBgCollapsed] = hex_color(pal.title, 0.9f);
    c[ImGuiCol_MenuBarBg] = hex_color(pal.title);
    c[ImGuiCol_ScrollbarBg] = hex_color(pal.title, 0.6f);
    c[ImGuiCol_ScrollbarGrab] = hex_color(pal.frame_active);
    c[ImGuiCol_ScrollbarGrabHovered] = lift(pal.frame_active, 1.3f);
    c[ImGuiCol_ScrollbarGrabActive] = lift(pal.frame_active, 1.7f);
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = ImVec4(accent.x * 1.05f, accent.y * 1.1f, accent.z * 1.5f, 1.0f);
    c[ImGuiCol_Button] = hex_color(pal.button);
    c[ImGuiCol_ButtonHovered] = hex_color(pal.frame_active);
    c[ImGuiCol_ButtonActive] = lift(pal.frame_active, 1.4f);
    c[ImGuiCol_Header] = accent_a(0.24f);
    c[ImGuiCol_HeaderHovered] = accent_a(0.38f);
    c[ImGuiCol_HeaderActive] = accent_a(0.52f);
    c[ImGuiCol_Separator] = hex_color(pal.border);
    c[ImGuiCol_SeparatorHovered] = accent_a(0.70f);
    c[ImGuiCol_SeparatorActive] = kAccent;
    c[ImGuiCol_ResizeGrip] = accent_a(0.15f);
    c[ImGuiCol_ResizeGripHovered] = accent_a(0.55f);
    c[ImGuiCol_ResizeGripActive] = accent_a(0.85f);
    c[ImGuiCol_Tab] = hex_color(pal.child);
    c[ImGuiCol_TabHovered] = hex_color(pal.frame_active);
    c[ImGuiCol_TabSelected] = hex_color(pal.button);
    c[ImGuiCol_TabSelectedOverline] = kAccent;
    c[ImGuiCol_TabDimmed] = hex_color(pal.window);
    c[ImGuiCol_TabDimmedSelected] = hex_color(pal.frame);
    c[ImGuiCol_TabDimmedSelectedOverline] = accent_a(0.5f);
    c[ImGuiCol_DockingPreview] = accent_a(0.45f);
    c[ImGuiCol_DockingEmptyBg] = hex_color(pal.title);
    c[ImGuiCol_PlotLines] = lift(pal.frame_active, 2.2f);
    c[ImGuiCol_PlotHistogram] = kAccent;
    c[ImGuiCol_TableHeaderBg] = hex_color(pal.frame);
    c[ImGuiCol_TableBorderStrong] = hex_color(pal.border);
    c[ImGuiCol_TableBorderLight] = lift(pal.border, 0.85f);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    c[ImGuiCol_TextSelectedBg] = accent_a(0.35f);
    c[ImGuiCol_DragDropTarget] = kAccent;
    // Sin recuadro de navegación por teclado: en la consola se confundiría con Blind/Pausa.
    c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_NavWindowingHighlight] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_NavWindowingDimBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.55f);
    if (pal.suite) { // Suite Cue (estética CueClock): carbón mate, paneles grafito y acento Ámbar Teatral propio de CueDMX
        const ImVec4 amber = hex_color(0xE5A93C); // acento exclusivo de CueDMX en la Suite Cue
        style.WindowRounding = 6.0f;
        style.ChildRounding = 4.0f;
        style.FrameRounding = 5.0f;
        style.PopupRounding = 6.0f;
        style.TabRounding = 5.0f;
        style.ScrollbarRounding = 4.0f;
        style.FrameBorderSize = 0.0f; // flat: sin marco en botones ni campos; el contraste lo da el carril oscuro
        style.WindowBorderSize = 1.0f;
        c[ImGuiCol_WindowBg] = hex_color(0x0D0E12);
        c[ImGuiCol_ChildBg] = hex_color(0x16181F);
        c[ImGuiCol_PopupBg] = hex_color(0x16181F, 0.98f);
        c[ImGuiCol_MenuBarBg] = hex_color(0x0D0E12);
        c[ImGuiCol_TitleBg] = hex_color(0x0D0E12);
        c[ImGuiCol_TitleBgActive] = hex_color(0x16181F);
        c[ImGuiCol_Border] = hex_color(0x252836);
        c[ImGuiCol_Separator] = hex_color(0x252836);
        c[ImGuiCol_FrameBg] = hex_color(0x080A0E); // carril hundido: se recorta sobre el panel #16181F sin contorno
        c[ImGuiCol_FrameBgHovered] = hex_color(0x1F2430);
        c[ImGuiCol_FrameBgActive] = hex_color(0x262D3D);
        c[ImGuiCol_Button] = ImVec4(0.10f, 0.12f, 0.15f, 0.85f); // #1A1E26 grafito translúcido
        c[ImGuiCol_ButtonHovered] = hex_color(0x262B36);
        c[ImGuiCol_ButtonActive] = ImVec4(amber.x, amber.y, amber.z, 0.35f); // pulsado: velo ámbar, el texto claro sigue legible
        c[ImGuiCol_HeaderActive] = ImVec4(amber.x, amber.y, amber.z, 0.50f);
        c[ImGuiCol_SliderGrab] = amber;
        c[ImGuiCol_SliderGrabActive] = hex_color(0xFBBF24);
        c[ImGuiCol_CheckMark] = amber;
        c[ImGuiCol_Tab] = hex_color(0x10131A); // inactivas: hundidas en el carbón
        c[ImGuiCol_TabHovered] = hex_color(0x1A1F2C);
        c[ImGuiCol_TabSelected] = hex_color(0x222736); // activa: más elevada que el panel #16181F
        c[ImGuiCol_TabSelectedOverline] = amber;
        c[ImGuiCol_TabDimmed] = hex_color(0x0D0E12);
        c[ImGuiCol_TabDimmedSelected] = hex_color(0x1C202C);
        c[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(amber.x, amber.y, amber.z, 0.5f);
        c[ImGuiCol_TableHeaderBg] = hex_color(0x16181F);
        c[ImGuiCol_DockingEmptyBg] = hex_color(0x0D0E12);
        c[ImGuiCol_ScrollbarBg] = hex_color(0x0D0E12, 0.6f);
        c[ImGuiCol_ScrollbarGrab] = hex_color(0x2B3040);
        c[ImGuiCol_ScrollbarGrabHovered] = hex_color(0x3A4054);
        c[ImGuiCol_ScrollbarGrabActive] = amber;
    }
    style.ScaleAllSizes(dpi);
    style.FontScaleDpi = dpi;
    style.FontScaleMain = look.scale; // escala de usuario (en Dear ImGui 1.92 sustituye a io.FontGlobalScale)
    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
        // Las ventanas de plataforma deben ser opacas y sin redondeo.
        style.WindowRounding = 0.0f;
        style.Colors[ImGuiCol_WindowBg].w = 1.0f;
    }
}

bool write_ppm(const std::string& path, int width, int height) {
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << "P6\n" << width << ' ' << height << "\n255\n";
    const auto row = static_cast<std::size_t>(width) * 3;
    for (int y = height - 1; y >= 0; --y) {
        out.write(reinterpret_cast<const char*>(pixels.data() + static_cast<std::size_t>(y) * row),
                  static_cast<std::streamsize>(row));
    }
    return static_cast<bool>(out);
}

// Ícono de la ventana a partir del isotipo (en Windows también llega por el recurso GLFW_ICON del .exe).
void set_window_icon(GLFWwindow* window) {
#if defined(__APPLE__)
    (void)window; // macOS: el ícono lo da el bundle de la aplicación
#else
#if GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR == 4
    if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) return; // GLFW 3.4 en Wayland: el ícono lo da el archivo .desktop
#endif
    // GLFW >= 3.5 lo aplica en Wayland con xdg-toplevel-icon; si el compositor no lo soporta solo avisa por el callback de error.
    constexpr int kSizes[] = {16, 32, 48, 64, 128};
    std::vector<std::vector<uint8_t>> pixels;
    std::vector<GLFWimage> images;
    for (const int size : kSizes) pixels.push_back(render_app_icon(size));
    for (std::size_t i = 0; i < pixels.size(); ++i) images.push_back({kSizes[i], kSizes[i], pixels[i].data()});
    glfwSetWindowIcon(window, static_cast<int>(images.size()), images.data());
#endif
}

// Fuente de la interfaz: la vectorial por defecto de Dear ImGui (ProggyForever) con su "Ó" corregida. Esa fuente asigna
// U+00D3 al glifo de la "O" sin acento ("POSICIÓN" se veía "POSICION"); se excluye de ella y se fusiona el glifo de
// res/font_patch.hpp con la misma configuración que aplica AddFontDefaultVector(), para que encaje en tamaño y línea.
// (Desde Dear ImGui 1.92 los glifos se cargan bajo demanda: no hacen falta rangos; los literales ya son UTF-8 por /utf-8.)
// Fuente sans-serif proporcional del sistema (aspecto de consola moderna). Devuelve false si no hay ninguna: se usa la
// fuente vectorial integrada de Dear ImGui. Los glifos que falten en la TTF salen de esa fuente integrada (fusión).
bool load_fonts(ImFontAtlas& atlas) {
    if (load_system_font(atlas)) return true;
    static constexpr ImWchar kOacute[] = {0x00D3, 0x00D3, 0};
    ImFontConfig base;
    base.PixelSnapH = true;
    base.GlyphExcludeRanges = kOacute;
    atlas.AddFontDefaultVector(&base);

    ImFontConfig patch;
    patch.MergeMode = true;
    patch.PixelSnapH = true;
    patch.FontDataOwnedByAtlas = false; // datos estáticos: el atlas no los libera
    patch.SizePixels = 13.0f;
    patch.Flags |= ImFontFlags_ImplicitRefSize;
    patch.ExtraSizeScale = 1.015f;
    patch.GlyphOffset.y = 0.5f * (patch.SizePixels / 16.0f);
    atlas.AddFontFromMemoryTTF(const_cast<uint8_t*>(kFontPatchOacute), static_cast<int>(sizeof(kFontPatchOacute)), patch.SizePixels,
                               &patch);
    return false;
}

// Textura OpenGL del isotipo para la barra de menús.
GLuint make_icon_texture(int size) {
    const auto pixels = render_app_icon(size);
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    return texture;
}

} // namespace

struct GuiApp::Impl {
    Engine& engine;
    GuiOptions options;
    GLFWwindow* window = nullptr;
    Mode mode;
    bool reset_layout = false;

    Snapshot snap;
    clock::time_point next_snapshot{};
    std::string remote_show_name = "\x01"; // último nombre de show enviado al motor (inicial distinto de cualquiera)

    std::string command;
    std::vector<HistoryEntry> history;
    std::vector<std::string> command_history;
    int history_pos = -1; // -1: línea nueva
    bool scroll_history = false;
    bool focus_command = true;

    float record_number = 1.0f;
    float record_fade = 3.0f;
    bool open_save = false;
    bool open_load = false;
    std::string show_name = "show";

    bool cursor_to_end = false; // tras componer con Command Keys: cursor al final, sin seleccionar todo

    // Edición en línea: buffers persistentes por widget mientras está activo.
    std::map<ImGuiID, std::string> text_edits;
    std::map<ImGuiID, float> float_edits;
    // Perillas (Encoders): modo del arrastre en curso (circular = agarrada por el aro) y último ángulo del puntero.
    struct KnobDrag {
        bool circular = false;
        float last_angle = 0.0f;
    };
    std::map<ImGuiID, KnobDrag> knob_drags;
    ImVec2 knob_last_max{-1.0f, -1.0f}; // esquina de la última perilla: si sigue siendo el último item, la siguiente se coloca a su lado
    uint32_t rename_id = 0; // fixture a renombrar (popup)
    std::string rename_text;
    bool open_rename = false;

    // Color Picker.
    float picker_rgb[3] = {1.0f, 1.0f, 1.0f};
    float picker_white = 0.0f;
    std::vector<uint32_t> picker_selection;

    // Cronómetro escénico.
    bool timer_running = false;
    clock::time_point timer_start{};
    std::chrono::duration<double> timer_accum{0.0};

    // Paneles del modo Pro (Vista → casillas; cada ventana con botón de cerrar).
    bool show_sheet = true, show_playback = true, show_command_line = true, show_command_keys = true;
    bool show_presets = true, show_color_picker = true, show_clock = true, show_layout = true;
    bool show_groups = true;
    core::PoolPager groups_pager{}, presets_pager{};
    int exec_page_active = 1;  // página de ejecutores en pantalla (la comparten todas las vistas de faders y botones)
    int exec_block_active = 1; // bloque de botones de la página activa (1 = 101..199, 2 = 201..299...)
    int pending_exec_page = 0; // página / bloque a mostrar cuando llegue el snapshot con la página o bloque recién creados
    int pending_exec_block = 0;
    int simple_ctl_tab = 0; // 0 = Control, 1 = Efectos
    uint32_t simple_buttons_bank = 0; // banco de 4 botones dentro de la página (0..7)
    ScriptWindow script_window;
    bool show_script = false;         // ventana flotante «Notas de Guion»
    core::PoolPager dimmer_pager{}, position_pager{}, color_pager{}, beam_pager{}, fx_pager{}, macro_pager{};
    bool show_pool_dimmer = false, show_pool_position = false, show_pool_color = false, show_pool_beam = false;
    bool show_pool_fx = false, show_pool_macros = false;
    uint32_t macro_edit_id = 0;
    std::string macro_edit_name, macro_edit_error;
    std::vector<core::MacroLine> macro_edit_lines; // editor de líneas con Delay
    int macro_bind_exec = 101;
    std::string macro_bind_text = "101";
    bool open_macro_edit = false;
    uint32_t editing_preset = 0;     // Preset volcado al programador con "Editar Preset" (0: ninguno)
    std::string pool_rename_cmd;     // comando "Label Group 3" / "Label Preset 5" del renombrado en curso
    std::string pool_rename_text;
    bool open_pool_rename = false;
    int bt_exec = 0;                 // diálogo «Destino del botón»
    int bt_target = 0;               // ButtonTarget
    float bt_cue = 1.0f;
    std::string bt_macro;
    std::string bt_error;
    bool open_button_target = false;
    int active_view = -1;   // vista V1..V5 aplicada por última vez (-1: ninguna)
    int pending_view = -1;  // vista a restaurar al inicio del próximo cuadro del modo Pro
    bool show_intensity = true, show_executors = true;
    bool show_buttons = true, show_masters = true, show_programmer = true, show_tracking = true;
    bool show_attributes = true;
    bool show_fx = false;
    bool fx_link_amplitudes = true; // [ Link / Proporción ]: Size Pan / Tilt (y demás ejes) conservan su proporción
    std::string simple_fx_status;
    uint32_t fx_edit_id = 0; // efecto cuyos parámetros edita la ventana de Efectos
    std::string fx_status;
    // Efectos de usuario: diálogo de creación y renombrado.
    bool fx_open_create = false;
    std::array<char, 64> fx_new_name{};
    int fx_new_target = 0;
    int fx_new_wave = 0;
    float fx_new_bpm = 60.0f, fx_new_size = 40.0f, fx_new_center = 50.0f, fx_new_spread = 0.0f;
    float fx_new_width = 50.0f;
    int fx_new_groups = 0, fx_new_direction = 0;
    bool fx_open_rename = false;
    std::string fx_create_error;
    uint32_t fx_rename_id = 0;
    std::array<char, 64> fx_rename_name{};
    bool show_cue_monitor = false; // ventana flotante independiente (también en Modo Simple)
    std::optional<float> monitor_scrolled_cue; // último cue al que se desplazó el monitor
    bool monitor_maximized = false; // Monitor de Cues a pantalla completa (área de trabajo)
    bool monitor_restore = false;
    ImVec2 monitor_saved_pos{80.0f, 80.0f};
    ImVec2 monitor_saved_size{960.0f, 640.0f};
    int monitor_scrolled_exec = 0;

    // SELEC: espera modal; el próximo clic sobre un ejecutor lo selecciona (sin dispararlo).
    bool select_pending = false;

    // Atajos de teclado globales (shortcuts.json) y Supr/Delete dual sobre CLEAR.
    core::ShortcutManager shortcuts;
    core::HoldTracker clear_key_hold;   // tecla asignada a CLEAR
    double last_clear_tap_time = -10.0;
    core::HoldTracker clear_mouse_hold; // clic sostenido sobre el botón LIMPIAR
    bool clear_mouse_long = false;      // la pulsación de ratón ya hizo Clear All: el clic al soltar no repite Clear
    bool show_shortcuts = false;
    bool show_converter = false;                      // ventana «Conversor de Librerías»
    gui::ConverterPanel converter_panel; // explorador interno + conversor (compartido con cuedmx-converter)
    bool show_control_master = false; // ventana flotante «Control Master / DBO»
    float flash_gm_prev = -1.0f;      // GM previo mientras FLASH GM está pulsado (<0 = inactivo)
    // Edición de la columna CMD de la hoja de cues (doble clic).
    bool cmd_edit_active = false, cmd_edit_focus = false;
    int cmd_edit_exec = 0;
    float cmd_edit_number = 0.0f;
    std::string cmd_edit_text;
    std::optional<core::ShortcutAction> shortcut_capture; // acción esperando una tecla
    bool shortcut_capture_add = false;                     // la tecla capturada se añade en vez de reemplazar
    std::string shortcuts_status;
    core::QuickEntry quick_entry;                          // A+A, A+n, C+n (entrada rápida de teclado)
    bool custom_capturing = false;                         // el formulario «Añadir Atajo» espera una tecla
    bool custom_form_open = false;
    std::string custom_key;
    int custom_kind = 2;                                   // 0 Macro · 1 Función nativa · 2 Comando CLI
    int custom_macro = 9001, custom_native = 0;
    char custom_text[200] = {};
    char custom_label[48] = {};
    bool shortcuts_status_error = false;

    // Preferencias locales y auto-guardado de respaldo en segundo plano.
    LocalPrefs prefs;
    LocalPrefs prefs_edit;
    bool open_preferences = false;
    std::string prefs_status;
    clock::time_point next_autosave{};
    std::future<std::pair<bool, std::string>> autosave_job;
    std::string toast_text;
    bool toast_error = false;
    clock::time_point toast_until{};

    // Indicador de actividad del motor (barra superior).
    uint64_t last_ticks = 0;
    double last_ticks_time = -10.0;
    bool engine_alive = true;

    // Atributos por familia: ruedas de gobos (slots indexados) y modo de los canales de rotación.
    int gobo_slots[2] = {8, 8};
    int color_slots = 8; // rueda de color sin tramos en el perfil: posiciones repartidas

    // Patch: alta de luminarias (perfil de la librería o del show).
    std::shared_ptr<const core::FixtureProfile> patch_profile;
    std::string patch_profile_label;
    std::vector<core::LibraryEntry> patch_library; // fixtures/: .candileja-fixture.json y modos de .gdtf
    std::string patch_filter;                      // búsqueda en vivo en los combos de perfil
    int patch_id = 1;
    int patch_count = 1;
    int patch_step = 0;     // intervalo entre direcciones iniciales; 0 = huella del perfil
    int patch_universe = 1; // base 1
    int patch_address = 1;  // base 1
    std::string patch_name;
    bool show_manual = false;
    bool show_about = false;
    bool show_license_text = false;

    // Executors: paginación.
    int faders_per_page = 8;
    int faders_per_page_index = 0;
    int fader_page = 0;

    // Special Masters (valores editados en la ventana).
    bool simple_cue_only_applied = false; // Cue Only por defecto aplicado en esta sesión del Modo Simple
    struct HoldState {
        float t = 0.0f;
        bool fired = false;
    };

    // Terminología elegida en Preferencias: español escolar (por omisión) o jerga técnica de consola.
    enum class Term { Blind, BlindOn, BlindHint, Preview, Goto, Clear, ClearAll, Delete, CueOnly, Tracking, PreviewPill, GotoThisCue, Store, Update, Undo, Highlight, Blackout };
    // Mayúscula inicial y resto en minúsculas ("DESHACER" -> "Deshacer"), para botones de rótulo normal.
    [[nodiscard]] std::string term_title(Term t) const {
        std::string s = term(t);
        bool start = true;
        for (char& c : s) {
            c = static_cast<char>(start ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c)));
            start = c == ' ';
        }
        return s;
    }
    [[nodiscard]] const char* term(Term t) const {
        const bool foh = prefs.terminology == "foh";
        switch (t) {
        case Term::Blind: return foh ? "BLIND (Hold 1.5s)" : "CIEGO (Mantener 1.5s)";
        case Term::BlindOn: return foh ? "BLIND ACTIVO (Toque p/ Salir)" : "CIEGO ACTIVO (Toque p/ Salir)";
        case Term::BlindHint: return foh ? "BLIND" : "CIEGO";
        case Term::Preview: return foh ? "PREVIEW" : "PREVER";
        case Term::Goto: return foh ? "GOTO" : "IR A CUE";
        case Term::Clear: return foh ? "CLEAR" : "LIMPIAR";
        case Term::ClearAll: return foh ? "CLEAR ALL" : "LIMPIAR TODO";
        case Term::Delete: return foh ? "DELETE" : "ELIMINAR";
        case Term::Store: return foh ? "STORE" : "GRABAR";
        case Term::Update: return foh ? "UPDATE" : "ACTUALIZAR";
        case Term::Undo: return foh ? "OOPS" : "DESHACER";
        case Term::Highlight: return foh ? "HIGHLIGHT" : "RESALTAR";
        case Term::Blackout: return foh ? "BLACKOUT" : "CORTE";
        case Term::CueOnly: return foh ? "CUE ONLY" : "SOLO ESCENA";
        case Term::Tracking: return foh ? "TRACKING" : "CONTINUO";
        case Term::PreviewPill: return foh ? "PREVIEW" : "PREVISUALIZACIÓN";
        case Term::GotoThisCue: return foh ? "Goto este Cue" : "Ir a este Cue";
        }
        return "";
    }
    HoldState blind_hold;    // pulsación sostenida de CIEGO
    HoldState tracking_hold; // pulsación sostenida de Tracking / Cue Only
    std::optional<float> preview_cue_num; // Preview activo: cue proyectado como fantasma (no toca la salida)
    float program_time_edit = 2.0f;
    float exec_time_edit = 2.0f;

    // Tracking Sheet (se recalcula a 2 Hz mientras la ventana está visible).
    struct TrackingCell {
        float value = -1.0f;
        uint8_t kind = 0; // 0 vacío · 1 grabado sin cambio · 3 heredado (tracking) · 4 grabado que baja · 5 grabado que sube
    };
    struct TrackingRow {
        uint32_t id;
        core::AttributeType type;
        std::string name;
        std::vector<TrackingCell> cells;
    };
    std::vector<float> tracking_cues;
    std::vector<std::string> tracking_cue_names;
    std::vector<TrackingRow> tracking_rows;
    clock::time_point next_tracking{};

    // Manual: temas (título + líneas) a partir del Markdown embebido.
    struct ManualTopic {
        std::string title;
        std::vector<std::string> lines;
    };
    std::vector<ManualTopic> manual;
    int manual_topic = 0;

    // Multiselección y marquesina.
    ImGuiSelectionBasicStorage sheet_selection;
    bool marquee = false;
    ImVec2 marquee_start{};

    // Intensidad.
    float intensity_fader = 0.0f;

    // Bloqueo Simple -> Pro.
    bool open_pin = false;
    std::string pin_entry;
    bool pin_error = false;
    bool open_change_pin = false;
    std::string current_pin, new_pin, new_pin_repeat;
    std::string pin_status;
    std::string current_show; // último show guardado/cargado desde la GUI (para persistir el PIN)

    // Grabación rápida del modo Simple.
    bool open_simple_record = false; // GRABAR con cues existentes: Siguiente / Sobrescribir / Fusionar
    std::string simple_record_name;
    float simple_record_fade = 2.0f;
    float simple_record_number = 1.0f; // cue destino del diálogo GRABAR (admite decimales: 2.1, 2.5)
    // DUPLICAR CUE: tiempos del original (entrada, salida, espera) para el cue nuevo si no se cambia el Tiempo.
    std::optional<std::array<float, 3>> duplicate_times;
    // Escenas frecuentes: ranura del diálogo de guardado / renombrado y nombre editado.
    bool open_scene_save = false;
    bool open_scene_rename = false;
    bool scene_pick_slot = false; // abierto con + Guardar escena actual: se elige la ranura en el diálogo
    int scene_slot = 0;
    std::size_t scene_links = 0; // cues vinculados a la escena que se reemplaza (se actualizan al guardar)
    std::string scene_name;
    // Diálogo de inicio (arranque sin argumentos).
    bool open_welcome = false;
    bool welcome_remember = false;
    std::vector<core::ShowFileInfo> welcome_shows;
    std::string simple_status;
    bool simple_status_ok = true;
    std::optional<float> simple_cue;  // cue seleccionado en la pestaña Cues del modo Simple
    bool simple_fade_link = true;     // editar Tiempo de Entrada y de Salida a la vez
    std::optional<float> follow_cue; // cue que la "Lista de Cues" del Modo Simple ya llevó a la vista
    int follow_exec = 0;
    bool show_floating_executors = false; // ejecutores del Modo Simple desacoplados en ventana flotante
    bool simple_exec_tab_request = false; // seleccionar la pestaña Ejecutores en el próximo cuadro
    bool simple_exec_tab_visible = false; // la pestaña integrada está a la vista
    int simple_exec_page = 0;
    bool show_simple_cues = false;    // ventana flotante de edición de cues del ejecutor activo

    // Renombrar ejecutor (popup compartido por los modos Simple y Avanzado).
    bool open_exec_rename = false;
    int exec_rename_id = 0;
    std::string exec_rename_text;

    bool open_new_show = false;

    // Diálogos de shows (carpeta shows/), confirmaciones y acción pendiente tras guardar.
    enum class AfterSave : uint8_t { None, NewShow, Quit };
    AfterSave after_save = AfterSave::None;
    std::vector<core::ShowFileInfo> show_files;
    // Destino de Guardar / Cargar show: 0 = almacenamiento local, i > 0 = usb_drives[i - 1].
    std::vector<core::UsbDrive> usb_drives;
    int show_dest = 0;
    std::string usb_status;
    bool usb_status_error = false;
    int show_selected = -1;
    bool open_overwrite = false;
    bool close_parent = false; // el modal anidado de sobrescritura cierra también el de Guardar
    bool open_exit_confirm = false;
    bool quit_confirmed = false;
    std::string window_title;

    // Fader de cuelist del modo Simple: Master (nivel del ejecutor activo) o Cruza Manual.
    bool xfade_manual = false;
    int manual_exec = 0; // ejecutor con la cruza manual activada en el motor (0 = ninguno)
    float xfade_pos = 0.0f;

    // Store sobre un cue existente (modal Overwrite / Merge).
    bool open_store = false;
    float store_number = 0;
    std::optional<float> store_fade, store_delay;
    bool store_cue_only = false;
    bool prefer_cue_only = false; // preferencia de UPDATE y valor inicial del modal

    // Confirmación de borrado.
    bool open_delete = false;
    std::string delete_command;
    std::vector<std::string> delete_commands; // borrado múltiple de cues (confirmación única)
    std::vector<float> cue_multi;             // cues marcados en la tabla de Cues del Ejecutor
    std::optional<float> cue_anchor;          // ancla de Shift+clic
    bool simple_cues_focused = false;         // la ventana Cues del Ejecutor tenía el foco el fotograma anterior
    std::string delete_label;

    // Layout View: posiciones normalizadas (0..1) por fixture y arrastre en curso.
    std::map<uint32_t, ImVec2> layout_pos;
    std::vector<float> layout_label_room; // ancho libre para la etiqueta de cada nodo (se reutiliza cada cuadro)
    uint32_t drag_id = 0;
    bool drag_moved = false;
    // BLOQUEADO (por defecto, en vivo): el lienzo solo selecciona; SETUP: mover luminarias, editar zonas y colores.
    bool layout_locked = true;
    float layout_zoom = 1.0f;
    ImVec2 layout_pan{0, 0};            // desplazamiento (px) del origen del lienzo respecto a la esquina del panel
    bool layout_pan_valid = false;      // false: centrar el lienzo en el próximo dibujo
    bool layout_fit_request = false;    // [ Fit ]: encuadrar todo en el próximo dibujo
    bool layout_snap_on = false;        // Snap to Grid: el arrastre se ajusta a la rejilla (Ctrl/Mayús lo invierten)
    float layout_space_units = 1.0f;    // paso de «Espaciar» (unidades de grilla)
    float layout_snap_units = 1.0f;     // paso de la rejilla en unidades virtuales (1 unidad = kLayoutPxPerUnit px al 100 %)
    static constexpr float kLayoutPxPerUnit = 50.0f;
    std::map<uint32_t, ImVec2> layout_drag_raw; // posición sin ajustar durante un arrastre (el snap no frena el ratón)
    bool layout_hand = false;           // herramienta mano: arrastrar con el botón izquierdo desplaza la vista
    ImVec2 layout_view_center{0.5f, 0.5f}; // centro visible en coordenadas del lienzo (donde se agregan los objetos)
    uint32_t layout_current = 0;        // ID del layout visible (0: el primero del pool)
    uint32_t layout_camera_loaded = 0;  // layout cuya cámara está cargada en la vista
    ImVec2 layout_last_view{1, 1};      // tamaño de la vista en el último dibujo (para guardar el pan en fracciones)
    std::string layout_name_edit;       // texto del diálogo de renombrado
    int layout_obj_drag = -1;           // objeto bajo el arrastre actual
    int layout_obj_menu = -1;           // objeto del menú contextual
    int layout_obj_selected = -1;
    std::vector<core::LayoutObject> layout_obj_work; // copia de trabajo durante el arrastre
    ImVec2 layout_obj_origin{0, 0};
    std::string layout_status;
    float layout_zoom_request = 0.0f;   // > 0: zoom pedido (se aplica al dibujar el lienzo)
    ImVec2 layout_zoom_anchor{-1, -1};  // punto de pantalla que queda fijo al hacer zoom (< 0: centro del lienzo)
    uint32_t fixture_menu = 0;          // luminaria del menú de color identificador

    // Zonas de escenario: selección, arrastre (mover / esquina) sobre una copia y edición en modal.
    enum class ZoneDrag : uint8_t { None, Move, TopLeft, TopRight, BottomLeft, BottomRight };
    int zone_selected = -1;
    ZoneDrag zone_drag = ZoneDrag::None;
    core::StageZone zone_drag_start;      // zona al empezar el arrastre
    std::vector<core::StageZone> zone_work; // zonas mientras se arrastra (se confirman al soltar)
    int zone_menu = -1;
    bool open_zone_edit = false;
    int zone_edit_index = -1;
    core::StageZone zone_edit;

    bool show_patch_manager = false;
    std::map<uint32_t, PatchEdit> patch_edits;
    uint32_t confirm_unpatch = 0;
    uint32_t renumber_id = 0;     // fixture cuyo ID se edita en la tabla del Patch (doble clic)
    int renumber_value = 0;
    bool renumber_focus = false;
    bool confirm_unpatch_scroll = false;
    std::string status_patch;
    bool status_patch_error = false;

    bool show_network = false;
    bool show_midi = false;
    std::string sacn_universes_edit;  // texto del campo de universos sACN (se aplica al confirmar)
    std::string sacn_universes_error;
    std::vector<std::string> serial_ports;
    bool serial_ports_scanned = false;
    bool usb_port_manual = false;
    net::UsbDmxDiagnostic usb_diag; // último fallo de apertura del puerto (para la guía anti-bloqueo)
    // Entradas físicas (MIDI): puertos detectados, estado y último guardado de asignaciones.
    std::vector<std::string> midi_devices, midi_out_devices;
    std::string midi_out_status;
    bool midi_out_status_error = false;
    int midi_selected = -1;
    std::string midi_status;
    bool midi_status_error = false;
    uint64_t midi_saved_revision = 0;
    int midi_new_target = 0;
    int midi_new_exec = 1;
    std::string midi_new_exec_text = "1";
    bool node_edits_loaded = false;
    std::vector<NodeEdit> node_edits;
    std::vector<net::ArtNetNode> applied_nodes;
    bool nodes_dirty = false;
    std::string status_network;
    bool status_network_error = false;

    FixtureEditor editor;
    GLuint icon_texture = 0; // isotipo de la barra de menús
    std::string remote_url;
    std::string local_ip;
    std::string discovery_error; // último fallo al activar el anuncio de red (vacío = sin problema)
    std::string net_status;
    double net_status_time = -10.0;

    [[nodiscard]] bool usb_port_listed(const std::string& port) const {
        if (port.empty()) return false;
        const std::string wanted = net::usb_dmx_normalize_port(port);
        return std::any_of(serial_ports.begin(), serial_ports.end(), [&](const std::string& p) { return net::usb_dmx_normalize_port(p) == wanted; });
    }

    // Lista los puertos serie y preselecciona uno: el único detectado (si no hay un puerto válido elegido o el usuario
    // pulsó Escanear) o, con varios y ninguno elegido, el primero.
    void scan_serial_ports_now(bool user_requested = false) {
        serial_ports = net::scan_serial_ports();
        serial_ports_scanned = true;
        if (serial_ports.empty()) return;
        const bool valid_choice = usb_port_listed(prefs.usb_port);
        std::string pick;
        if (serial_ports.size() == 1 && (!valid_choice || user_requested)) pick = serial_ports.front();
        else if (prefs.usb_port.empty()) pick = serial_ports.front();
        if (!pick.empty() && net::usb_dmx_normalize_port(pick) != net::usb_dmx_normalize_port(prefs.usb_port)) {
            prefs.usb_port = net::usb_dmx_display_port(pick);
            save_prefs_now();
        }
    }

    // Abre el puerto con las preferencias (solo hilo de la GUI; nunca desde el ciclo de 40 Hz). Actualiza estado y diagnóstico.
    bool try_open_usb(const std::string& port) {
        auto* usb = engine.usb_dmx();
        if (!usb) return false;
        net::UsbDmxProtocol protocol = net::UsbDmxProtocol::Pro;
        (void)net::usb_dmx_protocol_from_name(prefs.usb_protocol, protocol); // prefs ya validadas al leer
        std::string error;
        const bool ok = usb->open(port, protocol, &error);
        usb_diag = usb->diagnostic();
        usb_status_error = !ok;
        usb_status = ok ? "USB DMX conectado en " + net::usb_dmx_display_port(port) : "USB DMX: " + error;
        return ok;
    }

    // Automático: conecta el puerto guardado si sigue presente o el único detectado. Sin nodo USB, se queda en red.
    void auto_connect_usb() {
        auto* usb = engine.usb_dmx();
        if (!usb || usb->is_open()) return;
        if (!serial_ports_scanned) scan_serial_ports_now();
        std::string port;
        if (usb_port_listed(prefs.usb_port)) port = prefs.usb_port;
        else if (serial_ports.size() == 1) port = net::usb_dmx_display_port(serial_ports.front());
        if (port.empty()) {
            usb_diag = serial_ports.empty() ? net::usb_dmx_make_diagnostic(net::UsbDmxError::NotFound, "", 0, net::usb_dmx_current_platform())
                                            : net::UsbDmxDiagnostic{};
            usb_status_error = false;
            usb_status = serial_ports.empty() ? "Automático: no hay nodo USB, se usa la salida de red."
                                              : "Automático: hay varios puertos serie; elige uno en «Nodo USB».";
            return;
        }
        if (try_open_usb(port) && port != prefs.usb_port) {
            prefs.usb_port = net::usb_dmx_display_port(port);
            save_prefs_now();
        }
    }

    // Salida USB DMX: aplica las preferencias al emisor y, con `connect`, abre el puerto si corresponde al modo de salida.
    void apply_usb_prefs(bool connect) {
        auto* usb = engine.usb_dmx();
        if (!usb) return;
        const bool wanted = prefs.output_mode == "auto" || (prefs.output_mode == "usb" && prefs.usb_enabled);
        usb->set_universe(static_cast<uint16_t>(prefs.usb_universe - 1));
        usb->set_enabled(wanted);
        if (prefs.output_mode == "network") {
            if (usb->is_open()) usb->close(); // solo red: libera el puerto para otros programas
            return;
        }
        if (!connect || !wanted || usb->is_open()) return;
        if (prefs.output_mode == "auto") auto_connect_usb();
        else if (!prefs.usb_port.empty()) try_open_usb(prefs.usb_port);
    }

    // Modo de red y universos sACN de las preferencias -> motor.
    void apply_network_prefs() {
        NetworkOutputMode net_mode = NetworkOutputMode::ArtnetOnly;
        (void)network_mode_from_name(prefs.network_mode, net_mode); // ya validado al leer
        engine.set_network_mode(net_mode);
        if (std::string error; !engine.set_sacn_universes(prefs.sacn_universes, &error)) {
            prefs.sacn_universes.clear();
            (void)engine.set_sacn_universes("");
        }
        // Anuncio en la LAN: el motor ya lo arrancó por defecto; aquí manda la preferencia de este equipo.
        if (!prefs.discovery_enabled) (void)engine.set_discovery_enabled(false);
    }

    void connect_midi(const std::string& device) {
        std::string error;
        midi_status_error = !engine.midi_input().open(device, &error);
        midi_status = midi_status_error ? "MIDI: " + error : "MIDI conectado: " + device;
    }

    void connect_midi_output(const std::string& device) {
        std::string error;
        midi_out_status_error = !engine.midi_output().open(device, &error);
        midi_out_status = midi_out_status_error ? "MIDI salida: " + error : "MIDI salida conectada: " + device;
    }

    float dpi_scale = 1.0f;

    // Tema, escala y densidad de las preferencias -> estilo de Dear ImGui (en caliente).
    void apply_appearance() { apply_theme(dpi_scale, Appearance::from_prefs(prefs.theme, prefs.ui_scale, prefs.density)); }

    bool show_appearance = false;

    // Configuración > Apariencia: tema, tamaño de la interfaz y densidad. Cada cambio se aplica y se guarda al instante.
    void draw_appearance() {
        if (!show_appearance) return;
        ImGui::SetNextWindowSize(ImVec2(em(420), 0), ImGuiCond_Appearing);
        if (!ImGui::Begin("Apariencia", &show_appearance, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::End();
            return;
        }
        bool changed = false;
        ImGui::SeparatorText("Tema");
        for (const auto& t : kThemePalettes) {
            ImGui::PushID(t.id);
            ImGui::ColorButton("##sw", hex_color(t.window), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder,
                               ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()));
            ImGui::SameLine(0, 4);
            ImGui::ColorButton("##ac", hex_color(t.accent), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder,
                               ImVec2(ImGui::GetFrameHeight() * 0.5f, ImGui::GetFrameHeight()));
            ImGui::SameLine();
            if (ImGui::RadioButton(t.label, prefs.theme == t.id)) {
                prefs.theme = t.id;
                changed = true;
            }
            ImGui::PopID();
        }
        ImGui::SeparatorText("Tamaño de la interfaz");
        for (std::size_t i = 0; i < std::size(Appearance::kScaleIds); ++i) {
            if (ImGui::RadioButton(Appearance::kScaleLabels[i], prefs.ui_scale == Appearance::kScaleIds[i])) {
                prefs.ui_scale = Appearance::kScaleIds[i];
                changed = true;
            }
        }
        ImGui::SeparatorText("Densidad");
        if (ImGui::RadioButton("Modo Escritorio (compacto)", prefs.density == "desktop")) {
            prefs.density = "desktop";
            changed = true;
        }
        if (ImGui::RadioButton("Modo Táctil (botones y filas más altos)", prefs.density == "touch")) {
            prefs.density = "touch";
            changed = true;
        }
        ImGui::Spacing();
        if (ImGui::Button("Restablecer (Teatro Oscuro · 100 % · Escritorio)")) {
            prefs.theme = "suite";
            prefs.ui_scale = "standard";
            prefs.density = "desktop";
            changed = true;
        }
        if (changed) {
            apply_appearance();
            save_prefs_now();
        }
        ImGui::End();
    }

    void save_prefs_now() {
        if (std::string error; !save_local_prefs(prefs, &error)) {
            usb_status = "No se pudo guardar la configuración: " + error;
            usb_status_error = true;
        }
    }

    // La red inicial (config_red_default.json o broadcast al Universo 1) la aplica Engine::start().
    Impl(Engine& e, GuiOptions o) : engine(e), options(std::move(o)), mode(options.mode), editor(e) {
        prefs = load_local_prefs();
        if (std::string error; !shortcuts.load_or_create(core::default_shortcuts_path(), &error) && !error.empty()) {
            history.push_back({"Atajos de teclado: " + error + " (se usan los valores de fábrica)", HistoryEntry::Kind::Error});
        }
        apply_network_prefs();
        sacn_universes_edit = prefs.sacn_universes;
        apply_usb_prefs(true);
        engine.midi_mapper().set_bindings(prefs.midi_bindings);
        midi_saved_revision = engine.midi_mapper().revision();
        if (!prefs.midi_device.empty()) connect_midi(prefs.midi_device);
        engine.set_midi_page(prefs.midi_page, prefs.midi_page_size);
        if (!prefs.midi_out_device.empty()) connect_midi_output(prefs.midi_out_device);
        // Sin --simple / --pro en la línea de comandos manda la preferencia del equipo (p. ej. escuelas: Simple).
        if (!options.mode_explicit) mode = prefs.start_simple ? Mode::Simple : Mode::Pro;
    }

    // Solo al inicio del frame: `snap` no debe reemplazarse mientras se dibuja, porque los paneles lo
    // recorren por referencia y las acciones (clic, GO, faders) se disparan en mitad de esos bucles.
    void refresh() {
        if (current_show != remote_show_name) { // cabecera de CueDMX Remote
            remote_show_name = current_show;
            engine.set_show_name(current_show);
        }
        const auto now = clock::now();
        if (now < next_snapshot) return;
        snap = take_snapshot(engine, preview_cue_num);
        next_snapshot = now + kSnapshotInterval;
        if (pending_exec_page > 0) {
            exec_page_active = pending_exec_page;
            exec_block_active = pending_exec_block > 0 ? pending_exec_block : 1;
            pending_exec_page = pending_exec_block = 0;
        }
    }

    // Fuerza una copia nueva en el próximo frame (tras ejecutar una acción).
    void invalidate() noexcept { next_snapshot = {}; }

    void submit(const std::string& line) {
        if (line.empty()) return;
        // Preview es solo de la GUI (fantasma en planta y hoja); GO / Goto / Back lo desactivan.
        if (const auto pv = core::parse_command(line); pv.ok) {
            using K = core::Command::Kind;
            if (pv.command.kind == K::PreviewCue) {
                const bool exists = !pv.command.flag || std::any_of(snap.cues.begin(), snap.cues.end(), [&](const CueView& c) {
                                        return core::same_cue_number(c.number, pv.command.number);
                                    });
                preview_cue_num = pv.command.flag && exists ? std::optional<float>(pv.command.number) : std::nullopt;
                const std::string text = !exists ? "Error: Cue " + format_cue(pv.command.number) + " no existe"
                                         : pv.command.flag ? "Preview Cue " + format_cue(pv.command.number) : "Preview Off";
                history.push_back({line, HistoryEntry::Kind::Command});
                history.push_back({text, exists ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
                simple_status = text;
                simple_status_ok = exists;
                invalidate();
                return;
            }
            if (pv.command.kind == K::Go || pv.command.kind == K::GotoCue || pv.command.kind == K::Back) preview_cue_num.reset();
        }
        // Record Cue sobre un cue existente sin modo explícito: preguntar Overwrite / Merge (estilo consola profesional).
        if (const auto parsed = core::parse_command(line);
            parsed.ok && parsed.command.kind == core::Command::Kind::RecordCue &&
            parsed.command.store_mode == core::StoreMode::Ask) {
            const float number = parsed.command.number;
            // El cue se graba en el ejecutor seleccionado, no necesariamente en la cuelist principal.
            if (engine.with_state([&](Engine::State& st) { return st.executors.cuelist(st.executors.selected())->find(number) != nullptr; })) {
                store_number = number;
                store_fade = parsed.command.fade;
                store_delay = parsed.command.delay;
                store_cue_only = parsed.command.cue_only || prefer_cue_only ||
                                 !engine.with_state([](Engine::State& st) { return st.executors.tracking(st.executors.selected()); });
                open_store = true;
                return;
            }
        }
        command_history.push_back(line);
        history_pos = -1;
        history.push_back({line, HistoryEntry::Kind::Command});
        std::string lower = line;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == "exit" || lower == "quit") {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
            return;
        }
        const auto result = engine.execute(line);
        if (const auto parsed = core::parse_command(line);
            result.ok && parsed.ok &&
            (parsed.command.kind == core::Command::Kind::SaveShow || parsed.command.kind == core::Command::Kind::LoadShow)) {
            current_show = parsed.command.name.empty() ? "show" : parsed.command.name;
            if (parsed.command.kind == core::Command::Kind::LoadShow) node_edits_loaded = false; // red del show
        }
        if (!result.text.empty()) {
            history.push_back({result.text, result.ok ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
        }
        if (history.size() > 500) history.erase(history.begin(), history.begin() + 100);
        scroll_history = true;
        invalidate();
    }

    // Ejecuta un comando generado por la interfaz y lo registra en el historial.
    void run(const std::string& line) { submit(line); }

    // --------------------------------------------------------------- menú y diálogos

    // Barra de vistas: clic = restaurar la disposición de ventanas guardada; clic derecho = renombrar, color,
    // guardar la disposición actual o borrar; [ + ] guarda la disposición actual en una vista nueva. Lista dinámica: con más de
    // kViewsPerPage vistas se pagina con < >.
    static constexpr std::size_t kViewsPerPage = 5; // botones visibles a la vez (V1-V5, V6-V10...)
    std::size_t view_page = 0; // índice de la primera vista visible

    static constexpr float kViewButtonPadY = 1.0f;

    void draw_view_bar(float avail_width) {
        const ImGuiStyle& style = ImGui::GetStyle();
        const auto& views = snap.settings.views;
        if (view_page >= views.size()) view_page = views.empty() ? 0 : (views.size() - 1) / kViewsPerPage * kViewsPerPage;
        const bool paged = views.size() > kViewsPerPage;
        // Todos los botones de la barra (< V1..V5 > [ + ]) comparten altura, padding y línea base.
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(style.FramePadding.x, kViewButtonPadY));
        // Ancho máximo por botón: el hueco menos flechas y [ + ], repartido entre las vistas visibles.
        const float arrows_w = paged ? 2.0f * (ImGui::CalcTextSize("<").x + style.FramePadding.x * 2.0f + 2.0f) : 0.0f;
        const float plus_w = ImGui::CalcTextSize("+").x + style.FramePadding.x * 2.0f + 2.0f;
        const float button_max = std::max(30.0f, (avail_width - arrows_w - plus_w - 12.0f) / static_cast<float>(kViewsPerPage) - 2.0f);
        if (paged) {
            ImGui::BeginDisabled(view_page == 0);
            if (ImGui::Button("<##views")) view_page -= kViewsPerPage;
            ImGui::EndDisabled();
            ImGui::SameLine(0, 2);
        }
        const std::size_t last = std::min(views.size(), view_page + kViewsPerPage);
        for (std::size_t i = view_page; i < last; ++i) {
            const core::SavedView& view = views[i];
            const bool active = active_view == static_cast<int>(i);
            const ImVec4 accent = view.color != 0 ? rgba_to_vec(view.color) : ImVec4(0.30f, 0.36f, 0.48f, 1.0f);
            ImGui::PushID(static_cast<int>(i));
            ImGui::PushStyleColor(ImGuiCol_Button, active ? kAccent : ImVec4(accent.x * 0.55f, accent.y * 0.55f, accent.z * 0.55f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(0.05f, 0.05f, 0.05f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            std::string label = view.name.empty() ? "V" + std::to_string(i + 1) : view.name;
            // Recorta por ancho en píxeles (sin partir caracteres UTF-8).
            const float text_max = button_max - style.FramePadding.x * 2.0f;
            if (ImGui::CalcTextSize(label.c_str()).x > text_max) {
                while (!label.empty() && ImGui::CalcTextSize((label + "…").c_str()).x > text_max) {
                    do { label.pop_back(); } while (!label.empty() && (static_cast<unsigned char>(label.back()) & 0xC0) == 0x80);
                }
                label += "…";
            }
            if (ImGui::Button((label + "##view").c_str())) pending_view = static_cast<int>(i);
            if (view.color != 0 && !active) { // filete inferior con el color de acento
                const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(min.x, max.y - 2), max, ImGui::GetColorU32(accent));
            }
            ImGui::PopStyleColor(2);
            ImGui::SetItemTooltip("Vista %zu · %s · clic: restaurar · clic derecho: opciones", i + 1, view.name.c_str());
            // La zona de vistas es un hijo con WindowPadding 0 y los popups heredan ese estilo: se restaura el relleno normal
            // para que el texto y la flecha del submenú no queden pegados al borde (el ancho lo calcula Dear ImGui).
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
            ImGui::SetNextWindowSizeConstraints(ImVec2(240.0f * ImGui::GetStyle().FontScaleMain, 0.0f), ImVec2(350.0f * ImGui::GetStyle().FontScaleMain, 800.0f));
            const bool view_menu_open = ImGui::BeginPopupContextItem("view_menu");
            ImGui::PopStyleVar();
            if (view_menu_open) {
                ImGui::TextDisabled("Vista %zu · %s", i + 1, view.name.c_str());
                if (ImGui::MenuItem("Renombrar Vista...")) begin_pool_rename("@view " + std::to_string(i), view.name);
                if (const auto color = color_choice_menu(view.color)) {
                    engine.with_state([&](Engine::State& st) {
                        if (i < st.settings.views.size()) st.settings.views[i].color = *color;
                    });
                    engine.mark_dirty();
                    invalidate();
                }
                if (ImGui::MenuItem("Guardar Disposición Actual")) save_view(i);
                if (ImGui::MenuItem("Borrar Vista")) {
                    engine.with_state([&](Engine::State& st) {
                        if (i < st.settings.views.size()) st.settings.views.erase(st.settings.views.begin() + static_cast<std::ptrdiff_t>(i));
                    });
                    if (active_view == static_cast<int>(i)) active_view = -1;
                    else if (active_view > static_cast<int>(i)) --active_view;
                    engine.mark_dirty();
                    invalidate();
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
            ImGui::SameLine(0, 2);
        }
        if (paged) {
            ImGui::BeginDisabled(last >= views.size());
            if (ImGui::Button(">##views")) view_page += kViewsPerPage;
            ImGui::EndDisabled();
            ImGui::SameLine(0, 2);
        }
        ImGui::BeginDisabled(views.size() >= core::kMaxViews);
        if (ImGui::Button("+")) save_view(views.size());
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Guardar la disposición actual de ventanas en una vista nueva");
        ImGui::PopStyleVar();
    }

    // Guarda la disposición actual (ajustes de ventanas de Dear ImGui + paneles abiertos) en la vista `slot`
    // (una nueva si es el final de la lista; conserva nombre y color de una existente).
    void save_view(std::size_t slot) {
        size_t size = 0;
        const char* ini = ImGui::SaveIniSettingsToMemory(&size);
        if (!ini || size == 0 || size > core::kMaxViewIniSize || slot >= core::kMaxViews) return;
        core::SavedView view;
        view.ini.assign(ini, size);
        for (const auto& panel : pro_panels()) {
            if (*panel.open) view.open_panels.emplace_back(panel.label);
        }
        engine.with_state([&](Engine::State& st) {
            auto& views = st.settings.views;
            if (slot < views.size()) {
                view.name = views[slot].name;
                view.color = views[slot].color;
                views[slot] = std::move(view);
            } else {
                view.name = "Vista " + std::to_string(views.size() + 1);
                views.push_back(std::move(view));
                slot = views.size() - 1;
            }
        });
        active_view = static_cast<int>(slot);
        view_page = slot / kViewsPerPage * kViewsPerPage;
        engine.mark_dirty();
        invalidate();
    }

    // Restaura la vista pendiente: ajustes de ventana (posición, tamaño, docking) y paneles abiertos.
    void apply_pending_view() {
        const int slot = std::exchange(pending_view, -1);
        if (slot < 0 || static_cast<std::size_t>(slot) >= snap.settings.views.size()) return;
        const core::SavedView& view = snap.settings.views[static_cast<std::size_t>(slot)];
        if (view.empty()) return;
        ImGui::LoadIniSettingsFromMemory(view.ini.c_str(), view.ini.size());
        for (const auto& panel : pro_panels()) {
            *panel.open = std::find(view.open_panels.begin(), view.open_panels.end(), panel.label) != view.open_panels.end();
        }
        active_view = slot;
    }

    void draw_menu() {
        if (!ImGui::BeginMainMenuBar()) return;
        if (ImGui::BeginMenu("Show")) {
            if (ImGui::MenuItem("Show nuevo...")) open_new_show = true;
            if (ImGui::MenuItem("Guardar show...", "Ctrl+S")) open_save = true;
            if (ImGui::MenuItem("Cargar show...", "Ctrl+O")) open_load = true;
            ImGui::Separator();
            if (ImGui::MenuItem("Salir")) glfwSetWindowShouldClose(window, GLFW_TRUE);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Configuración")) {
            if (ImGui::MenuItem("Red y Nodos...", nullptr, false, mode == Mode::Pro)) {
                show_network = true;
                node_edits_loaded = false;
            }
            if (ImGui::MenuItem("Entradas Físicas (MIDI)...", nullptr, false, mode == Mode::Pro)) {
                show_midi = true;
                midi_devices = io::MidiInput::get_input_devices();
            }
            if (ImGui::MenuItem("Cambiar PIN de Seguridad...")) {
                current_pin.clear();
                new_pin.clear();
                new_pin_repeat.clear();
                pin_status.clear();
                open_change_pin = true;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Atajos de Teclado...")) show_shortcuts = true;
            if (ImGui::MenuItem("Preferencias Generales...")) open_preferences = true;
            if (ImGui::MenuItem("Apariencia...")) show_appearance = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Vista")) {
            if (ImGui::MenuItem("Modo Avanzado", "F1 (PIN)", mode == Mode::Pro)) request_pro();
            if (ImGui::MenuItem("Modo Simple", "F2", mode == Mode::Simple)) mode = Mode::Simple;
            ImGui::Separator();
            ImGui::MenuItem("Control Master / DBO", nullptr, &show_control_master);
            if (ImGui::BeginMenu("Ventanas")) {
                const bool pro = mode == Mode::Pro;
                const auto panels = pro_panels();
                for (std::size_t i = 0; i < panels.size(); ++i) {
                    if (i == kMainPanelCount) ImGui::Separator();
                    ImGui::MenuItem(panels[i].label, nullptr, panels[i].open, pro);
                }
                ImGui::Separator();
                // Disponible en ambos modos: pensado para una pantalla secundaria.
                ImGui::MenuItem("Monitor de Cuelist (Ventana Flotante)", "F3", &show_cue_monitor);
                ImGui::MenuItem("Libreto y Notas", nullptr, &show_script);
                ImGui::Separator();
                if (ImGui::MenuItem("Colores de Ventana...", nullptr, false, pro)) show_theme_editor = true;
                if (ImGui::MenuItem("Restablecer Layout por Defecto", nullptr, false, pro)) open_default_panels();
                ImGui::Separator();
                if (ImGui::MenuItem("Cerrar Todas las Ventanas")) close_all_panels();
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Ayuda")) {
            if (ImGui::MenuItem("Manual de Usuario", nullptr, show_manual)) show_manual = !show_manual;
            ImGui::Separator();
            if (ImGui::MenuItem("Acerca de CueDMX...")) {
                show_license_text = false;
                show_about = true;
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Herramientas", mode == Mode::Pro)) {
            if (ImGui::MenuItem("Editor de Luminarias", "Ctrl+E")) editor.open();
            if (ImGui::MenuItem("Asignación de Luces (Parcheo)", "Ctrl+P")) show_patch_manager = true;
            if (ImGui::MenuItem("Conversor de Librerías...")) show_converter = true;
            ImGui::EndMenu();
        }

        // Estado de red (una vez por segundo) antes de dibujar los indicadores de la barra.
        // Una vez por segundo: ¿avanza el hilo de 40 Hz? y primer nodo activo (IP de emisión).
        const double now = ImGui::GetTime();
        if (now - net_status_time > 1.0) {
            net_status_time = now;
            const auto nodes = engine.artnet_nodes();
            const auto it = std::find_if(nodes.begin(), nodes.end(), [](const auto& n) { return n.enabled; });
            net_status = it == nodes.end() ? std::string() : it->ip;
            const uint64_t ticks = engine.stats().ticker.ticks;
            engine_alive = ticks != last_ticks && !net_status.empty();
            last_ticks = ticks;
        }
        if (mode == Mode::Pro) {
            draw_menu_pro_layout();
        } else {
            // "CueDMX - [show *]", estado del motor e IP de emisión. El resto de la red: Configuración > Red y Nodos.
            const bool dirty = engine.dirty();
            std::string title = show_title();
            if (title.size() > 32) title = title.substr(0, 30) + "...";
            ImGui::Separator();
            if (icon_texture) {
                // Isotipo centrado en la línea de texto de la barra (el texto va desplazado por el relleno de los menús).
                const float h = ImGui::GetFontSize() * 1.15f;
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float top = p.y + text_base_offset() + (ImGui::GetTextLineHeight() - h) * 0.5f;
                ImGui::GetWindowDrawList()->AddImage(ImTextureRef(static_cast<ImTextureID>(icon_texture)), ImVec2(p.x, top),
                                                     ImVec2(p.x + h, top + h));
                ImGui::Dummy(ImVec2(h, ImGui::GetTextLineHeight()));
                ImGui::SameLine(0, 6);
            }
            ImGui::TextColored(kAccent, "CueDMX %s - [%s%s]", kVersion, title.c_str(), dirty ? " *" : "");
            ImGui::SetItemTooltip("%s%s", current_show.empty() ? "Show sin guardar" : core::showfile_path(current_show).c_str(),
                                  dirty ? "\nHay cambios sin guardar (Ctrl+S)" : "");
            draw_blind_badge();
            draw_menu_simple_status();
        }
        ImGui::EndMainMenuBar();
    }

    // Desplazamiento vertical con el que se dibujará el texto de la línea actual (en la barra de menús, el relleno
    // de los menús); los dibujos propios lo usan para quedar centrados con el texto vecino.
    static float text_base_offset() { return ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset; }

    // Indicador de transmisión, idéntico en ambos modos: LED + "DMX ON" en verde o "DMX OFF" en rojo.
    [[nodiscard]] const char* dmx_status_text() const { return engine_alive ? "DMX ON" : "DMX OFF"; }

    static constexpr float kDmxHaloScale = 2.6f; // el halo llega a 1.6 r a la derecha del centro (centro a r del borde)
    static constexpr float kDmxTextGap = 7.0f;   // px limpios entre el borde del halo y la «D» (igual en Simple y Pro)

    [[nodiscard]] float dmx_status_width() const {
        return ImGui::GetFontSize() * kDmxHaloScale * 0.4f + kDmxTextGap + ImGui::CalcTextSize(dmx_status_text()).x;
    }

    void draw_dmx_status() {
        const ImVec4 color = engine_alive ? kDmxOn : kDmxOff;
        const float r = ImGui::GetFontSize() * 0.4f; // diámetro ~ altura de las mayúsculas
        const float line = ImGui::GetTextLineHeight();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        // Centro anclado a la mitad exacta de la barra (coordenadas de pantalla de la ventana de menús).
        const ImVec2 center(p.x + r, ImGui::GetWindowPos().y + ImGui::GetWindowHeight() * 0.5f);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (engine_alive) dl->AddCircleFilled(center, r * 1.6f, ImGui::GetColorU32(ImVec4(color.x, color.y, color.z, 0.18f)), 24);
        dl->AddCircleFilled(center, r, ImGui::GetColorU32(color), 24);
        ImGui::Dummy(ImVec2(r * kDmxHaloScale, line));
        ImGui::SameLine(0, kDmxTextGap);
        ImGui::TextColored(color, "%s", dmx_status_text());
        if (engine_alive) {
            if (ImGui::BeginItemTooltip()) {
                ImGui::TextUnformatted("Motor DMX transmitiendo a 40 Hz");
                ImGui::Text("IP de emisión Art-Net: %s", net_status.c_str());
                if (!remote_url.empty()) ImGui::Text("CueDMX Remote (Web): %s (Control desde tablet/móvil)", remote_url.c_str());
                ImGui::EndTooltip();
            }
        } else {
            ImGui::SetItemTooltip("Sin transmisión DMX: el motor está detenido o no hay ningún nodo activo\n"
                                  "(Configuración > Red y Nodos, en Modo Pro)");
        }
    }

    // Candado dibujado (la fuente no trae el glifo) en un cuadro de alto `h` desde `min`.
    static void draw_lock(ImDrawList* dl, ImVec2 min, float h, ImU32 color) {
        const float w = h * 0.7f;
        dl->AddRectFilled(ImVec2(min.x, min.y + h * 0.45f), ImVec2(min.x + w, min.y + h), color, 2.0f);
        dl->PathArcTo(ImVec2(min.x + w * 0.5f, min.y + h * 0.45f), w * 0.32f, IM_PI, IM_PI * 2.0f, 12);
        dl->PathStroke(color, 0, std::max(1.5f, h * 0.12f));
    }

    // Modo Simple: solo estado de salida, acceso remoto y el paso al Modo Pro (sin IPs de nodos ni datos de Art-Net).
    // Badge ámbar en la barra de título mientras Blind está activo.
    void draw_blind_badge() {
        if (!snap.blind) return;
        ImGui::SameLine(0, 12.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, kBlindWarning);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kBlindWarning);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, kBlindWarning);
        ImGui::SmallButton("MODO BLIND");
        ImGui::PopStyleColor(4);
        ImGui::SetItemTooltip("Blind: el programador no sale al escenario");
    }

    void draw_menu_simple_status() {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float spacing = style.ItemSpacing.x;
        const std::string remote = remote_url.empty() ? std::string() : "Acceso Remoto: " + remote_url;
        const char* pro_label = "     Modo Pro"; // espacio a la izquierda para el candado
        const float button_w = ImGui::CalcTextSize(pro_label).x + style.FramePadding.x * 2.0f;
        const char* script_label = "Libreto";
        const float script_w = ImGui::CalcTextSize(script_label).x + style.FramePadding.x * 2.0f + spacing * 3.0f;
        float width = dmx_status_width() + spacing * 3.0f + button_w + script_w;
        const float remote_w = remote.empty() ? 0.0f : ImGui::CalcTextSize(remote.c_str()).x + spacing * 3.0f;
        ImGui::SameLine();
        const float avail = ImGui::GetContentRegionAvail().x - spacing;
        const bool show_remote = !remote.empty() && width + remote_w <= avail;
        if (show_remote) width += remote_w;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, avail - width));
        draw_dmx_status();
        if (show_remote) {
            ImGui::SameLine(0, spacing * 3.0f);
            ImGui::TextColored(kDim, "%s", remote.c_str());
            ImGui::SetItemTooltip("CueDMX Remote: abre esta dirección en un celular o tablet de la misma red");
        }
        ImGui::SameLine(0, spacing * 3.0f);
        if (ImGui::SmallButton(script_label)) show_script = !show_script;
        ImGui::SetItemTooltip("Libreto y notas: libreto de la obra con llamadas [cue X] y nota técnica del cue activo");
        ImGui::SameLine(0, spacing * 3.0f);
        if (ImGui::SmallButton(pro_label)) request_pro();
        const ImVec2 min = ImGui::GetItemRectMin();
        const float h = ImGui::GetItemRectSize().y * 0.7f;
        draw_lock(ImGui::GetWindowDrawList(), ImVec2(min.x + style.FramePadding.x, min.y + (ImGui::GetItemRectSize().y - h) * 0.5f), h,
                  ImGui::GetColorU32(kAccent));
        ImGui::SetItemTooltip("Pasar al Modo Pro (pide el PIN docente) · F1");
    }

    // Aplica el Grand Master (0..1) y conmuta el Blackout; compartido por la barra superior y la ventana Control Master.
    void set_grand_master_level(float v) {
        engine.with_state([&](Engine::State& st) { st.executors.set_grand_master(v); });
        invalidate();
    }

    static constexpr float kMenuGmSliderWidth = 75.0f;
    static constexpr float kMenuBlockSpacing = 6.0f;      // ItemSpacing.x del bloque derecho

    // Ancho del bloque derecho fijo de la barra Pro: [ DMX ] [ GM slider ] [ BO ] [ isotipo ].
    [[nodiscard]] float menu_right_block_width() const {
        const float spacing = kMenuBlockSpacing;
        const float gm_w = ImGui::CalcTextSize("GM").x + spacing + kMenuGmSliderWidth;
        const float bo_w = ImGui::CalcTextSize(" BO ").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float logo_w = icon_texture ? ImGui::GetFontSize() * 1.15f : 0.0f;
        return dmx_status_width() + gm_w + bo_w + logo_w + spacing * (logo_w > 0.0f ? 4.0f : 3.0f);
    }

    // Barra Pro en 3 zonas: menús a la izquierda, bloque Master fijo anclado a la derecha (siempre visible) y, entre
    // ambos, las vistas acotadas a 5 botones por página con < >.
    void draw_menu_pro_layout() {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float spacing = style.ItemSpacing.x;
        const float padding = style.WindowPadding.x + spacing;
        const char* simple_label = "Modo Simple (F2)";
        const float simple_w = ImGui::CalcTextSize(simple_label).x + style.FramePadding.x * 2.0f + spacing;
        const float block_w = menu_right_block_width() + simple_w;
        const float pos_x = ImGui::GetWindowWidth() - block_w - padding;
        draw_blind_badge();
        const float left_end = ImGui::GetCursorPosX();

        // Zona central: recortada al hueco entre los menús y el bloque derecho.
        const float central_w = pos_x - left_end - spacing;
        if (central_w > 40.0f) {
            ImGui::SameLine();
            ImGui::Separator();
            ImGui::SameLine();
            // Contenedor delimitado: sin barras de desplazamiento; lo que no cabe se recorta, nunca empuja el bloque derecho.
            const float zone_h = ImGui::GetFrameHeight();
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
            if (ImGui::BeginChild("##views_zone", ImVec2(central_w - spacing * 2.0f, zone_h), ImGuiChildFlags_None,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
                                      ImGuiWindowFlags_NoSavedSettings)) {
                ImGui::SetCursorPosY(std::max(0.0f, (zone_h - (ImGui::GetFontSize() + kViewButtonPadY * 2.0f)) * 0.5f));
                draw_view_bar(central_w - spacing * 2.0f);
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
        }

        // Zona derecha: anclaje rígido. Widgets más bajos (padding Y 1) y centrados respecto a la altura de la barra.
        const float menu_h = ImGui::GetWindowHeight();
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(pos_x, left_end));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kMenuBlockSpacing, 0.0f));
        ImGui::SetCursorPosY((menu_h - ImGui::GetFrameHeight()) * 0.5f); // centrado vertical exacto
        ImGui::AlignTextToFramePadding();
        draw_dmx_status();
        ImGui::SameLine(0, spacing);
        draw_menu_masters();
        if (icon_texture) {
            ImGui::SameLine(0, spacing);
            const float h = ImGui::GetFontSize() * 1.15f;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float top = ImGui::GetWindowPos().y + (ImGui::GetWindowHeight() - h) * 0.5f;
            ImGui::GetWindowDrawList()->AddImage(ImTextureRef(static_cast<ImTextureID>(icon_texture)), ImVec2(p.x, top),
                                                 ImVec2(p.x + h, top + h));
            ImGui::Dummy(ImVec2(h, ImGui::GetTextLineHeight()));
            ImGui::SetItemTooltip("CueDMX %s - [%s%s]\n%s", kVersion, show_title().c_str(), engine.dirty() ? " *" : "",
                                  current_show.empty() ? "Show sin guardar" : core::showfile_path(current_show).c_str());
        }
        // Extremo derecho, simétrico a «Modo Pro» de la vista Simple; conserva motor y salida DMX.
        ImGui::SameLine(0, spacing);
        if (ImGui::SmallButton(simple_label)) mode = Mode::Simple;
        ImGui::SetItemTooltip("Pasar al Modo Simple · F2");
        ImGui::PopStyleVar();
    }

    // Conversor universal de librerías: importa un archivo o carpeta (CueDMX, GDTF, MA2, QLC+, Freestyler) a la librería
    // de CueDMX o lo exporta a cualquiera de los 5 formatos.
    void draw_converter() {
        if (!show_converter) return;
        ImGui::SetNextWindowSize(ImVec2(em(560), em(420)), ImGuiCond_Appearing);
        dialog_size_limits(520);
        if (!ImGui::Begin("Conversor de Librerías", &show_converter)) {
            ImGui::End();
            return;
        }
        converter_panel.draw();
        ImGui::End();
    }

    // Línea de nota con llamadas «[cue X]» como badges ámbar (#E5A93C): clic = saltar a ese cue del ejecutor activo (Go Cue X).
    // Devuelve true si la línea tenía llamadas (y ya se dibujó); si no, no dibuja nada.
    bool draw_note_links(const std::string& line, const ImVec4& text_color, const char* id) {
        return draw_cue_line(line, text_color, id, [&](float cue) { run("Go Cue " + format_cue(cue)); }, CueLineOptions{.wrap = false});
    }

    // Ventana «CueDMX — Libreto y Notas» (script_window.cpp): libreto con llamadas [cue X] y notas técnicas del cue activo.
    void draw_script_window() {
        if (!show_script) return;
        ScriptWindowInput in;
        in.script = snap.settings.script;
        in.active_cue = snap.current ? snap.current : snap.next;
        in.active_name = snap.current ? snap.current_name : snap.next_name;
        in.active_prompt = snap.current ? snap.current_prompt : snap.next_prompt;
        in.title = current_show.empty() ? "Libreto" : current_show;
        in.cues.reserve(snap.cues.size());
        for (const auto& c : snap.cues) in.cues.push_back({c.number, c.name, c.prompt_text});
        ScriptWindowActions act;
        act.jump = [&](float cue) { run("Go Cue " + format_cue(cue)); };
        act.set_script = [&](const core::ShowScript& script) {
            engine.with_state([&](Engine::State& st) {
                st.settings.script = script;
                st.settings.script.script_text = core::clamp_note(st.settings.script.script_text, core::kMaxShowNotesLength);
                st.settings.script.font_scale = core::clamp_font_scale(st.settings.script.font_scale);
            });
            engine.mark_dirty();
            invalidate();
        };
        act.set_prompt = [&](float cue, const std::string& text) {
            engine.with_state([&](Engine::State& st) {
                if (core::Cuelist* list = st.executors.cuelist(st.executors.selected())) list->set_cue_prompt(cue, text);
            });
            engine.mark_dirty();
            invalidate();
        };
        act.notify = [&](const std::string& text, bool ok) {
            simple_status = text;
            simple_status_ok = ok;
            show_toast(text, !ok);
        };
        script_window.draw(show_script, in, act);
    }

    // Ventana «Control Master / DBO»: fader vertical de Grand Master, BLACKOUT y FLASH GM (100 % mientras se mantiene).
    void draw_control_master() {
        if (!show_control_master) return;
        ImGui::SetNextWindowSize(ImVec2(em(190), em(420)), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Control Master / DBO", &show_control_master)) {
            ImGui::End();
            return;
        }
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const float btn_h = em(48);
        const float fader_h = std::max(em(120), ImGui::GetContentRegionAvail().y - btn_h * 2.0f - ImGui::GetStyle().ItemSpacing.y * 4.0f -
                                                    ImGui::GetTextLineHeight() * 3.0f);
        const float fader_w = std::min(em(90), avail_w * 0.6f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail_w - fader_w) * 0.5f);
        const ImGuiID gm_id = ImGui::GetID("##cm_gm");
        float& gm = float_edits[gm_id];
        if (ImGui::GetActiveID() != gm_id) gm = snap.grand_master * 100.0f;
        if (with_wheel(ImGui::VSliderFloat("##cm_gm", ImVec2(fader_w, fader_h), &gm, 0.0f, 100.0f, "", ImGuiSliderFlags_AlwaysClamp), gm, 0.0f,
                       100.0f)) {
            set_grand_master_level(gm / 100.0f);
        }
        ImGui::SetItemTooltip("Grand Master: arrastra o usa la rueda del ratón");
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.8f);
        char big[24];
        std::snprintf(big, sizeof big, "%.0f%%", gm);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (avail_w - ImGui::CalcTextSize(big).x) * 0.5f));
        ImGui::TextColored(kAccent, "%s", big);
        ImGui::PopFont();
        char dmx[24];
        std::snprintf(dmx, sizeof dmx, "DMX %d", static_cast<int>(std::lround(gm * 2.55f)));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (avail_w - ImGui::CalcTextSize(dmx).x) * 0.5f));
        ImGui::TextColored(kDim, "%s", dmx);

        // BLACKOUT: rojo sobrio apagado; rojo brillante intermitente activo (salida DMX cortada).
        const bool blink = std::fmod(ImGui::GetTime(), 0.6) < 0.3;
        const ImVec4 bo_color = snap.blackout ? (blink ? ImVec4(0.95f, 0.10f, 0.10f, 1.0f) : ImVec4(0.60f, 0.05f, 0.05f, 1.0f))
                                              : ImVec4(0.32f, 0.07f, 0.07f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, bo_color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, snap.blackout ? bo_color : ImVec4(0.45f, 0.10f, 0.10f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.95f, 0.10f, 0.10f, 1.0f));
        if (ImGui::Button("BLACKOUT", ImVec2(avail_w, btn_h))) run(snap.blackout ? "Blackout Off" : "Blackout On");
        ImGui::PopStyleColor(3);
        ImGui::SetItemTooltip("Apagón General (BO): corta toda la intensidad de salida");

        // FLASH GM: 100 % mientras se mantiene pulsado; al soltar vuelve al nivel previo.
        ImGui::Button("FLASH GM", ImVec2(avail_w, btn_h));
        const bool held = ImGui::IsItemActive();
        if (held && flash_gm_prev < 0.0f) {
            flash_gm_prev = snap.grand_master;
            set_grand_master_level(1.0f);
        } else if (!held && flash_gm_prev >= 0.0f) {
            set_grand_master_level(flash_gm_prev);
            flash_gm_prev = -1.0f;
        }
        ImGui::SetItemTooltip("Mantén pulsado: Grand Master al 100 %%; al soltar vuelve al nivel anterior");
        ImGui::End();
    }

    void draw_menu_masters() {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("GM");
        ImGui::SameLine();
        // Slider y BO más bajos que la barra (padding Y 1) y centrados: margen simétrico arriba y abajo.
        const float full_h = ImGui::GetFrameHeight();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 1.0f));
        const float dy = (full_h - ImGui::GetFrameHeight()) * 0.5f;
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + dy);
        ImGui::SetNextItemWidth(kMenuGmSliderWidth);
        const ImGuiID gm_id = ImGui::GetID("##gm");
        float& gm = float_edits[gm_id];
        if (ImGui::GetActiveID() != gm_id) gm = snap.grand_master * 100.0f;
        if (with_wheel(ImGui::SliderFloat("##gm", &gm, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp), gm, 0.0f, 100.0f)) {
            set_grand_master_level(gm / 100.0f);
        }
        ImGui::SetItemTooltip("Master General (GM): escala toda la intensidad de salida");
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + dy);
        const bool blink = std::fmod(ImGui::GetTime(), 0.6) < 0.3;
        const ImVec4 bo_color = snap.blackout ? (blink ? kError : ImVec4(0.45f, 0.10f, 0.10f, 1.0f)) : ImVec4(0.22f, 0.24f, 0.28f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, bo_color);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kError);
        if (ImGui::Button(" BO ")) run(snap.blackout ? "Blackout Off" : "Blackout On");
        ImGui::PopStyleColor(2);
        ImGui::SetItemTooltip("Apagón General (Blackout): corta toda la intensidad al instante");
        ImGui::PopStyleVar();
    }

    void handle_shortcuts() {
        const ImGuiIO& io = ImGui::GetIO();
        if (shortcut_capture || custom_capturing) {
            capture_shortcut_key(); // la ventana de Atajos espera una tecla: nada se dispara
            return;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F1)) request_pro(); // desde Simple pide PIN
        if (ImGui::IsKeyPressed(ImGuiKey_F2)) mode = Mode::Simple;
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S)) open_save = true;
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_O)) open_load = true;
        if (mode == Mode::Pro && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_E)) editor.open();
        if (mode == Mode::Pro && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_P)) show_patch_manager = true;
        if (ImGui::IsKeyPressed(ImGuiKey_F3)) show_cue_monitor = !show_cue_monitor;
        handle_action_shortcuts();
    }

    // --------------------------------------------------------------- Atajos de teclado (shortcuts.json)

    struct KeyBinding {
        ImGuiKey key = ImGuiKey_None;
        bool ctrl = false, alt = false, shift = false;
    };

    // Teclas con nombre de Dear ImGui ("S", "Space", "Delete", "Pause", "F5"...) sin ratón, mandos ni modificadores.
    static const std::vector<std::pair<std::string, ImGuiKey>>& key_names() {
        static const std::vector<std::pair<std::string, ImGuiKey>> names = [] {
            std::vector<std::pair<std::string, ImGuiKey>> out;
            for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
                const auto key = static_cast<ImGuiKey>(k);
                if (ImGui::IsMouseKey(key) || ImGui::IsGamepadKey(key)) continue;
                const std::string name = ImGui::GetKeyName(key);
                if (name.empty() || name.find("Ctrl") != std::string::npos || name.find("Shift") != std::string::npos ||
                    name.find("Alt") != std::string::npos || name.find("Super") != std::string::npos || name.find("Reserved") != std::string::npos ||
                    name == "Menu") {
                    continue;
                }
                out.emplace_back(name, key);
            }
            return out;
        }();
        return names;
    }

    static std::string lower_copy(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    // "Ctrl+Shift+F5" -> tecla y modificadores. key == None si el nombre no existe en este teclado.
    static KeyBinding parse_binding(const std::string& text) {
        KeyBinding b;
        std::string rest = text;
        for (bool again = true; again;) {
            again = false;
            const std::string low = lower_copy(rest);
            for (const auto& [prefix, flag] : {std::pair{"ctrl+", &b.ctrl}, std::pair{"alt+", &b.alt}, std::pair{"shift+", &b.shift}}) {
                if (low.rfind(prefix, 0) == 0 && rest.size() > std::strlen(prefix)) {
                    *flag = true;
                    rest.erase(0, std::strlen(prefix));
                    again = true;
                    break;
                }
            }
        }
        const std::string wanted = lower_copy(rest);
        for (const auto& [name, key] : key_names()) {
            if (lower_copy(name) == wanted) {
                b.key = key;
                break;
            }
        }
        return b;
    }

    [[nodiscard]] bool binding_active(core::ShortcutAction action, bool held) const {
        const ImGuiIO& io = ImGui::GetIO();
        for (const std::string& text : shortcuts.keys(action)) {
            const KeyBinding b = parse_binding(text);
            if (b.key == ImGuiKey_None || io.KeyCtrl != b.ctrl || io.KeyAlt != b.alt || io.KeyShift != b.shift) continue;
            if (held ? ImGui::IsKeyDown(b.key) : ImGui::IsKeyPressed(b.key, false)) return true;
        }
        return false;
    }

    [[nodiscard]] std::string shortcut_hint(core::ShortcutAction action) const {
        std::string out;
        for (const std::string& k : shortcuts.keys(action)) out += (out.empty() ? "" : " / ") + k;
        return out;
    }

    // Acciones de teclado globales. Se ignoran con un cuadro de texto activo o un diálogo abierto.
    void handle_action_shortcuts() {
        using A = core::ShortcutAction;
        const ImGuiIO& io = ImGui::GetIO();
        const bool pro = mode == Mode::Pro;
        const bool blocked = io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        // CLEAR dual: toque corto = un paso de Clear (selección -> valores -> todo); 2 s sostenida = Clear All inmediato.
        const auto key_event = clear_key_hold.update(!blocked && binding_active(A::Clear, true) && !(show_simple_cues && simple_cues_focused), io.DeltaTime);
        if (!blocked) {
            if (key_event == core::HoldTracker::Event::Tap) {
                if (select_pending) select_pending = false; // igual que el botón: solo cancela SELEC
                else run(clear_cmd("Clear"));
            } else if (key_event == core::HoldTracker::Event::LongPress) {
                clear_all_now();
            }
        }
        if (blocked) return;
        // Esc solo sale/cierra: SELEC pendiente, Preview, ventana de Cues, Monitor y, por último, deselecciona.
        // Nunca limpia el programador ni dispara nada sobre el escenario.
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (select_pending) select_pending = false;
            else if (preview_cue_num) run("Preview Off");
            else if (show_simple_cues) show_simple_cues = false;
            else if (show_cue_monitor) show_cue_monitor = false;
            else if (!snap.selection.empty()) apply_selection({}, "Deseleccionar");
        }
        if (binding_active(A::MasterGo, false)) run("Go");
        if (binding_active(A::PauseCuelist, false)) run("Pause");
        if (!pro) return;
        if (io.KeyShift && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(ImGuiKey_P, false)) {
            // Shift+P: alterna la previsualización del cue siguiente (el que dispararía GO).
            if (preview_cue_num) {
                run("Preview Off");
            } else if (!snap.cues.empty()) {
                float next = snap.cues.front().number;
                if (snap.current) {
                    for (const auto& c : snap.cues) {
                        if (c.number > *snap.current && !core::same_cue_number(c.number, *snap.current)) {
                            next = c.number;
                            break;
                        }
                    }
                }
                run("Preview Cue " + format_cue(next));
            }
        }
        if (binding_active(A::Store, false)) append_command("Record Cue");
        if (binding_active(A::Update, false)) run(prefer_cue_only ? "Update CueOnly" : "Update");
        if (binding_active(A::BlindToggle, false)) run(snap.blind ? "Blind Off" : "Blind On");
        if (binding_active(A::Highlight, false)) run(snap.highlight ? "Highlight Off" : "Highlight On");
        handle_quick_entry();
    }

    // A+A = At Full · A+<n> = At n · "." = At Zero · C+<n> = paleta de color n · atajos de usuario.
    void handle_quick_entry() {
        using A = core::ShortcutAction;
        const double now = ImGui::GetTime();
        const auto exec = [&](const std::optional<std::string>& line) {
            if (line) run(*line);
        };
        if (binding_active(A::IntensityPrefix, false)) exec(quick_entry.press_intensity_prefix(now));
        if (binding_active(A::ColorPrefix, false)) exec(quick_entry.press_color_prefix(now));
        if (binding_active(A::ZeroCut, false)) exec(quick_entry.press_zero());
        if (quick_entry.active(now) && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt) {
            for (int d = 0; d <= 9; ++d) {
                if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + d), false) ||
                    ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_Keypad0 + d), false)) {
                    exec(quick_entry.press_digit(d, now));
                }
            }
        }
        for (const core::CustomShortcut& c : shortcuts.customs()) {
            const KeyBinding b = parse_binding(c.key);
            const ImGuiIO& io = ImGui::GetIO();
            if (b.key == ImGuiKey_None || io.KeyCtrl != b.ctrl || io.KeyAlt != b.alt || io.KeyShift != b.shift || !ImGui::IsKeyPressed(b.key, false)) continue;
            if (c.kind == core::CustomShortcut::Kind::Native && c.value.rfind("view_", 0) == 0) {
                pending_view = std::atoi(c.value.c_str() + 5) - 1;
            } else if (const std::string line = c.command(); !line.empty()) {
                run(line);
            }
        }
    }

    // Doble pulsación de LIMPIAR (< 0,5 s): pánico, corte inmediato sin fundido de Prog Time.
    bool clear_double_tap() {
        const double now = ImGui::GetTime();
        const bool dbl = now - last_clear_tap_time < 0.5;
        last_clear_tap_time = dbl ? -10.0 : now;
        return dbl;
    }
    std::string clear_cmd(const char* base) { return clear_double_tap() ? std::string(base) + " Now" : std::string(base); }

    void clear_all_now() {
        run(clear_cmd("Clear All"));
        show_toast("CLEAR ALL: selección, programador y patch por defecto", false);
    }

    // Barra de progreso de la pulsación larga sobre el último botón dibujado (LIMPIAR).
    void draw_clear_hold_feedback() {
        const float progress = std::max(clear_key_hold.progress(), clear_mouse_hold.progress());
        if (progress <= 0.0f) return;
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(min, ImVec2(min.x + (max.x - min.x) * progress, max.y), ImGui::GetColorU32(ImVec4(1.0f, 0.75f, 0.2f, 0.55f)), 5.0f);
        dl->AddRect(min, max, ImGui::GetColorU32(ImVec4(1.0f, 0.75f, 0.2f, 1.0f)), 5.0f, 0, 2.0f);
        const char* text = progress >= 1.0f ? "CLEAR ALL" : "Mantener: CLEAR ALL";
        const ImVec2 size = ImGui::CalcTextSize(text);
        dl->AddText(ImVec2(min.x + ((max.x - min.x) - size.x) * 0.5f, max.y - size.y - 3.0f), ImGui::GetColorU32(ImVec4(1, 1, 1, 1)), text);
    }

    // Espera una tecla para la acción en reasignación. Escape cancela; las teclas reservadas se rechazan.
    void capture_shortcut_key() {
        const ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            shortcut_capture.reset();
            custom_capturing = false;
            return;
        }
        for (const auto& [name, key] : key_names()) {
            if (!ImGui::IsKeyPressed(key, false)) continue;
            std::string text = std::string(io.KeyCtrl ? "Ctrl+" : "") + (io.KeyAlt ? "Alt+" : "") + (io.KeyShift ? "Shift+" : "") + name;
            const std::string low = lower_copy(text);
            if (name == "F1" || name == "F2" || name == "F3" || low == "ctrl+s" || low == "ctrl+o" || low == "ctrl+e" || low == "ctrl+p" ||
                name == "Enter" || name == "Tab") {
                shortcuts_status = text + " está reservada por el programa";
                shortcuts_status_error = true;
                return;
            }
            if (custom_capturing) { // formulario «Añadir Atajo»
                if (shortcuts.owner_of(text) || shortcuts.custom_index_of(text)) {
                    shortcuts_status = text + " ya está en uso";
                    shortcuts_status_error = true;
                    return;
                }
                custom_key = text;
                custom_capturing = false;
                shortcuts_status.clear();
                return;
            }
            core::ShortcutAction conflict{};
            const auto result = shortcut_capture_add ? shortcuts.add_key(*shortcut_capture, text, &conflict)
                                                     : shortcuts.assign(*shortcut_capture, text, &conflict);
            if (result == core::ShortcutManager::AssignResult::Conflict) {
                shortcuts_status = shortcuts.owner_of(text) ? text + " ya está asignada a «" + core::shortcut_action_label(conflict) + "»"
                                                            : text + " ya está asignada a un atajo de usuario";
                shortcuts_status_error = true;
                return; // sigue esperando otra tecla
            }
            if (result == core::ShortcutManager::AssignResult::Invalid) {
                shortcuts_status = "Tecla no válida (máximo 3 teclas por acción)";
                shortcuts_status_error = true;
            } else {
                save_shortcuts();
                shortcuts_status = std::string(core::shortcut_action_label(*shortcut_capture)) + " = " + shortcut_hint(*shortcut_capture);
                shortcuts_status_error = false;
            }
            shortcut_capture.reset();
            return;
        }
    }

    void save_shortcuts() {
        std::string error;
        if (!shortcuts.save(core::default_shortcuts_path(), &error)) {
            shortcuts_status = "No se pudo guardar shortcuts.json: " + error;
            shortcuts_status_error = true;
        }
    }

    // Formulario «Añadir Atajo»: tecla + (Macro | función nativa | comando CLI libre).
    void draw_custom_shortcut_form() {
        ImGui::Indent();
        ImGui::Text("Tecla: %s", custom_key.empty() ? "(ninguna)" : custom_key.c_str());
        ImGui::SameLine();
        if (ImGui::Button(custom_capturing ? "Pulsa una tecla..." : "Capturar tecla")) {
            custom_capturing = !custom_capturing;
            shortcut_capture.reset();
        }
        ImGui::RadioButton("Macro", &custom_kind, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Función nativa", &custom_kind, 1);
        ImGui::SameLine();
        ImGui::RadioButton("Comando libre", &custom_kind, 2);
        std::string value;
        if (custom_kind == 0) {
            ImGui::SetNextItemWidth(em(120));
            ImGui::InputInt("ID de macro", &custom_macro, 1, 10);
            custom_macro = std::clamp(custom_macro, 1, 9999);
            value = std::to_string(custom_macro);
        } else if (custom_kind == 1) {
            const auto& natives = core::native_shortcut_functions();
            custom_native = std::clamp(custom_native, 0, static_cast<int>(natives.size()) - 1);
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::BeginCombo("Función", natives[static_cast<std::size_t>(custom_native)].label)) {
                for (std::size_t i = 0; i < natives.size(); ++i) {
                    const std::string item = std::string("[") + core::shortcut_category_label(natives[i].category) + "] " + natives[i].label;
                    if (ImGui::Selectable(item.c_str(), static_cast<int>(i) == custom_native)) custom_native = static_cast<int>(i);
                }
                ImGui::EndCombo();
            }
            value = natives[static_cast<std::size_t>(custom_native)].id;
        } else {
            ImGui::SetNextItemWidth(em(320));
            ImGui::InputTextWithHint("Comando", "Fixture 1 Thru 4 @ 30", custom_text, sizeof custom_text);
            value = custom_text;
        }
        ImGui::SetNextItemWidth(em(200));
        ImGui::InputTextWithHint("Nombre (opcional)", "Mi atajo", custom_label, sizeof custom_label);
        std::string reason;
        if (custom_kind == 2 && !value.empty()) {
            const auto parsed = core::parse_command(value);
            if (!parsed.ok) reason = "Sintaxis: " + parsed.error;
        }
        ImGui::BeginDisabled(custom_key.empty() || value.empty() || !reason.empty());
        if (ImGui::Button("Guardar atajo", ImVec2(em(140), 0))) {
            const auto kind = custom_kind == 0 ? core::CustomShortcut::Kind::Macro
                              : custom_kind == 1 ? core::CustomShortcut::Kind::Native
                                                 : core::CustomShortcut::Kind::Command;
            if (shortcuts.add_custom(custom_key, kind, value, custom_label) == core::ShortcutManager::AssignResult::Ok) {
                save_shortcuts();
                shortcuts_status = "Atajo " + custom_key + " guardado";
                shortcuts_status_error = false;
                custom_key.clear();
                custom_text[0] = custom_label[0] = '\0';
                custom_form_open = false;
            } else {
                shortcuts_status = "No se pudo añadir el atajo (tecla en uso o datos inválidos)";
                shortcuts_status_error = true;
            }
        }
        ImGui::EndDisabled();
        if (!reason.empty()) ImGui::TextColored(kError, "%s", reason.c_str());
        ImGui::Unindent();
    }

    void draw_shortcuts_window() {
        if (!show_shortcuts) return;
        ImGui::SetNextWindowSize(ImVec2(em(560), em(430)), ImGuiCond_Appearing);
        dialog_size_limits(520);
        if (!ImGui::Begin("Atajos de Teclado", &show_shortcuts)) {
            ImGui::End();
            return;
        }
        if (!show_shortcuts) {
            shortcut_capture.reset();
            custom_capturing = false;
        }
        text_wrapped_colored(kDim, "Clic en «Reasignar» y pulsa la nueva tecla (Escape cancela). «+» añade una tecla secundaria. Se guardan en %s",
                             core::default_shortcuts_path().c_str());
        ImGui::Spacing();
        for (std::size_t cat = 0; cat < core::kShortcutCategoryCount; ++cat) {
            const auto category = static_cast<core::ShortcutCategory>(cat);
            ImGui::SeparatorText(core::shortcut_category_label(category));
            if (!ImGui::BeginTable(("shortcut_table" + std::to_string(cat)).c_str(), 3,
                                   ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                continue;
            }
            ImGui::TableSetupColumn("Acción", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("Teclas", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("##edit", ImGuiTableColumnFlags_WidthFixed, em(210));
            for (std::size_t i = 0; i < core::kShortcutActionCount; ++i) {
                const auto action = static_cast<core::ShortcutAction>(i);
                if (core::shortcut_action_category(action) != category) continue;
                const bool waiting = shortcut_capture == action;
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(core::shortcut_action_label(action));
                ImGui::TableNextColumn();
                if (waiting) {
                    ImGui::TextColored(kAccent, "Pulsa una tecla...");
                } else {
                    const auto keys = shortcuts.keys(action); // copia: remove_key modifica la lista
                    for (std::size_t k = 0; k < keys.size(); ++k) {
                        if (k) ImGui::SameLine();
                        ImGui::PushID(static_cast<int>(k));
                        const std::string chip = "[" + keys[k] + "]";
                        ImGui::TextUnformatted(chip.c_str());
                        if (keys.size() > 1) {
                            if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                                shortcuts.remove_key(action, keys[k]);
                                save_shortcuts();
                            }
                            ImGui::SetItemTooltip("Clic derecho: quitar esta tecla");
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::TableNextColumn();
                if (ImGui::Button(waiting && !shortcut_capture_add ? "Cancelar" : "Reasignar", ImVec2(em(90), 0))) {
                    shortcut_capture = waiting && !shortcut_capture_add ? std::nullopt : std::optional(action);
                    shortcut_capture_add = false;
                    custom_capturing = false;
                    shortcuts_status.clear();
                }
                ImGui::SameLine();
                if (ImGui::Button(waiting && shortcut_capture_add ? "Cancelar" : "+", ImVec2(em(waiting && shortcut_capture_add ? 90.0f : 34.0f), 0))) {
                    shortcut_capture = waiting && shortcut_capture_add ? std::nullopt : std::optional(action);
                    shortcut_capture_add = true;
                    custom_capturing = false;
                    shortcuts_status.clear();
                }
                ImGui::SetItemTooltip("Añadir una tecla secundaria");
                ImGui::PopID();
            }
            // Atajos de usuario de esta categoría.
            for (std::size_t i = 0; i < shortcuts.customs().size(); ++i) {
                const core::CustomShortcut& c = shortcuts.customs()[i];
                if (c.category() != category) continue;
                ImGui::PushID(static_cast<int>(1000 + i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const std::string what = c.kind == core::CustomShortcut::Kind::Native && core::find_native_shortcut(c.value)
                                             ? core::find_native_shortcut(c.value)->label
                                             : c.kind == core::CustomShortcut::Kind::Macro ? "Macro " + c.value : c.value;
                ImGui::TextUnformatted((c.label.empty() ? what : c.label + " · " + what).c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(("[" + c.key + "]").c_str());
                ImGui::TableNextColumn();
                if (ImGui::Button("Quitar", ImVec2(em(90), 0))) {
                    shortcuts.remove_custom(i);
                    save_shortcuts();
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        if (ImGui::Button(custom_form_open ? "Cerrar formulario" : "+ Añadir Atajo", ImVec2(em(200), 0))) {
            custom_form_open = !custom_form_open;
            custom_capturing = false;
        }
        if (custom_form_open) draw_custom_shortcut_form();
        if (!shortcuts_status.empty()) ImGui::TextColored(shortcuts_status_error ? kError : kGo, "%s", shortcuts_status.c_str());
        ImGui::Spacing();
        text_wrapped_colored(kDim, "CLEAR (Supr): toque corto = Clear Selección, Clear Activo y Clear Todo en sucesión; mantenida 2 s = Clear All inmediato.");
        ImGui::BeginDisabled(shortcuts.is_default());
        if (ImGui::Button("Restablecer valores de fábrica", ImVec2(em(260), 0))) {
            shortcuts.reset_defaults();
            shortcut_capture.reset();
            save_shortcuts();
            shortcuts_status = "Atajos restablecidos a los valores de fábrica";
            shortcuts_status_error = false;
        }
        ImGui::EndDisabled();
        ImGui::End();
    }

    // --------------------------------------------------------------- SELEC y color de ejecutores

    // Con SELEC en espera: el último item dibujado (grupo o child con todo el ejecutor) es un destino de selección.
    // Sus controles están deshabilitados mientras tanto, así el clic no dispara GO / FLASH / fader.
    void exec_select_target(int exec) {
        if (!select_pending) return;
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(min, max);
        const float blink = std::fmod(ImGui::GetTime(), 0.8) < 0.4 ? 1.0f : 0.45f;
        ImGui::GetWindowDrawList()->AddRect(ImVec2(min.x - 2, min.y - 2), ImVec2(max.x + 2, max.y + 2),
                                            ImGui::GetColorU32(hovered ? ImVec4(1, 1, 1, 1) : ImVec4(kAccent.x, kAccent.y, kAccent.z, blink)),
                                            4.0f, 0, hovered ? 3.0f : 1.5f);
        if (hovered) ImGui::SetTooltip("Clic: seleccionar el Ejecutor %d", exec);
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            select_pending = false;
            select_exec(exec); // ExecutorPool::select(): destino de GO / PAUSA / ATRÁS y de los cues
            history.push_back({"SELEC: Ejecutor " + std::to_string(exec) + " seleccionado", HistoryEntry::Kind::Ok});
        }
    }

    // Abre la espera de SELEC sobre un bloque de ejecutor: deshabilitado pero con su aspecto normal.
    void begin_exec_block() const {
        if (!select_pending) return;
        ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.0f);
        ImGui::BeginDisabled();
    }

    void end_exec_block() const {
        if (!select_pending) return;
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
    }

    void set_exec_color(int exec, uint32_t rgba) {
        engine.with_state([&](Engine::State& st) { st.executors.set_color(exec, rgba); });
        engine.mark_dirty();
        invalidate();
    }

    // Submenú "Cambiar Color" de los menús contextuales de ejecutor.
    void draw_color_menu(int exec, uint32_t current) {
        if (!ImGui::BeginMenu("Cambiar Color")) return;
        for (std::size_t i = 0; i < std::size(kTheatreColors); ++i) {
            const auto& c = kTheatreColors[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::ColorButton("##exec_col", rgba_to_vec(c.rgba), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder,
                               ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
            ImGui::SameLine();
            if (ImGui::MenuItem(c.name, nullptr, current == c.rgba)) set_exec_color(exec, c.rgba);
            ImGui::PopID();
        }
        ImGui::Separator();
        ImVec4 custom = current == core::kNoExecutorColor ? ImVec4(0.5f, 0.5f, 0.5f, 1.0f) : rgba_to_vec(current);
        ImGui::SetNextItemWidth(220);
        if (ImGui::ColorEdit4("Libre", &custom.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_DisplayHex)) {
            set_exec_color(exec, vec_to_rgba(custom));
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Sin color", nullptr, current == core::kNoExecutorColor)) set_exec_color(exec, core::kNoExecutorColor);
        ImGui::EndMenu();
    }

    // Franja superior con el color del ejecutor (gris tenue si no tiene).
    static void exec_color_stripe(uint32_t rgba, float width) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec4 c = rgba == core::kNoExecutorColor ? ImVec4(0.22f, 0.24f, 0.28f, 1.0f) : rgba_to_vec(rgba);
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + width, p.y + 5.0f), ImGui::GetColorU32(c), 2.0f);
        ImGui::Dummy(ImVec2(width, 5.0f));
    }

    // Tinte del fader de nivel con el color del ejecutor. Devuelve cuántos colores apilar para quitar.
    static int push_fader_tint(uint32_t rgba) {
        if (rgba == core::kNoExecutorColor) return 0;
        const ImVec4 c = rgba_to_vec(rgba);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, shade(c, 0.28f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, shade(c, 0.38f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, shade(c, 0.48f));
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, shade(c, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, shade(c, 1.2f));
        return 5;
    }

    // Limpiar Todo: selección, valores del programador y Resaltar en un solo paso (se puede deshacer).
    void clear_all() {
        const bool now = clear_double_tap();
        engine.checkpoint("Limpiar Todo", core::kUndoProgrammer, std::chrono::milliseconds(0));
        // Selección, valores, efectos en vivo (osciladores) y Resaltar: la planta queda limpia con un clic.
        engine.with_state([now](Engine::State& st) { st.programmer.clear_all(now); });
        history.push_back({"Limpiar Todo: selección, programador, efectos y Resaltar borrados", HistoryEntry::Kind::Ok});
        simple_status = "Todo limpio: selección, programador y efectos detenidos";
        simple_status_ok = true;
        invalidate();
    }

    void confirm_delete(std::string command_line, std::string label) {
        delete_command = std::move(command_line);
        delete_commands.clear();
        delete_label = std::move(label);
        open_delete = true;
    }

    void draw_store_dialog() {
        if (open_store) ImGui::OpenPopup("Grabar sobre Cue existente");
        open_store = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Grabar sobre Cue existente", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        const CueView* cue = nullptr;
        for (const auto& c : snap.cues) {
            if (core::same_cue_number(c.number, store_number)) cue = &c;
        }
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
        ImGui::Text("El Cue %s ya existe", format_cue(store_number).c_str());
        ImGui::PopFont();
        if (cue) ImGui::TextColored(kDim, "'%s' · %zu valor(es) grabados", cue->name.c_str(), cue->values);
        ImGui::Spacing();
        ImGui::TextUnformatted("Propagación del cambio:");
        if (ImGui::RadioButton("Tracking (sigue en los cues siguientes)", !store_cue_only)) store_cue_only = false;
        if (ImGui::RadioButton("Solo este Cue (el cue siguiente conserva lo anterior)", store_cue_only)) store_cue_only = true;
        ImGui::Spacing();
        const ImVec4 overwrite_color(0.62f, 0.12f, 0.12f, 1.0f);
        const ImVec4 merge_color(0.45f, 0.30f, 0.12f, 1.0f);
        auto store = [&](const char* record_mode) {
            char line[160];
            std::snprintf(line, sizeof(line), "Record Cue %g", static_cast<double>(store_number));
            std::string cmd = line;
            if (store_fade) cmd += " Fade " + format_cue(*store_fade);
            if (store_delay) cmd += " Delay " + format_cue(*store_delay);
            cmd += record_mode;
            if (store_cue_only) cmd += " CueOnly";
            ImGui::CloseCurrentPopup();
            submit(cmd);
        };
        if (big_button("SOBRESCRIBIR", ImVec2(em(170), em(48)), &overwrite_color, 1.1f)) store(" Overwrite");
        ImGui::SetItemTooltip("Reemplaza todo el contenido del cue por el programador");
        ImGui::SameLine();
        if (big_button("MEZCLAR", ImVec2(em(150), em(48)), &merge_color, 1.1f)) store(" Merge");
        ImGui::SetItemTooltip("Fusiona el programador con lo que ya tiene el cue");
        ImGui::SameLine();
        if (big_button("Cancelar", ImVec2(em(120), em(48)), nullptr, 1.0f) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    void draw_delete_dialog() {
        if (open_delete) ImGui::OpenPopup("Confirmar borrado");
        open_delete = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Confirmar borrado", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        if (delete_commands.empty()) ImGui::Text("¿Eliminar %s?", delete_label.c_str());
        else ImGui::Text("¿Deseas eliminar los %zu cues seleccionados?", delete_commands.size());
        ImGui::TextColored(kDim, "Esta acción no se puede deshacer.");
        if (big_button("ELIMINAR", ImVec2(em(140), em(40)), &kError, 1.0f)) {
            ImGui::CloseCurrentPopup();
            if (delete_commands.empty()) {
                run(delete_command);
            } else {
                for (const auto& line : delete_commands) run(line);
                delete_commands.clear();
                cue_multi.clear();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), em(40))) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    [[nodiscard]] std::string show_title() const {
        return current_show.empty() ? std::string("Sin Título") : core::show_display_name(current_show);
    }

    // Título de la ventana del sistema: "CueDMX v1.0.0 - [show *]".
    void update_window_title() {
        std::string title = std::string("CueDMX ") + kVersion + " - [" + show_title() + (engine.dirty() ? " *]" : "]");
        if (title == window_title) return;
        window_title = std::move(title);
        glfwSetWindowTitle(window, window_title.c_str());
    }

    // Tras guardar con éxito desde un diálogo: continuar con lo que esperaba el guardado.
    void finish_after_save() {
        const AfterSave next = std::exchange(after_save, AfterSave::None);
        if (engine.dirty()) return; // el guardado falló
        if (next == AfterSave::NewShow) open_new_show = true;
        if (next == AfterSave::Quit) {
            quit_confirmed = true;
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
    }

    void save_show_as(const std::string& name) {
        run("Save Show " + name);
        if (show_dest > 0 && show_dest <= static_cast<int>(usb_drives.size())) {
            // Destino USB: se guarda en shows/ y se copia a <pendrive>/CueDMX/shows/.
            std::string error;
            const auto& drive = usb_drives[static_cast<std::size_t>(show_dest - 1)];
            if (core::copy_show_to_usb(core::showfile_path(name), drive.path, &error)) {
                history.push_back({"Show copiado a USB " + drive.label + ": " + core::usb_shows_dir(drive.path), HistoryEntry::Kind::Ok});
            } else {
                history.push_back({"No se pudo copiar el show al USB: " + error, HistoryEntry::Kind::Error});
            }
        }
        finish_after_save();
    }

    // Lista de shows del destino elegido (local o pendrive).
    void refresh_show_files() {
        show_selected = -1;
        if (show_dest <= 0 || show_dest > static_cast<int>(usb_drives.size())) {
            show_dest = 0;
            show_files = core::list_shows();
            return;
        }
        show_files.clear();
        namespace fs = std::filesystem;
        for (const auto& path : core::list_usb_shows(usb_drives[static_cast<std::size_t>(show_dest - 1)].path)) {
            core::ShowFileInfo info;
            info.file = fs::path(path).filename().string();
            info.name = core::show_display_name(info.file);
            std::error_code ec;
            info.size = fs::file_size(path, ec);
            const auto stamp = fs::last_write_time(path, ec);
            if (!ec) {
                // Sin std::chrono::clock_cast (AppleClang no lo implementa): se traslada la marca entre relojes por diferencia.
                const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                    stamp - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
                info.modified = std::chrono::system_clock::to_time_t(sctp);
            }
            show_files.push_back(std::move(info));
        }
        std::sort(show_files.begin(), show_files.end(), [](const core::ShowFileInfo& a, const core::ShowFileInfo& b) { return a.modified > b.modified; });
    }

    [[nodiscard]] bool show_target_exists(const std::string& name) const {
        std::error_code ec;
        if (show_dest > 0 && show_dest <= static_cast<int>(usb_drives.size())) {
            const auto file = std::filesystem::path(core::showfile_path(name)).filename();
            return std::filesystem::exists(std::filesystem::path(core::usb_shows_dir(usb_drives[static_cast<std::size_t>(show_dest - 1)].path)) / file, ec);
        }
        return std::filesystem::exists(core::showfile_path(name), ec);
    }

    // Guardar / Cargar: lista de la carpeta shows/ (nombre, fecha y tamaño). Solo se usa esa carpeta.
    void draw_show_dialogs() {
        if (open_save || open_load) {
            usb_drives = core::scan_usb_drives();
            show_dest = 0;
            refresh_show_files();
            if (open_save) show_name = current_show.empty() ? std::string() : core::show_display_name(current_show);
        }
        if (open_save) ImGui::OpenPopup("Guardar show");
        if (open_load) ImGui::OpenPopup("Cargar show");
        open_save = open_load = false;
        for (const bool save : {true, false}) {
            const char* title = save ? "Guardar show" : "Cargar show";
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            ImGui::SetNextWindowSize(ImVec2(std::min(720.0f, vp->WorkSize.x - 40.0f), std::min(480.0f, vp->WorkSize.y - 40.0f)),
                                     ImGuiCond_Appearing);
            ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
            dialog_size_limits(420);
            if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoSavedSettings)) continue;
            {
                // Destino: almacenamiento local o un pendrive (CueDMX/shows/).
                const bool usb_dest = show_dest > 0 && show_dest <= static_cast<int>(usb_drives.size());
                const std::string current = usb_dest ? "USB: " + usb_drives[static_cast<std::size_t>(show_dest - 1)].label + " (" +
                                                           usb_drives[static_cast<std::size_t>(show_dest - 1)].path + ")"
                                                     : std::string("Almacenamiento local");
                field_label("Destino:");
                ImGui::SetNextItemWidth(em(340));
                if (ImGui::BeginCombo("##show_dest", current.c_str())) {
                    if (ImGui::Selectable("Almacenamiento local", !usb_dest) && usb_dest) {
                        show_dest = 0;
                        refresh_show_files();
                    }
                    for (int i = 0; i < static_cast<int>(usb_drives.size()); ++i) {
                        const auto& d = usb_drives[static_cast<std::size_t>(i)];
                        if (ImGui::Selectable(("USB: " + d.label + " (" + d.path + ")").c_str(), show_dest == i + 1) && show_dest != i + 1) {
                            show_dest = i + 1;
                            std::string error;
                            if (!core::prepare_usb_folders(d.path, &error)) history.push_back({"USB: " + error, HistoryEntry::Kind::Error});
                            refresh_show_files();
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                if (ImGui::Button("Actualizar")) {
                    const std::string selected = usb_dest ? usb_drives[static_cast<std::size_t>(show_dest - 1)].path : std::string();
                    usb_drives = core::scan_usb_drives();
                    show_dest = 0;
                    for (std::size_t i = 0; i < usb_drives.size(); ++i) {
                        if (usb_drives[i].path == selected) show_dest = static_cast<int>(i) + 1;
                    }
                    refresh_show_files();
                }
                ImGui::SetItemTooltip("Vuelve a buscar pendrives");
            }
            if (show_dest > 0 && show_dest <= static_cast<int>(usb_drives.size())) {
                ImGui::TextColored(kDim, "Carpeta de shows: %s", core::usb_shows_dir(usb_drives[static_cast<std::size_t>(show_dest - 1)].path).c_str());
            } else {
                ImGui::TextColored(kDim, "Carpeta de shows: %s/", std::string(core::kShowsDir).c_str());
            }
            const float footer = ImGui::GetFrameHeightWithSpacing() * (save ? 3.0f : 2.0f) + ImGui::GetTextLineHeightWithSpacing();
            bool activate = false;
            constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                              ImGuiTableFlags_BordersOuter;
            if (ImGui::BeginTable("show_files", 3, flags, ImVec2(0, -footer))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Modificado", ImGuiTableColumnFlags_WidthFixed, header_width("0000-00-00 00:00", 0.0f));
                ImGui::TableSetupColumn("Tamaño", ImGuiTableColumnFlags_WidthFixed, header_width("000.0 KB", 0.0f));
                ImGui::TableHeadersRow();
                for (int i = 0; i < static_cast<int>(show_files.size()); ++i) {
                    const auto& info = show_files[static_cast<std::size_t>(i)];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::PushID(i);
                    if (ImGui::Selectable(info.name.c_str(), show_selected == i,
                                          ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
                        show_selected = i;
                        if (save) show_name = info.name;
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) activate = true;
                    }
                    ImGui::SetItemTooltip("%s", info.file.c_str());
                    ImGui::PopID();
                    ImGui::TableNextColumn();
                    char date[32] = "-";
                    std::tm local{};
#ifdef _WIN32
                    const bool has_date = localtime_s(&local, &info.modified) == 0;
#else
                    const bool has_date = localtime_r(&info.modified, &local) != nullptr;
#endif
                    if (has_date) std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M", &local);
                    ImGui::TextUnformatted(date);
                    ImGui::TableNextColumn();
                    ImGui::Text("%.1f KB", static_cast<double>(info.size) / 1024.0);
                }
                if (show_files.empty()) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextColored(kDim, "No hay shows guardados todavía.");
                }
                ImGui::EndTable();
            }
            const bool has_selection = show_selected >= 0 && show_selected < static_cast<int>(show_files.size());
            if (save) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("Nombre:");
                ImGui::SameLine();
                if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(-FLT_MIN);
                // Solo nombres de archivo: las barras y ':' llevarían el show fuera de shows/.
                const bool enter = ImGui::InputText("##show", &show_name, ImGuiInputTextFlags_EnterReturnsTrue |
                                                                               ImGuiInputTextFlags_CallbackCharFilter,
                                                    [](ImGuiInputTextCallbackData* d) {
                                                        return d->EventChar == '/' || d->EventChar == '\\' || d->EventChar == ':' ? 1 : 0;
                                                    });
                std::string name = show_name;
                name.erase(0, name.find_first_not_of(' '));
                name.erase(name.find_last_not_of(' ') + 1);
                ImGui::TextColored(kDim, "Se guardará como %s", name.empty() ? "-" : core::showfile_path(name).c_str());
                ImGui::BeginDisabled(name.empty());
                if ((ImGui::Button("Guardar", ImVec2(em(140), 0)) || enter || activate) && !name.empty()) {
                    show_name = name;
                    if (show_target_exists(name)) {
                        open_overwrite = true;
                    } else {
                        ImGui::CloseCurrentPopup();
                        save_show_as(name);
                    }
                }
                ImGui::EndDisabled();
            } else {
                if (engine.dirty()) text_wrapped_colored(kAccent, "El show actual tiene cambios sin guardar: se perderán al cargar otro.");
                else text_wrapped_colored(kDim, "Cargar sustituye el patch, los presets, los cues y los ejecutores actuales.");
                ImGui::BeginDisabled(!has_selection);
                if ((ImGui::Button("Cargar", ImVec2(em(140), 0)) || activate) && has_selection) {
                    const auto& info = show_files[static_cast<std::size_t>(show_selected)];
                    bool ok = true;
                    if (show_dest > 0 && show_dest <= static_cast<int>(usb_drives.size())) {
                        // Desde el pendrive: se importa a shows/ y se carga desde ahí.
                        std::string error;
                        const std::string source = (std::filesystem::path(core::usb_shows_dir(usb_drives[static_cast<std::size_t>(show_dest - 1)].path)) / info.file).string();
                        ok = core::copy_show_from_usb(source, std::string(core::kShowsDir), nullptr, &error);
                        if (!ok) history.push_back({"No se pudo importar el show del USB: " + error, HistoryEntry::Kind::Error});
                    }
                    if (ok) run("Load Show " + info.file);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsPopupOpen("Sobrescribir show"))) {
                if (save) after_save = AfterSave::None;
                ImGui::CloseCurrentPopup();
            }

            if (save) {
                if (open_overwrite) ImGui::OpenPopup("Sobrescribir show");
                open_overwrite = false;
                dialog_size_limits(420);
                if (ImGui::BeginPopupModal("Sobrescribir show", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::Text("Ya existe %s.", core::showfile_path(show_name).c_str());
                    ImGui::TextUnformatted("¿Reemplazarlo con el show actual?");
                    if (big_button("SOBRESCRIBIR", ImVec2(em(160), em(40)), &kError, 1.0f)) {
                        ImGui::CloseCurrentPopup();
                        save_show_as(show_name);
                        close_parent = true;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancelar", ImVec2(em(120), em(40))) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                if (std::exchange(close_parent, false)) ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    // Cerrar la ventana con cambios sin guardar pide confirmación (salvo en pruebas automatizadas).
    bool should_exit() {
        if (!glfwWindowShouldClose(window)) return false;
        if (quit_confirmed || !engine.dirty() || options.max_frames > 0) return true;
        glfwSetWindowShouldClose(window, GLFW_FALSE);
        open_exit_confirm = true;
        return false;
    }

    void draw_exit_dialog() {
        if (open_exit_confirm) ImGui::OpenPopup("Cambios sin guardar");
        open_exit_confirm = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Cambios sin guardar", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("El show [%s] tiene cambios sin guardar.", show_title().c_str());
        ImGui::TextColored(kDim, "Si sales ahora, se perderán.");
        if (big_button("GUARDAR Y SALIR", ImVec2(em(200), em(40)), &kGo, 1.0f)) {
            ImGui::CloseCurrentPopup();
            after_save = AfterSave::Quit;
            if (current_show.empty()) {
                open_save = true;
            } else {
                save_show_as(current_show);
            }
        }
        ImGui::SameLine();
        if (big_button("SALIR SIN GUARDAR", ImVec2(em(200), em(40)), &kError, 1.0f)) {
            ImGui::CloseCurrentPopup();
            quit_confirmed = true;
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), em(40))) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // --------------------------------------------------------------- edición en línea

    // Texto editable que solo confirma al soltar el foco tras editar. Mientras el widget está activo usa un
    // buffer propio, así la copia del estado (que se refresca a 30 Hz) no pisa lo que se escribe.
    bool edit_text(const char* label, const std::string& current, std::string& out) {
        const ImGuiID id = ImGui::GetID(label);
        std::string& buffer = text_edits[id];
        if (ImGui::GetActiveID() != id) buffer = current;
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputText(label, &buffer);
        if (!ImGui::IsItemDeactivatedAfterEdit()) return false;
        out = buffer;
        return true;
    }

    // Primer comando del CMD que el parser rechaza ("" si todos son válidos). Separador ';'.
    static std::string cue_cmd_error(const std::string& text) {
        for (const std::string& part : core::split_script(text)) {
            if (const auto parsed = core::parse_command(part); !parsed.ok) return "'" + part + "': " + parsed.error;
        }
        return {};
    }

    // Guarda el CMD de un cue (vacío lo quita) tras validar su sintaxis. Devuelve true si se guardó.
    bool apply_cue_cmd(int exec, float number, const std::string& text) {
        const auto first = text.find_first_not_of(" \t");
        const std::string trimmed = first == std::string::npos ? std::string{} : text.substr(first, text.find_last_not_of(" \t") - first + 1);
        if (const std::string error = cue_cmd_error(trimmed); !error.empty()) {
            show_toast("CMD no guardado: " + error, true);
            return false;
        }
        return edit_cue(exec, "CMD de Cue", [&](core::Cuelist& list) { return list.set_cue_cmd(number, trimmed); });
    }

    // Celda CMD de la hoja de cues: doble clic para editar; Enter guarda, Escape cancela.
    void cue_cmd_cell(int exec, const CueView& c) {
        const bool editing = cmd_edit_active && cmd_edit_exec == exec && core::same_cue_number(cmd_edit_number, c.number);
        if (!editing) {
            const bool empty = c.cmd.empty();
            ImGui::PushStyleColor(ImGuiCol_Text, empty ? kDim : kAccent);
            ImGui::Selectable(empty ? "-" : c.cmd.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                cmd_edit_active = true;
                cmd_edit_exec = exec;
                cmd_edit_number = c.number;
                cmd_edit_text = c.cmd;
                cmd_edit_focus = true;
            }
            if (empty) {
                ImGui::SetItemTooltip("Doble clic: comando que se ejecuta al disparar este cue (ej. Go Exec 2; Macro 4)");
            } else {
                ImGui::SetItemTooltip("%s\nDoble clic: editar", c.cmd.c_str());
            }
            return;
        }
        if (cmd_edit_focus) {
            ImGui::SetKeyboardFocusHere();
            cmd_edit_focus = false;
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool enter = ImGui::InputTextWithHint("##cmd", "Go Exec 2; Off Exec 1.3; Macro 4", &cmd_edit_text, ImGuiInputTextFlags_EnterReturnsTrue);
        const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape);
        if (cancel) {
            cmd_edit_active = false;
        } else if (enter || ImGui::IsItemDeactivated()) {
            apply_cue_cmd(exec, c.number, cmd_edit_text);
            cmd_edit_active = false;
        }
    }

    bool edit_seconds(const char* label, float current, float& out, float width = -FLT_MIN) {
        const ImGuiID id = ImGui::GetID(label);
        float& buffer = float_edits[id];
        if (ImGui::GetActiveID() != id) buffer = current;
        ImGui::SetNextItemWidth(width);
        ImGui::InputFloat(label, &buffer, 0.0f, 0.0f, "%.1f");
        if (!ImGui::IsItemDeactivatedAfterEdit()) return false;
        out = std::max(buffer, 0.0f);
        return true;
    }

    void begin_rename(uint32_t id, const std::string& name) {
        rename_id = id;
        rename_text = name;
        open_rename = true;
    }

    void draw_rename_popup() {
        if (open_rename) ImGui::OpenPopup("Renombrar luminaria");
        open_rename = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Renombrar luminaria", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Nombre de la luminaria %u:", rename_id);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(320);
        const bool enter = ImGui::InputText("##rename", &rename_text, ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::Button("Aceptar", ImVec2(em(120), 0)) || enter) {
            if (!engine.rename_fixture(rename_id, rename_text)) {
                history.push_back({"Error: nombre vacío o fixture inexistente", HistoryEntry::Kind::Error});
            }
            invalidate();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Edición directa de un cue del ejecutor `exec` (no siempre la cuelist principal), con punto de deshacer
    // sobre esa misma cuelist.
    template <typename Fn>
    bool edit_cue(int exec, const char* label, Fn&& fn) {
        engine.checkpoint(label, core::kUndoCues, std::chrono::milliseconds(0), exec);
        const bool ok = engine.with_state([&](Engine::State& st) {
            core::Cuelist* list = st.executors.cuelist(exec);
            return list && fn(*list);
        });
        invalidate();
        return ok;
    }

    void begin_exec_rename(int exec, const std::string& name) {
        exec_rename_id = exec;
        exec_rename_text = name;
        open_exec_rename = true;
    }

    void draw_exec_rename_popup() {
        if (open_exec_rename) ImGui::OpenPopup("Renombrar ejecutor");
        open_exec_rename = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Renombrar ejecutor", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Nombre del Ejecutor %d (ej. \"Escena 1\", \"Rojo\", \"Efecto Lluvia\"):", exec_rename_id);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(360);
        const bool enter = ImGui::InputText("##exec_rename", &exec_rename_text, ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::Button("Aceptar", ImVec2(em(120), 0)) || enter) {
            const int exec = exec_rename_id;
            std::string name = exec_rename_text;
            name.erase(0, name.find_first_not_of(' '));
            name.erase(name.find_last_not_of(' ') + 1);
            if (name.empty()) name = core::ExecutorPool::default_name(exec);
            engine.with_state([&](Engine::State& st) { st.executors.set_name(exec, name); });
            engine.mark_dirty();
            history.push_back({"Ejecutor " + std::to_string(exec) + " = '" + name + "'", HistoryEntry::Kind::Ok});
            persist_show(("Ejecutor " + std::to_string(exec) + " renombrado a '" + name + "'").c_str());
            invalidate();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Show nuevo: conservar luces y patch (y la red actual) o empezar desde cero (solo queda la red predeterminada).
    void draw_new_show_dialog() {
        if (open_new_show) ImGui::OpenPopup("Nuevo Show");
        open_new_show = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Nuevo Show", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        if (engine.dirty()) {
            ImGui::TextColored(kAccent, "El show [%s] tiene cambios sin guardar.", show_title().c_str());
            if (ImGui::Button("Guardar primero...")) {
                ImGui::CloseCurrentPopup();
                after_save = AfterSave::NewShow;
                if (current_show.empty()) {
                    open_save = true;
                } else {
                    save_show_as(current_show);
                }
            }
            ImGui::Separator();
        }
        const ImVec2 size(360, 48);
        bool create = false;
        bool keep_patch = false;
        if (mode == Mode::Simple) {
            // Modo Simple: única opción protegida; vaciar también el patch queda en el menú del Modo Pro.
            text_wrapped_colored(ImGui::GetStyleColorVec4(ImGuiCol_Text),
                                 "¿Comenzar nueva obra? Se vaciarán todas las escenas, ejecutores y programador. "
                                 "Se conservarán las luminarias asignadas y las direcciones DMX (Patch).");
            ImGui::Spacing();
            if (big_button("Conservar Patch y Limpiar Escenas", ImVec2(420, 48), &kGo, 1.0f)) create = keep_patch = true;
        } else {
            if (big_button("Mantener Luces y Parcheo (Patch)", size, &kGo, 1.0f)) create = keep_patch = true;
            text_wrapped_colored(kDim, "Vacía cues, notas, ejecutores y programador. Conserva luminarias, canales DMX,\n"
                                     "universos, presets y la red actual.");
            ImGui::Spacing();
            if (big_button("Empezar desde cero (Borrar Todo)", size, &kError, 1.0f)) create = true;
            text_wrapped_colored(kDim, "Borra luminarias, patch, presets, cues, programador y ejecutores.\n"
                                     "Solo se conserva la red predeterminada de este equipo (%s).",
                               engine.network_defaults_path().c_str());
        }
        ImGui::Spacing();
        if (ImGui::Button("Cancelar", ImVec2(em(120), em(36))) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        if (create) {
            engine.new_show(keep_patch);
            if (mode == Mode::Simple) apply_simple_cue_only_default();
            current_show.clear();
            close_all_panels();
            simple_cue.reset();
            xfade_manual = false;
            manual_exec = 0;
            if (!keep_patch) {
                layout_pos.clear();
                patch_edits.clear();
                node_edits_loaded = false;
            }
            history.push_back({std::string(keep_patch ? "Show nuevo (luces y patch conservados)" : "Show nuevo desde cero") +
                                   " · red: " + std::to_string(engine.artnet_nodes().size()) + " nodo(s)",
                               HistoryEntry::Kind::Ok});
            invalidate();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // --------------------------------------------------------------- modo Pro

    struct PanelToggle {
        const char* label;
        bool* open;
    };
    // Primeros del submenú Vista > Ventanas (paneles de trabajo principales); el resto va tras un separador.
    static constexpr std::size_t kMainPanelCount = 6;

    std::array<PanelToggle, 23> pro_panels() {
        return {{{"Fixture Sheet (Hoja de Luminarias)", &show_sheet},
                 {"Tracking Sheet", &show_tracking},
                 {"Layout 2D (Vista de Escenario)", &show_layout},
                 {"Lista de Cues / Playback", &show_playback},
                 {"Encoders / Atributos por Familia", &show_attributes},
                 {"Command Keys / Teclado", &show_command_keys},
                 {kCommandLine, &show_command_line},
                 {kPresets, &show_presets},
                 {kGroups, &show_groups},
                 {kPoolDimmer, &show_pool_dimmer},
                 {kPoolPosition, &show_pool_position},
                 {kPoolColor, &show_pool_color},
                 {kPoolBeam, &show_pool_beam},
                 {kPoolFx, &show_pool_fx},
                 {kPoolMacros, &show_pool_macros},
                 {kColorPicker, &show_color_picker},
                 {kIntensity, &show_intensity},
                 {kProgrammerSheet, &show_programmer},
                 {kExecutors, &show_executors},
                 {kButtonExecutors, &show_buttons},
                 {kSpecialMasters, &show_masters},
                 {kClock, &show_clock},
                 {kFx, &show_fx}}};
    }

    // Distribución de docks predeterminada con todos los paneles abiertos.
    void open_default_panels() {
        reset_layout = true;
        for (const auto& panel : pro_panels()) *panel.open = true;
    }

    // Área de trabajo despejada (Show nuevo): el usuario abre lo que necesita desde Vista > Ventanas.
    void close_all_panels() {
        for (const auto& panel : pro_panels()) *panel.open = false;
        show_cue_monitor = false;
    }

    void build_layout(ImGuiID dock_id, const ImGuiViewport* viewport) {
        ImGui::DockBuilderRemoveNode(dock_id);
        ImGui::DockBuilderAddNode(dock_id, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock_id, viewport->WorkSize);
        ImGuiID top = 0, bottom = 0, left = 0, right = 0;
        ImGui::DockBuilderSplitNode(dock_id, ImGuiDir_Down, 0.28f, &bottom, &top);
        ImGui::DockBuilderSplitNode(top, ImGuiDir_Right, 0.40f, &right, &left);
        ImGuiID sheet = 0, tools = 0, playback = 0, clock_node = 0, keys = 0, cli = 0;
        ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.42f, &tools, &sheet);
        ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.30f, &clock_node, &playback);
        ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, 0.40f, &keys, &cli);
        ImGui::DockBuilderDockWindow(kFixtureSheet, sheet);
        ImGui::DockBuilderDockWindow(kLayoutView, sheet);
        ImGui::DockBuilderDockWindow(kPresets, tools);
        ImGui::DockBuilderDockWindow(kGroups, tools);
        for (const char* title : {kPoolDimmer, kPoolPosition, kPoolColor, kPoolBeam, kPoolFx, kPoolMacros}) ImGui::DockBuilderDockWindow(title, tools);
        ImGui::DockBuilderDockWindow(kColorPicker, tools);
        ImGui::DockBuilderDockWindow(kPlayback, playback);
        ImGui::DockBuilderDockWindow(kClock, clock_node);
        ImGui::DockBuilderDockWindow(kIntensity, tools);
        ImGui::DockBuilderDockWindow(kExecutors, sheet);
        ImGui::DockBuilderDockWindow(kProgrammerSheet, sheet);
        ImGui::DockBuilderDockWindow(kTrackingSheet, sheet);
        ImGui::DockBuilderDockWindow(kButtonExecutors, tools);
        ImGui::DockBuilderDockWindow(kAttributeFamilies, tools);
        ImGui::DockBuilderDockWindow(kFx, tools);
        ImGui::DockBuilderDockWindow(kSpecialMasters, clock_node);
        ImGui::DockBuilderDockWindow(kCommandLine, cli);
        ImGui::DockBuilderDockWindow(kCommandKeys, keys);
        ImGui::DockBuilderFinish(dock_id);
    }

    // ---------------------------------------------------------- Acentos cromáticos de ventana

    // Acento predeterminado por ventana (identificación inmediata): magenta = color, verde = posición, naranja = grupos,
    // azul = ejecutores... 0: sin acento.
    static uint32_t default_window_accent(std::string_view title) {
        if (title == kColorPicker || title == kPoolColor) return 0xC2389EFFu;
        if (title == kPoolPosition) return 0x3FA34DFFu;
        if (title == kPoolDimmer || title == kIntensity) return 0xD9B13BFFu;
        if (title == kPoolBeam) return 0x2CB5C4FFu;
        if (title == kGroups) return 0xE67E22FFu;
        if (title == kExecutors || title == kButtonExecutors || title == kPlayback) return 0x3B7DD8FFu;
        if (title == kFx || title == kPoolFx) return 0x8E5BD0FFu;
        if (title == kPoolMacros) return 0xC0504DFFu;
        return 0;
    }

    [[nodiscard]] uint32_t window_accent(std::string_view title) const {
        for (const auto& t : snap.settings.window_themes) {
            if (t.window == title) return t.color;
        }
        return default_window_accent(title);
    }

    static constexpr std::array<const char*, 23> kThemedWindows = {
        kFixtureSheet, kLayoutView, kPlayback, kCommandLine, kCommandKeys, kPresets, kGroups, kPoolDimmer, kPoolPosition, kPoolColor,
        kPoolBeam, kPoolFx, kPoolMacros, kColorPicker, kClock, kIntensity, kExecutors, kButtonExecutors, kSpecialMasters,
        kProgrammerSheet, kTrackingSheet, kAttributeFamilies, kFx};

    // Dibuja la ventana `title` con su acento: cabecera, pestaña y borde teñidos, más un filete superior (visible también
    // cuando la ventana está acoplada y su cabecera es una pestaña).
    // Clic derecho sobre la pestaña de un panel acoplado: color de pestaña, cerrar panel y restablecer la disposición.
    void tab_context_menu(const char* title) {
        ImGuiWindow* w = ImGui::FindWindowByName(title);
        if (!w || !w->WasActive || !w->DockIsActive || !w->DockNode || !w->DockNode->TabBar) return;
        ImGuiTabBar* bar = w->DockNode->TabBar;
        const ImGuiTabItem* tab = ImGui::TabBarFindTabByID(bar, w->TabId);
        const std::string popup = std::string("##tab_ctx_") + title;
        if (tab && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            const float x0 = bar->BarRect.Min.x + tab->Offset - bar->ScrollingAnim;
            if (ImGui::IsMouseHoveringRect(ImVec2(x0, bar->BarRect.Min.y), ImVec2(x0 + tab->Width, bar->BarRect.Max.y), false)) {
                ImGui::OpenPopup(popup.c_str());
            }
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(em(220.0f), 0.0f), ImVec2(FLT_MAX, FLT_MAX));
        if (!ImGui::BeginPopup(popup.c_str())) return;
        ImGui::TextDisabled("%s", title);
        // Misma paleta que el menú de las Vistas (colores de teatro, selector libre y «Sin color»).
        if (const auto color = color_choice_menu(window_accent(title), "Color de Pestaña")) set_window_accent(title, *color, false);
        if (ImGui::MenuItem("Color predeterminado")) set_window_accent(title, 0, true);
        ImGui::Separator();
        if (ImGui::MenuItem("Cerrar Panel")) {
            for (const auto& panel : pro_panels()) {
                if (std::string_view(panel.label) == title) *panel.open = false;
            }
        }
        if (ImGui::MenuItem("Restablecer Disposición")) open_default_panels();
        ImGui::EndPopup();
    }

    template <typename Fn>
    void themed(const char* title, bool open, Fn&& fn) {
        if (!open) return;
        themed_window(title, fn);
        tab_context_menu(title);
    }

    template <typename Fn>
    void themed_window(const char* title, Fn&& fn) {
        const uint32_t rgba = window_accent(title);
        if (rgba == 0) {
            fn();
            return;
        }
        const ImVec4 c = rgba_to_vec(rgba);
        const auto shade = [&](float k, float a = 1.0f) { return ImVec4(c.x * k, c.y * k, c.z * k, a); };
        ImGui::PushStyleColor(ImGuiCol_TitleBg, shade(0.40f));
        ImGui::PushStyleColor(ImGuiCol_TitleBgActive, shade(0.75f));
        ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, shade(0.30f));
        ImGui::PushStyleColor(ImGuiCol_Border, shade(0.85f, 0.9f));
        ImGui::PushStyleColor(ImGuiCol_Tab, shade(0.40f));
        ImGui::PushStyleColor(ImGuiCol_TabSelected, shade(0.80f));
        ImGui::PushStyleColor(ImGuiCol_TabHovered, shade(1.0f));
        fn();
        ImGui::PopStyleColor(7);
        if (ImGuiWindow* w = ImGui::FindWindowByName(title); w && w->WasActive && !w->Hidden && !w->Collapsed) {
            w->DrawList->PushClipRect(w->Pos, ImVec2(w->Pos.x + w->Size.x, w->Pos.y + w->Size.y), false);
            w->DrawList->AddRectFilled(ImVec2(w->Pos.x, w->Pos.y + w->TitleBarHeight), ImVec2(w->Pos.x + w->Size.x, w->Pos.y + w->TitleBarHeight + 3.0f),
                                       ImGui::GetColorU32(c));
            w->DrawList->PopClipRect();
        }
    }

    bool show_theme_editor = false;

    void set_window_accent(const char* title, uint32_t rgba, bool reset) {
        engine.with_state([&](Engine::State& st) {
            auto& themes = st.settings.window_themes;
            std::erase_if(themes, [&](const core::WindowTheme& t) { return t.window == title; });
            if (!reset) themes.push_back({title, rgba});
        });
        engine.mark_dirty();
        invalidate();
    }

    void draw_theme_editor() {
        if (!show_theme_editor) return;
        ImGui::SetNextWindowSize(ImVec2(em(360), em(420)), ImGuiCond_FirstUseEver);
        dialog_size_limits(340);
        if (!ImGui::Begin("Colores de Ventana", &show_theme_editor)) {
            ImGui::End();
            return;
        }
        ImGui::TextColored(kDim, "Color de acento de cada panel (cabecera, pestaña y borde). Se guarda con el show.");
        for (const char* title : kThemedWindows) {
            ImGui::PushID(title);
            const uint32_t current = window_accent(title);
            if (ImGui::ColorButton("##accent", current != 0 ? rgba_to_vec(current) : ImVec4(0.2f, 0.2f, 0.2f, 1.0f),
                                   ImGuiColorEditFlags_NoTooltip, ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()))) {
                ImGui::OpenPopup("accent_menu");
            }
            if (ImGui::BeginPopup("accent_menu")) {
                for (const auto& c : kTheatreColors) {
                    if (ImGui::ColorButton(c.name, rgba_to_vec(c.rgba), ImGuiColorEditFlags_NoTooltip, ImVec2(24, 24))) {
                        set_window_accent(title, c.rgba, false);
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                }
                ImGui::NewLine();
                ImVec4 custom = current != 0 ? rgba_to_vec(current) : ImVec4(0.5f, 0.5f, 0.5f, 1.0f);
                ImGui::SetNextItemWidth(220);
                if (ImGui::ColorEdit3("Libre", &custom.x, ImGuiColorEditFlags_DisplayHex)) {
                    custom.w = 1.0f;
                    set_window_accent(title, vec_to_rgba(custom), false);
                }
                if (ImGui::Selectable("Sin acento")) set_window_accent(title, 0, false);
                if (ImGui::Selectable("Restablecer el predeterminado")) set_window_accent(title, 0, true);
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(title);
            ImGui::PopID();
        }
        ImGui::End();
    }

    void draw_pro() {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImGuiID dock_id = ImGui::GetID("CueDMXDock.v11"); // .v11: pools por tipo, Efectos y Macros
        if (pending_view >= 0) apply_pending_view();
        if (reset_layout || !ImGui::DockBuilderGetNode(dock_id)) build_layout(dock_id, viewport);
        reset_layout = false;
        ImGui::DockSpaceOverViewport(dock_id, viewport);

        themed(kFixtureSheet, show_sheet, [&] { draw_fixture_sheet(); });
        themed(kLayoutView, show_layout, [&] { draw_layout_view(); });
        themed(kPlayback, show_playback, [&] { draw_playback(); });
        themed(kCommandLine, show_command_line, [&] {
            if (ImGui::Begin(kCommandLine, &show_command_line)) draw_command_line();
            ImGui::End();
        });
        themed(kCommandKeys, show_command_keys, [&] { draw_command_keys(); });
        themed(kPresets, show_presets, [&] { draw_presets(); });
        themed(kGroups, show_groups, [&] { draw_groups(); });
        themed(kPoolDimmer, show_pool_dimmer, [&] {
            draw_typed_pool(kPoolDimmer, show_pool_dimmer, dimmer_pager, core::PresetType::Intensity, "Presets de intensidad (Dimmer).");
        });
        themed(kPoolPosition, show_pool_position, [&] {
            draw_typed_pool(kPoolPosition, show_pool_position, position_pager, core::PresetType::Position, "Presets de posición (Pan / Tilt).");
        });
        themed(kPoolColor, show_pool_color, [&] {
            draw_typed_pool(kPoolColor, show_pool_color, color_pager, core::PresetType::Color, "Paletas de color (RGB / CMY / rueda).");
        });
        themed(kPoolBeam, show_pool_beam, [&] {
            draw_typed_pool(kPoolBeam, show_pool_beam, beam_pager, core::PresetType::Beam, "Gobo, prisma, focus, zoom y shutter.");
        });
        themed(kPoolFx, show_pool_fx, [&] { draw_fx_pool(); });
        themed(kPoolMacros, show_pool_macros, [&] { draw_macro_pool(); });
        themed(kColorPicker, show_color_picker, [&] { draw_color_picker(); });
        themed(kClock, show_clock, [&] { draw_clock(); });
        themed(kIntensity, show_intensity, [&] { draw_intensity(); });
        themed(kExecutors, show_executors, [&] { draw_executors(); });
        themed(kButtonExecutors, show_buttons, [&] { draw_button_executors(); });
        themed(kSpecialMasters, show_masters, [&] { draw_special_masters(); });
        themed(kProgrammerSheet, show_programmer, [&] { draw_programmer_sheet(); });
        themed(kTrackingSheet, show_tracking, [&] { draw_tracking_sheet(); });
        themed(kAttributeFamilies, show_attributes, [&] { draw_attribute_families(); });
        themed(kFx, show_fx, [&] { draw_fx(); });
        draw_theme_editor();
        draw_rename_popup();
    }

    void draw_fixture_sheet() {
        min_panel_size(320, 140);
        if (!ImGui::Begin(kFixtureSheet, &show_sheet)) {
            ImGui::End();
            return;
        }
        if (snap.blind) {
            ImGui::TextColored(kBlind, "CIEGO (Blind): los valores en cian son del programador y no salen al escenario.");
        }
        if (snap.editing_cue) ImGui::TextColored(kAccent, "Editando Cue %s (ACTUALIZAR para guardar)", format_cue(snap.editing_cue).c_str());
        if (snap.preview_cue) {
            ImGui::TextColored(kBlind, "%s: Cue %s%s%s · las celdas en cian son proyectadas y no salen al escenario (Shift+P: salir)",
                               term(Term::PreviewPill), format_cue(snap.preview_cue).c_str(), snap.preview_name.empty() ? "" : " - ", snap.preview_name.c_str());
        }
        draw_selection_bar();
        const char* hint = "· Ctrl/Shift+clic · arrastrar: caja · doble clic / clic derecho: renombrar";
        ImGui::SameLine();
        if (ImGui::CalcTextSize(hint).x <= ImGui::GetContentRegionAvail().x) {
            ImGui::TextColored(kDim, "%s", hint);
        } else {
            ImGui::TextColored(kDim, "(?)");
            ImGui::SetItemTooltip("%s", hint + 3);
        }
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV;
        const float fixtures_min_w = em(52 + 44 + 46 * 4 + 52 * 2) + header_width("Univ.Dir", em(64)) + em(110) * 3.0f +
                                     ImGui::GetStyle().CellPadding.x * 24.0f;
        if (begin_fit_table("fixtures", 12, flags, fixtures_min_w)) {
            ImGui::TableSetupScrollFreeze(1, 1);
            ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, em(52));
            ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch, 1.6f);
            ImGui::TableSetupColumn("Modelo", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("Univ.Dir", ImGuiTableColumnFlags_WidthFixed, header_width("Univ.Dir", 64.0f));
            ImGui::TableSetupColumn("Intensidad", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("Color", ImGuiTableColumnFlags_WidthFixed, em(44));
            ImGui::TableSetupColumn("R", ImGuiTableColumnFlags_WidthFixed, em(46));
            ImGui::TableSetupColumn("G", ImGuiTableColumnFlags_WidthFixed, em(46));
            ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, em(46));
            ImGui::TableSetupColumn("W", ImGuiTableColumnFlags_WidthFixed, em(46));
            ImGui::TableSetupColumn("Pan", ImGuiTableColumnFlags_WidthFixed, em(52));
            ImGui::TableSetupColumn("Tilt", ImGuiTableColumnFlags_WidthFixed, em(52));
            ImGui::TableHeadersRow();

            // Multiselección de ImGui (clic, Ctrl, Shift y caja de arrastre) sobre índices de fila; la selección
            // resultante se vuelca al programador al final.
            const int count = static_cast<int>(snap.fixtures.size());
            sheet_selection.Clear();
            std::vector<char> was_selected(static_cast<std::size_t>(count), 0);
            for (int i = 0; i < count; ++i) {
                if (snap.fixtures[static_cast<std::size_t>(i)].selected) {
                    sheet_selection.SetItemSelected(static_cast<ImGuiID>(i), true);
                    was_selected[static_cast<std::size_t>(i)] = 1;
                }
            }
            constexpr ImGuiMultiSelectFlags ms_flags =
                ImGuiMultiSelectFlags_BoxSelect1d | ImGuiMultiSelectFlags_ClearOnEscape | ImGuiMultiSelectFlags_ClearOnClickVoid;
            sheet_selection.ApplyRequests(ImGui::BeginMultiSelect(ms_flags, sheet_selection.Size, count));

            const float font_scale = ImGui::GetStyle().FontScaleMain;
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f * font_scale, 6.0f * font_scale));
            for (int row = 0; row < count; ++row) {
                const FixtureView& f = snap.fixtures[static_cast<std::size_t>(row)];
                ImGui::TableNextRow(ImGuiTableRowFlags_None, 28.0f * font_scale);
                const bool row_selected = sheet_selection.Contains(static_cast<ImGuiID>(row));
                if (row_selected) {
                    const ImU32 sel_color = ImGui::GetColorU32(ImGuiCol_Header);
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, sel_color);
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, sel_color);
                }
                ImGui::TableNextColumn();
                char label[32];
                std::snprintf(label, sizeof(label), "%u", f.id);
                ImGui::SetNextItemSelectionUserData(row);
                bool tree_open = false;
                if (f.cell_count > 0) {
                    // Aparato multizona: fila raíz (Master) con las celdas 1.1 .. 1.N como hijas desplegables.
                    ImGuiTreeNodeFlags tree_flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_DrawLinesToNodes;
                    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
                    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0, 0, 0, 0));
                    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0, 0, 0, 0));
                    tree_open = ImGui::TreeNodeEx(label, tree_flags);
                    ImGui::PopStyleColor(3);
                } else {
                    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
                    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0, 0, 0, 0));
                    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0, 0, 0, 0));
                    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0)); // sin recuadro claro de foco
                    ImGui::Selectable(label, false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick);
                    ImGui::PopStyleColor(4);
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) begin_rename(f.id, f.name);
                if (ImGui::BeginPopupContextItem()) {
                    ImGui::TextDisabled("Luminaria %u · %s", f.id, f.model.c_str());
                    if (ImGui::MenuItem("Renombrar...")) begin_rename(f.id, f.name);
                    if (ImGui::MenuItem("Seleccionar")) run("Fixture " + std::to_string(f.id));
                    ImGui::EndPopup();
                }

                ImGui::TableNextColumn();
                ImGui::TextUnformatted(f.name.c_str());
                ImGui::TableNextColumn();
                ImGui::TextColored(kDim, "%s", f.model.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%u.%u", f.universe + 1u, f.address + 1u);

                const bool gh = snap.preview_cue && f.ghost; // celdas proyectadas por el Preview, teñidas de cian
                const auto proj = [&](float ghost, float real) { return gh && ghost >= 0.0f ? ghost : real; };
                const auto tint = [&] {
                    if (gh) ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, IM_COL32(34, 150, 175, 70));
                };
                const float s_dimmer = proj(f.ghost_dimmer, f.dimmer), s_red = proj(f.ghost_red, f.red), s_green = proj(f.ghost_green, f.green),
                            s_blue = proj(f.ghost_blue, f.blue), s_white = proj(f.ghost_white, f.white), s_pan = proj(f.ghost_pan, f.pan),
                            s_tilt = proj(f.ghost_tilt, f.tilt);
                ImGui::TableNextColumn();
                tint();
                const float intensity = f.has_dimmer ? s_dimmer : (f.has_rgb ? std::max({s_red, s_green, s_blue, s_white}) : -1.0f);
                if (intensity >= 0.0f) {
                    char pct[16];
                    std::snprintf(pct, sizeof(pct), "%.0f%%", static_cast<double>(intensity * 100.0f));
                    const bool blind_dim = f.blind_mask & (f.has_dimmer ? kBlindDimmer : (kBlindRed | kBlindGreen | kBlindBlue));
                    if (blind_dim) ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kBlind);
                    if (row_selected) ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0.3f)); // deja ver la franja de la fila
                    ImGui::ProgressBar(intensity, ImVec2(-FLT_MIN, 0), pct);
                    if (row_selected) ImGui::PopStyleColor();
                    if (blind_dim) ImGui::PopStyleColor();
                } else {
                    ImGui::TextDisabled("-");
                }

                ImGui::TableNextColumn();
                tint();
                if (f.has_rgb) {
                    const float w = std::max(s_white, 0.0f);
                    const ImVec4 col(std::min(1.0f, s_red + w), std::min(1.0f, s_green + w), std::min(1.0f, s_blue + w), 1.0f);
                    ImGui::PushID(static_cast<int>(f.id));
                    ImGui::ColorButton("##fixture_swatch", col, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder,
                                       ImVec2(32, ImGui::GetTextLineHeight()));
                    ImGui::PopID();
                } else {
                    ImGui::TextDisabled("-");
                }
                const std::pair<float, uint8_t> cells[] = {{s_red, kBlindRed},     {s_green, kBlindGreen}, {s_blue, kBlindBlue},
                                                           {s_white, kBlindWhite}, {s_pan, kBlindPan},     {s_tilt, kBlindTilt}};
                for (const auto& [v, bit] : cells) {
                    ImGui::TableNextColumn();
                    tint();
                    value_cell(v, (f.blind_mask & bit) != 0);
                }
                if (tree_open) {
                    // Filas hijas: una por celda, con su propia salida. El botón con su ID (1.k) la selecciona sola.
                    const float master = f.master_dimmer >= 0.0f ? f.master_dimmer : 1.0f;
                    for (int k = 1; k <= f.cell_count; ++k) {
                        const CellView& cell = f.cells[static_cast<std::size_t>(k - 1)];
                        ImGui::TableNextRow();
                        ImGui::PushID(k);
                        ImGui::TableNextColumn();
                        char cell_label[40];
                        std::snprintf(cell_label, sizeof(cell_label), "%u.%d##cell", f.id, k);
                        if (cell.selected) ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
                        if (ImGui::SmallButton(cell_label)) select(core::target_id(f.id, static_cast<uint32_t>(k)));
                        if (cell.selected) ImGui::PopStyleColor();
                        ImGui::SetItemTooltip("Selecciona solo esta celda (Ctrl+clic: suma o quita)");
                        ImGui::TableNextColumn();
                        ImGui::TextColored(kDim, "Celda %d", k);
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("%s", cell.has_rgb() ? "RGB" : "Dimmer");
                        ImGui::TableNextColumn();
                        ImGui::Text("%u.%u", f.universe + 1u, f.address + cell.offset + 1u);
                        ImGui::TableNextColumn();
                        if (cell.dimmer >= 0.0f) {
                            char pct[16];
                            std::snprintf(pct, sizeof(pct), "%.0f%%", static_cast<double>(cell.dimmer * master * 100.0f));
                            ImGui::ProgressBar(cell.dimmer, ImVec2(-FLT_MIN, 0), pct);
                        } else {
                            ImGui::TextDisabled("-");
                        }
                        ImGui::TableNextColumn();
                        if (cell.has_rgb()) {
                            const float w = std::max(cell.white, 0.0f);
                            ImGui::ColorButton("##cc", ImVec4(std::min(1.0f, cell.red + w), std::min(1.0f, cell.green + w), std::min(1.0f, cell.blue + w), 1.0f),
                                               ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder, ImVec2(32, ImGui::GetTextLineHeight()));
                        } else {
                            ImGui::TextDisabled("-");
                        }
                        for (const float v : {cell.red, cell.green, cell.blue, cell.white, -1.0f, -1.0f}) {
                            ImGui::TableNextColumn();
                            value_cell(v, false);
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
            }
            ImGui::PopStyleVar();
            sheet_selection.ApplyRequests(ImGui::EndMultiSelect());

            // Volcar al programador solo lo que cambió en la hoja: las filas recién marcadas se agregan enteras (Master y
            // celdas), las desmarcadas se quitan completas; lo demás (p. ej. celdas sueltas) se conserva tal cual.
            std::vector<uint32_t> targets = snap.selection;
            bool changed = false;
            for (int i = 0; i < count; ++i) {
                const bool now = sheet_selection.Contains(static_cast<ImGuiID>(i));
                if (now == (was_selected[static_cast<std::size_t>(i)] != 0)) continue;
                changed = true;
                const uint32_t id = snap.fixtures[static_cast<std::size_t>(i)].id;
                const auto affected = fixture_targets(id);
                if (now) {
                    for (const uint32_t t : affected) {
                        if (std::find(targets.begin(), targets.end(), t) == targets.end()) targets.push_back(t);
                    }
                } else {
                    std::erase_if(targets, [&](uint32_t t) { return std::find(affected.begin(), affected.end(), t) != affected.end(); });
                }
            }
            if (changed) apply_selection_exact(targets, "Selección");
            ImGui::EndTable();
        }
        ImGui::End();
    }

    // Aparatos que se mueven al arrastrar el destino `grabbed`: toda la selección si está seleccionado, o solo su aparato.
    // Cada aparato aparece una vez aunque tenga varias celdas seleccionadas.
    [[nodiscard]] std::vector<uint32_t> drag_fixtures(uint32_t grabbed, bool grabbed_selected) const {
        std::vector<uint32_t> out;
        const auto add = [&](uint32_t target) {
            const uint32_t id = core::target_fixture(target);
            if (layout_shows(id) && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
        };
        if (grabbed_selected) {
            for (const uint32_t t : snap.selection) add(t);
        } else {
            add(grabbed);
        }
        return out;
    }

    // Aparatos con algo seleccionado (Master o celdas), cada uno una vez.
    [[nodiscard]] std::size_t selected_fixture_count() const {
        return static_cast<std::size_t>(std::count_if(snap.fixtures.begin(), snap.fixtures.end(), [](const FixtureView& f) { return f.selected; }));
    }

    // Destinos de un aparato: Master + celdas.
    [[nodiscard]] std::vector<uint32_t> fixture_targets(uint32_t fixture) const {
        std::vector<uint32_t> out{fixture};
        for (const auto& f : snap.fixtures) {
            if (f.id != fixture) continue;
            for (int k = 1; k <= f.cell_count; ++k) out.push_back(core::target_id(fixture, static_cast<uint32_t>(k)));
        }
        return out;
    }

    // Línea de comando "Fixture ..." para un conjunto de destinos: "5" si el aparato está entero seleccionado, "5.3" por
    // cada celda suelta (y "5.0" para el Master solo).
    [[nodiscard]] std::string selection_command(const std::vector<uint32_t>& targets) const {
        std::vector<uint32_t> fixtures;
        for (const uint32_t t : targets) {
            if (std::find(fixtures.begin(), fixtures.end(), core::target_fixture(t)) == fixtures.end()) fixtures.push_back(core::target_fixture(t));
        }
        std::string line = "Fixture";
        bool first = true;
        const auto emit = [&](const std::string& token) {
            line += (first ? " " : " + ") + token;
            first = false;
        };
        for (const uint32_t fixture : fixtures) {
            const auto all = fixture_targets(fixture);
            const bool whole = std::all_of(all.begin(), all.end(), [&](uint32_t t) { return std::find(targets.begin(), targets.end(), t) != targets.end(); });
            if (whole) {
                emit(std::to_string(fixture));
                continue;
            }
            for (const uint32_t t : targets) {
                if (core::target_fixture(t) == fixture) emit(core::target_instance(t) == 0 ? std::to_string(fixture) + ".0" : core::format_sub_fixture(core::from_target(t)));
            }
        }
        return line;
    }

    // Clic en un destino: el ID de un aparato (borde del bloque / aparato simple) lo selecciona entero; "id.k" solo esa celda.
    // Con Ctrl alterna (un aparato entero se quita completo si ya lo estaba).
    void select(uint32_t id) {
        const bool whole = core::target_instance(id) == 0;
        if (!ImGui::GetIO().KeyCtrl) {
            run(whole ? "Fixture " + std::to_string(id) : "Fixture " + core::format_sub_fixture(core::from_target(id)));
            return;
        }
        std::vector<uint32_t> targets = snap.selection;
        const std::vector<uint32_t> affected = whole ? fixture_targets(id) : std::vector<uint32_t>{id};
        const bool all_selected = std::all_of(affected.begin(), affected.end(), [&](uint32_t t) { return std::find(targets.begin(), targets.end(), t) != targets.end(); });
        if (all_selected) {
            std::erase_if(targets, [&](uint32_t t) { return std::find(affected.begin(), affected.end(), t) != affected.end(); });
        } else {
            for (const uint32_t t : affected) {
                if (std::find(targets.begin(), targets.end(), t) == targets.end()) targets.push_back(t);
            }
        }
        if (targets.empty()) {
            run("Clear");
            return;
        }
        run(selection_command(targets));
    }

    void draw_cue_display(float scale) {
        const float big = ImGui::GetStyle().FontSizeBase * scale;
        if (ImGui::BeginTable("cue_display", 2, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextColumn();
            ImGui::TextColored(kDim, "CUE ACTUAL");
            ImGui::PushFont(nullptr, big);
            ImGui::TextColored(kGo, "%s", format_cue(snap.current).c_str()); // verde: cue en vivo
            ImGui::PopFont();
            ImGui::TextUnformatted(snap.current_name.empty() ? " " : snap.current_name.c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(kDim, "PRÓXIMO");
            ImGui::PushFont(nullptr, big);
            ImGui::TextColored(kAccent, "%s", snap.awaiting_restart ? kRestartTitle : format_cue(snap.next).c_str()); // ámbar: en espera
            ImGui::PopFont();
            if (snap.awaiting_restart) {
                ImGui::TextColored(kAccent, "%s", kRestartHint);
            } else {
                ImGui::TextColored(kDim, "%s", snap.next_name.empty() ? " " : snap.next_name.c_str());
            }
            ImGui::EndTable();
        }
        char overlay[48];
        std::snprintf(overlay, sizeof(overlay), "%s%s", transport_name(snap.transport), snap.fading ? "  ·  FUNDIDO" : "");
        const float progress = snap.fading ? snap.progress : (snap.current ? 1.0f : 0.0f);
        ImGui::ProgressBar(progress, ImVec2(-FLT_MIN, ImGui::GetFrameHeight()), overlay);
    }

    void draw_transport(float height) {
        const float w = ImGui::GetContentRegionAvail().x;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float unit = (w - spacing * 2) / 4.0f;
        if (big_button("ATRÁS", ImVec2(unit, height), kBtnBack)) run("Back");
        ImGui::SameLine();
        if (big_button("PAUSA", ImVec2(unit, height), snap.transport == core::TransportState::Paused ? kBtnPaused : kBtnPause)) {
            run("Pause");
        }
        ImGui::SameLine();
        if (big_button(go_label(snap.awaiting_restart), ImVec2(-FLT_MIN, height), go_color(snap.awaiting_restart))) run("Go");
    }

    // La cruza manual vive en el PlaybackEngine del ejecutor activo: se traslada si cambia el ejecutor y se
    // restablece si el motor la perdió (Show nuevo, carga de show).
    void sync_manual_crossfade(int exec) {
        engine.with_state([&](Engine::State& st) {
            if (manual_exec != 0 && manual_exec != exec) {
                if (auto* pb = st.executors.playback(manual_exec)) pb->set_manual_crossfade(false);
            }
            if (auto* pb = st.executors.playback(exec); pb && pb->manual_crossfade() != xfade_manual) {
                pb->set_manual_crossfade(xfade_manual, xfade_pos);
            }
        });
        manual_exec = xfade_manual ? exec : 0;
    }

    // Fader de cuelist: Master (nivel de salida del ejecutor activo) o Cruza Manual (la mano marca el crossfade
    // al cue siguiente; cada recorrido completo, en cualquier sentido, es un cue).
    void draw_cue_fader() {
        const int exec = snap.selected_exec;
        const ExecutorView& e = exec_view(exec);
        sync_manual_crossfade(exec);
        if (ImGui::RadioButton("Master", !xfade_manual)) xfade_manual = false;
        ImGui::SameLine();
        if (ImGui::RadioButton("Cruza Manual", xfade_manual)) xfade_manual = true;
        ImGui::SetItemTooltip("Lleva el fader de un extremo al otro para pasar al cue siguiente a tu ritmo.\n"
                              "El tiempo del cue no corre mientras cruzas a mano.");
        sync_manual_crossfade(exec);

        // Fader de altura estándar (130 px) con su etiqueta a la derecha, en una sola línea.
        const ImGuiID master_id = ImGui::GetID("##exec_master");
        float& pct = float_edits[master_id];
        if (ImGui::GetActiveID() != master_id) pct = e.level * 100.0f;
        const auto side_label = [&](const std::string& text) {
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(kDim, "%s", text.c_str());
        };
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 20.0f);
        ImGui::SetNextItemWidth(130.0f);
        if (!xfade_manual) {
            if (with_wheel(ImGui::SliderFloat("##exec_master", &pct, 0.0f, 100.0f, "", ImGuiSliderFlags_AlwaysClamp), pct, 0.0f, 100.0f)) {
                const float v = pct / 100.0f;
                engine.with_state([&](Engine::State& st) { st.executors.set_level(exec, v); });
                engine.mark_dirty();
                invalidate();
            }
            ImGui::SetItemTooltip("Intensidad de salida del Ejecutor %d (%s)", exec, e.name.c_str());
            char text[16];
            std::snprintf(text, sizeof(text), "%.0f%%", static_cast<double>(pct));
            side_label(text);
            ImGui::PopStyleVar();
            return;
        }
        if (with_wheel(ImGui::SliderFloat("##xfade", &xfade_pos, 0.0f, 1.0f, "", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput),
                       xfade_pos, 0.0f, 1.0f)) {
            const float v = xfade_pos;
            const bool ok = engine.with_state([&](Engine::State& st) {
                auto* pb = st.executors.playback(exec);
                return pb && pb->set_manual_position(v);
            });
            if (!ok) {
                simple_status = "Cruza Manual: no hay cue siguiente en el Ejecutor " + std::to_string(exec);
                simple_status_ok = false;
            }
            invalidate();
        }
        ImGui::SetItemTooltip("Cruza Manual: lleva el fader de un extremo al otro para pasar al cue siguiente");
        side_label(snap.fading ? [&] { char t[16]; std::snprintf(t, sizeof(t), "%.0f%%", static_cast<double>(snap.progress * 100.0f)); return std::string(t); }()
                               : (snap.next ? "Cue " + format_cue(snap.next) : std::string("--")));
        ImGui::PopStyleVar();
    }

    void draw_playback() {
        min_panel_size(360, 200);
        if (!ImGui::Begin(kPlayback, &show_playback)) {
            ImGui::End();
            return;
        }
        const auto& sel = exec_view(snap.selected_exec);
        const int exec = sel.exec; // las ediciones de la tabla van a la cuelist de este ejecutor
        ImGui::TextColored(kAccent, "Ejecutor %d · %s", sel.exec, sel.name.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Renombrar")) begin_exec_rename(sel.exec, sel.name);
        ImGui::SameLine();
        text_wrapped_colored(kDim, "(Select Exec <n> o botón SELECC. en Ejecutores)");
        mib_controls(sel);
        draw_cue_display(2.6f);
        ImGui::Spacing();
        draw_transport(64.0f);

        ImGui::SeparatorText("Grabar");
        stepper_float("Cue", record_number, 1.0f, 0.001f, 99999.0f, "%g");
        ImGui::SameLine(0, 24);
        stepper_float("Tiempo (s)", record_fade, 0.5f, 0.0f, 3600.0f, "%g");
        ImGui::SameLine();
        if (ImGui::Button("Grabar Cue")) {
            char line[96];
            std::snprintf(line, sizeof(line), "Record Cue %g Fade %g", static_cast<double>(record_number),
                          static_cast<double>(record_fade));
            run(line);
            record_number = std::floor(record_number) + 1.0f;
        }

        ImGui::SeparatorText("Lista de Cues · clic: editar · doble clic en el número: Ir a");
        if (exec == 1) {
            ImGui::SmallButton("Arrastrar lista de cues a un ejecutor");
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                const int main_exec = 1;
                ImGui::SetDragDropPayload(kCuelistPayload, &main_exec, sizeof(main_exec));
                ImGui::Text("Lista principal (%zu cues) -> soltar en Ejecutores", snap.cues.size());
                ImGui::EndDragDropSource();
            }
        }
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV;
        const float cues_min_w = em(52 + 116 + 190 + 120) + em(60) * 3.0f + em(120) * 2.0f + ImGui::GetStyle().CellPadding.x * 18.0f;
        if (begin_fit_table("cues", 9, flags, cues_min_w)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Cue", ImGuiTableColumnFlags_WidthFixed, em(52));
            ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            // Pesos en píxeles: cada columna recibe al menos el ancho de su cabecera en español.
            ImGui::TableSetupColumn("T. Entrada", ImGuiTableColumnFlags_WidthStretch, header_width("T. Entrada", 60.0f) / 160.0f);
            ImGui::TableSetupColumn("T. Salida", ImGuiTableColumnFlags_WidthStretch, header_width("T. Salida", 60.0f) / 160.0f);
            ImGui::TableSetupColumn("Espera", ImGuiTableColumnFlags_WidthStretch, header_width("Espera", 52.0f) / 160.0f);
            ImGui::TableSetupColumn("Disparo", ImGuiTableColumnFlags_WidthFixed, em(116));
            ImGui::TableSetupColumn("MIB", ImGuiTableColumnFlags_WidthFixed, em(190));
            ImGui::TableSetupColumn("CMD", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Notas / Info", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < snap.cues.size(); ++i) {
                const CueView& c = snap.cues[i];
                const float number = c.number;
                const bool active = snap.current && core::same_cue_number(*snap.current, number);
                const bool armed = !active && !snap.awaiting_restart && snap.next && core::same_cue_number(*snap.next, number);
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                if (active) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(kGo.x, kGo.y, kGo.z, 0.30f)));
                if (armed) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.20f)));
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                const std::string label = format_cue(number);
                ImGui::PushStyleColor(ImGuiCol_Text, active ? kGo : armed ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_Text));
                ImGui::Selectable(label.c_str(), active, ImGuiSelectableFlags_AllowDoubleClick);
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) run("Goto Cue " + label);
                ImGui::SetItemTooltip("Doble clic: ir al Cue %s (%zu valores) · clic derecho: más opciones", label.c_str(), c.values);
                if (ImGui::BeginPopupContextItem("cue_menu")) {
                    ImGui::TextDisabled("Cue %s · %s", label.c_str(), c.name.c_str());
                    if (ImGui::MenuItem(term(Term::GotoThisCue))) run("Goto Cue " + label);
                    if (ImGui::MenuItem("Editar (cargar en el programador)")) run("Edit Cue " + label);
                    if (ImGui::MenuItem("Actualizar (fusionar programador)")) {
                        run("Update Cue " + label + (prefer_cue_only ? " CueOnly" : ""));
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Eliminar Cue...")) confirm_delete("Delete Cue " + label, "el Cue " + label + " '" + c.name + "'");
                    ImGui::EndPopup();
                }

                ImGui::TableNextColumn();
                if (std::string name; edit_text("##name", c.name, name)) {
                    edit_cue(exec, "Nombre de Cue", [&](core::Cuelist& list) { return list.set_cue_name(number, name); });
                }
                float fade_in = c.fade_in, fade_out = c.fade_out, delay = c.delay;
                bool times = false;
                ImGui::TableNextColumn();
                times |= edit_seconds("##in", c.fade_in, fade_in);
                ImGui::TableNextColumn();
                times |= edit_seconds("##out", c.fade_out, fade_out);
                ImGui::TableNextColumn();
                times |= edit_seconds("##delay", c.delay, delay);
                ImGui::SetItemTooltip(c.trigger == core::TriggerType::Follow
                                          ? "Seguir: segundos de espera tras terminar el fundido del cue anterior"
                                          : "Espera antes de empezar el fundido de este cue");
                if (times) {
                    edit_cue(exec, "Tiempos de Cue",
                             [&](core::Cuelist& list) { return list.set_cue_times(number, fade_in, fade_out, delay); });
                }

                ImGui::TableNextColumn();
                int trigger = static_cast<int>(c.trigger);
                ImGui::SetNextItemWidth(c.trigger == core::TriggerType::Time ? 76.0f : -FLT_MIN);
                if (ImGui::Combo("##trig", &trigger, "Manual (GO)\0Seguir\0Tiempo\0")) {
                    const auto type = static_cast<core::TriggerType>(trigger);
                    const float t = c.trigger_time;
                    edit_cue(exec, "Disparo de Cue", [&](core::Cuelist& list) { return list.set_cue_trigger(number, type, t); });
                }
                ImGui::SetItemTooltip("Manual: con GO · Seguir: al terminar el fundido del cue anterior · "
                                      "Tiempo: N s después de arrancar el cue anterior");
                if (c.trigger == core::TriggerType::Time) {
                    ImGui::SameLine();
                    if (float t = c.trigger_time; edit_seconds("##trig_time", c.trigger_time, t)) {
                        edit_cue(exec, "Disparo de Cue",
                                 [&](core::Cuelist& list) { return list.set_cue_trigger(number, core::TriggerType::Time, t); });
                    }
                }
                ImGui::TableNextColumn();
                cue_mib_controls(exec, c, sel.mib, sel.mib_time, 70.0f);
                ImGui::TableNextColumn();
                cue_cmd_cell(exec, c);
                ImGui::TableNextColumn();
                if (std::string notes; edit_text("##notes", c.notes, notes)) {
                    edit_cue(exec, "Notas de Cue", [&](core::Cuelist& list) { return list.set_cue_notes(number, notes); });
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::End();
    }

    void draw_command_line() {
        const float input_height = ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing();
        if (ImGui::BeginChild("history", ImVec2(0, -input_height), ImGuiChildFlags_Borders)) {
            for (const auto& e : history) {
                switch (e.kind) {
                case HistoryEntry::Kind::Command: ImGui::Text("> %s", e.text.c_str()); break;
                case HistoryEntry::Kind::Ok: ImGui::TextColored(kDim, "%s", e.text.c_str()); break;
                case HistoryEntry::Kind::Error: ImGui::TextColored(kError, "%s", e.text.c_str()); break;
                }
            }
            if (scroll_history) ImGui::SetScrollHereY(1.0f);
            scroll_history = false;
        }
        ImGui::EndChild();

        ImGui::SetNextItemWidth(-FLT_MIN);
        if (focus_command) {
            ImGui::SetKeyboardFocusHere();
            focus_command = false;
        }
        constexpr ImGuiInputTextFlags flags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory |
                                              ImGuiInputTextFlags_CallbackAlways;
        if (ImGui::InputTextWithHint("##command", "1 Thru 4 @ 50 · Fixture 1 Thru 4 At 50 · Group 2 At Preset 1.3 · Record Cue 1 Fade 3 · Go",
                                     &command, flags, history_callback, this)) {
            submit(command);
            command.clear();
            focus_command = true;
        }
        // Confirmación de sintaxis en vivo (el parser no toca el estado): las tres sintaxis se validan igual.
        if (const std::string_view typed = command; typed.find_first_not_of(' ') == std::string_view::npos) {
            ImGui::TextColored(kDim, "Sintaxis Rápida: 1 Thru 5 @ 50 · Sintaxis Estructurada: Fixture 1 + 3 Color \"Rojo\" · Atajos Directos: P3 · Macros: Odd, Even, Park");
        } else if (const auto parsed = core::parse_command(command); parsed.ok) {
            ImGui::TextColored(kGo, "Sintaxis correcta · Enter / Please para ejecutar");
        } else {
            ImGui::TextColored(kError, "%s", parsed.error.c_str());
        }
    }

    // Flechas arriba/abajo: navegar por los comandos anteriores. Además coloca el cursor al final tras
    // componer con Command Keys (el foco por teclado seleccionaría todo el texto).
    static int history_callback(ImGuiInputTextCallbackData* data) {
        auto* self = static_cast<Impl*>(data->UserData);
        if (data->EventFlag == ImGuiInputTextFlags_CallbackAlways) {
            if (self->cursor_to_end) {
                data->CursorPos = data->SelectionStart = data->SelectionEnd = data->BufTextLen;
                self->cursor_to_end = false;
            }
            return 0;
        }
        if (data->EventFlag != ImGuiInputTextFlags_CallbackHistory || self->command_history.empty()) return 0;
        const int size = static_cast<int>(self->command_history.size());
        int& pos = self->history_pos;
        if (data->EventKey == ImGuiKey_UpArrow) {
            pos = pos < 0 ? size - 1 : std::max(0, pos - 1);
        } else if (data->EventKey == ImGuiKey_DownArrow && pos >= 0) {
            pos = pos + 1 >= size ? -1 : pos + 1;
        }
        const std::string text = pos >= 0 ? self->command_history[static_cast<std::size_t>(pos)] : std::string();
        data->DeleteChars(0, data->BufTextLen);
        data->InsertChars(0, text.c_str());
        return 0;
    }

    // --------------------------------------------------------------- modo Simple

    // --- Cues del ejecutor activo (ventana flotante): lista con fades y edición rápida del cue seleccionado.

    // Guarda el show en su archivo si ya tiene uno (cambios de tiempos persistentes al momento).
    void persist_show(const char* what) {
        if (current_show.empty()) {
            simple_status = std::string(what) + " (guarda el show para conservarlo)";
        } else {
            const auto result = engine.execute("Save Show " + current_show);
            simple_status = result.ok ? std::string(what) + " y guardado en " + core::showfile_path(current_show) : result.text;
            simple_status_ok = result.ok;
            return;
        }
        simple_status_ok = true;
    }

    // Tiempos de un cue del ejecutor seleccionado (el que muestra la pestaña Cues).
    void set_cue_times(const CueView& cue, float fade_in, float fade_out, float delay) {
        fade_in = std::clamp(fade_in, 0.0f, 600.0f);
        fade_out = std::clamp(fade_out, 0.0f, 600.0f);
        delay = std::clamp(delay, 0.0f, 600.0f);
        const float number = cue.number;
        if (!edit_cue(snap.selected_exec, "Tiempos de Cue",
                      [&](core::Cuelist& list) { return list.set_cue_times(number, fade_in, fade_out, delay); })) {
            return;
        }
        char msg[128];
        std::snprintf(msg, sizeof(msg), "Cue %s: entrada %.1fs / salida %.1fs / espera %.1fs", format_cue(number).c_str(),
                      static_cast<double>(fade_in), static_cast<double>(fade_out), static_cast<double>(delay));
        persist_show(msg);
    }

    // Nombre o notas de un cue del ejecutor seleccionado.
    // Edición múltiple: aplica el cambio de tiempo a todos los cues marcados; cada uno conserva sus otros tiempos.
    void set_cues_times(const std::vector<CueView>& cues, std::optional<float> fade_in, std::optional<float> fade_out, std::optional<float> delay) {
        const auto clamp = [](float v) { return std::clamp(v, 0.0f, 600.0f); };
        if (!edit_cue(snap.selected_exec, "Tiempos de Cues", [&](core::Cuelist& list) {
                bool ok = false;
                for (const auto& c : cues) {
                    ok |= list.set_cue_times(c.number, clamp(fade_in.value_or(c.fade_in)), clamp(fade_out.value_or(c.fade_out)),
                                             clamp(delay.value_or(c.delay)));
                }
                return ok;
            })) {
            return;
        }
        persist_show(("Tiempos de " + std::to_string(cues.size()) + " cues").c_str());
    }

    void set_cue_text(const CueView& cue, bool notes, std::string text) {
        const float number = cue.number;
        if (!edit_cue(snap.selected_exec, notes ? "Notas de Cue" : "Nombre de Cue", [&](core::Cuelist& list) {
                return notes ? list.set_cue_notes(number, std::move(text)) : list.set_cue_name(number, std::move(text));
            })) {
            return;
        }
        persist_show(("Cue " + format_cue(number) + (notes ? ": notas actualizadas" : ": nombre actualizado")).c_str());
    }

    // Como edit_text, en varias líneas.
    bool edit_multiline(const char* label, const std::string& current, std::string& out, ImVec2 size) {
        const ImGuiID id = ImGui::GetID(label);
        std::string& buffer = text_edits[id];
        if (ImGui::GetActiveID() != id) buffer = current;
        ImGui::InputTextMultiline(label, &buffer, size);
        if (!ImGui::IsItemDeactivatedAfterEdit()) return false;
        out = buffer;
        return true;
    }

    // Fila de ajuste: -1s, -0.5s, valor editable, +0.5s, +1s.
    void fade_stepper(const char* id, const char* title, float value, const std::function<void(float)>& apply) {
        ImGui::PushID(id);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(title);
        ImGui::SameLine(110);
        const ImVec2 b(64, 44);
        if (big_button("-1s", b, nullptr, 1.1f)) apply(value - 1.0f);
        ImGui::SameLine();
        if (big_button("-0.5", b, nullptr, 1.1f)) apply(value - 0.5f);
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
        if (float edited = value; edit_seconds("##value", value, edited, 90.0f)) apply(edited);
        ImGui::PopFont();
        ImGui::EndGroup();
        ImGui::SameLine();
        if (big_button("+0.5", b, nullptr, 1.1f)) apply(value + 0.5f);
        ImGui::SameLine();
        if (big_button("+1s", b, nullptr, 1.1f)) apply(value + 1.0f);
        ImGui::PopID();
    }

    // Coloca el siguiente elemento a la derecha si cabe; si no, en una fila nueva.
    static void text_wrapped_colored(const ImVec4& color, const char* fmt, ...) IM_FMTARGS(2) {
        va_list args;
        va_start(args, fmt);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextV(fmt, args);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        va_end(args);
    }

    static void flow_next(std::size_t index, float item_width, float spacing, float& used) {
        const float avail = ImGui::GetContentRegionAvail().x; // el cursor está al inicio de la fila
        if (index && used + spacing + item_width <= avail) {
            ImGui::SameLine(0, spacing);
            used += spacing + item_width;
        } else {
            if (index) ImGui::Spacing();
            used = item_width;
        }
    }

    [[nodiscard]] bool cue_marked(float n) const {
        return std::any_of(cue_multi.begin(), cue_multi.end(), [&](float m) { return core::same_cue_number(m, n); });
    }

    // ELIMINAR / Supr sobre la tabla: uno = confirmación estándar; varios = un único diálogo de seguridad.
    void request_delete_cues() {
        std::vector<const CueView*> sel;
        for (const auto& c : snap.cues) {
            if (cue_marked(c.number)) sel.push_back(&c);
        }
        if (sel.empty() && simple_cue) {
            for (const auto& c : snap.cues) {
                if (core::same_cue_number(c.number, *simple_cue)) sel.push_back(&c);
            }
        }
        if (sel.empty()) return;
        if (sel.size() == 1) {
            confirm_delete("Delete Cue " + format_cue(sel[0]->number), "el Cue " + format_cue(sel[0]->number) + " '" + sel[0]->name + "'");
            return;
        }
        delete_command.clear();
        delete_commands.clear();
        for (const auto* c : sel) delete_commands.push_back("Delete Cue " + format_cue(c->number));
        delete_label = std::to_string(sel.size()) + " cues";
        open_delete = true;
    }

    void draw_simple_cues() {
        const ExecutorView& active = exec_view(snap.selected_exec);
        if (snap.cues.empty()) {
            ImGui::TextColored(kDim, "El Ejecutor %d (%s) todavía no tiene cues: usa GRABAR para guardar la primera escena.",
                               active.exec, active.name.c_str());
            return;
        }
        // Selección por defecto: el cue en reproducción o el primero.
        const auto find = [&](std::optional<float> n) -> const CueView* {
            if (!n) return nullptr;
            for (const auto& c : snap.cues) {
                if (core::same_cue_number(c.number, *n)) return &c;
            }
            return nullptr;
        };
        if (!find(simple_cue)) simple_cue = snap.current && find(snap.current) ? snap.current : std::optional<float>(snap.cues.front().number);
        const CueView* selected = find(simple_cue);

        // El panel de edición conserva un ancho mínimo para sus pasos de tiempo y botones.
        constexpr float kEditMin = 520.0f; // los pasos de tiempo (-1s -0.5 [valor] +0.5 +1s) con su etiqueta miden ~490 px
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const float list_w = std::max(380.0f, std::min(avail_w * 0.60f, avail_w - kEditMin - ImGui::GetStyle().ItemSpacing.x));
        if (ImGui::BeginChild("simple_cue_list", ImVec2(list_w, 0), ImGuiChildFlags_Borders)) {
            ImGui::TextColored(kAccent, "Lista de Cues · Ejecutor %d · %s", active.exec, active.name.c_str());
            if (selected) {
                // Barra de herramientas única: Ir a cue · Prever · Eliminar.
                draw_cue_goto_preview(selected->number, em(150), em(30));
                ImGui::SameLine();
                if (ImGui::Button((std::string(term(Term::Delete)) + "##del_cue").c_str(), ImVec2(0, em(30)))) request_delete_cues();
            }
            mib_controls(active);
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.15f);
            constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                                              ImGuiTableFlags_BordersInnerV;
            // Columnas de tiempo con el ancho de su cabecera o de "000.0 s"; con poco ancho la tabla se desplaza en
            // horizontal en lugar de recortar Nombre y Notas.
            if (ImGui::BeginTable("simple_cues", 6, flags | ImGuiTableFlags_ScrollX)) {
                const float time_w = header_width("000.0 s", header_width("Entrada", 0.0f));
                ImGui::TableSetupScrollFreeze(1, 1);
                ImGui::TableSetupColumn("Cue", ImGuiTableColumnFlags_WidthFixed, header_width("> 000.00", 64.0f));
                ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthFixed, em(160.0f));
                ImGui::TableSetupColumn("Entrada", ImGuiTableColumnFlags_WidthFixed, time_w);
                ImGui::TableSetupColumn("Salida", ImGuiTableColumnFlags_WidthFixed, time_w);
                ImGui::TableSetupColumn("Espera", ImGuiTableColumnFlags_WidthFixed, time_w);
                ImGui::TableSetupColumn("Notas / Info", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                ImGui::TableHeadersRow();
                for (std::size_t row = 0; row < snap.cues.size(); ++row) {
                    const auto& c = snap.cues[row];
                    ImGui::PushID(static_cast<int>(row)); // ID único por fila (selectable y menú contextual)
                    const bool playing = snap.current && core::same_cue_number(*snap.current, c.number);
                    const bool is_selected = cue_marked(c.number) || (cue_multi.empty() && selected && core::same_cue_number(selected->number, c.number));
                    ImGui::TableNextRow(ImGuiTableRowFlags_None, 36.0f);
                    if (playing) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(0.96f, 0.72f, 0.24f, 0.25f)));
                    ImGui::TableNextColumn();
                    const std::string label = (playing ? "> " : "  ") + format_cue(c.number);
                    ImGui::PushStyleColor(ImGuiCol_Text, playing ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_Text));
                    if (ImGui::Selectable(label.c_str(), is_selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick,
                                          ImVec2(0, 30))) {
                        const ImGuiIO& kio = ImGui::GetIO();
                        if (kio.KeyShift && cue_anchor) {
                            // Rango continuo entre el ancla y la fila pulsada.
                            std::size_t a = row, b = row;
                            for (std::size_t i = 0; i < snap.cues.size(); ++i) {
                                if (core::same_cue_number(snap.cues[i].number, *cue_anchor)) a = i;
                            }
                            if (a > b) std::swap(a, b);
                            if (!kio.KeyCtrl) cue_multi.clear();
                            for (std::size_t i = a; i <= b; ++i) {
                                if (!cue_marked(snap.cues[i].number)) cue_multi.push_back(snap.cues[i].number);
                            }
                        } else if (kio.KeyCtrl) {
                            if (cue_multi.empty() && simple_cue) cue_multi.push_back(*simple_cue);
                            if (cue_marked(c.number)) {
                                std::erase_if(cue_multi, [&](float m) { return core::same_cue_number(m, c.number); });
                            } else {
                                cue_multi.push_back(c.number);
                            }
                            cue_anchor = c.number;
                        } else {
                            cue_multi = {c.number};
                            cue_anchor = c.number;
                        }
                        simple_cue = c.number;
                        if (preview_cue_num) preview_cue_num = c.number; // con Preview activo, la fila elegida se previsualiza
                    }
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) run("Goto Cue " + format_cue(c.number));
                    ImGui::PopStyleColor();
                    if (ImGui::BeginPopupContextItem("simple_cue_menu")) {
                        simple_cue = c.number;
                        ImGui::TextDisabled("Cue %s · %s", format_cue(c.number).c_str(), c.name.c_str());
                        if (ImGui::MenuItem(term(Term::GotoThisCue))) run("Goto Cue " + format_cue(c.number));
                        if (ImGui::MenuItem("Eliminar Cue...")) {
                            if (!cue_marked(c.number)) cue_multi = {c.number};
                            request_delete_cues();
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(c.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::Text("%.1f s", static_cast<double>(c.fade_in));
                    ImGui::TableNextColumn();
                    ImGui::Text("%.1f s", static_cast<double>(c.fade_out));
                    ImGui::TableNextColumn();
                    ImGui::Text("%.1f s", static_cast<double>(c.delay));
                    ImGui::TableNextColumn();
                    ImGui::TextColored(kDim, "%s", c.notes.c_str());
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::PopFont();
            const bool typing = ImGui::GetIO().WantTextInput;
            if (!typing && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
                ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
                request_delete_cues();
            }
        }
        ImGui::EndChild();
        if (!selected) return;

        ImGui::SameLine();
        // Margen interior (sobre todo a la derecha): los controles no rozan el borde de la ventana.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(6.0f), em(4.0f)));
        const bool edit_open = ImGui::BeginChild("simple_cue_edit", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar();
        if (!edit_open) {
            ImGui::EndChild();
            return;
        }
        const CueView cue = *selected; // copia: aplicar invalida la vista en el próximo frame
        std::vector<CueView> multi;
        std::vector<float> multi_numbers;
        if (cue_multi.size() > 1) {
            for (const auto& c : snap.cues) {
                if (cue_marked(c.number)) {
                    multi.push_back(c);
                    multi_numbers.push_back(c.number);
                }
            }
        }
        const bool batch = multi.size() > 1;
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
        if (batch) ImGui::TextColored(kAccent, "Edición Múltiple (%zu cues seleccionados)", multi.size());
        else ImGui::TextColored(kAccent, "Cue %s", format_cue(cue.number).c_str());
        ImGui::PopFont();
        if (!batch) {
            ImGui::TextColored(kDim, "Nombre");
            if (std::string name; edit_text("##simple_name", cue.name, name)) set_cue_text(cue, false, std::move(name));
            ImGui::TextColored(kDim, "Notas / Info (ej. \"Entra cuando el actor se va\")");
            if (std::string notes; edit_multiline("##simple_notes", cue.notes, notes, ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 3.5f))) {
                set_cue_text(cue, true, std::move(notes));
            }
            ImGui::TextColored(kDim, "CMD (se ejecuta al disparar el cue, ej. \"Go Exec 2; Macro 4\")");
            if (std::string cmd; edit_text("##simple_cmd", cue.cmd, cmd)) {
                if (apply_cue_cmd(active.exec, cue.number, cmd)) persist_show(("CMD del Cue " + format_cue(cue.number)).c_str());
            }
        } else {
            ImGui::TextColored(kDim, "Los tiempos y el MIB se aplican a todos los cues marcados.");
        }
        ImGui::Spacing();
        ImGui::Checkbox("Tiempo de Entrada y de Salida iguales", &simple_fade_link);
        if (simple_fade_link) {
            fade_stepper("fade", "Tiempo", cue.fade_in, [&](float v) {
                if (batch) set_cues_times(multi, v, v, std::nullopt);
                else set_cue_times(cue, v, v, cue.delay);
            });
        } else {
            fade_stepper("in", "Entrada", cue.fade_in, [&](float v) {
                if (batch) set_cues_times(multi, v, std::nullopt, std::nullopt);
                else set_cue_times(cue, v, cue.fade_out, cue.delay);
            });
            fade_stepper("out", "Salida", cue.fade_out, [&](float v) {
                if (batch) set_cues_times(multi, std::nullopt, v, std::nullopt);
                else set_cue_times(cue, cue.fade_in, v, cue.delay);
            });
        }
        fade_stepper("delay", "Espera", cue.delay, [&](float v) {
            if (batch) set_cues_times(multi, std::nullopt, std::nullopt, v);
            else set_cue_times(cue, cue.fade_in, cue.fade_out, v);
        });
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("MIB");
        ImGui::SameLine(110);
        if (cue_mib_controls(active.exec, cue, active.mib, active.mib_time, 90.0f, batch ? &multi_numbers : nullptr)) {
            persist_show(batch ? "MIB de los cues seleccionados" : ("MIB del Cue " + format_cue(cue.number)).c_str());
        }
        if (batch) {
            ImGui::Spacing();
            ImGui::PushTextWrapPos(0.0f);
            text_wrapped_colored(kDim, "Los valores mostrados son los del último cue marcado. Los cambios se pueden deshacer con DESHACER.");
            ImGui::PopTextWrapPos();
            ImGui::EndChild();
            return;
        }
        ImGui::Spacing();
        // Acciones a todo el ancho del panel; los dos botones de herramientas se reparten la fila y, si el texto no
        // cabe en una línea, pasa a dos (nunca se recorta).
        const float full = ImGui::GetContentRegionAvail().x;
        const ImVec4 tool_color(0.20f, 0.30f, 0.45f, 1.0f);
        const float half = (full - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        const bool one_line = button_width("CARGAR A CONTROLES") <= half;
        if (big_button("DUPLICAR CUE", ImVec2(half, 48), &tool_color, 1.0f)) duplicate_cue(cue);
        ImGui::SetItemTooltip("Abre GRABAR con este cue cargado en los controles, en el siguiente número\n"
                              "(editable: 2.1 lo inserta entre el 2 y el 3)");
        ImGui::SameLine();
        if (big_button(one_line ? "CARGAR A CONTROLES" : "CARGAR A\nCONTROLES", ImVec2(half, 48), &tool_color, 1.0f)) {
            load_cue_to_controls(cue.number);
        }
        ImGui::SetItemTooltip("Pone el look completo de este cue en los faders, la rueda y la planta para retocarlo\n"
                              "(reemplaza lo que hay en los controles; DESHACER lo revierte)");
        ImGui::PushTextWrapPos(0.0f);
        text_wrapped_colored(kDim, "Los cambios se aplican al momento y se pueden deshacer con DESHACER.");
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    }

    // Ejecutor activo del modo Simple: destino de GO / PAUSA / ATRÁS, de los cues y de GRABAR.
    void select_exec(int exec) {
        engine.with_state([&](Engine::State& st) { st.executors.select(exec); });
        simple_cue.reset();
        invalidate();
    }

    // Rueda del mouse sobre el último control: ±1 % del rango por paso (con Shift, ±0,2 %). Mientras el puntero está
    // encima, la rueda es del control y no desplaza la ventana.
    static bool wheel_nudge(float& value, float lo, float hi) {
        if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) return false;
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        const ImGuiIO& io = ImGui::GetIO();
        const float ticks = io.MouseWheel != 0.0f ? io.MouseWheel : (io.KeyShift ? io.MouseWheelH : 0.0f);
        if (ticks == 0.0f) return false;
        value = std::clamp(value + ticks * (hi - lo) * (io.KeyShift ? 0.002f : 0.01f), lo, hi);
        return true;
    }

    // `changed` (resultado del control recién dibujado) o un paso de la rueda del mouse sobre él.
    static bool with_wheel(bool changed, float& value, float lo, float hi) { return wheel_nudge(value, lo, hi) || changed; }

    // Ancho de un botón con su texto visible (sin el sufijo "##id").
    static float button_width(const char* label) {
        return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    }

    // Texto para un botón de ancho fijo: reduce la letra hasta un 80 % y, si aún no cabe, lo acorta con "...".
    static std::pair<std::string, float> fit_label(std::string text, float width) {
        const float room = width - ImGui::GetStyle().FramePadding.x * 2.0f;
        const float full = ImGui::CalcTextSize(text.c_str()).x;
        if (full <= room) return {text, 1.0f};
        const float scale = std::max(0.8f, room / full);
        const auto fits = [&](const std::string& t) { return ImGui::CalcTextSize(t.c_str()).x * scale <= room; };
        if (fits(text)) return {text, scale};
        while (!text.empty()) {
            // Quitar un carácter UTF-8 completo (bytes de continuación 10xxxxxx y el inicial).
            std::size_t n = text.size() - 1;
            while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) --n;
            text.erase(n);
            if (fits(text + "...")) return {text + "...", scale};
        }
        return {"...", scale};
    }

    // SameLine si `width` cabe en lo que queda de la línea; si no, el control siguiente baja a una línea nueva.
    static void same_line_or_wrap(float width) {
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < width) ImGui::NewLine();
    }

    // Etiqueta delante del control, en la misma línea ("Etiqueta [control]"); `min_width` alinea columnas.
    static void field_label(const char* text, float min_width = 0.0f) {
        // En coordenadas de pantalla: SameLine(x) suma el desplazamiento de un BeginGroup y dentro de un grupo
        // empujaría el control fuera del panel.
        ImGui::AlignTextToFramePadding();
        const float x = ImGui::GetCursorScreenPos().x;
        ImGui::TextUnformatted(text);
        ImGui::SameLine();
        const float column = x + std::max(min_width, ImGui::CalcTextSize(text).x + ImGui::GetStyle().ItemSpacing.x);
        ImGui::SetCursorScreenPos(ImVec2(column, ImGui::GetCursorScreenPos().y));
    }

    // "Etiqueta: [-] [valor] [+]" (orden natural; mantener pulsado un botón repite el paso).
    // Una etiqueta que empieza con "##" no se muestra (celdas de tabla con cabecera).
    static bool stepper_int(const char* label, int& value, int lo, int hi, float width = 64.0f) {
        ImGui::PushID(label);
        if (label[0] != '#') field_label((std::string(label) + ":").c_str());
        const float inner = ImGui::GetStyle().ItemInnerSpacing.x;
        const ImVec2 button(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
        const int before = value;
        ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
        if (ImGui::Button("-##dec", button)) --value;
        ImGui::SameLine(0, inner);
        ImGui::SetNextItemWidth(width);
        ImGui::InputInt("##value", &value, 0, 0);
        ImGui::SameLine(0, inner);
        if (ImGui::Button("+##inc", button)) ++value;
        ImGui::PopItemFlag();
        value = std::clamp(value, lo, hi);
        ImGui::PopID();
        return value != before;
    }

    static bool stepper_float(const char* label, float& value, float step, float lo, float hi, const char* format, float width = 64.0f) {
        ImGui::PushID(label);
        field_label((std::string(label) + ":").c_str());
        const float inner = ImGui::GetStyle().ItemInnerSpacing.x;
        const ImVec2 button(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
        const float before = value;
        ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
        if (ImGui::Button("-##dec", button)) value -= step;
        ImGui::SameLine(0, inner);
        ImGui::SetNextItemWidth(width);
        ImGui::InputFloat("##value", &value, 0.0f, 0.0f, format);
        ImGui::SameLine(0, inner);
        if (ImGui::Button("+##inc", button)) value += step;
        ImGui::PopItemFlag();
        value = std::clamp(value, lo, hi);
        ImGui::PopID();
        return value != before;
    }

    // Slider 0..100 % de un atributo con su etiqueta delante; mientras se arrastra usa su propio buffer (la copia del
    // estado no lo pisa). También responde a la rueda del mouse.
    bool attr_slider(const char* label, float current, float& out, float width) {
        ImGui::PushID(label);
        const ImGuiID id = ImGui::GetID("##slider");
        float& pct = float_edits[id];
        if (ImGui::GetActiveID() != id) pct = std::max(current, 0.0f) * 100.0f;
        if (const char* end = ImGui::FindRenderedTextEnd(label); end != label) field_label(std::string(label, end).c_str(), 110.0f);
        ImGui::SetNextItemWidth(std::max(60.0f, std::min(width, ImGui::GetContentRegionAvail().x)));
        const bool changed =
            with_wheel(ImGui::SliderFloat("##slider", &pct, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp), pct, 0.0f, 100.0f);
        ImGui::PopID();
        if (!changed) return false;
        out = pct / 100.0f;
        return true;
    }

    // ---- Selector dual de atributos: Encoders (perillas 360°) / Faders (deslizadores táctiles) -------------------------

    [[nodiscard]] bool knob_mode() const noexcept { return prefs.attribute_view == "knobs"; }

    // La selección usa 16 bits para el atributo (canal Bit16 o canal fino aparte): se muestra 0-65535.
    [[nodiscard]] bool selection_is_16bit(core::AttributeType type) const {
        for (const auto& f : snap.fixtures) {
            if (!f.selected || !f.profile) continue;
            for (const auto& ch : f.profile->channels) {
                if (ch.attribute == type && ch.resolution == core::Resolution::Bit16) return true;
            }
        }
        return (type == core::AttributeType::Pan && selection_has(core::AttributeType::PanFine)) ||
               (type == core::AttributeType::Tilt && selection_has(core::AttributeType::TiltFine));
    }

    static std::string dmx_text(float value, bool bit16) {
        return "DMX " + std::to_string(bit16 ? core::to_dmx16(std::clamp(value, 0.0f, 1.0f)) : core::to_dmx8(std::clamp(value, 0.0f, 1.0f)));
    }

    // Perilla virtual sin tope: el aro gira una vuelta completa por cada 0-100 %. Arrastre vertical desde el centro (200 px por
    // vuelta) o circular agarrando el aro; rueda del mouse 1 % por paso y con Shift 0,1 % (ajuste fino); Shift mientras se
    // arrastra también afina. Devuelve true si `value` (0..1) cambió.
    bool knob_widget(const char* id, float& value, float diameter, bool bit16) {
        ImGuiIO& io = ImGui::GetIO();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImGuiID item_id = ImGui::GetID(id);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton(id, ImVec2(diameter, diameter));
        const ImVec2 center(origin.x + diameter * 0.5f, origin.y + diameter * 0.5f);
        const float radius = diameter * 0.5f;
        constexpr float kTwoPi = 6.2831853f, kPi = 3.1415927f;
        bool changed = false;
        const float before = value;
        const auto angle_of = [&](const ImVec2& m) { return std::atan2(m.y - center.y, m.x - center.x); };
        if (ImGui::IsItemActivated()) {
            const float dx = io.MousePos.x - center.x, dy = io.MousePos.y - center.y;
            knob_drags[item_id] = {std::sqrt(dx * dx + dy * dy) > radius * 0.6f, angle_of(io.MousePos)};
        }
        if (ImGui::IsItemActive()) {
            KnobDrag& drag = knob_drags[item_id];
            const float fine = io.KeyShift ? 0.1f : 1.0f;
            if (drag.circular) {
                float delta = angle_of(io.MousePos) - drag.last_angle;
                if (delta > kPi) delta -= kTwoPi;
                if (delta < -kPi) delta += kTwoPi;
                drag.last_angle = angle_of(io.MousePos);
                value += delta / kTwoPi * fine;
            } else {
                value -= io.MouseDelta.y / 200.0f * fine;
            }
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
            const float ticks = io.MouseWheel != 0.0f ? io.MouseWheel : (io.KeyShift ? io.MouseWheelH : 0.0f);
            if (ticks != 0.0f) value += ticks * (io.KeyShift ? 0.001f : 0.01f);
        }
        value = std::clamp(value, 0.0f, 1.0f);
        changed = value != before;

        const bool active = ImGui::IsItemActive();
        const bool hovered = ImGui::IsItemHovered();
        const float start = -kPi * 0.5f; // arriba
        dl->AddCircleFilled(center, radius - 2.0f, ImGui::GetColorU32(ImVec4(0.12f, 0.13f, 0.16f, 1.0f)), 48);
        dl->PathArcTo(center, radius - 6.0f, 0.0f, kTwoPi, 48);
        dl->PathStroke(ImGui::GetColorU32(ImVec4(0.26f, 0.28f, 0.33f, 1.0f)), ImDrawFlags_Closed, 6.0f);
        if (value > 0.0f) {
            dl->PathArcTo(center, radius - 6.0f, start, start + value * kTwoPi, 48);
            dl->PathStroke(ImGui::GetColorU32(active ? ImVec4(1.0f, 0.82f, 0.35f, 1.0f) : kAccent), 0, 6.0f);
        }
        const float a = start + value * kTwoPi;
        dl->AddLine(ImVec2(center.x + std::cos(a) * (radius - 16.0f), center.y + std::sin(a) * (radius - 16.0f)),
                    ImVec2(center.x + std::cos(a) * (radius - 3.0f), center.y + std::sin(a) * (radius - 3.0f)),
                    ImGui::GetColorU32(ImVec4(1, 1, 1, 1)), 3.0f);
        if (hovered || active) dl->AddCircle(center, radius - 1.0f, ImGui::GetColorU32(ImVec4(1, 1, 1, 0.35f)), 48, 1.5f);
        // Lectura central: porcentaje y valor DMX.
        char pct[16];
        std::snprintf(pct, sizeof(pct), "%.*f%%", io.KeyShift ? 1 : 0, static_cast<double>(value * 100.0f));
        const std::string dmx = dmx_text(value, bit16);
        const ImVec2 pct_size = ImGui::CalcTextSize(pct), dmx_size = ImGui::CalcTextSize(dmx.c_str());
        dl->AddText(ImVec2(center.x - pct_size.x * 0.5f, center.y - pct_size.y), ImGui::GetColorU32(ImVec4(1, 1, 1, 1)), pct);
        dl->AddText(ImVec2(center.x - dmx_size.x * 0.5f, center.y + 1.0f), ImGui::GetColorU32(kDim), dmx.c_str());
        return changed;
    }

    // Control de un atributo según la preferencia (Encoders / Faders). `current` < 0: atributo ausente. Etiqueta "Texto##id".
    // Mientras se arrastra usa un buffer propio (la copia del estado se refresca a 30 Hz y no debe pisar el gesto).
    bool attr_control(const char* label, float current, float& out, float width, core::AttributeType type) {
        const char* end = ImGui::FindRenderedTextEnd(label);
        const std::string text(label, end);
        const bool bit16 = selection_is_16bit(type);
        ImGui::PushID(label);
        const ImGuiID id = ImGui::GetID("##control");
        float& buffer = float_edits[id];
        const ImGuiID active = ImGui::GetActiveID();
        if (active != ImGui::GetID("##knob") && active != ImGui::GetID("##fader")) buffer = std::max(current, 0.0f);
        bool changed = false;
        if (knob_mode()) {
            const float diameter = em(92.0f);
            const float cell_w = std::max(diameter, ImGui::CalcTextSize(text.c_str()).x) + ImGui::GetStyle().ItemSpacing.x;
            const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
            const ImVec2 previous = ImGui::GetItemRectMax();
            if (previous.x == knob_last_max.x && previous.y == knob_last_max.y && previous.x + ImGui::GetStyle().ItemSpacing.x + cell_w <= right) {
                ImGui::SameLine();
            }
            ImGui::BeginGroup();
            const float text_w = ImGui::CalcTextSize(text.c_str()).x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (diameter - text_w) * 0.5f));
            ImGui::TextUnformatted(text.c_str());
            changed = knob_widget("##knob", buffer, diameter, bit16);
            ImGui::EndGroup();
            knob_last_max = ImGui::GetItemRectMax();
            ImGui::SetItemTooltip("Arrastrar: vertical (centro) o circular (aro) · rueda: 1 %% · Shift+rueda: 0,1 %% (fino)");
        } else {
            changed = fader_widget("##fader", text.c_str(), buffer, width, bit16);
        }
        ImGui::PopID();
        if (!changed) return false;
        out = buffer;
        return true;
    }

    // Deslizador ergonómico para pantallas táctiles: pista alta, grab grande y lectura (% y DMX) superpuesta.
    bool fader_widget(const char* id, const char* text, float& value, float width, bool bit16) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, em(12.0f)));
        ImGui::AlignTextToFramePadding(); // etiqueta centrada con la pista alta del fader
        if (text[0] != '\0') field_label(text, 110.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, em(34.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 8.0f);
        ImGui::SetNextItemWidth(std::max(em(200.0f), std::min(width, ImGui::GetContentRegionAvail().x)));
        float pct = value * 100.0f;
        bool changed = ImGui::SliderFloat(id, &pct, 0.0f, 100.0f, "", ImGuiSliderFlags_AlwaysClamp);
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        ImGui::PopStyleVar(3);
        float v = pct / 100.0f;
        changed = wheel_nudge(pct, 0.0f, 100.0f) || changed;
        if (changed) v = pct / 100.0f;
        ImGui::Dummy(ImVec2(0.0f, 2.0f)); // holgura antes de los accesos 0 % / 50 % / FULL
        char line[48];
        std::snprintf(line, sizeof(line), "%.0f%%  ·  %s", static_cast<double>(v * 100.0f), dmx_text(v, bit16).c_str());
        const ImVec2 size = ImGui::CalcTextSize(line);
        ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + (max.x - min.x - size.x) * 0.5f, min.y + (max.y - min.y - size.y) * 0.5f),
                                            ImGui::GetColorU32(ImVec4(1, 1, 1, 1)), line);
        if (changed) value = v;
        return changed;
    }

    // Cabecera del panel de atributos: [ (o) Encoders ] / [ ||| Faders ]; la elección se guarda en config_local.json.
    void draw_attribute_view_toggle() {
        const bool knobs = knob_mode();
        const auto choice = [&](const char* label, bool selected, bool knob_icon) {
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const float h = ImGui::GetFrameHeight();
            const float icon_w = h;
            ImGui::PushStyleColor(ImGuiCol_Button, selected ? kAccent : ImVec4(0.22f, 0.24f, 0.28f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, selected ? ImVec4(0.1f, 0.1f, 0.1f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            const bool clicked = ImGui::Button(label, ImVec2(icon_w + ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 3.0f, h));
            ImGui::PopStyleColor(2);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 ink = ImGui::GetColorU32(selected ? ImVec4(0.1f, 0.1f, 0.1f, 1.0f) : ImVec4(0.85f, 0.85f, 0.85f, 1.0f));
            const ImVec2 c(pos.x + ImGui::GetStyle().FramePadding.x + h * 0.35f, pos.y + h * 0.5f);
            if (knob_icon) {
                dl->AddCircle(c, h * 0.26f, ink, 20, 2.0f);
                dl->AddLine(c, ImVec2(c.x + h * 0.14f, c.y - h * 0.2f), ink, 2.0f);
            } else {
                for (int i = 0; i < 3; ++i) {
                    const float x = c.x - h * 0.22f + static_cast<float>(i) * h * 0.22f;
                    dl->AddRectFilled(ImVec2(x - 2.0f, c.y - h * 0.24f + static_cast<float>((i * 2) % 3) * h * 0.1f), ImVec2(x + 2.0f, c.y + h * 0.26f), ink, 1.5f);
                }
            }
            return clicked;
        };
        // El texto del botón deja sitio al icono con espacios iniciales.
        if (choice("       Encoders", knobs, true) && !knobs) {
            prefs.attribute_view = "knobs";
            save_prefs_now();
        }
        ImGui::SetItemTooltip("Perillas virtuales 360° sin tope");
        ImGui::SameLine();
        if (choice("       Faders", !knobs, false) && knobs) {
            prefs.attribute_view = "faders";
            save_prefs_now();
        }
        ImGui::SetItemTooltip("Deslizadores lineales grandes, ideales para pantallas táctiles");
    }

    // Tramos con nombre del canal `type` comunes a toda la selección (mismos tramos en todos los perfiles); vacío si el
    // perfil no los declara o si la selección mezcla ruedas distintas.
    [[nodiscard]] std::vector<core::ChannelSlot> selection_slots(core::AttributeType type) const {
        const std::vector<core::ChannelSlot>* common = nullptr;
        for (const auto& f : snap.fixtures) {
            if (!f.selected || !f.profile) continue;
            const auto& channels = f.profile->channels;
            const auto ch = std::find_if(channels.begin(), channels.end(), [&](const core::ChannelDefinition& c) { return c.attribute == type; });
            if (ch == channels.end()) continue;
            if (!common) {
                common = &ch->slots;
            } else if (*common != ch->slots) {
                return {};
            }
        }
        return common ? *common : std::vector<core::ChannelSlot>{};
    }

    // Rueda indexada (color o gobos) de la selección: un botón por tramo del perfil (con el color del filtro si lo
    // declara) o, sin datos, "Abierto" + N posiciones repartidas; debajo, un fader de recorrido completo (0-100 %,
    // DMX 0-255) para posiciones intermedias: medios colores (split colors) o medios gobos.
    void wheel_selector(core::AttributeType type, const char* title, int& fallback_positions, float width) {
        const float value = selected_attr(type);
        if (value < 0.0f) return;
        ImGui::PushID(static_cast<int>(type));
        const auto slots = selection_slots(type);
        const auto pick = [&](float v) { set_selected_attr(type, v); };
        constexpr float kButtonH = 40.0f, kGap = 6.0f;
        float used = 0.0f;
        std::string current;
        if (!slots.empty()) {
            int active = -1;
            for (std::size_t k = 0; k < slots.size() && active < 0; ++k) {
                if (value >= slots[k].from - 1e-4f && value <= slots[k].to + 1e-4f) active = static_cast<int>(k);
            }
            for (std::size_t k = 0; k < slots.size(); ++k) {
                const auto& slot = slots[k];
                const float w = std::clamp(ImGui::CalcTextSize(slot.name.c_str()).x + 20.0f, 56.0f, 150.0f);
                flow_next(k, w, kGap, used);
                const bool on = static_cast<int>(k) == active;
                ImGui::PushID(static_cast<int>(k));
                // Un tramo sin nombre daría Button(""), con el mismo ID que el PushID: discriminador propio.
                const std::string label = slot.name + "##col_slot_btn";
                bool pressed = false;
                if (slot.color != 0) {
                    // Botón del color del filtro: atenuado salvo el que está en escena.
                    const ImVec4 filter = shade(rgba_to_vec(slot.color), 1.0f);
                    const ImVec4 fill = on ? filter : shade(filter, 0.45f);
                    const bool dark_text = is_bright(fill);
                    if (dark_text) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
                    pressed = big_button(label.c_str(), ImVec2(w, kButtonH), &fill, 1.0f);
                    if (dark_text) ImGui::PopStyleColor();
                } else {
                    pressed = big_button(label.c_str(), ImVec2(w, kButtonH), on ? &kAccent : nullptr, 1.0f);
                }
                if (on) {
                    ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 230),
                                                        ImGui::GetStyle().FrameRounding, 0, 2.5f);
                }
                if (slot.color != 0) {
                    ImGui::SetItemTooltip("%s · #%06X · DMX %ld a %ld", slot.name.c_str(), static_cast<unsigned>(slot.color >> 8),
                                          std::lround(slot.from * 255.0f), std::lround(slot.to * 255.0f));
                } else {
                    ImGui::SetItemTooltip("%s · DMX %ld a %ld", slot.name.c_str(), std::lround(slot.from * 255.0f), std::lround(slot.to * 255.0f));
                }
                if (pressed) pick((slot.from + slot.to) * 0.5f);
                ImGui::PopID();
            }
            if (active >= 0) current = slots[static_cast<std::size_t>(active)].name;
        } else {
            const int segments = fallback_positions + 1;
            const int active = std::min(static_cast<int>(value * static_cast<float>(segments)), segments - 1);
            for (int k = 0; k < segments; ++k) {
                const float w = k == 0 ? 84.0f : 48.0f;
                flow_next(static_cast<std::size_t>(k), w, kGap, used);
                const std::string label = (k == 0 ? std::string("Abierto") : std::to_string(k)) + "##col_slot_btn";
                ImGui::PushID(k);
                if (big_button(label.c_str(), ImVec2(w, kButtonH), k == active ? &kAccent : nullptr, 1.0f)) {
                    pick(k == 0 ? 0.0f : (static_cast<float>(k) + 0.5f) / static_cast<float>(segments));
                }
                ImGui::PopID();
            }
            stepper_int("Posiciones", fallback_positions, 1, 24);
            ImGui::SetItemTooltip("El perfil no declara los tramos de esta rueda: se reparten N posiciones iguales");
            current = active == 0 ? std::string("Abierto") : std::to_string(active);
        }
        // Fader de recorrido completo; el valor va en la etiqueta de arriba (el grab no lo tapa).
        ImGui::TextColored(kDim, "%s:", title);
        ImGui::SameLine();
        ImGui::Text("%.0f%% · DMX %ld · %s", static_cast<double>(value * 100.0f), std::lround(value * 255.0f), current.c_str());
        const ImGuiID id = ImGui::GetID("##wheel_position");
        float& pct = float_edits[id];
        if (ImGui::GetActiveID() != id) pct = value * 100.0f;
        ImGui::SetNextItemWidth(std::max(80.0f, width));
        if (with_wheel(ImGui::SliderFloat("##wheel_position", &pct, 0.0f, 100.0f, "", ImGuiSliderFlags_AlwaysClamp), pct, 0.0f, 100.0f)) {
            pick(pct / 100.0f);
        }
        ImGui::SetItemTooltip("Recorrido completo de la rueda: posiciones intermedias para medios colores o medios gobos");
        ImGui::PopID();
    }

    // Escribe un atributo en un aparato: su ID si es simple; si tiene celdas, en cada destino seleccionado de ese aparato
    // (el Master y / o las celdas), cada uno solo si tiene el atributo.
    void set_attr_targets(Engine::State& st, const FixtureView& f, core::AttributeType type, float value) {
        if (f.cell_count == 0) {
            st.programmer.set_attribute(f.id, type, value);
            return;
        }
        for (const uint32_t t : snap.selection) {
            if (core::target_fixture(t) == f.id) st.programmer.set_attribute(t, type, value);
        }
    }

    template <typename Match>
    void set_attribute_where(Match&& match, core::AttributeType type, float value) {
        engine.checkpoint(attr_label(type)); // arrastrar el slider: un solo paso de deshacer
        engine.with_state([&](Engine::State& st) {
            for (const auto& f : snap.fixtures) {
                if (match(f) && f.has(type)) set_attr_targets(st, f, type, value);
            }
        });
        invalidate();
    }

    // --------------------------------------------------------------- Modo Simple: planta, controles, MASTER y reproductor

    static constexpr float kSimpleMasterWidth = 130.0f; // columna MASTER fija a la derecha
    static constexpr ImGuiWindowFlags kFixedChild = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

    static constexpr float kStatusBottomMargin = 8.0f; // aire bajo DESHACER / LIMPIAR TODO

    // Modo Simple: todos los ejecutores arrancan en Cue Only (sin arrastre de tracking); se cambia a mano con pulsación sostenida.
    void apply_simple_cue_only_default() {
        engine.with_state([&](Engine::State& st) {
            for (const int exec : st.executors.ids()) {
                st.executors.set_tracking(exec, false); // la Vista Simple siempre arranca en Solo Escena / Cue Only
            }
        });
        invalidate();
    }

    void draw_simple() {
        if (!simple_cue_only_applied) {
            simple_cue_only_applied = true;
            apply_simple_cue_only_default();
        }
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                           ImGuiWindowFlags_NoDocking | kFixedChild;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 12));
        ImGui::Begin("CueDMX Simple", nullptr, flags);
        ImGui::PopStyleVar();

        // Márgenes fijos descontados del área útil: columna MASTER, reproductor inferior y fila de estado.
        const ImGuiStyle& style = ImGui::GetStyle();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        if (ImGui::BeginChild("simple_main", ImVec2(avail.x - em(kSimpleMasterWidth) - style.ItemSpacing.x, avail.y),
                              ImGuiChildFlags_None, kFixedChild)) {
            // Panel inferior con altura mínima garantizada (selector, cues, estado, fader y transporte); el superior
            // (pestañas Layout 2D / Ejecutores) toma el resto, descontando la fila de estado y los espacios.
            const float bottom_required_h = em(215.0f);
            const float total_avail_h = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight() - style.ItemSpacing.y * 2.0f - kStatusBottomMargin;
            const float top_h = (total_avail_h > bottom_required_h + 100.0f) ? (total_avail_h - bottom_required_h) : (total_avail_h * 0.5f);
            const float center_h = top_h;
            const float bottom_h = total_avail_h - top_h;
            draw_simple_center(center_h);
            draw_simple_bottom(bottom_h);
            draw_simple_status_row();
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (ImGui::BeginChild("simple_master", ImVec2(0, avail.y), ImGuiChildFlags_Borders, kFixedChild)) draw_simple_master();
        ImGui::EndChild();

        draw_simple_record_dialogs();
        draw_scene_save_dialog();
        draw_scene_rename_dialog();
        ImGui::End();
        draw_simple_cue_window();
        draw_simple_executors_window();
    }

    void select_all_fixtures() {
        std::vector<uint32_t> ids;
        for (const auto& f : snap.fixtures) ids.push_back(f.id);
        apply_selection(ids, "Seleccionar todo");
    }

    // Centro: planta 2D (izquierda) y controles de la selección (derecha).
    void draw_simple_center(float height) {
        const float avail = ImGui::GetContentRegionAvail().x;
        // Con la pestaña Ejecutores visible (cuadro anterior) la grilla toma todo el ancho y se oculta el panel derecho.
        const bool full_width = simple_exec_tab_visible && !show_floating_executors;
        const float controls_w = std::clamp(avail * 0.44f, em(340.0f), em(640.0f));
        if (ImGui::BeginChild("simple_stage", ImVec2(full_width ? 0.0f : avail - controls_w - ImGui::GetStyle().ItemSpacing.x, height),
                              ImGuiChildFlags_Borders, kFixedChild)) {
          if (ImGui::BeginTabBar("simple_stage_tabs")) {
            if (ImGui::BeginTabItem("Planta / Layout 2D")) {
            if (big_button("TODOS", ImVec2(em(110), 0), nullptr, 1.1f)) select_all_fixtures();
            flow_same_line(em(110));
            if (big_button((std::string(term(Term::Clear)) + "##desel").c_str(), ImVec2(em(110), 0), nullptr, 1.1f)) apply_selection({}, "Deseleccionar");
            ImGui::SetItemTooltip("Quita la selección (los valores ya puestos se mantienen)");
            flow_same_line(em(250));
            draw_blind_button(ImVec2(snap.blind ? em(250) : em(190), 0), 1.1f, true);
            if (snap.settings.layouts.size() > 1) {
                flow_same_line(em(150));
                draw_layout_selector(false);
            }
            flow_same_line(em(200));
            draw_simple_scenes();
            flow_same_line(em(150));
            draw_layout_toolbar();
            flow_same_line(em(60));
            char hint[128];
            std::snprintf(hint, sizeof(hint), "%zu/%zu · Ctrl+clic: sumar · arrastrar: caja",
                          selected_fixture_count(), snap.fixtures.size());
            ImGui::AlignTextToFramePadding();
            if (ImGui::CalcTextSize(hint).x <= ImGui::GetContentRegionAvail().x) {
                ImGui::TextColored(kDim, "%s", hint);
            } else {
                ImGui::TextColored(kDim, "%zu/%zu", selected_fixture_count(), snap.fixtures.size());
            }
            draw_layout_canvas("simple_canvas", ImGui::GetContentRegionAvail(), false);
            ImGui::EndTabItem();
            }
            const bool open_exec = simple_exec_tab_request;
            simple_exec_tab_request = false;
            simple_exec_tab_visible = false;
            if (ImGui::BeginTabItem("Ejecutores (Faders)", nullptr, open_exec ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None)) {
                simple_exec_tab_visible = true;
                if (show_floating_executors) {
                    ImGui::Spacing();
                    ImGui::TextColored(kAccent, "Ejecutores abiertos en ventana flotante");
                    if (ImGui::Button("Reintegrar")) show_floating_executors = false;
                    ImGui::SetItemTooltip("Vuelve a mostrar los faders en esta pestaña");
                } else {
                    draw_simple_executors_body(false);
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
          }
        }
        ImGui::EndChild();
        if (full_width) return;
        ImGui::SameLine();
        if (ImGui::BeginChild("simple_controls", ImVec2(0, height), ImGuiChildFlags_Borders, kFixedChild)) draw_simple_controls();
        ImGui::EndChild();
    }

    // Intensidad de la selección: Dimmer si lo tiene; si no, escala el color del selector (RGB sin dimmer).
    void set_simple_intensity(const std::vector<const FixtureView*>& selection, float value) {
        engine.checkpoint("Intensidad");
        engine.with_state([&](Engine::State& st) {
            for (const FixtureView* f : selection) {
                if (f->has_dimmer) {
                    st.programmer.set_attribute(f->id, core::AttributeType::Dimmer, value);
                } else if (f->has_rgb) {
                    st.programmer.set_attribute(f->id, core::AttributeType::Red, picker_rgb[0] * value);
                    st.programmer.set_attribute(f->id, core::AttributeType::Green, picker_rgb[1] * value);
                    st.programmer.set_attribute(f->id, core::AttributeType::Blue, picker_rgb[2] * value);
                }
            }
        });
        invalidate();
    }

    // Intensidad de la selección: fader vertical a toda la altura, accesos FULL / 50% / 0% y FOCO.
    void simple_intensity_block(const std::vector<const FixtureView*>& selection, float height) {
        const FixtureView& first = *selection.front();
        const float level = first.prog_dimmer >= 0.0f ? first.prog_dimmer : first.has_dimmer ? first.dimmer : std::max({first.red, first.green, first.blue});
        const ImGuiID fader_id = ImGui::GetID("##simple_intensity");
        float& value = float_edits[fader_id];
        if (ImGui::GetActiveID() != fader_id) value = std::max(level, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 30.0f);
        if (with_wheel(ImGui::VSliderFloat("##simple_intensity", ImVec2(72, std::max(120.0f, height)), &value, 0.0f, 1.0f, ""), value,
                       0.0f, 1.0f)) {
            set_simple_intensity(selection, value);
        }
        ImGui::PopStyleVar();
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 2.0f);
        ImGui::Text("%3.0f%%", static_cast<double>(value * 100.0f));
        ImGui::PopFont();
        const ImVec2 button(100, 36);
        for (const auto& [label, v] : {std::pair{"FULL", 1.0f}, std::pair{"50%", 0.5f}, std::pair{"0%", 0.0f}}) {
            if (ImGui::Button(label, button)) set_simple_intensity(selection, v);
        }
        // FOCO: blanco pleno para enfocar o probar la lámpara; al apagarlo vuelve a lo que tenía.
        const bool focused = std::all_of(selection.begin(), selection.end(), [](const FixtureView* f) { return f->focused; });
        const ImVec4 focus_color(0.85f, 0.85f, 0.80f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, focused ? ImVec4(0.05f, 0.05f, 0.05f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
        if (big_button("FOCO", ImVec2(button.x, 44), focused ? &focus_color : nullptr, 1.1f)) {
            engine.with_state([&](Engine::State& st) {
                for (const FixtureView* f : selection) st.programmer.set_focus(f->id, !focused);
            });
            invalidate();
        }
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("Foco: la selección al 100%% en blanco abierto (prueba de lámpara / enfoque).\n"
                              "Pulsar de nuevo para volver a sus valores.");
        ImGui::EndGroup();
    }

    // Rotación bipolar (gobo / prisma): -100 % antihorario .. 0 quieto .. +100 % horario, sobre la convención
    // habitual de los canales de rotación (0-50 % índice, 50-75 % horario, 75-100 % antihorario; lento -> rápido).
    static float rotation_to_speed(float value) {
        if (value < 0.5f) return 0.0f;
        return value < 0.75f ? (value - 0.5f) / 0.25f : -(value - 0.75f) / 0.25f;
    }

    static float speed_to_rotation(float speed) {
        if (std::fabs(speed) < 0.005f) return 0.0f;
        return speed > 0.0f ? 0.5f + std::min(speed, 0.996f) * 0.25f : 0.75f + std::min(-speed, 1.0f) * 0.25f;
    }

    void rotation_slider(const char* label, core::AttributeType type, float width) {
        ImGui::PushID(static_cast<int>(type));
        const ImGuiID id = ImGui::GetID("##rotation");
        float& pct = float_edits[id];
        if (ImGui::GetActiveID() != id) pct = rotation_to_speed(selected_attr(type)) * 100.0f;
        // Valor en la etiqueta: en el centro del deslizador lo taparía el grab (0 % = quieto).
        ImGui::TextColored(kDim, "%s:", label);
        ImGui::SameLine();
        ImGui::Text("%+.0f%%", static_cast<double>(pct));
        const float stop_w = 80.0f;
        ImGui::SetNextItemWidth(std::max(80.0f, width - stop_w - ImGui::GetStyle().ItemSpacing.x));
        if (with_wheel(ImGui::SliderFloat("##rotation", &pct, -100.0f, 100.0f, "", ImGuiSliderFlags_AlwaysClamp), pct, -100.0f, 100.0f)) {
            set_selected_attr(type, speed_to_rotation(pct / 100.0f));
        }
        ImGui::SetItemTooltip("Izquierda: giro antihorario · centro: quieto · derecha: giro horario");
        ImGui::SameLine();
        if (ImGui::Button("Quieto", ImVec2(stop_w, 0))) set_selected_attr(type, 0.0f);
        ImGui::PopID();
    }

    // Controles contextuales en pestañas compactas: solo aparecen las familias que tienen todas las luminarias
    // seleccionadas, y cada pestaña reparte la altura del panel entre sus controles (sin desplazamiento).
    // Efectos rápidos (Modo Simple): macros según lo que tengan las luminarias seleccionadas, STOMP y una sola velocidad.
    void draw_simple_fx() {
        using T = core::AttributeType;
        using P = core::FxPreset;
        bool dimmer = false, position = false, color = false;
        for (const auto& f : snap.fixtures) {
            if (!f.selected) continue;
            dimmer = dimmer || f.has(T::Dimmer);
            position = position || f.has(T::Pan) || f.has(T::Tilt);
            color = color || f.has_rgb;
        }
        if (snap.selection.empty()) {
            ImGui::TextWrapped("Selecciona una o más luminarias para aplicar efectos");
            return;
        }
        const ImVec2 size(0, em(40));
        float used = 0.0f;
        std::size_t shown = 0;
        const auto macro = [&](const char* label, P preset) {
            const float w = ImGui::CalcTextSize(label).x + em(28);
            flow_next(shown++, w, 6.0f, used);
            if (big_button((std::string(label) + "##qfx" + std::to_string(static_cast<int>(preset))).c_str(), ImVec2(w, size.y), nullptr, 1.0f)) {
                const std::size_t n = engine.apply_fx_preset(preset);
                simple_fx_status = n == 0 ? "La selección no admite este efecto" : std::string(core::fx_preset_label(preset)) + " en " + std::to_string(n) + " luminaria(s)";
                invalidate();
            }
        };
        if (dimmer) {
            macro("Ola Dimmer", P::DimmerWave);
            macro("Chase", P::DimmerChase);
            macro("Pulse", P::DimmerPulse);
        }
        if (position) {
            macro("Círculo", P::PanTiltCircle);
            macro("Ocho / Ballyhoo", P::PanTiltBallyhoo);
            macro("Pan Wave", P::PanWave);
        }
        if (color) {
            macro("Arcoíris RGB", P::RgbRainbow);
            macro("Color Chase", P::ColorChase);
        }
        if (shown == 0) ImGui::TextWrapped("Estas luminarias no admiten efectos rápidos.");

        const ImVec4 stomp_color(0.80f, 0.15f, 0.15f, 1.0f);
        // La fuente por defecto no trae «✕»: la cruz se dibuja a mano a la izquierda del texto.
        const bool stomp_pressed = big_button("          FRENAR / STOMP##stomp", ImVec2(-FLT_MIN, em(44)), &stomp_color, 1.1f);
        {
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            const float cx = a.x + (b.x - a.x) * 0.5f - em(86), cy = (a.y + b.y) * 0.5f, r = em(7);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddLine(ImVec2(cx - r, cy - r), ImVec2(cx + r, cy + r), IM_COL32(255, 255, 255, 255), 3.0f);
            dl->AddLine(ImVec2(cx - r, cy + r), ImVec2(cx + r, cy - r), IM_COL32(255, 255, 255, 255), 3.0f);
        }
        if (stomp_pressed) {
            const std::size_t n = engine.stomp(core::FxStompScope::All);
            simple_fx_status = n == 0 ? "No hay efectos activos en la selección" : "Efectos frenados en la selección";
            invalidate();
        }
        ImGui::SetItemTooltip("Detiene al instante cualquier efecto de las luminarias seleccionadas");

        const float bpm_now = engine.with_state([](Engine::State& st) { return st.programmer.fx().speed().bpm(); });
        float bpm = bpm_now;
        const float tap_w = em(90);
        const ImGuiStyle& fx_style = ImGui::GetStyle();
        const float fx_avail = ImGui::GetContentRegionAvail().x;
        const bool tap_inline = fx_avail >= 260.0f;
        const float bpm_label_w = ImGui::CalcTextSize("Velocidad (BPM)").x + fx_style.ItemInnerSpacing.x;
        const float bpm_w = tap_inline ? fx_avail - tap_w - fx_style.ItemSpacing.x - bpm_label_w : fx_avail - bpm_label_w;
        ImGui::SetNextItemWidth(std::max(40.0f, bpm_w));
        if (ImGui::SliderFloat("Velocidad (BPM)", &bpm, core::kFxMinBpm, core::kFxMaxBpm, "%.0f", ImGuiSliderFlags_Logarithmic)) {
            engine.with_state([&](Engine::State& st) { st.programmer.fx().speed().set_bpm(bpm); });
            engine.mark_dirty();
        }
        if (tap_inline) ImGui::SameLine();
        if (big_button("TAP", ImVec2(tap_inline ? tap_w : std::min(tap_w, fx_avail), em(36)), &kAccent, 1.1f)) {
            engine.with_state([](Engine::State& st) { st.programmer.fx().speed().tap_tempo(); });
            engine.mark_dirty();
        }
        ImGui::SetItemTooltip("Toca al ritmo de la música: el BPM sale del promedio de los últimos toques");

        // Fase (abanico) y master de velocidad de los efectos del programador sobre la selección.
        struct FxSel { bool any = false; float phase = 0.0f; bool follow = true; int master = 0; };
        const FxSel cur = engine.with_state([](Engine::State& st) {
            FxSel r;
            for (const auto& e : st.programmer.fx().effects()) {
                if (e.cue_owner != 0) continue;
                const bool hit = std::any_of(e.fixtures.begin(), e.fixtures.end(), [&](uint32_t id) {
                    const auto sel = st.programmer.selection();
                    return std::find(sel.begin(), sel.end(), id) != sel.end();
                });
                if (!hit) continue;
                r = {true, e.phase_delta, e.follow_master, e.speed_master};
                break;
            }
            return r;
        });
        const auto edit_fx = [&](auto&& fn) {
            engine.with_state([&](Engine::State& st) {
                std::vector<uint32_t> ids;
                const auto sel = st.programmer.selection();
                for (const auto& e : st.programmer.fx().effects()) {
                    if (e.cue_owner != 0) continue;
                    if (std::any_of(e.fixtures.begin(), e.fixtures.end(), [&](uint32_t id) { return std::find(sel.begin(), sel.end(), id) != sel.end(); })) {
                        ids.push_back(e.id);
                    }
                }
                for (const uint32_t id : ids) {
                    if (auto* e = st.programmer.fx().find(id)) fn(*e);
                }
                st.programmer.fx().rebuild();
            });
            engine.mark_dirty();
            invalidate();
        };
        ImGui::BeginDisabled(!cur.any);
        float phase = cur.phase;
        ImGui::SetNextItemWidth(std::max(40.0f, fx_avail - ImGui::CalcTextSize("Fase (abanico)").x - fx_style.ItemInnerSpacing.x));
        if (ImGui::SliderFloat("Fase (abanico)", &phase, 0.0f, 360.0f, "%.0f°", ImGuiSliderFlags_AlwaysClamp)) {
            edit_fx([&](core::EffectInstance& e) { e.phase_delta = phase; });
        }
        const int master_index = cur.follow ? cur.master + 1 : 0;
        static constexpr const char* kMasters[] = {"Manual (BPM propio)", "Velocidad 1", "Velocidad 2", "Velocidad 3", "Velocidad 4"};
        ImGui::SetNextItemWidth(std::max(40.0f, fx_avail - ImGui::CalcTextSize("Master").x - fx_style.ItemInnerSpacing.x));
        if (ImGui::BeginCombo("Master", kMasters[master_index])) {
            for (int m = 0; m < 5; ++m) {
                if (!ImGui::Selectable(kMasters[m], m == master_index)) continue;
                edit_fx([&](core::EffectInstance& e) {
                    e.follow_master = m > 0;
                    if (m > 0) e.speed_master = static_cast<uint8_t>(m - 1);
                });
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (!cur.any) ImGui::SetItemTooltip("Aplica un efecto a la selección para ajustar su fase y su master");
        if (!simple_fx_status.empty()) ImGui::TextColored(kDim, "%s", simple_fx_status.c_str());
    }

    // Panel derecho del Modo Simple: dos pestañas fijas, de modo que alternar color y efectos no mueve ningún control.
    void draw_simple_controls() {
        const ImGuiStyle& style = ImGui::GetStyle();
        if (snap.blind) draw_blind_glow(ImGui::GetWindowDrawList(), ImGui::GetWindowPos(),
                                        ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
        const float tab_w = (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x) * 0.5f;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 8));
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
        const char* const names[2] = {"Control##ctl_tab", "Efectos##fx_tab"};
        for (int i = 0; i < 2; ++i) {
            if (i > 0) ImGui::SameLine();
            const bool on = simple_ctl_tab == i;
            ImGui::PushStyleColor(ImGuiCol_Button, on ? style.Colors[ImGuiCol_TabSelected] : style.Colors[ImGuiCol_Tab]);
            if (ImGui::Button(names[i], ImVec2(tab_w, 0))) simple_ctl_tab = i;
            ImGui::PopStyleColor();
        }
        ImGui::PopStyleVar(2);
        if (simple_ctl_tab == 0) {
            if (ImGui::BeginChild("ctl_color_body", ImVec2(0, 0), ImGuiChildFlags_None, kFixedChild)) draw_simple_control_tab();
            ImGui::EndChild();
        } else {
            if (ImGui::BeginChild("ctl_fx_body", ImVec2(0, 0), ImGuiChildFlags_None)) draw_simple_fx();
            ImGui::EndChild();
        }
    }

    void draw_simple_control_tab() {
        using T = core::AttributeType;
        std::vector<const FixtureView*> selection;
        for (const auto& f : snap.fixtures) {
            if (f.selected) selection.push_back(&f);
        }
        if (selection.empty()) {
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
            ImGui::TextColored(kAccent, "Sin selección");
            ImGui::PopFont();
            ImGui::TextWrapped("Toca una luminaria en la planta para controlarla. Ctrl+clic suma más, arrastrar en el fondo "
                               "dibuja una caja y TODOS las elige a todas.");
            return;
        }
        const auto all = [&](auto&& pred) {
            return std::all_of(selection.begin(), selection.end(), [&](const FixtureView* f) { return pred(*f); });
        };
        const auto common = [&](T t) { return all([t](const FixtureView& f) { return f.has(t); }); };
        const FixtureView& first = *selection.front();
        const bool intensity = all([](const FixtureView& f) { return f.has_dimmer || f.has_rgb; });
        const bool mix = all([](const FixtureView& f) { return f.has_rgb || f.has_cmy(); }); // mezcla RGB o CMY
        const bool white = all([](const FixtureView& f) { return f.has_rgb && f.has_white; });
        const bool color_wheel = common(T::ColorWheel);
        const bool position = common(T::Pan) && common(T::Tilt);
        constexpr T kBeam[] = {T::Shutter, T::Zoom, T::Focus, T::Iris, T::Frost};
        constexpr T kOptics[] = {T::Gobo, T::GoboRotation, T::Gobo2, T::Gobo2Rotation, T::Prism, T::PrismRotation};
        const bool beam = std::any_of(std::begin(kBeam), std::end(kBeam), common);
        const bool optics = std::any_of(std::begin(kOptics), std::end(kOptics), common);
        const auto extras = std::count_if(std::begin(kExtraColors), std::end(kExtraColors), common);

        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.25f);
        if (selection.size() == 1) {
            ImGui::TextColored(kAccent, "%u · %s", first.id, first.name.c_str());
        } else {
            ImGui::TextColored(kAccent, "%zu luminarias", selection.size());
        }
        ImGui::PopFont();
        const bool same_model = all([&](const FixtureView& f) { return f.model == first.model; });
        ImGui::TextColored(kDim, "%s", same_model ? first.model.c_str() : "Selección mixta: solo atributos comunes");
        if (!intensity && !mix && !color_wheel && extras == 0 && !position && !beam && !optics) {
            ImGui::TextWrapped("Estas luminarias no comparten controles. Selecciona aparatos del mismo tipo.");
            return;
        }

        // Pestañas altas para uso táctil; cada cuerpo ocupa el resto del panel.
        const ImVec2 tab_padding(8, 8);
        auto tab = [&](const char* label, bool available, bool scroll, auto&& body) {
            if (!available) return;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, tab_padding);
            const bool open = ImGui::BeginTabItem(label);
            ImGui::PopStyleVar();
            if (!open) return;
            if (ImGui::BeginChild("tab_body", ImVec2(0, 0), ImGuiChildFlags_None, scroll ? ImGuiWindowFlags_None : kFixedChild)) body();
            ImGui::EndChild();
            ImGui::EndTabItem();
        };
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, tab_padding);
        const bool tabs = ImGui::BeginTabBar("simple_attr_tabs", ImGuiTabBarFlags_FittingPolicyShrink);
        ImGui::PopStyleVar();
        if (!tabs) return;

        // Con rueda de color fija la pestaña puede desplazarse (mezcla + rueda + fader no siempre caben).
        // Con poca altura la pestaña se desplaza en vertical: los sliders de Blanco / Ámbar / UV nunca quedan tapados.
        tab("INTENSIDAD / COLOR", intensity || mix || color_wheel || extras > 0, true, [&] {
            const ImGuiStyle& style = ImGui::GetStyle();
            const float height = ImGui::GetContentRegionAvail().y;
            if (intensity) simple_intensity_block(selection, height);
            if (!mix && !color_wheel && extras == 0) return;
            if (intensity) ImGui::SameLine(0, 16);
            ImGui::BeginGroup();
            // Se descuenta la barra de desplazamiento: si aparece, la columna no cambia de ancho (sin parpadeo).
            const float col_w = ImGui::GetContentRegionAvail().x - style.ScrollbarSize;
            const float slider_h = ImGui::GetFrameHeightWithSpacing();
            const float sliders_h = slider_h * static_cast<float>((white ? 1 : 0) + extras) + style.ItemSpacing.y * 2.0f;
            if (mix) {
                sync_picker_to_selection();
                // Rueda lo más grande posible: las muestras van en columna(s) a su derecha y no le restan alto.
                constexpr float kSwatch = 36.0f, kGap = 6.0f;
                constexpr int kCount = static_cast<int>(std::size(kSwatches));
                const float wheel_h = height - sliders_h - style.ItemSpacing.y;
                const int per_col = std::clamp(static_cast<int>((wheel_h + kGap) / (kSwatch + kGap)), 1, kCount);
                const int cols = (kCount + per_col - 1) / per_col;
                const float swatches_w = static_cast<float>(cols) * (kSwatch + kGap);
                const float wheel = std::clamp(std::min(col_w - swatches_w - style.ItemSpacing.x, wheel_h), 120.0f, 520.0f);
                bool changed = false;
                ImGui::SetNextItemWidth(wheel);
                changed |= ImGui::ColorPicker3("##simple_picker", picker_rgb,
                                               ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview |
                                                   ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
                ImGui::SameLine();
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kGap, kGap));
                ImGui::BeginGroup();
                for (std::size_t k = 0; k < std::size(kSwatches); ++k) {
                    const auto& sw = kSwatches[k];
                    if (k > 0 && static_cast<int>(k) % per_col == 0) {
                        ImGui::EndGroup();
                        ImGui::SameLine();
                        ImGui::BeginGroup();
                    }
                    ImGui::PushID(static_cast<int>(k));
                    if (ImGui::ColorButton("##col_swatch", sw.preview(), ImGuiColorEditFlags_NoBorder | ImGuiColorEditFlags_NoTooltip,
                                           ImVec2(kSwatch, kSwatch))) {
                        picker_rgb[0] = sw.r;
                        picker_rgb[1] = sw.g;
                        picker_rgb[2] = sw.b;
                        picker_white = sw.w;
                        changed = true;
                    }
                    ImGui::SetItemTooltip("%s", sw.name);
                    ImGui::PopID();
                }
                ImGui::EndGroup();
                ImGui::PopStyleVar();
                if (white) {
                    // Misma columna de etiqueta que Ámbar / UV (attr_slider) y el mismo ancho.
                    float pct = picker_white * 100.0f;
                    field_label("Blanco:", 110.0f);
                    ImGui::SetNextItemWidth(std::max(60.0f, col_w - 110.0f));
                    if (with_wheel(ImGui::SliderFloat("##simple_w", &pct, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp), pct, 0.0f, 100.0f)) {
                        picker_white = pct / 100.0f;
                        changed = true;
                    }
                }
                if (changed) apply_color_to_selection();
            }
            for (const auto t : kExtraColors) {
                if (!common(t)) continue;
                const std::string label = attr_label(t) + ":##simple";
                if (float v = 0.0f; attr_slider(label.c_str(), selected_attr(t), v, col_w - 110.0f)) set_selected_attr(t, v);
            }
            if (color_wheel) {
                if (mix || extras > 0) ImGui::SeparatorText("Rueda de color");
                wheel_selector(T::ColorWheel, "Rueda de color", color_slots, col_w);
            }
            ImGui::EndGroup();
        });

        tab("POSICIÓN", position, false, [&] {
            const ImGuiStyle& style = ImGui::GetStyle();
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            constexpr float kSide = 270.0f; // Pan / Tilt grueso y fino a la derecha del pad
            const float fine_h = ImGui::GetFrameHeightWithSpacing() * 6.0f + 44.0f;
            const bool side = avail.x >= kSide + 160.0f + style.ItemSpacing.x;
            const float pad = side ? std::min(avail.y - 4.0f, avail.x - kSide - style.ItemSpacing.x)
                                   : std::min(avail.x, avail.y - fine_h);
            const float pan = selected_attr(T::Pan), tilt = selected_attr(T::Tilt);
            position_pad(pan, tilt, std::max(100.0f, pad));
            if (side) ImGui::SameLine();
            ImGui::BeginGroup();
            fine_position_slider(T::Pan, pan);
            fine_position_slider(T::Tilt, tilt);
            if (big_button("CENTRAR", ImVec2(em(130), em(40)), nullptr, 1.0f)) set_position(0.5f, 0.5f);
            ImGui::SetItemTooltip("Pan y Tilt al 50 %% (posición central del cabezal)");
            ImGui::EndGroup();
        });

        tab("HAZ / BEAM", beam, false, [&] {
            const ImGuiStyle& style = ImGui::GetStyle();
            const float width = ImGui::GetContentRegionAvail().x;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 10)); // deslizadores altos, cómodos al tacto
            ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 24.0f);
            const auto slider = [&](T t, const char* label) {
                ImGui::TextColored(kDim, "%s", label);
                const std::string id = std::string("##simple_") + std::string(core::attribute_name(t));
                if (float v = 0.0f; attr_slider(id.c_str(), selected_attr(t), v, width)) set_selected_attr(t, v);
            };
            if (common(T::Shutter)) {
                slider(T::Shutter, "Obturador (Shutter)");
                const float shutter = selected_attr(T::Shutter);
                const float third = (width - style.ItemSpacing.x * 2.0f) / 3.0f;
                if (big_button("Abierto", ImVec2(third, 0), shutter >= 0.99f ? &kGo : nullptr, 1.0f)) set_selected_attr(T::Shutter, 1.0f);
                ImGui::SameLine();
                if (big_button("Estrobo", ImVec2(third, 0), shutter > 0.01f && shutter < 0.99f ? &kAccent : nullptr, 1.0f)) {
                    set_selected_attr(T::Shutter, 0.5f);
                }
                ImGui::SetItemTooltip("Estrobo a velocidad media: ajusta con el deslizador (rango según el aparato)");
                ImGui::SameLine();
                if (big_button("Cerrado", ImVec2(third, 0), nullptr, 1.0f)) set_selected_attr(T::Shutter, 0.0f);
            }
            for (const auto& [t, label] : {std::pair{T::Zoom, "Zoom"}, std::pair{T::Focus, "Focus"}, std::pair{T::Iris, "Iris"},
                                           std::pair{T::Frost, "Frost"}}) {
                if (common(t)) slider(t, label);
            }
            ImGui::PopStyleVar(2);
        });

        tab("GOBOS / ÓPTICA", optics, true, [&] {
            const float width = ImGui::GetContentRegionAvail().x;
            const std::pair<T, T> wheels[] = {{T::Gobo, T::GoboRotation}, {T::Gobo2, T::Gobo2Rotation}};
            for (std::size_t w = 0; w < std::size(wheels); ++w) {
                const auto [gobo, rotation] = wheels[w];
                if (common(gobo)) {
                    ImGui::SeparatorText(w == 0 ? "Gobo" : "Gobo 2");
                    wheel_selector(gobo, w == 0 ? "Rueda de gobos" : "Rueda de gobos 2", gobo_slots[w], width);
                }
                if (common(rotation)) rotation_slider(w == 0 ? "Rotación del gobo" : "Rotación del gobo 2", rotation, width);
            }
            if (common(T::Prism) || common(T::PrismRotation)) ImGui::SeparatorText("Prisma");
            if (common(T::Prism)) {
                const bool on = selected_attr(T::Prism) >= 1.0f / 3.0f;
                if (big_button(on ? "PRISMA: ON" : "PRISMA: OFF", ImVec2(std::min(width, 220.0f), 44), on ? &kAccent : nullptr, 1.1f)) {
                    set_selected_attr(T::Prism, on ? 0.0f : 0.5f);
                }
                ImGui::SetItemTooltip("Inserta o retira el prisma");
            }
            if (common(T::PrismRotation)) rotation_slider("Rotación del prisma", T::PrismRotation, width);
        });
        ImGui::EndTabBar();
    }

    void set_grand_master(float value) {
        engine.with_state([&](Engine::State& st) { st.executors.set_grand_master(value); });
        invalidate();
    }

    // Columna MASTER: Grand Master vertical (escala 0-100 %, doble clic = Full) y Blackout. Lee el estado del motor en
    // cada frame, así refleja también los cambios desde la línea de comandos o CueDMX Remote.
    // Prog Time / Exec Time compactos sobre el Grand Master.
    void draw_simple_time_controls() {
        if (!ImGui::IsAnyItemActive()) {
            program_time_edit = snap.program_time;
            exec_time_edit = snap.exec_time;
        }
        const auto slider = [&](const char* label, const char* id, float& seconds, const char* tip) {
            ImGui::TextUnformatted(label);
            ImGui::SetNextItemWidth(-FLT_MIN);
            const bool changed =
                with_wheel(ImGui::SliderFloat(id, &seconds, 0.0f, 10.0f, "%.1f s", ImGuiSliderFlags_AlwaysClamp), seconds, 0.0f, 10.0f);
            ImGui::SetItemTooltip("%s", tip);
            return changed;
        };
        if (slider("Prog Time", "##simple_prog_time", program_time_edit, "Fundido del programador y de la salida de Blind (0 = corte)")) {
            engine.with_state([&](Engine::State& st) { st.programmer.set_program_time(program_time_edit > 0.0f, program_time_edit); });
            invalidate();
        }
        if (slider("Exec Time", "##simple_exec_time", exec_time_edit,
                   "Tiempo de ejecución manual para los ejecutores con «Usar Exec Time» (clic derecho en el ejecutor); 0 = tiempos grabados")) {
            engine.with_state([&](Engine::State& st) { st.executors.set_exec_time(exec_time_edit > 0.0f, exec_time_edit); });
            invalidate();
        }
        ImGui::Separator();
    }

    void draw_simple_master() {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float w = ImGui::GetContentRegionAvail().x;
        const auto centered = [&](const char* text, const ImVec4& color) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - ImGui::CalcTextSize(text).x) * 0.5f));
            ImGui::TextColored(color, "%s", text);
        };
        ImGui::PushFont(nullptr, style.FontSizeBase * 1.25f);
        centered("MASTER", kAccent);
        ImGui::PopFont();
        ImGui::Separator();
        draw_simple_time_controls();

        constexpr float kGrab = 34.0f;
        constexpr float kBlackoutH = 84.0f;
        const float pct_h = style.FontSizeBase * 1.6f + style.ItemSpacing.y;
        const float notice_h = ImGui::GetTextLineHeightWithSpacing() * 2.0f; // reservado para "BLACKOUT ACTIVO"
        const float fader_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - kBlackoutH - pct_h - notice_h - style.ItemSpacing.y * 2.0f);
        const float fader_w = 52.0f;
        const float scale_w = ImGui::CalcTextSize("100%").x + 8.0f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - scale_w - fader_w) * 0.5f) + scale_w);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImGuiID id = ImGui::GetID("##simple_gm");
        float& gm = float_edits[id];
        if (ImGui::GetActiveID() != id) gm = snap.grand_master * 100.0f;
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, kGrab);
        const bool changed =
            with_wheel(ImGui::VSliderFloat("##simple_gm", ImVec2(fader_w, fader_h), &gm, 0.0f, 100.0f, "", ImGuiSliderFlags_AlwaysClamp), gm, 0.0f, 100.0f);
        ImGui::PopStyleVar();
        const bool full = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        ImGui::SetItemTooltip("Master General: escala toda la intensidad de salida · doble clic: 100%%");
        if (full) gm = 100.0f;
        if (changed || full) set_grand_master(gm / 100.0f);

        // Escala porcentual alineada con el recorrido del grab.
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float inset = 2.0f + kGrab * 0.5f;
        for (int k = 0; k <= 4; ++k) {
            const float y = p.y + inset + (fader_h - inset * 2.0f) * (1.0f - static_cast<float>(k) / 4.0f);
            char text[8];
            std::snprintf(text, sizeof(text), "%d%%", k * 25);
            const ImVec2 ts = ImGui::CalcTextSize(text);
            dl->AddText(ImVec2(p.x - 8.0f - ts.x, y - ts.y * 0.5f), ImGui::GetColorU32(kDim), text);
            dl->AddLine(ImVec2(p.x - 5.0f, y), ImVec2(p.x - 1.0f, y), ImGui::GetColorU32(kDim));
        }

        char pct[16];
        std::snprintf(pct, sizeof(pct), "%.0f%%", static_cast<double>(gm));
        ImGui::PushFont(nullptr, style.FontSizeBase * 1.6f);
        centered(pct, ImGui::GetStyleColorVec4(ImGuiCol_Text));
        ImGui::PopFont();

        const bool blink = std::fmod(ImGui::GetTime(), 0.6) < 0.3;
        const ImVec4 bo_idle(0.50f, 0.10f, 0.10f, 1.0f);
        const ImVec4 bo_active = blink ? kError : ImVec4(0.70f, 0.08f, 0.08f, 1.0f);
        if (big_button((std::string(term(Term::Blackout)) + "##simple_bo").c_str(), ImVec2(w, kBlackoutH), snap.blackout ? &bo_active : &bo_idle,
                       prefs.terminology == "foh" ? 1.3f : 2.0f)) {
            run(snap.blackout ? "Blackout Off" : "Blackout On");
        }
        if (snap.blackout) {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, blink ? 255 : 120),
                                                style.FrameRounding, 0, 3.0f);
        }
        ImGui::SetItemTooltip("Apagón General (Blackout): corta toda la intensidad al instante");
        if (snap.blackout) {
            centered("BLACKOUT", blink ? kError : ImVec4(0.75f, 0.30f, 0.28f, 1.0f));
            centered("ACTIVO", blink ? kError : ImVec4(0.75f, 0.30f, 0.28f, 1.0f));
        }
    }

    // Abajo: reproductor de la obra (izquierda) y accesos rápidos a otros ejecutores (derecha).
    void draw_simple_bottom(float height) {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float quick_w = std::clamp(avail * 0.30f, 230.0f, 420.0f);
        if (ImGui::BeginChild("simple_playback", ImVec2(avail - quick_w - ImGui::GetStyle().ItemSpacing.x, height), ImGuiChildFlags_Borders,
                              kFixedChild)) {
            draw_simple_playback();
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (ImGui::BeginChild("simple_quick", ImVec2(0, height), ImGuiChildFlags_Borders, kFixedChild)) draw_simple_side_tabs();
        ImGui::EndChild();
    }

    // Panel inferior derecho: "Lista de Cues" (por omisión) y "[ Botones ]".
    void draw_simple_side_tabs() {
        if (!ImGui::BeginTabBar("simple_side_tabs")) return;
        if (ImGui::BeginTabItem("Lista de Cues")) {
            // Barra compacta solo de esta pestaña: sobre el cue elegido en la tabla (o el activo / el primero).
            if (const auto target = toolbar_cue()) draw_cue_goto_preview(*target, em(130), 0.0f);
            draw_simple_cue_follow();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Botones")) {
            if (ImGui::BeginChild("quick_body", ImVec2(0, 0), ImGuiChildFlags_None, kFixedChild)) draw_simple_buttons();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    // Cues del ejecutor activo siguiendo la función: actual en verde, próximo (armado para GO) en ámbar, resto atenuado.
    // La lista se desplaza sola al cambiar el cue en curso o el ejecutor.
    void draw_simple_cue_follow() {
        if (snap.cues.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, kDim);
            ImGui::TextWrapped("El ejecutor activo no tiene cues. Arma la escena y pulsa GRABAR para crear el primero.");
            ImGui::PopStyleColor();
            return;
        }
        const std::optional<float> focus = snap.current ? snap.current : snap.next;
        const bool follow = focus != follow_cue || snap.selected_exec != follow_exec;
        follow_cue = focus;
        follow_exec = snap.selected_exec;

        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV;
        // Anchos medidos sobre el contenido real: # y Fade fijos (lo que ocupa el cue más largo); Nombre y Notas se reparten
        // el resto en proporción a su texto, así no se elide nada mientras haya espacio.
        const float pad2 = ImGui::GetStyle().CellPadding.x * 2.0f;
        const auto fade_text = [](const CueView& c) {
            char t[40];
            if (c.fade_out == c.fade_in) std::snprintf(t, sizeof t, "%.1f s", static_cast<double>(c.fade_in));
            else std::snprintf(t, sizeof t, "%.1f/%.1f s", static_cast<double>(c.fade_in), static_cast<double>(c.fade_out));
            return std::string(t);
        };
        float cue_w = header_width("000.00", em(35.0f)), fade_w = header_width("Fade", em(55.0f));
        float name_need = header_width("Nombre", em(60.0f)), notes_need = header_width("Notas / Info", em(60.0f));
        for (const auto& c : snap.cues) {
            cue_w = std::max(cue_w, ImGui::CalcTextSize(format_cue(c.number).c_str()).x + pad2);
            fade_w = std::max(fade_w, ImGui::CalcTextSize(fade_text(c).c_str()).x + pad2);
            name_need = std::max(name_need, ImGui::CalcTextSize(c.name.c_str()).x + pad2);
            notes_need = std::max(notes_need, ImGui::CalcTextSize(c.notes.c_str()).x + pad2);
        }
        const float min_w = cue_w + fade_w + em(60.0f) * 2.0f + pad2 * 4.0f;
        if (!begin_fit_table("simple_follow", 4, flags, min_w)) return;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, cue_w);
        ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch, name_need);
        ImGui::TableSetupColumn("Fade", ImGuiTableColumnFlags_WidthFixed, fade_w);
        ImGui::TableSetupColumn("Notas / Info", ImGuiTableColumnFlags_WidthStretch, notes_need);
        ImGui::TableHeadersRow();
        const ImVec4 live_text(0.55f, 1.0f, 0.70f, 1.0f);
        for (const auto& c : snap.cues) {
            const bool live = snap.current && core::same_cue_number(*snap.current, c.number);
            const bool armed = !snap.awaiting_restart && snap.next && core::same_cue_number(*snap.next, c.number);
            ImGui::TableNextRow();
            if (live) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(kGo.x, kGo.y, kGo.z, 0.55f)));
            if (armed) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.22f)));
            ImGui::PushStyleColor(ImGuiCol_Text, live ? live_text : armed ? kAccent : kDim);
            ImGui::TableNextColumn();
            if (follow && focus && core::same_cue_number(*focus, c.number)) ImGui::SetScrollHereY(0.35f);
            {
                const bool chosen = simple_cue && core::same_cue_number(*simple_cue, c.number);
                const std::string row_label = format_cue(c.number) + "##follow_row";
                if (ImGui::Selectable(row_label.c_str(), chosen, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_AllowOverlap)) {
                    simple_cue = c.number;
                    if (preview_cue_num) preview_cue_num = c.number;
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) run("Goto Cue " + format_cue(c.number));
            }
            ImGui::TableNextColumn();
            if (text_ellipsis(c.name.c_str(), ImGui::GetContentRegionAvail().x)) ImGui::SetItemTooltip("%s", c.name.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(fade_text(c).c_str());
            ImGui::TableNextColumn();
            if (!c.notes.empty() && text_ellipsis(c.notes.c_str(), ImGui::GetContentRegionAvail().x)) {
                ImGui::SetItemTooltip("%s", c.notes.c_str());
            }
            ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }

    void draw_simple_playback() {
        const ImGuiStyle& style = ImGui::GetStyle();
        const int exec = snap.selected_exec;
        const ExecutorView& active = exec_view(exec);
        const float width = ImGui::GetContentRegionAvail().x;

        char preview[96];
        std::snprintf(preview, sizeof(preview), "Ejecutor: %s - %s", exec_ref(exec).c_str(), active.name.c_str());
        ImGui::SetNextItemWidth(std::clamp(width * 0.38f, 180.0f, 320.0f));
        if (ImGui::BeginCombo("##simple_exec", preview, ImGuiComboFlags_HeightLarge)) {
            // 1 a 8 siempre; del 9 en adelante solo los que tienen cues.
            for (const auto& e : snap.executors) {
                if (e.exec > 8 && e.cue_count == 0 && e.exec != exec) continue;
                if (core::ExecutorPool::is_button_slot(e.exec) && e.exec != exec) continue; // los botones se eligen en [ Botones ]
                char label[112];
                std::snprintf(label, sizeof(label), "%s - %s · %zu cue(s)##exec_sel%d", exec_ref(e.exec).c_str(), e.name.c_str(), e.cue_count, e.exec);
                if (ImGui::Selectable(label, e.exec == exec)) select_exec(e.exec);
                if (e.exec == exec) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Ejecutor activo: GO, PAUSA, ATRÁS y GRABAR actúan sobre él");
        // Cada botón sigue en la línea si cabe entero; si no, pasa a la línea siguiente (nunca se recorta).
        same_line_or_wrap(tracking_toggle_width());
        tracking_toggle(exec, active.tracking);
        same_line_or_wrap(em(90.0f));
        // SELEC: el próximo toque sobre un acceso rápido lo hace el ejecutor activo, sin dispararlo.
        const bool blink = std::fmod(ImGui::GetTime(), 0.6) < 0.3;
        const ImVec4 select_dim(0.55f, 0.38f, 0.08f, 1.0f);
        if (big_button("SELEC", ImVec2(em(90), 0), select_pending ? (blink ? &kAccent : &select_dim) : nullptr, 1.0f)) {
            select_pending = !select_pending;
        }
        ImGui::SetItemTooltip(select_pending ? "Toca un acceso rápido para seleccionarlo (ESC o SELEC cancelan)"
                                             : "Elegir el ejecutor activo tocando un acceso rápido");
        same_line_or_wrap(button_width("Renombrar"));
        if (ImGui::Button("Renombrar")) begin_exec_rename(exec, active.name);
        const char* cues_label = show_simple_cues ? "Ocultar Cues" : "Editar Cues...";
        same_line_or_wrap(button_width(cues_label));
        if (ImGui::Button(cues_label)) show_simple_cues = !show_simple_cues;
        ImGui::SetItemTooltip("Nombres, notas y tiempos de los cues del ejecutor activo");

        // Cue actual y próximo, con la barra de fundido.
        const float big = style.FontSizeBase * 1.9f;
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(style.CellPadding.x, 0.0f)); // compacta el bloque para no morder la botonera
        const bool cue_table = ImGui::BeginTable("simple_cue_status", 2, ImGuiTableFlags_SizingStretchSame);
        if (cue_table) {
            // Nota / pie de escena en una segunda línea, en gris atenuado y recortada si no cabe (tooltip con el texto
            // completo). La línea se reserva aunque no haya nota para que la botonera no salte al cambiar de cue.
            const auto note = [&](const std::string& notes) {
                if (notes.empty()) {
                    ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
                    return;
                }
                ImGui::PushStyleColor(ImGuiCol_Text, kNote);
                if (text_ellipsis(notes.c_str(), ImGui::GetContentRegionAvail().x)) ImGui::SetItemTooltip("%s", notes.c_str());
                ImGui::PopStyleColor();
            };
            const auto cell = [&](const char* title, std::optional<float> number, const std::string& name, const std::string& notes,
                                  const ImVec4& color) {
                ImGui::TableNextColumn();
                // Etiqueta y nombre centrados verticalmente respecto al número grande.
                const float y0 = ImGui::GetCursorPosY();
                const float dy = (big - ImGui::GetFontSize()) * 0.5f;
                ImGui::SetCursorPosY(y0 + dy);
                ImGui::TextColored(kDim, "%s", title);
                ImGui::SameLine();
                ImGui::SetCursorPosY(y0);
                ImGui::PushFont(nullptr, big);
                ImGui::TextColored(color, "%s", format_cue(number).c_str());
                ImGui::PopFont();
                ImGui::SameLine();
                ImGui::SetCursorPosY(y0 + dy);
                ImGui::TextColored(color, "%s", name.c_str());
                note(notes);
            };
            cell("CUE ACTUAL", snap.current, snap.current_name, snap.current_notes, kGo); // verde: en vivo
            if (snap.awaiting_restart) {
                ImGui::TableNextColumn();
                const float y0 = ImGui::GetCursorPosY();
                const float dy = (big - ImGui::GetFontSize()) * 0.5f;
                ImGui::SetCursorPosY(y0 + dy);
                ImGui::TextColored(kDim, "PRÓXIMO");
                ImGui::SameLine();
                ImGui::SetCursorPosY(y0);
                ImGui::PushFont(nullptr, big);
                ImGui::TextColored(kAccent, "%s", kRestartTitle);
                ImGui::PopFont();
                ImGui::SameLine();
                ImGui::SetCursorPosY(y0 + dy);
                ImGui::TextColored(kAccent, "%s", kRestartHint);
                note({});
            } else {
                cell("PRÓXIMO", snap.next, snap.next_name, snap.next_notes, kAccent); // ámbar: en espera
            }
            ImGui::EndTable();
        }
        ImGui::PopStyleVar();
        if (!snap.current_prompt.empty()) { // pie de guion: una línea compacta; sin nota no ocupa espacio
            std::string flat = snap.current_prompt;
            std::replace(flat.begin(), flat.end(), '\n', ' ');
            const ImVec4 prompt_color(0.95f, 0.78f, 0.45f, 0.95f);
            if (!draw_note_links("\xC2\xBB " + flat, prompt_color, "prompt_line")) {
                ImGui::PushStyleColor(ImGuiCol_Text, prompt_color);
                if (text_ellipsis(("\xC2\xBB " + flat).c_str(), ImGui::GetContentRegionAvail().x)) ImGui::SetItemTooltip("%s", snap.current_prompt.c_str());
                ImGui::PopStyleColor();
            }
        }
        char overlay[48];
        std::snprintf(overlay, sizeof(overlay), "%s%s", transport_name(snap.transport), snap.fading ? "  ·  FUNDIDO" : "");
        ImGui::ProgressBar(snap.fading ? snap.progress : (snap.current ? 1.0f : 0.0f), ImVec2(-FLT_MIN, ImGui::GetFrameHeight() * 0.75f), overlay);

        // Fader de cruza manual / nivel y transporte.
        // Recuadro compacto: selector Master/Cruza y fader en dos líneas; los botones de transporte usan esa misma altura.
        const float row_h = ImGui::GetFrameHeight() * 2.0f + style.ItemSpacing.y + style.WindowPadding.y * 2.0f;
        // Ancho mínimo = los dos selectores Master / Cruza Manual en una línea (con el padding actual) + padding del recuadro.
        const float radio_w = ImGui::GetFrameHeight() + style.ItemInnerSpacing.x;
        const float selector_w = ImGui::CalcTextSize("Master").x + ImGui::CalcTextSize("Cruza Manual").x + radio_w * 2.0f +
                                 style.ItemSpacing.x + style.WindowPadding.x * 2.0f;
        const float fader_w = std::max(std::clamp(width * 0.30f, 200.0f, 340.0f), selector_w);
        if (ImGui::BeginChild("cue_fader", ImVec2(fader_w, row_h), ImGuiChildFlags_Borders, kFixedChild)) draw_cue_fader();
        ImGui::EndChild();
        ImGui::SameLine();
        const float unit = std::max(1.0f, (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x * 4) / 6.0f);
        // OFF: libera la salida solo de este ejecutor (lejos de GO para no pulsarlo por error).
        const bool running = active.state != core::TransportState::Stopped;
        ImGui::BeginDisabled(!running);
        if (big_button("OFF", ImVec2(unit, row_h), kBtnOff)) {
            engine.with_state([&](Engine::State& st) { st.executors.off(exec); });
            simple_status = "Ejecutor " + std::to_string(exec) + " apagado";
            simple_status_ok = true;
            invalidate();
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Apaga el Ejecutor %d y libera su salida (los demás siguen igual)", exec);
        ImGui::SameLine();
        if (big_button("ATRÁS", ImVec2(unit, row_h), kBtnBack)) run("Back");
        ImGui::SameLine();
        if (big_button("PAUSA", ImVec2(unit, row_h), snap.transport == core::TransportState::Paused ? kBtnPaused : kBtnPause)) run("Pause");
        ImGui::SameLine();
        if (big_button(go_label(snap.awaiting_restart), ImVec2(unit * 2.0f, row_h), go_color(snap.awaiting_restart), 2.2f)) run("Go");
        ImGui::SetItemTooltip(snap.awaiting_restart ? "Fin de lista: reinicia el show en el Cue 1 (Espacio)\nATRÁS o PAUSA cancelan"
                                                    : "Siguiente cue (Espacio)");
        ImGui::SameLine();
        if (big_button((std::string(term(Term::Store)) + "##simple_store").c_str(), ImVec2(-FLT_MIN, row_h), kBtnRecord)) simple_record_pressed();
        ImGui::SetItemTooltip(active.cue_count == 0 ? "Graba la escena actual como Cue 1 del Ejecutor %d"
                                                    : "Siguiente cue, sobrescribir o fusionar con el cue actual (Ejecutor %d)",
                              exec);
    }

    // Botón de ejecutor con Color Coding (atenuado apagado, pleno y con borde al estar activo), pulsación según su modo
    // (Alternar / Flash / Temporal), destino de SELEC y menú contextual.
    void exec_button(const ExecutorView& e, ImVec2 size, const char* label, float font_scale) {
        ImGui::PushID(e.exec);
        const bool on = e.state != core::TransportState::Stopped || e.fx_on;
        const bool colored = e.color != core::kNoExecutorColor;
        const ImVec4 tint = colored ? rgba_to_vec(e.color) : ImVec4(0.85f, 0.55f, 0.10f, 1.0f);
        const ImVec4 fill = on ? shade(tint, 1.0f) : shade(tint, 0.32f);
        const bool dark_text = on && is_bright(fill);
        if (dark_text) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.05f, 0.05f, 1.0f));
        begin_exec_block();
        big_button(label, size, on || colored ? &fill : nullptr, font_scale);
        end_exec_block();
        if (dark_text) ImGui::PopStyleColor();
        if (on) {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 230),
                                                ImGui::GetStyle().FrameRounding, 0, 2.5f);
        }
        exec_select_target(e.exec);
        // Pulsar y soltar según el modo del botón (Toggle actúa al pulsar).
        if (ImGui::IsItemActivated()) {
            engine.with_state([&](Engine::State& st) { st.executors.press_button(e.exec, true); });
            invalidate();
        }
        if (ImGui::IsItemDeactivated()) {
            engine.with_state([&](Engine::State& st) { st.executors.press_button(e.exec, false); });
            invalidate();
        }
        if (ImGui::BeginPopupContextItem("button_menu")) {
            ImGui::TextDisabled("Ejecutor %s · %s", exec_ref(e.exec).c_str(), e.name.c_str());
            for (const auto m : {core::ButtonMode::Toggle, core::ButtonMode::Flash, core::ButtonMode::Temp, core::ButtonMode::Go}) {
                if (ImGui::MenuItem(button_mode_label(m), nullptr, e.button_mode == m)) {
                    engine.with_state([&](Engine::State& st) { st.executors.set_button_mode(e.exec, m); });
                    engine.mark_dirty();
                    invalidate();
                }
            }
            ImGui::Separator();
            // Efecto en el botón: se aplica a las luminarias seleccionadas que lo admitan.
            if (ImGui::BeginMenu("Asignar efecto a la selección")) {
                for (int p = 0; p < static_cast<int>(core::FxPreset::Custom); ++p) {
                    const auto preset = static_cast<core::FxPreset>(p);
                    if (!ImGui::MenuItem(std::string(core::fx_preset_label(preset)).c_str(), nullptr, e.fx_label == core::fx_preset_label(preset))) continue;
                    const bool assigned = engine.with_state([&](Engine::State& st) {
                        return st.executors.assign_fx(e.exec, preset, st.programmer.fx_targets(preset));
                    });
                    if (assigned) engine.mark_dirty();
                    else history.push_back({"Selecciona luminarias que admitan este efecto antes de asignarlo", HistoryEntry::Kind::Error});
                    invalidate();
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Destino del botón (Cuelist / Cue / Macro)...")) begin_button_target(e);
            if (!e.fx_label.empty() && ImGui::MenuItem("Quitar efecto del botón")) {
                engine.with_state([&](Engine::State& st) { st.executors.clear_fx(e.exec); });
                engine.mark_dirty();
                invalidate();
            }
            if (ImGui::MenuItem("Usar Exec Time", nullptr, e.exec_time)) {
                engine.with_state([&](Engine::State& st) { st.executors.set_uses_exec_time(e.exec, !e.exec_time); });
                engine.mark_dirty();
                invalidate();
            }
            ImGui::SetItemTooltip("El disparo de este botón usa el valor de Exec Time de la columna derecha; sin marcar, su tiempo grabado");
            if (ImGui::MenuItem("Grabar el programador en este ejecutor (cue)")) run("Record Exec " + exec_ref(e.exec));
            ImGui::Separator();
            if (ImGui::MenuItem("Renombrar Ejecutor...")) begin_exec_rename(e.exec, e.name);
            draw_color_menu(e.exec, e.color);
            if (ImGui::MenuItem("Seleccionar (Select Exec)")) run("Select Exec " + exec_ref(e.exec));
            if (e.exec > 1 && ImGui::MenuItem("Copiar lista de cues principal")) copy_main_to_executor(e.exec);
            ImGui::Separator();
            if (ImGui::MenuItem("Vaciar / Borrar Ejecutor...")) {
                confirm_delete("Delete Exec " + exec_ref(e.exec), "el Ejecutor " + exec_ref(e.exec) + " '" + e.name + "' (cues y efecto)");
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }

    // Botones de la página activa, por bloque (101..199, 201..299...) y en bancos de 4 botones amplios y táctiles (2x2).
    void draw_simple_buttons() {
        clamp_exec_view();
        constexpr int kBank = 4;
        constexpr int kBanks = (core::kButtonsPerBlock + kBank - 1) / kBank;
        const ImGuiStyle& style = ImGui::GetStyle();
        const int page = exec_page_active;
        const int blocks = exec_block_count(page);
        simple_buttons_bank = std::min<uint32_t>(simple_buttons_bank, kBanks - 1);
        const int bank = static_cast<int>(simple_buttons_bank);
        const int first = exec_block_active * 100 + bank * kBank + 1;
        const int last = std::min(first + kBank - 1, exec_block_active * 100 + core::kButtonsPerBlock);
        const std::string prefix = page > 1 ? std::to_string(page) + "." : std::string();

        // Fila 1: página activa. Fila 2: bloque (selector), banco de 4 y «+» (agregar bloque / página).
        draw_exec_page_nav("sb_nav");
        ImGui::SetNextItemWidth(em(112));
        char block_text[32];
        std::snprintf(block_text, sizeof block_text, "%d..%d", exec_block_active * 100 + 1, exec_block_active * 100 + core::kButtonsPerBlock);
        if (ImGui::BeginCombo("##sb_block", block_text)) {
            for (int blk = 1; blk <= blocks; ++blk) {
                char item[32];
                std::snprintf(item, sizeof item, "%d..%d", blk * 100 + 1, blk * 100 + core::kButtonsPerBlock);
                if (ImGui::Selectable(item, blk == exec_block_active)) {
                    exec_block_active = blk;
                    simple_buttons_bank = 0;
                }
            }
            ImGui::Separator();
            ImGui::BeginDisabled(blocks >= core::kMaxButtonBlocks);
            if (ImGui::Selectable("+ Agregar bloque de botones")) add_button_block();
            ImGui::EndDisabled();
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Bloque de botones de la página %d (%s101..%s199 es el primero)", page, prefix.c_str(), prefix.c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(bank == 0);
        if (ImGui::Button("<##sb_bprev")) --simple_buttons_bank;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d..%d", first, last);
        ImGui::SetItemTooltip("Flash: se mantiene mientras lo presionas · Toggle: enciende / apaga · Temp · Go\n"
                              "Clic derecho: acción, nombre, color, grabar el programador y vaciar");
        ImGui::SameLine();
        ImGui::BeginDisabled(bank + 1 >= kBanks);
        if (ImGui::Button(">##sb_bnext")) ++simple_buttons_bank;
        ImGui::EndDisabled();

        constexpr int columns = 2;
        constexpr float kScale = 1.0f;
        const float spacing = style.ItemSpacing.x;
        const float avail_y = ImGui::GetContentRegionAvail().y - style.ItemSpacing.y;
        const float btn_h = std::max(1.0f, (avail_y - style.ItemSpacing.y) * 0.5f);
        const float btn_w = (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x) * 0.5f;
        const ImVec2 size(btn_w, btn_h);
        for (int i = 0; first + i <= last; ++i) {
            const int exec = core::executor_id(page, first + i);
            if (!core::ExecutorPool::valid_id(exec)) break;
            if (i % columns != 0) ImGui::SameLine(0, spacing);
            const ExecutorView& e = exec_view(exec);
            char label[160];
            std::snprintf(label, sizeof(label), "%s\n%s\n%s", exec_ref(exec).c_str(), e.fx_label.empty() ? e.name.c_str() : e.fx_label.c_str(),
                          button_mode_label(e.button_mode));
            exec_button(e, size, label, kScale);
        }
    }

    // Fila inferior: mensaje de estado (una línea) y acciones generales a la derecha.
    void draw_simple_status_row() {
        const ImGuiStyle& style = ImGui::GetStyle();
        constexpr float kButton = 130.0f;
        const char* hint = "Espacio = GO";
        const float right = ImGui::CalcTextSize(hint).x + kButton * 2.0f + style.ItemSpacing.x * 2.0f;
        const float start_x = ImGui::GetCursorPosX();
        const float avail = ImGui::GetContentRegionAvail().x;
        ImGui::AlignTextToFramePadding();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushClipRect(p, ImVec2(p.x + std::max(0.0f, avail - right - style.ItemSpacing.x), p.y + ImGui::GetFrameHeight()), true);
        ImGui::TextColored(simple_status_ok ? kGo : kError, "%s", simple_status.empty() ? " " : simple_status.c_str());
        ImGui::PopClipRect();
        ImGui::SameLine(0, 0);
        ImGui::SetCursorPosX(start_x + std::max(0.0f, avail - right));
        ImGui::AlignTextToFramePadding(); // centrado vertical respecto a los botones
        ImGui::TextColored(kDim, "%s", hint);
        ImGui::SameLine();
        ImGui::BeginDisabled(snap.undo_depth == 0);
        if (ImGui::Button((term_title(Term::Undo) + "##simple_undo").c_str(), ImVec2(kButton, 0))) run("Oops");
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Deshace la última grabación o acción (OOPS)");
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.14f, 0.14f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kError);
        if (ImGui::Button((term_title(Term::ClearAll) + "##simple_clear_all").c_str(), ImVec2(kButton, 0))) clear_all();
        ImGui::PopStyleColor(2);
        ImGui::SetItemTooltip("Deselecciona las luminarias, vacía el programador, detiene los efectos y apaga Resaltar");
        ImGui::Dummy(ImVec2(0.0f, kStatusBottomMargin));
    }

    // Número con el que se direcciona un ejecutor en la línea de comandos: "5", "101" (página 1) o "2.5", "2.101".
    static std::string exec_ref(int exec) { return core::format_executor_id(exec); }

    // Campo de texto para un ejecutor tal como se escribe en consola ("5", "101", "2.5", "2.101"). Conserva el último valor
    // válido en `exec`; con texto inválido avisa en rojo.
    bool exec_ref_input(const char* label, int& exec, std::string& text) {
        ImGui::PushID(label);
        field_label((std::string(label) + ":").c_str());
        ImGui::SetNextItemWidth(em(70));
        ImGui::InputText("##exec_ref", &text);
        const auto parsed = core::parse_executor_ref(text);
        if (parsed) exec = *parsed;
        else ImGui::SetItemTooltip("Formato: 5, 101, 2.5 o 2.101");
        if (!parsed && !text.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kError, "no válido");
        }
        ImGui::PopID();
        return parsed.has_value();
    }

    // Ejecutor del snapshot por su número interno (un hueco devuelve uno vacío, nunca falla).
    [[nodiscard]] const ExecutorView& exec_view(int exec) const noexcept {
        static const ExecutorView kMissing{};
        if (exec < 1 || static_cast<std::size_t>(exec) >= snap.exec_index.size()) return kMissing;
        const int index = snap.exec_index[static_cast<std::size_t>(exec)];
        return index >= 0 ? snap.executors[static_cast<std::size_t>(index)] : kMissing;
    }

    [[nodiscard]] int exec_page_count() const noexcept { return std::max(1, static_cast<int>(snap.exec_layout.size())); }
    [[nodiscard]] int exec_block_count(int page) const noexcept {
        return page >= 1 && static_cast<std::size_t>(page) <= snap.exec_layout.size() ? snap.exec_layout[static_cast<std::size_t>(page - 1)]
                                                                                       : core::kDefaultButtonBlocks;
    }
    // Mantiene la página y el bloque activos dentro de lo que existe.
    void clamp_exec_view() {
        exec_page_active = std::clamp(exec_page_active, 1, exec_page_count());
        exec_block_active = std::clamp(exec_block_active, 1, exec_block_count(exec_page_active));
    }
    void set_exec_status(const std::string& text, bool ok) {
        history.push_back({text, ok ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
        simple_status = text;
        simple_status_ok = ok;
    }
    // "+ Agregar página": una página nueva (faders P.1..P.99 y botones P.101..) sin tocar las anteriores.
    void add_exec_page() {
        int pages = 0;
        const bool ok = engine.with_state([&](Engine::State& st) {
            const bool added = st.executors.add_page();
            pages = st.executors.page_count();
            return added;
        });
        if (ok) {
            engine.mark_dirty();
            pending_exec_page = pages; // se muestra en cuanto el snapshot la incluye
            pending_exec_block = 1;
            set_exec_status("Página " + std::to_string(pages) + " agregada: faders " + std::to_string(pages) + ".1..." + std::to_string(pages) +
                                ".99, botones " + std::to_string(pages) + ".101...", true);
        } else {
            set_exec_status("No se pueden agregar más páginas (máximo " + std::to_string(core::kMaxPages) + ")", false);
        }
        invalidate();
    }
    // "+ Agregar bloque de botones" en la página activa: el siguiente bloque de centena (301..399, 401..499...).
    void add_button_block() {
        const int page = exec_page_active;
        int blocks = 0;
        const bool ok = engine.with_state([&](Engine::State& st) {
            const bool added = st.executors.add_button_block(page);
            blocks = st.executors.button_blocks(page);
            return added;
        });
        if (ok) {
            engine.mark_dirty();
            pending_exec_page = page;
            pending_exec_block = blocks;
            const std::string prefix = page > 1 ? std::to_string(page) + "." : std::string();
            set_exec_status("Bloque de botones " + prefix + std::to_string(blocks * 100 + 1) + ".." + prefix + std::to_string(blocks * 100 + 99) + " agregado", true);
        } else {
            set_exec_status("La página ya tiene el máximo de bloques de botones (" + std::to_string(core::kMaxButtonBlocks) + ")", false);
        }
        invalidate();
    }
    // Navegación de páginas: `<` Página n / N `>` y `+ Pág`. Se repite (con la misma página activa) en todas las vistas.
    void draw_exec_page_nav(const char* id) {
        clamp_exec_view();
        const int pages = exec_page_count();
        ImGui::PushID(id);
        ImGui::BeginDisabled(exec_page_active <= 1);
        if (ImGui::Button("<##pg_prev")) --exec_page_active;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("Página %d / %d", exec_page_active, pages);
        ImGui::SetItemTooltip(exec_page_active == 1 ? "Página base: faders 1..99, botones 101..199, 201..299 (sin prefijo)"
                                                     : "Página %d: se escribe con prefijo (faders %d.1..%d.99, botones %d.101...)",
                              exec_page_active, exec_page_active, exec_page_active, exec_page_active);
        ImGui::SameLine();
        ImGui::BeginDisabled(exec_page_active >= pages);
        if (ImGui::Button(">##pg_next")) ++exec_page_active;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(pages >= core::kMaxPages);
        if (ImGui::Button("+ Página##pg_add")) add_exec_page();
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Agregar una página nueva sin borrar ni pisar lo anterior (separar actos o escenas)");
        ImGui::PopID();
    }

    // Menú de clic derecho de un ejecutor (compartido por el Modo Pro y el Modo Simple).
    static const char* executor_mode_label(core::ExecutorMode m) {
        switch (m) {
        case core::ExecutorMode::Playback: return "Playback";
        case core::ExecutorMode::Velocidad1: return "Velocidad 1 (BPM)";
        case core::ExecutorMode::Velocidad2: return "Velocidad 2 (BPM)";
        case core::ExecutorMode::Velocidad3: return "Velocidad 3 (BPM)";
        case core::ExecutorMode::Velocidad4: return "Velocidad 4 (BPM)";
        case core::ExecutorMode::RateMaster: return "Rate Master (0.25x-4x)";
        case core::ExecutorMode::ExecTime: return "Exec Time (0-10 s)";
        case core::ExecutorMode::ProgTime: return "Prog Time (0-10 s)";
        }
        return "Playback";
    }

    void set_speed_link(int exec, uint8_t link) {
        engine.with_state([&](Engine::State& st) { st.executors.set_speed_master_link(exec, link); });
        engine.mark_dirty();
        invalidate();
    }

    void set_executor_mode(int exec, core::ExecutorMode mode) {
        engine.with_state([&](Engine::State& st) { st.executors.set_mode(exec, mode); });
        engine.mark_dirty();
        invalidate();
    }

    void draw_executor_context_menu(const ExecutorView& e) {
        if (!ImGui::BeginPopupContextItem("popup_exec_menu")) return;
        ImGui::TextDisabled("Ejecutor %d · %zu cue(s)", e.exec, e.cue_count);
        ImGui::Separator();
        if (e.exec > 1 && ImGui::MenuItem("Asignar Cuelist (copiar lista principal)")) copy_main_to_executor(e.exec);
        if (ImGui::MenuItem("Renombrar Ejecutor...")) begin_exec_rename(e.exec, e.name);
        if (ImGui::MenuItem("Vaciar / Borrar Ejecutor...")) {
            confirm_delete("Delete Exec " + exec_ref(e.exec), "el Ejecutor " + exec_ref(e.exec) + " '" + e.name + "' (cues y efecto)");
        }
        draw_color_menu(e.exec, e.color);
        if (ImGui::BeginMenu("Función del fader")) {
            for (const auto m : {core::ExecutorMode::Playback, core::ExecutorMode::Velocidad1, core::ExecutorMode::Velocidad2, core::ExecutorMode::Velocidad3,
                                   core::ExecutorMode::Velocidad4, core::ExecutorMode::RateMaster, core::ExecutorMode::ExecTime, core::ExecutorMode::ProgTime}) {
                if (ImGui::MenuItem(executor_mode_label(m), nullptr, e.mode == m) && e.mode != m) set_executor_mode(e.exec, m);
            }
            ImGui::EndMenu();
        }
        if (e.mode == core::ExecutorMode::Playback && ImGui::BeginMenu("Vínculo de velocidad")) {
            static constexpr const char* kLinks[] = {"Off (sin vínculo)", "Velocidad 1", "Velocidad 2", "Velocidad 3", "Velocidad 4"};
            for (uint8_t link = 0; link < 5; ++link) {
                if (ImGui::MenuItem(kLinks[link], nullptr, e.speed_link == link) && e.speed_link != link) set_speed_link(e.exec, link);
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Usar Exec Time", nullptr, e.exec_time)) {
            engine.with_state([&](Engine::State& st) { st.executors.set_uses_exec_time(e.exec, !e.exec_time); });
            engine.mark_dirty();
            invalidate();
        }
        ImGui::SetItemTooltip("Este ejecutor sigue el valor de Exec Time en lugar de los tiempos grabados en sus cues");
        const bool htp = e.mix_mode != core::DimmerMixMode::LTP_Override;
        if (ImGui::MenuItem("HTP (Mezclar)", nullptr, htp) && !htp) {
            engine.with_state([&](Engine::State& st) { st.executors.set_dimmer_mix_mode(e.exec, core::DimmerMixMode::HTP); });
            engine.mark_dirty();
            invalidate();
        }
        if (ImGui::MenuItem("LTP Override (Pisar)", nullptr, !htp) && htp) {
            engine.with_state([&](Engine::State& st) { st.executors.set_dimmer_mix_mode(e.exec, core::DimmerMixMode::LTP_Override); });
            engine.mark_dirty();
            invalidate();
        }
        bool auto_off = e.auto_off;
        if (ImGui::MenuItem("Auto-off al quedar cubierto", nullptr, auto_off)) {
            engine.with_state([&](Engine::State& st) { st.executors.set_auto_off_on_overwritten(e.exec, !auto_off); });
            engine.mark_dirty();
            invalidate();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Apagar")) {
            engine.with_state([&](Engine::State& st) { st.executors.off(e.exec); });
            invalidate();
        }
        if (e.exec > 1 && ImGui::MenuItem("Vaciar / Resetear")) {
            engine.with_state([&](Engine::State& st) {
                st.executors.assign(e.exec, core::Cuelist{}, core::ExecutorPool::default_name(e.exec), st.executors.level(e.exec));
            });
            engine.mark_dirty();
            invalidate();
        }
        ImGui::EndPopup();
    }

    // Faders de ejecutores: 4 páginas de 8 verticales con modo de mezcla, Auto-off, FLASH, GO y OFF. Se dibuja en la
    // pestaña del Modo Simple o en la ventana flotante (`floating`).
    void draw_simple_executors_body(bool floating) {
        constexpr int kPerPage = 8;
        clamp_exec_view();
        const int sub_pages = (core::kFadersPerPage + kPerPage - 1) / kPerPage;
        simple_exec_page = std::clamp(simple_exec_page, 0, sub_pages - 1);
        draw_exec_page_nav("sf_nav");
        ImGui::SameLine();
        if (ImGui::Button("<##sf_prev") && simple_exec_page > 0) --simple_exec_page;
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        const std::string fader_prefix = exec_page_active > 1 ? std::to_string(exec_page_active) + "." : std::string();
        ImGui::Text("Faders %s%d..%s%d", fader_prefix.c_str(), simple_exec_page * kPerPage + 1, fader_prefix.c_str(),
                    std::min((simple_exec_page + 1) * kPerPage, core::kFadersPerPage));
        ImGui::SameLine();
        if (ImGui::Button(">##sf_next") && simple_exec_page < sub_pages - 1) ++simple_exec_page;
        ImGui::SameLine();
        if (floating) {
            if (ImGui::Button("Reintegrar")) {
                show_floating_executors = false;
                simple_exec_tab_request = true;
            }
            ImGui::SetItemTooltip("Devuelve los faders a la pestaña Ejecutores");
        } else if (ImGui::Button("Desacoplar / Ventana flotante")) {
            show_floating_executors = true;
        }

        const int first = simple_exec_page * kPerPage + 1;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const float column = std::max(64.0f, (avail_w - spacing * (kPerPage - 1)) / kPerPage);
        // Cabecera, HTP, Auto-off, porcentaje (2 filas + 2 de texto) + una fila FLASH/GO/OFF + franja de color.
        const float fader_h = std::clamp(ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 4.0f - ImGui::GetTextLineHeightWithSpacing() * 2.0f - 28.0f - 14.0f, 60.0f, 170.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 2.0f));
        for (int label = first; label < first + kPerPage && label <= core::kFadersPerPage; ++label) {
            const int exec = core::executor_id(exec_page_active, label);
            const ExecutorView& e = exec_view(exec);
            const bool active = e.state != core::TransportState::Stopped;
            ImGui::PushID(exec);
            if (label > first) ImGui::SameLine();
            ImGui::BeginGroup();
            exec_color_stripe(e.color, column);
            char header[96];
            std::snprintf(header, sizeof(header), "%s %s", exec_ref(exec).c_str(), e.name.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, active ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            ImGui::Selectable(header, active, ImGuiSelectableFlags_None, ImVec2(column, 0));
            ImGui::PopStyleColor();
            if (e.speed_link > 0 && e.mode == core::ExecutorMode::Playback) { // badge [V1]..[V4] en cian, a la derecha del nombre
                char badge[8];
                std::snprintf(badge, sizeof(badge), "[V%d]", e.speed_link);
                ImGui::SameLine(0, 0);
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() - ImGui::CalcTextSize(badge).x - ImGui::GetStyle().FramePadding.x);
                ImGui::TextColored(ImVec4(0.133f, 0.827f, 0.933f, 1.0f), "%s", badge);
            }
            ImGui::SetItemTooltip("%s · %zu cue(s)", e.name.c_str(), e.cue_count);
            draw_executor_context_menu(e);

            // Función del fader: Playback | Speed | Rate | Time (combo compacto; también en el menú contextual).
            {
                static constexpr const char* kModeShort[] = {"Playback", "Vel 1", "Vel 2", "Vel 3", "Vel 4", "Rate", "Exec T", "Prog T"};
                int mode_index = static_cast<int>(e.mode);
                ImGui::SetNextItemWidth(column);
                if (ImGui::Combo("##mode", &mode_index, kModeShort, 8)) set_executor_mode(exec, static_cast<core::ExecutorMode>(mode_index));
                ImGui::SetItemTooltip("Función del fader: Playback (cuelist) · Speed Master · Rate Master · Exec Time");
            }
            const bool is_master = e.mode != core::ExecutorMode::Playback;
            if (is_master) {
                static constexpr const char* kMasterTitle[] = {"", "Velocidad 1", "Velocidad 2", "Velocidad 3", "Velocidad 4", "Rate Master", "Exec Time", "Prog Time"};
                ImGui::TextColored(kDim, "%s", kMasterTitle[static_cast<int>(e.mode)]);
                ImGui::Dummy(ImVec2(column, ImGui::GetFrameHeight() * 2.0f + 2.0f));
            } else {
                // Modo de mezcla del Dimmer: HTP (mezclar) o PISAR (sustituye a los ejecutores anteriores).
                const bool override_mode = e.mix_mode == core::DimmerMixMode::LTP_Override;
                if (big_button(override_mode ? "PISAR" : "HTP", ImVec2(column, 0), override_mode ? &kAccent : nullptr, 0.9f)) {
                    const auto next = override_mode ? core::DimmerMixMode::HTP : core::DimmerMixMode::LTP_Override;
                    engine.with_state([&](Engine::State& st) { st.executors.set_dimmer_mix_mode(exec, next); });
                    engine.mark_dirty();
                    invalidate();
                }
                ImGui::SetItemTooltip("HTP: se mezcla con los demás (gana el nivel más alto).\nPISAR: sus luminarias mandan sobre los ejecutores anteriores.");
                bool auto_off = e.auto_off;
                if (ImGui::Checkbox("Auto-off", &auto_off)) {
                    engine.with_state([&](Engine::State& st) { st.executors.set_auto_off_on_overwritten(exec, auto_off); });
                    engine.mark_dirty();
                    invalidate();
                }
                ImGui::SetItemTooltip("Se apaga solo cuando otro ejecutor en PISAR cubre todas sus luminarias");
                // Vínculo de velocidad: Off | Vel 1..4 (los efectos de sus cues siguen ese master).
                static constexpr const char* kLinkShort[] = {"Vel: Off", "Vel 1", "Vel 2", "Vel 3", "Vel 4"};
                int link = e.speed_link;
                ImGui::SetNextItemWidth(column);
                if (ImGui::Combo("##vlink", &link, kLinkShort, 5)) set_speed_link(exec, static_cast<uint8_t>(link));
                ImGui::SetItemTooltip("Vínculo de velocidad: los efectos de los cues de este ejecutor corren al BPM de Velocidad 1..4");
            }

            const ImGuiID fid = ImGui::GetID("##level");
            float& level = float_edits[fid];
            if (ImGui::GetActiveID() != fid) level = e.level;
            const float slider_w = std::min(column, 70.0f);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (column - slider_w) * 0.5f);
            // Grab de contexto: ámbar Playback (salvo color propio), cian Speed, violeta Rate / Time.
            const uint32_t tint_rgba = core::speed_master_index(e.mode) >= 0 ? 0x22D3EEFFu
                                       : is_master                                ? 0xA78BFAFFu
                                       : e.color != core::kNoExecutorColor        ? e.color
                                                                                  : 0xF59E0BFFu;
            const int tint = push_fader_tint(tint_rgba);
            if (with_wheel(ImGui::VSliderFloat("##level", ImVec2(slider_w, fader_h), &level, 0.0f, 1.0f, ""), level, 0.0f, 1.0f)) {
                const float v = level;
                engine.with_state([&](Engine::State& st) { st.executors.set_level(exec, v); });
                engine.mark_dirty();
                invalidate();
            }
            ImGui::PopStyleColor(tint);
            char pct[16];
            switch (e.mode) {
            case core::ExecutorMode::Velocidad1: case core::ExecutorMode::Velocidad2: case core::ExecutorMode::Velocidad3: case core::ExecutorMode::Velocidad4:
                std::snprintf(pct, sizeof(pct), "%.0f BPM", static_cast<double>(e.mode_value)); break;
            case core::ExecutorMode::RateMaster: std::snprintf(pct, sizeof(pct), "%.2fx", static_cast<double>(e.mode_value)); break;
            case core::ExecutorMode::ExecTime: case core::ExecutorMode::ProgTime: std::snprintf(pct, sizeof(pct), "%.1fs", static_cast<double>(e.mode_value)); break;
            case core::ExecutorMode::Playback: std::snprintf(pct, sizeof(pct), "%3.0f%%", static_cast<double>((e.flash ? 1.0f : e.level) * 100.0f)); break;
            }
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (column - ImGui::CalcTextSize(pct).x) * 0.5f));
            ImGui::TextUnformatted(pct);

            if (is_master) { // botón contextual: TAP / 1.0x / OFF
                const char* label = core::speed_master_index(e.mode) >= 0 ? "TAP" : e.mode == core::ExecutorMode::RateMaster ? "1.0x" : "OFF";
                if (big_button(label, ImVec2(column, 28), nullptr, 0.7f)) {
                    engine.with_state([&](Engine::State& st) { st.executors.press_button(exec, true); });
                    engine.mark_dirty();
                    invalidate();
                }
                ImGui::SetItemTooltip(core::speed_master_index(e.mode) >= 0 ? "Tap Tempo: fija el BPM al ritmo de los toques"
                                      : e.mode == core::ExecutorMode::RateMaster ? "Vuelve a velocidad normal (1.0x)"
                                                                                 : e.mode == core::ExecutorMode::ProgTime ? "Prog Time a 0 s" : "Exec Time a 0 s");
                ImGui::EndGroup();
                ImGui::PopID();
                continue;
            }
            const float btn_w = (column - spacing * 2.0f) / 3.0f;
            big_button("FLASH", ImVec2(btn_w, 28), e.flash ? &kAccent : nullptr, 0.7f);
            if (ImGui::IsItemActivated()) {
                engine.with_state([&](Engine::State& st) { st.executors.set_flash(exec, true); });
                invalidate();
            }
            if (ImGui::IsItemDeactivated()) {
                engine.with_state([&](Engine::State& st) { st.executors.set_flash(exec, false); });
                invalidate();
            }
            ImGui::SameLine();
            if (big_button(go_label(e.awaiting_restart), ImVec2(btn_w, 28), go_color(e.awaiting_restart), 0.7f)) {
                engine.with_state([&](Engine::State& st) { st.executors.go(exec); });
                invalidate();
            }
            ImGui::SetItemTooltip("GO: dispara el siguiente cue");
            ImGui::SameLine();
            ImGui::BeginDisabled(!active);
            if (big_button("OFF", ImVec2(btn_w, 28), nullptr, 0.7f)) {
                engine.with_state([&](Engine::State& st) { st.executors.off(exec); });
                invalidate();
            }
            ImGui::EndDisabled();
            ImGui::EndGroup();
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
    }

    void draw_simple_executors_window() {
        if (!show_floating_executors) return;
        ImGui::SetNextWindowSize(ImVec2(980, 560), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(640, 420), ImVec2(FLT_MAX, FLT_MAX));
        if (ImGui::Begin("Ejecutores (Faders)", &show_floating_executors, ImGuiWindowFlags_NoDocking)) draw_simple_executors_body(true);
        ImGui::End();
    }

    // Botón Maximizar / Restaurar en la barra de título de la ventana actual (a la izquierda del cierre). El icono se dibuja
    // con la lista de dibujo (un cuadrado = maximizar; dos cuadrados solapados = restaurar): no depende de la fuente.
    static bool title_maximize_button(bool maximized) {
        ImGuiWindow* w = ImGui::GetCurrentWindow();
        const float th = w->TitleBarHeight;
        const ImVec2 size(th - 4.0f, th - 4.0f);
        const ImVec2 pos(w->Pos.x + w->Size.x - th * 2.0f - 4.0f, w->Pos.y + 2.0f);
        const ImVec2 saved = ImGui::GetCursorScreenPos();
        ImGui::PushClipRect(w->Pos, ImVec2(w->Pos.x + w->Size.x, w->Pos.y + th), false); // la barra de título queda fuera del área de contenido
        ImGui::SetCursorScreenPos(pos);
        const bool clicked = ImGui::InvisibleButton("##maximize", size);
        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = w->DrawList;
        if (hovered) dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::GetColorU32(ImGuiCol_ButtonHovered), 4.0f);
        const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
        const float m = size.x * 0.28f, side = size.x - m * 2.0f;
        const ImVec2 a(pos.x + m, pos.y + m);
        if (maximized) {
            const float d = side * 0.28f;
            dl->AddRect(ImVec2(a.x, a.y + d), ImVec2(a.x + side - d, a.y + side), col, 1.0f, 0, 1.5f);
            dl->AddRect(ImVec2(a.x + d, a.y), ImVec2(a.x + side, a.y + side - d), col, 1.0f, 0, 1.5f);
        } else {
            dl->AddRect(a, ImVec2(a.x + side, a.y + side), col, 1.0f, 0, 1.5f);
        }
        ImGui::SetItemTooltip(maximized ? "Restaurar tamaño" : "Maximizar");
        ImGui::PopClipRect();
        ImGui::SetCursorScreenPos(saved);
        return clicked;
    }

    bool simple_cues_maximized = false;
    bool simple_cues_restore = false;

    void draw_simple_cue_window() {
        if (!show_simple_cues) return;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        if (simple_cues_maximized) {
            ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
            ImGui::SetNextWindowSize(viewport->WorkSize, ImGuiCond_Always);
        } else if (simple_cues_restore) {
            ImGui::SetNextWindowSize(ImVec2(1000, 560), ImGuiCond_Always);
            ImGui::SetNextWindowPos(ImVec2(viewport->GetWorkCenter().x, viewport->GetWorkCenter().y), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            simple_cues_restore = false;
        } else {
            ImGui::SetNextWindowSize(ImVec2(1000, 560), ImGuiCond_FirstUseEver);
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(940, 500), ImVec2(FLT_MAX, FLT_MAX));
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | (simple_cues_maximized ? ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize : 0);
        if (ImGui::Begin("Cues del Ejecutor", &show_simple_cues, flags)) {
            if (title_maximize_button(simple_cues_maximized)) {
                simple_cues_maximized = !simple_cues_maximized;
                simple_cues_restore = !simple_cues_maximized;
            }
            draw_simple_cues();
        }
        simple_cues_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        ImGui::End();
    }

    void simple_record(int exec, std::optional<float> number, std::string name, float fade) {
        const auto result = engine.quick_record(exec, number, std::move(name), fade);
        if (result.ok && number && duplicate_times && (*duplicate_times)[0] == fade) {
            const auto [in, out, delay] = *duplicate_times;
            engine.with_state([&](Engine::State& st) { st.executors.cuelist(exec)->set_cue_times(*number, in, out, delay); });
        }
        duplicate_times.reset();
        simple_status = result.text;
        simple_status_ok = result.ok;
        history.push_back({result.text, result.ok ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
        invalidate();
    }

    // GRABAR: sin cues graba directamente el Cue 1; con cues pregunta Siguiente / Sobrescribir / Fusionar.
    void simple_record_pressed() {
        const int exec = snap.selected_exec;
        if (!snap.recordable) {
            simple_status = "Nada que grabar: mueve algún control o lanza un efecto antes de GRABAR";
            simple_status_ok = false;
            return;
        }
        if (exec_view(exec).cue_count == 0) {
            simple_record(exec, 1.0f, "", simple_record_fade);
            return;
        }
        simple_record_name.clear();
        simple_record_number = engine.next_cue_number(exec);
        duplicate_times.reset();
        open_simple_record = true;
    }

    // CARGAR A CONTROLES: el look del cue pasa al programador (faders, rueda y planta) para retocarlo.
    bool load_cue_to_controls(float number) {
        const auto result = engine.load_cue_to_programmer(snap.selected_exec, number);
        simple_status = result.text;
        simple_status_ok = result.ok;
        history.push_back({result.text, result.ok ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
        invalidate();
        return result.ok;
    }

    // DUPLICAR CUE: carga el cue y abre GRABAR en el siguiente número (editable, con decimales) con sus tiempos.
    void duplicate_cue(const CueView& cue) {
        if (!load_cue_to_controls(cue.number)) return;
        simple_record_name = cue.name + " (copia)";
        simple_record_fade = cue.fade_in;
        simple_record_number = engine.next_cue_number(snap.selected_exec);
        duplicate_times = std::array<float, 3>{cue.fade_in, cue.fade_out, cue.delay};
        open_simple_record = true;
    }

    // MIB (Move In Black) de la cuelist de un ejecutor: casilla y tiempo de reposicionamiento.
    void mib_controls(const ExecutorView& e) {
        ImGui::PushID("mib");
        bool enabled = e.mib;
        float time = e.mib_time;
        bool changed = ImGui::Checkbox("MIB (Move In Black)", &enabled);
        ImGui::SetItemTooltip("Con el cue terminado, las luminarias apagadas que se encienden en el cue siguiente\n"
                              "se reposicionan (Pan/Tilt, color, gobos) a oscuras antes del GO.");
        if (enabled) {
            ImGui::SameLine();
            changed |= stepper_float("Tiempo MIB (s)", time, 0.5f, 0.0f, 60.0f, "%g", 48.0f);
        }
        if (changed) {
            engine.with_state([&](Engine::State& st) { st.executors.cuelist(e.exec)->set_mib(enabled, time); });
            engine.mark_dirty();
            invalidate();
        }
        ImGui::PopID();
    }

    // MIB de un cue (entrante): modo Auto | ON | OFF y, si no está anulado, su tiempo (vacío: el de la cuelist).
    bool cue_mib_controls(int exec, const CueView& c, bool list_mib, float list_time, float time_w, const std::vector<float>* targets = nullptr) {
        ImGui::PushID("cue_mib");
        const float number = c.number;
        // Con varios cues marcados el cambio de MIB se propaga a todos.
        const auto set_mib = [&](core::MibMode m, std::optional<float> t) {
            return edit_cue(exec, "MIB de Cue", [&](core::Cuelist& list) {
                bool ok = false;
                if (targets) {
                    for (const float n : *targets) ok |= list.set_cue_mib(n, m, t);
                } else {
                    ok = list.set_cue_mib(number, m, t);
                }
                return ok;
            });
        };
        bool changed = false;
        int mib_choice = static_cast<int>(c.mib_mode);
        ImGui::SetNextItemWidth(64.0f);
        if (ImGui::Combo("##mib_choice", &mib_choice, "Auto\0ON\0OFF\0")) {
            const auto m = static_cast<core::MibMode>(mib_choice);
            const auto t = c.mib_time;
            changed = set_mib(m, t);
        }
        ImGui::SetItemTooltip("Move In Black al preparar este cue (con el anterior terminado):\n"
                              "Auto: lo que diga la cuelist (ahora %s) · ON: siempre · OFF: nunca",
                              list_mib ? "activado" : "desactivado");
        if (c.mib_mode != core::MibMode::Disabled) {
            ImGui::SameLine();
            const float shown = c.mib_time.value_or(list_time);
            if (float t = shown; edit_seconds("##time", shown, t, time_w)) {
                const auto m = c.mib_mode;
                changed = set_mib(m, t);
            }
            if (c.mib_time) {
                ImGui::SetItemTooltip("Tiempo MIB propio de este cue (s)");
                ImGui::SameLine();
                if (ImGui::SmallButton("Lista")) {
                    const auto m = c.mib_mode;
                    changed = set_mib(m, std::nullopt);
                }
                ImGui::SetItemTooltip("Volver al tiempo MIB de la cuelist (%.1f s)", static_cast<double>(list_time));
            } else {
                ImGui::SetItemTooltip("Tiempo MIB de la cuelist (s); editarlo fija uno propio para este cue");
            }
        }
        if (changed) engine.mark_dirty();
        ImGui::PopID();
        return changed;
    }

    // ------------------------------------------------------------- Escenas frecuentes (modo Simple)

    // Desplegable de la barra de la planta: clic en una escena la pone en los controles; "..." la actualiza con los
    // controles, la renombra o la elimina; al final, guardar la escena armada en una ranura libre.
    void draw_simple_scenes() {
        const auto& scenes = snap.settings.quick_scenes;
        const char* preview = "Escenas Frecuentes";
        ImGui::SetNextItemWidth(ImGui::CalcTextSize(preview).x + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2.0f);
        // Ancho fijo del desplegable: sin él, las filas que llenan el ancho disponible lo agrandan frame a frame
        // hasta cubrir la planta. Alto máximo como ImGuiComboFlags_HeightLarge (~20 filas).
        const float popup_w = em(300.0f);
        ImGui::SetNextWindowSizeConstraints(ImVec2(popup_w, 0.0f),
                                            ImVec2(popup_w, ImGui::GetTextLineHeightWithSpacing() * 20.0f +
                                                                      ImGui::GetStyle().WindowPadding.y * 2.0f));
        if (!ImGui::BeginCombo("##quick_scenes", preview, ImGuiComboFlags_HeightLarge)) {
            ImGui::SetItemTooltip("Escenas guardadas del show: clic para ponerla en los controles");
            return;
        }
        bool any = false;
        const float more_w = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetStyle().ItemSpacing.x;
        for (int i = 0; i < core::kQuickSceneCount; ++i) {
            const auto index = static_cast<std::size_t>(i);
            if (index >= scenes.size() || scenes[index].empty()) continue;
            any = true;
            const core::QuickScene& scene = scenes[index];
            ImGui::PushID(i);
            const std::string label = std::to_string(i + 1) + ": " + scene.name;
            if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowOverlap,
                                  ImVec2(ImGui::GetContentRegionAvail().x - more_w, 0))) {
                const auto result = engine.recall_quick_scene(i);
                simple_status = result.text;
                simple_status_ok = result.ok;
                invalidate();
            }
            if (scene.preset_id != 0) {
                ImGui::SetItemTooltip("%s · %zu valor(es) · Preset %u\nClic: a los controles", scene.name.c_str(), scene.values.size(),
                                      scene.preset_id);
            } else {
                ImGui::SetItemTooltip("%s · %zu valor(es)\nClic: a los controles", scene.name.c_str(), scene.values.size());
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("...")) ImGui::OpenPopup("scene_menu");
            if (ImGui::BeginPopup("scene_menu")) {
                ImGui::TextDisabled("Ranura %d · %s", i + 1, scene.name.c_str());
                if (ImGui::MenuItem("Actualizar con los controles actuales...", nullptr, false, !snap.programmer.empty())) {
                    begin_scene_save(i);
                }
                if (ImGui::MenuItem("Renombrar...")) {
                    scene_slot = i;
                    scene_name = scene.name;
                    open_scene_rename = true;
                }
                if (ImGui::MenuItem("Eliminar")) {
                    engine.clear_quick_scene(i);
                    simple_status = "Escena '" + scene.name + "' eliminada";
                    simple_status_ok = true;
                    invalidate();
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        if (!any) ImGui::TextColored(kDim, "Sin escenas guardadas");
        ImGui::Separator();
        if (ImGui::Selectable("+ Guardar escena actual...", false, snap.programmer.empty() ? ImGuiSelectableFlags_Disabled : 0)) {
            // Primera ranura libre (o la 1 si están todas ocupadas); en el diálogo se elige otra.
            int slot = 0;
            while (slot < core::kQuickSceneCount && static_cast<std::size_t>(slot) < scenes.size() &&
                   !scenes[static_cast<std::size_t>(slot)].empty()) {
                ++slot;
            }
            begin_scene_save(slot < core::kQuickSceneCount ? slot : 0, true);
        }
        if (snap.programmer.empty()) ImGui::SetItemTooltip("Arma la escena en los controles para poder guardarla");
        ImGui::EndCombo();
    }

    void begin_scene_save(int slot, bool pick_slot = false) {
        if (snap.programmer.empty()) {
            simple_status = "Nada que guardar: arma la escena en los controles y vuelve a intentarlo";
            simple_status_ok = false;
            return;
        }
        const auto& scenes = snap.settings.quick_scenes;
        scene_slot = slot;
        scene_pick_slot = pick_slot;
        scene_name = static_cast<std::size_t>(slot) < scenes.size() ? scenes[static_cast<std::size_t>(slot)].name : std::string();
        scene_links = engine.quick_scene_cue_links(slot);
        open_scene_save = true;
    }

    void draw_scene_save_dialog() {
        if (open_scene_save) ImGui::OpenPopup("Guardar Escena");
        open_scene_save = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Guardar Escena", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        const auto& scenes = snap.settings.quick_scenes;
        const auto slot_name = [&](int i) {
            const auto index = static_cast<std::size_t>(i);
            return index < scenes.size() && !scenes[index].empty() ? scenes[index].name : std::string();
        };
        if (scene_pick_slot) {
            // Ranuras 1..8 como botones: las ocupadas muestran su nombre (se reemplazan al guardar).
            ImGui::TextColored(kDim, "Ranura:");
            for (int i = 0; i < core::kQuickSceneCount; ++i) {
                if (i % 4 != 0) ImGui::SameLine();
                ImGui::PushID(i);
                const std::string used = slot_name(i);
                const std::string label = std::to_string(i + 1) + ": " + (used.empty() ? std::string("Vacía") : used) + "##pick";
                if (big_button(label.c_str(), ImVec2(em(150), 0), i == scene_slot ? &kAccent : nullptr, 1.0f) && i != scene_slot) {
                    scene_slot = i;
                    scene_name = used;
                    scene_links = engine.quick_scene_cue_links(i);
                }
                ImGui::PopID();
            }
            if (!slot_name(scene_slot).empty()) ImGui::TextColored(kAccent, "La ranura %d ya tiene una escena: se reemplaza.", scene_slot + 1);
        }
        ImGui::Text("Ranura %d · %zu valor(es) en los controles", scene_slot + 1, snap.programmer.size());
        if (scene_links > 0) ImGui::TextColored(kAccent, "%zu cue(s) usan esta escena: se actualizan al guardar.", scene_links);
        field_label("Nombre:");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(280);
        const std::string hint = "Escena " + std::to_string(scene_slot + 1) + " (ej. General, Noche Azul)";
        const bool enter = ImGui::InputTextWithHint("##scene_name", hint.c_str(), &scene_name, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        if (ImGui::Button("Guardar", ImVec2(em(140), 0)) || enter) {
            const auto result = engine.store_quick_scene(scene_slot, scene_name);
            simple_status = result.text;
            simple_status_ok = result.ok;
            history.push_back({result.text, result.ok ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
            invalidate();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void draw_scene_rename_dialog() {
        if (open_scene_rename) ImGui::OpenPopup("Renombrar Escena");
        open_scene_rename = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Renombrar Escena", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Ranura %d", scene_slot + 1);
        field_label("Nombre:");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(280);
        const bool enter = ImGui::InputText("##scene_rename", &scene_name, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        ImGui::BeginDisabled(scene_name.empty());
        if (ImGui::Button("Renombrar", ImVec2(em(140), 0)) || (enter && !scene_name.empty())) {
            if (engine.rename_quick_scene(scene_slot, scene_name)) {
                simple_status = "Escena " + std::to_string(scene_slot + 1) + " renombrada a '" + scene_name + "'";
                simple_status_ok = true;
            }
            invalidate();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // ------------------------------------------------------------- Diálogo de inicio

    // Arranque sin argumentos: la elección recordada o el diálogo.
    void begin_startup() {
        if (prefs.start_action == "ask") {
            welcome_shows = core::list_shows();
            open_welcome = true;
        } else {
            start_with(prefs.start_action);
        }
    }

    // Vuelve la GUI al estado de un show recién creado o cargado desde fuera de Load Show.
    void reset_show_view() {
        simple_cue_only_applied = false; // la sesión Simple vuelve a arrancar en Cue Only
        current_show.clear();
        simple_cue.reset();
        xfade_manual = false;
        manual_exec = 0;
        layout_pos.clear();
        patch_edits.clear();
        node_edits_loaded = false;
        invalidate();
    }

    void start_with(const std::string& action) {
        if (action == "last") {
            const auto shows = core::list_shows();
            if (!shows.empty()) {
                run("Load Show " + shows.front().file);
                return;
            }
            history.push_back({"No hay shows guardados: se empieza un show limpio", HistoryEntry::Kind::Error});
        }
        if (action == "demo") {
            engine.load_demo_show();
            reset_show_view();
            history.push_back({"Show Demo Escolar cargado: 6 dimmers, 6 Par LED RGBW, 6 cabezales y 3 cues (MIB activo)",
                               HistoryEntry::Kind::Ok});
            return;
        }
        engine.new_show(false);
        reset_show_view();
        close_all_panels();
        history.push_back({"Show nuevo limpio", HistoryEntry::Kind::Ok});
    }

    void draw_welcome() {
        if (open_welcome) ImGui::OpenPopup("Bienvenido a CueDMX");
        open_welcome = false;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Bienvenido a CueDMX", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
            return;
        }
        ImGui::TextColored(kDim, "¿Con qué show quieres empezar?");
        ImGui::Spacing();
        const ImVec2 size(440, 64);
        std::string choice;
        const core::ShowFileInfo* last = welcome_shows.empty() ? nullptr : &welcome_shows.front();
        char label[192] = "Continuar último show\n(no hay shows guardados)";
        if (last) {
            char date[32] = "";
            std::tm local{};
#ifdef _WIN32
            const bool has_date = localtime_s(&local, &last->modified) == 0;
#else
            const bool has_date = localtime_r(&last->modified, &local) != nullptr;
#endif
            if (has_date) std::strftime(date, sizeof(date), "%d/%m/%Y %H:%M", &local);
            std::snprintf(label, sizeof(label), "Continuar último show\n%s · %s", last->name.c_str(), date);
        }
        ImGui::BeginDisabled(!last);
        if (big_button(label, size, &kGo, 1.1f)) choice = "last";
        ImGui::EndDisabled();
        if (big_button("Nuevo show limpio\n(sin luminarias ni cues)", size, nullptr, 1.1f)) choice = "new";
        const ImVec4 demo_color(0.20f, 0.30f, 0.45f, 1.0f);
        if (big_button("Cargar Show Demo Escolar\n(18 luces, planta y 3 cues para practicar)", size, &demo_color, 1.1f)) choice = "demo";
        ImGui::Spacing();
        ImGui::Checkbox("Recordar mi elección y no volver a preguntar", &welcome_remember);
        ImGui::TextColored(kDim, "Se puede cambiar en Preferencias Generales.");
        if (!choice.empty()) {
            if (welcome_remember) {
                prefs.start_action = choice;
                if (std::string error; !save_local_prefs(prefs, &error)) {
                    history.push_back({"No se pudo guardar la preferencia: " + error, HistoryEntry::Kind::Error});
                }
            }
            start_with(choice);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // Tracking ON / OFF (Cue Only) del ejecutor: rige la reproducción de su cuelist (salida, Preview) y la grabación.
    // Ancho fijo (el del texto más largo): conmutar no mueve el resto de la fila.
    float tracking_toggle_width() const {
        return std::max(button_width(term(Term::Tracking)), button_width(term(Term::CueOnly)));
    }

    // Alternar Tracking / Cue Only exige mantener pulsado kBlindHoldSeconds (relleno progresivo): evita cambios accidentales.
    void tracking_toggle(int exec, bool tracking) {
        const ImVec4 cue_only_color(0.55f, 0.38f, 0.12f, 1.0f); // ámbar suave
        const std::string label = std::string(term(tracking ? Term::Tracking : Term::CueOnly)) + "##exec_tracking";
        big_button(label.c_str(), ImVec2(tracking_toggle_width(), 0), tracking ? &kGo : &cue_only_color, 1.0f);
        if (hold_fill(tracking_hold, kBlindHoldSeconds, IM_COL32(255, 255, 255, 80))) {
            engine.with_state([&](Engine::State& st) { st.executors.set_tracking(exec, !tracking); });
            engine.mark_dirty();
            invalidate();
        }
        ImGui::SetItemTooltip("%s\nMantener pulsado 1,5 s para cambiar a %s",
                              tracking ? "Tracking ON: lo grabado sigue en los cues siguientes hasta que otro cue lo cambie"
                                       : "Tracking OFF (Cue Only): cada cue es una foto aislada; lo no grabado en el cue vuelve a cero / por defecto",
                              term(tracking ? Term::CueOnly : Term::Tracking));
    }

    void draw_simple_record_dialogs() {
        if (open_simple_record) ImGui::OpenPopup("Grabar");
        open_simple_record = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Grabar", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        const int exec = snap.selected_exec;
        const ExecutorView& e = exec_view(exec);
        const float next = engine.next_cue_number(exec);
        const bool empty = !snap.recordable;
        const bool has_current = snap.current.has_value();
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
        ImGui::Text("Grabar en el Ejecutor %d · %s", exec, e.name.c_str());
        ImGui::PopFont();
        if (has_current) {
            ImGui::TextColored(kDim, "%zu cue(s) grabados · en escena: Cue %s%s%s%s", e.cue_count, format_cue(snap.current).c_str(),
                               snap.current_name.empty() ? "" : " '", snap.current_name.c_str(), snap.current_name.empty() ? "" : "'");
        } else {
            ImGui::TextColored(kDim, "%zu cue(s) grabados · ningún cue en escena", e.cue_count);
        }
        if (empty) ImGui::TextColored(kError, "Todos los controles están sin tocar: mueve alguno antes de grabar.");
        ImGui::Spacing();

        const ImVec2 size(480, 58);
        const ImVec4 overwrite_color(0.62f, 0.12f, 0.12f, 1.0f);
        const ImVec4 merge_color(0.45f, 0.30f, 0.12f, 1.0f);

        // Cue destino: el siguiente por defecto; con decimales (2.1, 2.5) se inserta entre dos cues existentes.
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f);
        if (stepper_float("Cue", simple_record_number, 0.1f, 0.001f, 9999.0f, "%g", 90.0f)) {
            simple_record_number = std::round(simple_record_number * 1000.0f) / 1000.0f;
        }
        ImGui::PopFont();
        ImGui::SameLine();
        if (ImGui::Button("Siguiente")) simple_record_number = next;
        ImGui::SetItemTooltip("Vuelve al siguiente número libre (%s)", format_cue(next).c_str());
        if (has_current) {
            ImGui::SameLine();
            const std::string scene = "En escena (" + format_cue(snap.current) + ")";
            if (ImGui::Button(scene.c_str())) simple_record_number = *snap.current;
            ImGui::SetItemTooltip("Elige el cue en escena para sobrescribirlo o fusionarlo");
        }
        const float number = simple_record_number;
        const auto existing = std::find_if(snap.cues.begin(), snap.cues.end(),
                                           [&](const CueView& c) { return core::same_cue_number(c.number, number); });
        const bool exists = existing != snap.cues.end();

        const std::string placeholder = exists && !existing->name.empty() ? existing->name : "Escena " + format_cue(number);
        field_label("Nombre:");
        ImGui::SetNextItemWidth(size.x * 0.40f);
        ImGui::InputTextWithHint("##rec_name", placeholder.c_str(), &simple_record_name);
        ImGui::SameLine(0, 16);
        ImGui::BeginDisabled(exists);
        field_label("Tiempo:");
        ImGui::SetNextItemWidth(-FLT_MIN);
        with_wheel(ImGui::SliderFloat("##rec_fade", &simple_record_fade, 0.0f, 10.0f, "%.1f s", ImGuiSliderFlags_AlwaysClamp),
                   simple_record_fade, 0.0f, 10.0f);
        ImGui::EndDisabled();
        if (exists) ImGui::SetItemTooltip("Un cue existente conserva sus tiempos (edítalos en Editar Cues...)");
        field_label("Modo:");
        tracking_toggle(exec, e.tracking);
        ImGui::Spacing();

        char label[112];
        ImGui::BeginDisabled(empty);
        if (!exists) {
            std::snprintf(label, sizeof(label), "+   Grabar Cue %s", format_cue(number).c_str());
            if (big_button(label, size, &kGo, 1.2f)) {
                simple_record(exec, number, simple_record_name, simple_record_fade);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemTooltip(number < next ? "Inserta una memoria nueva entre los cues existentes"
                                                : "Graba una memoria nueva a continuación de la última");
        } else {
            ImGui::TextColored(kAccent, "El Cue %s ya existe%s%s%s: ¿sobrescribir o fusionar?", format_cue(number).c_str(),
                               existing->name.empty() ? "" : " ('", existing->name.c_str(), existing->name.empty() ? "" : "')");
            std::snprintf(label, sizeof(label), "<->   Sobrescribir Cue %s", format_cue(number).c_str());
            if (big_button(label, size, &overwrite_color, 1.2f)) {
                simple_update(exec, number, true);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemTooltip("Reemplaza por completo la memoria con el estado actual");
            std::snprintf(label, sizeof(label), "(+)   Fusionar con Cue %s (Merge)", format_cue(number).c_str());
            if (big_button(label, size, &merge_color, 1.2f)) {
                simple_update(exec, number, false);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemTooltip("Agrega los cambios al cue sin pisar el resto");
        }
        ImGui::EndDisabled();
        ImGui::Spacing();
        if (ImGui::Button("Cancelar", ImVec2(size.x, 40)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void simple_update(int exec, float number, bool overwrite) {
        char line[96];
        std::snprintf(line, sizeof(line), "Record Cue %g %s%s", static_cast<double>(number), overwrite ? "Overwrite" : "Merge",
                      exec_view(exec).tracking ? "" : " CueOnly");
        const auto result = engine.execute(line);
        history.push_back({result.text, result.ok ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
        if (result.ok) {
            engine.with_state([](Engine::State& st) { st.programmer.clear_values(); }); // el playback retoma el control
            persist_show(result.text.c_str());
        } else {
            simple_status = result.text;
            simple_status_ok = false;
        }
        invalidate();
    }

    // --------------------------------------------------------------- Monitor de Lista de Cues (ventana flotante)

    static std::string trigger_text(const CueView& c) {
        char buf[48];
        switch (c.trigger) {
        case core::TriggerType::Go: return "GO";
        case core::TriggerType::Follow: return "Seguir";
        case core::TriggerType::Time: std::snprintf(buf, sizeof(buf), "Tiempo %.1f s", static_cast<double>(c.trigger_time)); return buf;
        }
        return "?";
    }

    // Solo lectura y transporte, pensado para una pantalla secundaria: con viewports cada ventana de la plataforma es
    // independiente (NoAutoMerge), así se puede llevar a otro monitor y maximizar.
    // Botón cuadrado minimalista en la barra de título, a la izquierda de la cruz: maximiza / restaura el monitor.
    void draw_monitor_maximize_button() {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float size = ImGui::GetFontSize();
        const ImVec2 pos = ImGui::GetWindowPos();
        const float x1 = pos.x + ImGui::GetWindowSize().x - style.FramePadding.x - size - style.ItemInnerSpacing.x;
        const ImVec2 a(x1 - size, pos.y + style.FramePadding.y);
        const ImVec2 b(a.x + size, a.y + size);
        const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(a, b);
        ImDrawList* dl = ImGui::GetForegroundDrawList(ImGui::GetWindowViewport());
        if (hovered) dl->AddRectFilled(a, b, ImGui::GetColorU32(ImGuiCol_ButtonHovered), size * 0.5f);
        const float m = size * 0.28f;
        const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
        if (monitor_maximized) { // dos cuadrados superpuestos: restaurar
            dl->AddRect(ImVec2(a.x + m + 2.0f, a.y + m - 1.0f), ImVec2(b.x - m + 1.0f, b.y - m - 2.0f), col, 0.0f, 0, 1.2f);
            dl->AddRect(ImVec2(a.x + m - 1.0f, a.y + m + 2.0f), ImVec2(b.x - m - 2.0f, b.y - m + 1.0f), col, 0.0f, 0, 1.2f);
        } else {
            dl->AddRect(ImVec2(a.x + m, a.y + m), ImVec2(b.x - m, b.y - m), col, 0.0f, 0, 1.2f);
        }
        if (hovered) {
            ImGui::SetTooltip("%s", monitor_maximized ? "Restaurar tamaño y posición anteriores" : "Maximizar a toda el área de trabajo");
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (!monitor_maximized) {
                    monitor_saved_pos = ImGui::GetWindowPos();
                    monitor_saved_size = ImGui::GetWindowSize();
                } else {
                    monitor_restore = true;
                }
                monitor_maximized = !monitor_maximized;
            }
        }
    }

    void draw_cue_monitor() {
        if (!show_cue_monitor) return;
        ImGuiWindowClass window_class;
        window_class.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        ImGui::SetNextWindowClass(&window_class);
        ImGuiWindowFlags monitor_flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse;
        if (monitor_maximized) { // 100 % del área de trabajo del viewport principal
            const ImGuiViewport* vp = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(vp->WorkPos, ImGuiCond_Always);
            ImGui::SetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
            monitor_flags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
        } else if (monitor_restore) { // devuelve la posición y el tamaño flotantes previos
            ImGui::SetNextWindowPos(monitor_saved_pos, ImGuiCond_Always);
            ImGui::SetNextWindowSize(monitor_saved_size, ImGuiCond_Always);
            monitor_restore = false;
        } else {
            ImGui::SetNextWindowSize(ImVec2(960, 640), ImGuiCond_FirstUseEver);
        }
        if (!ImGui::Begin(kCueMonitor, &show_cue_monitor, monitor_flags)) {
            ImGui::End();
            return;
        }
        const ExecutorView& sel = exec_view(snap.selected_exec);
        ImGui::TextColored(kDim, "EJECUTOR %d · %s", sel.exec, sel.name.c_str());
        ImGui::SameLine();
        ImGui::TextColored(snap.transport == core::TransportState::Playing ? kGo
                           : snap.transport == core::TransportState::Paused ? kAccent
                                                                             : kDim,
                           "· %s", transport_name(snap.transport));
        // Herramientas del monitor: sobre el cue elegido (fila marcada, si no el activo / el primero).
        if (const auto target = toolbar_cue()) {
            ImGui::SameLine(0, em(16.0f));
            draw_cue_goto_preview(*target, em(120), 0.0f);
        }
        draw_monitor_maximize_button();

        const CueView* current = nullptr;
        const CueView* next = nullptr;
        for (const auto& c : snap.cues) {
            if (snap.current && core::same_cue_number(c.number, *snap.current)) current = &c;
            if (snap.next && core::same_cue_number(c.number, *snap.next)) next = &c;
        }
        // Encabezado de estado en vivo: cue actual (grande) y próximo.
        const float big = ImGui::GetStyle().FontSizeBase * 3.2f;
        if (ImGui::BeginTable("monitor_header", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("actual", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("proximo", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableNextColumn();
            ImGui::TextColored(kDim, "CUE ACTUAL");
            ImGui::PushFont(nullptr, big);
            ImGui::TextColored(kGo, "%s", format_cue(snap.current).c_str());
            ImGui::PopFont();
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
            ImGui::TextUnformatted(current && !current->name.empty() ? current->name.c_str() : " ");
            ImGui::PopFont();
            if (snap.current) ImGui::TextColored(kDim, "en escena desde hace %s", core::format_duration(static_cast<double>(snap.cue_elapsed)).c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(kDim, "PRÓXIMO");
            ImGui::PushFont(nullptr, big * 0.75f);
            ImGui::TextColored(kAccent, "%s", snap.awaiting_restart ? kRestartTitle : format_cue(snap.next).c_str());
            ImGui::PopFont();
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f);
            ImGui::TextUnformatted(snap.awaiting_restart ? kRestartHint
                                   : next && !next->name.empty() ? next->name.c_str()
                                                                 : (snap.next ? " " : "Fin de la lista"));
            ImGui::PopFont();
            if (next) {
                ImGui::TextColored(kDim, "%s · entrada %.1f s", trigger_text(*next).c_str(), static_cast<double>(next->fade_in));
            }
            ImGui::EndTable();
        }
        // Barra de fundido en tiempo real.
        char overlay[96];
        if (snap.fading) {
            std::snprintf(overlay, sizeof(overlay), "FUNDIDO al Cue %s · %.0f%%", format_cue(snap.current).c_str(),
                          static_cast<double>(snap.progress * 100.0f));
        } else {
            std::snprintf(overlay, sizeof(overlay), "%s", snap.current ? "Cue completo" : "Sin cue en escena");
        }
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, snap.fading ? kGo : kAccent);
        ImGui::ProgressBar(snap.fading ? snap.progress : (snap.current ? 1.0f : 0.0f), ImVec2(-FLT_MIN, ImGui::GetFrameHeight() * 1.4f),
                           overlay);
        ImGui::PopStyleColor();
        ImGui::Spacing();
        draw_transport(56.0f);
        ImGui::Spacing();

        // Secuencia completa del ejecutor seleccionado.
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                          ImGuiTableFlags_BordersOuter;
        const float monitor_min_w = header_width("Número", 64.0f) + header_width("Fade In", 64.0f) + header_width("Fade Out", 64.0f) +
                                    header_width("Delay", 56.0f) + header_width("Tiempo 00.0 s", 80.0f) + em(120) * 2.0f +
                                    ImGui::GetStyle().CellPadding.x * 14.0f;
        if (begin_fit_table("monitor_cues", 7, flags, monitor_min_w)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Número", ImGuiTableColumnFlags_WidthFixed, header_width("Número", 64.0f));
            ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("Fade In", ImGuiTableColumnFlags_WidthFixed, header_width("Fade In", 64.0f));
            ImGui::TableSetupColumn("Fade Out", ImGuiTableColumnFlags_WidthFixed, header_width("Fade Out", 64.0f));
            ImGui::TableSetupColumn("Delay", ImGuiTableColumnFlags_WidthFixed, header_width("Delay", 56.0f));
            ImGui::TableSetupColumn("Disparo", ImGuiTableColumnFlags_WidthFixed, header_width("Tiempo 00.0 s", 80.0f));
            ImGui::TableSetupColumn("Notas", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableHeadersRow();
            // Al cambiar el cue en escena (o el ejecutor) se lleva la fila activa a la vista.
            const bool scroll = snap.selected_exec != monitor_scrolled_exec || snap.current != monitor_scrolled_cue;
            for (const auto& c : snap.cues) {
                const bool is_current = snap.current && core::same_cue_number(*snap.current, c.number);
                const bool is_next = snap.next && core::same_cue_number(*snap.next, c.number);
                ImGui::TableNextRow(ImGuiTableRowFlags_None, ImGui::GetTextLineHeight() * 1.6f);
                // Mismo criterio que el transporte: CUE ACTUAL en verde esmeralda, PRÓXIMO en ámbar.
                if (is_current) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(kGo.x, kGo.y, kGo.z, 0.30f)));
                if (is_next) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.22f)));
                const ImVec4 text = is_current ? kGo : is_next ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_Text);
                ImGui::TableNextColumn();
                if (is_current && scroll) ImGui::SetScrollHereY(0.3f);
                {
                    const std::string row_label =
                        std::string(is_current ? "> " : is_next ? "· " : "  ") + format_cue(c.number) + "##monitor_row";
                    ImGui::PushStyleColor(ImGuiCol_Text, text);
                    const bool chosen = simple_cue && core::same_cue_number(*simple_cue, c.number);
                    if (ImGui::Selectable(row_label.c_str(), chosen,
                                          ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick | ImGuiSelectableFlags_AllowOverlap)) {
                        simple_cue = c.number;
                        if (preview_cue_num) preview_cue_num = c.number;
                    }
                    ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) run("Goto Cue " + format_cue(c.number));
                    ImGui::SetItemTooltip("Doble clic: %s", term(Term::Goto));
                }
                ImGui::TableNextColumn();
                ImGui::TextColored(text, "%s", c.name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%.1f s", static_cast<double>(c.fade_in));
                ImGui::TableNextColumn();
                ImGui::Text("%.1f s", static_cast<double>(c.fade_out));
                ImGui::TableNextColumn();
                ImGui::Text("%.1f s", static_cast<double>(c.delay));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(trigger_text(c).c_str());
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", c.notes.c_str());
            }
            if (snap.cues.empty()) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextColored(kDim, "Sin cues");
            }
            monitor_scrolled_exec = snap.selected_exec;
            monitor_scrolled_cue = snap.current;
            ImGui::EndTable();
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Preferencias y auto-guardado

    [[nodiscard]] std::string autosave_path() const {
        std::string name = current_show.empty() ? std::string("Sin_Titulo") : core::show_display_name(current_show);
        for (char& c : name) {
            if (c == '/' || c == '\\' || c == ':') c = '_';
        }
        return (std::filesystem::path(core::kShowsDir) / ".backup" / (name + "_autosave.cdj.json")).string();
    }

    void draw_preferences() {
        if (open_preferences) {
            ImGui::OpenPopup(kPreferences);
            prefs_edit = prefs;
            prefs_status.clear();
        }
        open_preferences = false;
        const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(work.x * 0.95f, work.y * 0.95f));
        if (!ImGui::BeginPopupModal(kPreferences, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::SeparatorText("Vista por omisión al iniciar");
        if (ImGui::RadioButton("Modo Simple (escuelas y docencia)", prefs_edit.start_simple)) prefs_edit.start_simple = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("Modo Pro", !prefs_edit.start_simple)) prefs_edit.start_simple = false;
        text_wrapped_colored(kDim, "Con Modo Simple, pasar al Modo Avanzado pide el PIN de seguridad.");
        ImGui::SeparatorText("Terminología de los controles");
        if (ImGui::RadioButton("Español completo / escolar", prefs_edit.terminology == "es")) prefs_edit.terminology = "es";
        if (ImGui::RadioButton("Jerga técnica internacional (FOH)", prefs_edit.terminology == "foh")) prefs_edit.terminology = "foh";
        text_wrapped_colored(kDim, "Afecta a la Vista Simple y al Modo Pro.");
        ImGui::SeparatorText("Auto-guardado de respaldo");
        static constexpr int kMinutes[] = {0, 2, 5, 10};
        static constexpr const char* kLabels[] = {"Desactivado", "Cada 2 minutos", "Cada 5 minutos", "Cada 10 minutos"};
        int index = static_cast<int>(std::find(std::begin(kMinutes), std::end(kMinutes), prefs_edit.autosave_minutes) - std::begin(kMinutes));
        ImGui::SetNextItemWidth(220);
        if (ImGui::Combo("##autosave", &index, kLabels, IM_ARRAYSIZE(kLabels))) prefs_edit.autosave_minutes = kMinutes[index];
        text_wrapped_colored(kDim, "Si hay cambios sin guardar, se copia el show a\n%s\n(no reemplaza al show guardado).",
                           autosave_path().c_str());
        ImGui::SeparatorText("Al abrir el programa");
        int start = static_cast<int>(std::find_if(std::begin(kStartActions), std::end(kStartActions),
                                                  [&](const char* a) { return prefs_edit.start_action == a; }) -
                                     std::begin(kStartActions));
        ImGui::SetNextItemWidth(280);
        if (ImGui::Combo("##start_action", &start, kStartActionLabels, IM_ARRAYSIZE(kStartActionLabels))) {
            prefs_edit.start_action = kStartActions[start];
        }
        text_wrapped_colored(kDim, "Solo al iniciar sin argumentos (doble clic en el programa).");
        if (!prefs_status.empty()) ImGui::TextColored(kError, "%s", prefs_status.c_str());
        ImGui::Spacing();
        if (ImGui::Button("Guardar", ImVec2(em(140), 0))) {
            std::string error;
            if (save_local_prefs(prefs_edit, &error)) {
                const bool interval_changed = prefs_edit.autosave_minutes != prefs.autosave_minutes;
                prefs = prefs_edit;
                if (interval_changed) next_autosave = {}; // reprogramar desde ahora
                history.push_back({std::string("Preferencias guardadas en ") + kLocalConfigFile, HistoryEntry::Kind::Ok});
                ImGui::CloseCurrentPopup();
            } else {
                prefs_status = "No se pudo guardar: " + error;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void show_toast(std::string text, bool error) {
        toast_text = std::move(text);
        toast_error = error;
        toast_until = clock::now() + std::chrono::seconds(error ? 6 : 3);
    }

    // Temporizador del auto-guardado: la escritura corre en otro hilo (Engine::save_backup) y no frena la interfaz.
    void tick_autosave() {
        using namespace std::chrono_literals;
        if (autosave_job.valid() && autosave_job.wait_for(0s) == std::future_status::ready) {
            const auto [ok, detail] = autosave_job.get();
            show_toast(ok ? "Copia de respaldo guardada" : "Copia de respaldo fallida: " + detail, !ok);
            if (ok) history.push_back({"Copia de respaldo guardada en " + detail, HistoryEntry::Kind::Ok});
        }
        if (prefs.autosave_minutes <= 0) return;
        const auto now = clock::now();
        const auto interval = std::chrono::minutes(prefs.autosave_minutes);
        if (next_autosave == clock::time_point{}) next_autosave = now + interval;
        if (now < next_autosave) return;
        next_autosave = now + interval;
        if (!engine.dirty() || autosave_job.valid()) return;
        autosave_job = std::async(std::launch::async, [&e = engine, path = autosave_path()] {
            std::string error;
            const bool ok = e.save_backup(path, &error);
            return std::pair<bool, std::string>(ok, ok ? path : error);
        });
    }

    // Aviso sutil en la esquina inferior derecha, sin foco ni interacción.
    void draw_toast() {
        const auto now = clock::now();
        if (toast_text.empty() || now >= toast_until) return;
        const float left = std::chrono::duration<float>(toast_until - now).count();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowViewport(vp->ID);
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 16.0f, vp->WorkPos.y + vp->WorkSize.y - 16.0f), ImGuiCond_Always,
                                ImVec2(1.0f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.85f * std::min(1.0f, left));
        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;
        if (ImGui::Begin("##toast", nullptr, flags)) ImGui::TextColored(toast_error ? kError : kGo, "%s", toast_text.c_str());
        ImGui::End();
    }

    // --------------------------------------------------------------- Command Keys (modo Pro)

    // Añade palabras a la línea de comandos (estilo consola: las teclas componen, PLEASE ejecuta).
    void append_command(const char* words) {
        if (!command.empty() && command.back() != ' ') command += ' ';
        command += words;
        command += ' ';
        focus_command = true;
        cursor_to_end = true;
    }

    // --------------------------------------------------------------- selección

    // Sustituye la selección del programador (con punto de deshacer) sin pasar por el historial de comandos.
    // IDs de aparato (entero: Master + celdas) o destinos de celda (1.k) en el orden dado.
    void apply_selection(const std::vector<uint32_t>& ids, const char* label) {
        engine.checkpoint(label, core::kUndoProgrammer, std::chrono::milliseconds(0));
        engine.with_state([&](Engine::State& st) {
            st.programmer.deselect_all();
            for (const uint32_t id : ids) st.programmer.select_fixture(id);
        });
        invalidate();
    }

    // Destinos exactos: el ID simple es solo el Master (no arrastra sus celdas). Conserva selecciones parciales.
    void apply_selection_exact(const std::vector<uint32_t>& targets, const char* label) {
        engine.checkpoint(label, core::kUndoProgrammer, std::chrono::milliseconds(0));
        engine.with_state([&](Engine::State& st) {
            st.programmer.deselect_all();
            for (const uint32_t t : targets) st.programmer.select_target(t);
        });
        invalidate();
    }

    void draw_selection_bar() {
        if (ImGui::Button("TODOS")) {
            std::vector<uint32_t> ids;
            for (const auto& f : snap.fixtures) ids.push_back(f.id);
            apply_selection(ids, "Seleccionar todo");
        }
        if (flow_button("DESELECCIONAR")) apply_selection({}, "Deseleccionar");
        if (flow_button("INVERTIR")) {
            std::vector<uint32_t> ids;
            for (const auto& f : snap.fixtures) {
                if (!f.selected) ids.push_back(f.id);
            }
            apply_selection(ids, "Invertir selección");
        }
        flow_same_line(ImGui::CalcTextSize("00/00 seleccionado(s)").x);
        ImGui::TextColored(kDim, "%zu/%zu seleccionado(s)", selected_fixture_count(), snap.fixtures.size());
    }

    // --------------------------------------------------------------- Intensity / Dimmer

    // Salida actual del atributo en el primer fixture seleccionado que lo tenga; -1 si ninguno lo tiene.
    [[nodiscard]] float selected_attr(core::AttributeType type) const {
        for (const auto& f : snap.fixtures) {
            if (f.selected && f.has(type)) return f.attr(type);
        }
        return -1.0f;
    }

    void set_selected_attr(core::AttributeType type, float value) {
        set_attribute_where([](const FixtureView& f) { return f.selected; }, type, value);
    }

    void set_intensity(float value) {
        engine.checkpoint("Intensidad");
        engine.with_state([&](Engine::State& st) { st.programmer.set_attribute_for_selected(core::AttributeType::Dimmer, value); });
        invalidate();
    }

    void adjust_intensity(float delta) {
        engine.checkpoint("Intensidad");
        engine.with_state([&](Engine::State& st) {
            for (const auto& f : snap.fixtures) {
                if (!f.selected || !f.has_dimmer) continue;
                if (f.cell_count == 0) {
                    const float current = st.programmer.get_value(f.id, core::AttributeType::Dimmer).value_or(std::max(f.dimmer, 0.0f));
                    st.programmer.set_attribute(f.id, core::AttributeType::Dimmer, current + delta);
                    continue;
                }
                for (const uint32_t t : snap.selection) { // aparato multizona: cada destino seleccionado con su propio nivel
                    if (core::target_fixture(t) != f.id) continue;
                    const float fallback = core::target_instance(t) == 0 ? std::max(f.master_dimmer, 0.0f)
                                                                         : std::max(f.cells[core::target_instance(t) - 1u].dimmer, 0.0f);
                    const float current = st.programmer.get_value(t, core::AttributeType::Dimmer).value_or(fallback);
                    st.programmer.set_attribute(t, core::AttributeType::Dimmer, current + delta);
                }
            }
        });
        invalidate();
    }

    void draw_intensity() {
        if (!ImGui::Begin(kIntensity, &show_intensity)) {
            ImGui::End();
            return;
        }
        float sum = 0.0f;
        int count = 0;
        for (const auto& f : snap.fixtures) {
            if (!f.selected || !f.has_dimmer) continue;
            sum += f.dimmer;
            ++count;
        }
        const float level = count ? sum / static_cast<float>(count) : 0.0f;
        if (count == 0) {
            ImGui::TextColored(kAccent, "Selecciona luminarias con intensidad.");
        } else {
            ImGui::TextColored(kDim, "%d luminaria(s) · media %.0f%%%s", count, static_cast<double>(level * 100.0f),
                               snap.align != "Off" ? "  · ALINEAR activo" : "");
        }
        ImGui::BeginDisabled(count == 0);

        // Fader directo (absoluto).
        const float avail_h = std::max(ImGui::GetContentRegionAvail().y - 8.0f, 120.0f);
        const ImGuiID fader_id = ImGui::GetID("##intensity_fader");
        if (ImGui::GetActiveID() != fader_id) intensity_fader = level;
        if (with_wheel(ImGui::VSliderFloat("##intensity_fader", ImVec2(64, avail_h), &intensity_fader, 0.0f, 1.0f, ""), intensity_fader, 0.0f,
                       1.0f)) {
            set_intensity(intensity_fader);
        }
        ImGui::SameLine();

        // Encoder: arrastrar (vertical u horizontal) o rueda; Shift = paso fino.
        ImGui::BeginGroup();
        const float knob = std::clamp(std::min(ImGui::GetContentRegionAvail().x * 0.45f, avail_h * 0.6f), 90.0f, 160.0f);
        const ImVec2 knob_pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##encoder", ImVec2(knob, knob));
        const ImGuiIO& io = ImGui::GetIO();
        const float step = io.KeyShift ? 0.001f : 0.005f; // por píxel
        if (ImGui::IsItemActive() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)) {
            adjust_intensity((io.MouseDelta.x - io.MouseDelta.y) * step);
        }
        if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f) adjust_intensity(io.MouseWheel * (io.KeyShift ? 0.001f : 0.01f));
        ImGui::SetItemTooltip("Arrastrar o rueda: grueso · con Shift: fino");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 c(knob_pos.x + knob * 0.5f, knob_pos.y + knob * 0.5f);
        const float r = knob * 0.45f;
        constexpr float kStart = 2.356f, kSweep = 4.712f; // 135° .. 405° (270° de recorrido)
        dl->AddCircleFilled(c, r, IM_COL32(30, 33, 40, 255), 48);
        dl->PathArcTo(c, r - 4.0f, kStart, kStart + kSweep, 48);
        dl->PathStroke(IM_COL32(55, 60, 70, 255), 0, 6.0f);
        if (level > 0.0f) {
            dl->PathArcTo(c, r - 4.0f, kStart, kStart + kSweep * level, 48);
            dl->PathStroke(ImGui::GetColorU32(kAccent), 0, 6.0f);
        }
        const float a = kStart + kSweep * level;
        dl->AddLine(c, ImVec2(c.x + std::cos(a) * (r - 12.0f), c.y + std::sin(a) * (r - 12.0f)), IM_COL32(230, 230, 235, 255), 3.0f);
        char pct[16];
        std::snprintf(pct, sizeof(pct), "%.0f%%", static_cast<double>(level * 100.0f));
        const ImVec2 ts = ImGui::CalcTextSize(pct);
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y + r * 0.35f), IM_COL32(220, 220, 225, 255), pct);
        ImGui::EndGroup();
        ImGui::SameLine();
        ImGui::BeginGroup();

        // Accesos directos absolutos y relativos.
        const float bw = 58.0f;
        const std::pair<const char*, float> absolute[] = {{"0%", 0.0f},  {"20%", 0.2f}, {"40%", 0.4f},
                                                          {"60%", 0.6f}, {"80%", 0.8f}, {"FULL", 1.0f}};
        for (std::size_t i = 0; i < std::size(absolute); ++i) {
            if (i % 3) ImGui::SameLine();
            if (ImGui::Button(absolute[i].first, ImVec2(bw, 0))) set_intensity(absolute[i].second);
        }
        const std::pair<const char*, float> relative[] = {{"+10%", 0.10f}, {"-10%", -0.10f}, {"+5%", 0.05f}, {"-5%", -0.05f}};
        for (std::size_t i = 0; i < std::size(relative); ++i) {
            if (i % 2) ImGui::SameLine();
            if (ImGui::Button(relative[i].first, ImVec2(bw * 1.5f + 2.0f, 0))) adjust_intensity(relative[i].second);
        }
        ImGui::EndDisabled();
        // Obturador: independiente de que la selección tenga dimmer.
        if (const float shutter = selected_attr(core::AttributeType::Shutter); shutter >= 0.0f) {
            ImGui::SeparatorText("Obturador (Shutter)");
            const float row_w = bw * 3.0f + ImGui::GetStyle().ItemSpacing.x * 2.0f;
            if (float v = 0.0f; attr_slider("##shutter", shutter, v, row_w)) set_selected_attr(core::AttributeType::Shutter, v);
            const float half = (row_w - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
            if (big_button("Abierto", ImVec2(half, 0), &kGo, 1.0f)) set_selected_attr(core::AttributeType::Shutter, 1.0f);
            ImGui::SameLine();
            if (big_button("Cerrado", ImVec2(half, 0), nullptr, 1.0f)) set_selected_attr(core::AttributeType::Shutter, 0.0f);
        }
        ImGui::EndGroup();
        ImGui::End();
    }

    // --------------------------------------------------------------- Atributos por familia

    // ¿Algún fixture seleccionado tiene el atributo?
    [[nodiscard]] bool selection_has(core::AttributeType type) const {
        return std::any_of(snap.fixtures.begin(), snap.fixtures.end(), [&](const FixtureView& f) { return f.selected && f.has(type); });
    }

    // Slider 0..100 % sobre la selección (con valor de salida actual). Devuelve true si cambió.
    // Etiqueta del canal `type` en la selección: el `name` del perfil si lo declara (varios nombres distintos se unen
    // con " / "); si no, la etiqueta del atributo.
    [[nodiscard]] std::string selection_channel_label(core::AttributeType type) const {
        std::vector<std::string> names;
        for (const auto& f : snap.fixtures) {
            if (!f.selected || !f.profile) continue;
            for (const auto& ch : f.profile->channels) {
                if (ch.attribute == type && !ch.name.empty() && std::find(names.begin(), names.end(), ch.name) == names.end()) {
                    names.push_back(ch.name);
                }
            }
        }
        if (names.empty()) return attr_label(type);
        std::string joined = names.front();
        for (std::size_t i = 1; i < names.size(); ++i) joined += " / " + names[i];
        return joined;
    }

    bool family_slider(core::AttributeType type, const char* label = nullptr) {
        const float current = selected_attr(type);
        if (current < 0.0f) return false;
        const std::string text = label ? std::string(label) : selection_channel_label(type);
        float v = 0.0f;
        if (!attr_control((text + "##" + std::string(core::attribute_name(type))).c_str(), current, v, 420.0f, type)) return false;
        set_selected_attr(type, v);
        return true;
    }

    // Pan y Tilt juntos en un solo paso de deshacer (arrastrar el pad).
    void set_position(std::optional<float> pan, std::optional<float> tilt) {
        engine.checkpoint("Posición");
        engine.with_state([&](Engine::State& st) {
            for (const auto& f : snap.fixtures) {
                if (!f.selected) continue;
                if (pan && f.has(core::AttributeType::Pan)) set_attr_targets(st, f, core::AttributeType::Pan, *pan);
                if (tilt && f.has(core::AttributeType::Tilt)) set_attr_targets(st, f, core::AttributeType::Tilt, *tilt);
            }
        });
        invalidate();
    }

    // Pad XY: Pan en horizontal, Tilt en vertical (arriba = 100 %). Con Shift el arrastre es fino (1/10).
    // `side` > 0 fija el lado; si no, se ajusta al espacio disponible.
    void position_pad(float pan, float tilt, float side = 0.0f) {
        const float size = side > 0.0f ? side
                                       : std::clamp(std::min(ImGui::GetContentRegionAvail().x * 0.5f, ImGui::GetContentRegionAvail().y - 8.0f),
                                                    140.0f, 320.0f);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##xy", ImVec2(size, size));
        const ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsItemActive()) {
            float x = std::max(pan, 0.0f), y = std::max(tilt, 0.0f);
            if (io.KeyShift) {
                x += io.MouseDelta.x / size * 0.1f;
                y -= io.MouseDelta.y / size * 0.1f;
            } else {
                x = (io.MousePos.x - p0.x) / size;
                y = 1.0f - (io.MousePos.y - p0.y) / size;
            }
            if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || ImGui::IsItemActivated()) {
                set_position(std::clamp(x, 0.0f, 1.0f), std::clamp(y, 0.0f, 1.0f));
                pan = std::clamp(x, 0.0f, 1.0f);
                tilt = std::clamp(y, 0.0f, 1.0f);
            }
        }
        ImGui::SetItemTooltip("Arrastrar: Pan (horizontal) y Tilt (vertical) · Shift: movimiento fino");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p1(p0.x + size, p0.y + size);
        dl->AddRectFilled(p0, p1, IM_COL32(18, 20, 25, 255), 6.0f);
        for (int i = 1; i < 4; ++i) {
            const float t = size * static_cast<float>(i) / 4.0f;
            const ImU32 grid = i == 2 ? IM_COL32(70, 76, 88, 255) : IM_COL32(38, 42, 50, 255);
            dl->AddLine(ImVec2(p0.x + t, p0.y), ImVec2(p0.x + t, p1.y), grid);
            dl->AddLine(ImVec2(p0.x, p0.y + t), ImVec2(p1.x, p0.y + t), grid);
        }
        dl->AddRect(p0, p1, IM_COL32(70, 76, 88, 255), 6.0f);
        if (pan >= 0.0f && tilt >= 0.0f) {
            const ImVec2 c(p0.x + pan * size, p0.y + (1.0f - tilt) * size);
            dl->AddLine(ImVec2(c.x, p0.y), ImVec2(c.x, p1.y), ImGui::GetColorU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.35f)));
            dl->AddLine(ImVec2(p0.x, c.y), ImVec2(p1.x, c.y), ImGui::GetColorU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.35f)));
            dl->AddCircleFilled(c, 7.0f, ImGui::GetColorU32(kAccent), 20);
        }
    }

    // Pan o Tilt: slider grueso + ajuste fino (arrastre a 1/100 de %) y valor de 16 bits.
    void fine_position_slider(core::AttributeType type, float value) {
        ImGui::PushID(static_cast<int>(type));
        ImGui::TextUnformatted(attr_label(type).c_str());
        float v = 0.0f;
        if (attr_control("##coarse", value, v, 320.0f, type)) set_position(type == core::AttributeType::Pan ? std::optional(v) : std::nullopt,
                                                                    type == core::AttributeType::Tilt ? std::optional(v) : std::nullopt);
        const ImGuiID id = ImGui::GetID("##fine");
        float& pct = float_edits[id];
        if (ImGui::GetActiveID() != id) pct = std::max(value, 0.0f) * 100.0f;
        ImGui::SetNextItemWidth(160);
        if (with_wheel(ImGui::DragFloat("##fine", &pct, 0.005f, 0.0f, 100.0f, "fino %.3f%%", ImGuiSliderFlags_AlwaysClamp), pct, 0.0f, 100.0f)) {
            const float f = pct / 100.0f;
            set_position(type == core::AttributeType::Pan ? std::optional(f) : std::nullopt,
                         type == core::AttributeType::Tilt ? std::optional(f) : std::nullopt);
        }
        ImGui::SetItemTooltip("Arrastrar: ajuste fino (16 bits) · doble clic: escribir el valor");
        ImGui::SameLine();
        ImGui::TextColored(kDim, "DMX %u", core::to_dmx16(std::max(value, 0.0f)));
        ImGui::PopID();
    }

    // Canales de rotación (gobo, prisma) con la convención más habitual: 0-50 % indexación angular (0-360°),
    // 50-75 % giro horario y 75-100 % antihorario (lento -> rápido). El slider DMX ajusta el valor exacto del aparato.
    void rotation_control(core::AttributeType type) {
        const float value = selected_attr(type);
        if (value < 0.0f) return;
        ImGui::PushID(static_cast<int>(type));
        ImGui::SeparatorText(attr_label(type).c_str());
        const int kind = value < 0.5f ? 0 : (value < 0.75f ? 1 : 2);
        const char* modes[] = {"Indexación", "Giro horario", "Giro antihorario"};
        for (int k = 0; k < 3; ++k) {
            if (k) ImGui::SameLine();
            if (ImGui::RadioButton(modes[k], kind == k) && kind != k) {
                set_selected_attr(type, k == 0 ? 0.0f : (k == 1 ? 0.5f : 0.75f));
            }
        }
        if (kind == 0) {
            float degrees = value / 0.5f * 360.0f;
            field_label("Ángulo", 110.0f);
            ImGui::SetNextItemWidth(260);
            if (with_wheel(ImGui::SliderFloat("##angle", &degrees, 0.0f, 359.0f, "%.0f°", ImGuiSliderFlags_AlwaysClamp), degrees, 0.0f, 359.0f)) {
                set_selected_attr(type, degrees / 360.0f * 0.5f);
            }
        } else {
            const float base = kind == 1 ? 0.5f : 0.75f;
            float speed = (value - base) / 0.25f * 100.0f;
            field_label("Velocidad", 110.0f);
            ImGui::SetNextItemWidth(260);
            if (with_wheel(ImGui::SliderFloat("##speed", &speed, 0.0f, 99.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp), speed, 0.0f, 99.0f)) {
                set_selected_attr(type, base + speed / 100.0f * 0.25f);
            }
        }
        float raw = 0.0f;
        if (attr_control("DMX", value, raw, 320.0f, type)) set_selected_attr(type, raw);
        ImGui::PopID();
    }

    // Rueda de gobos: tramos del perfil (o N posiciones repartidas) y fader de recorrido completo.
    void gobo_wheel(core::AttributeType type, int& slots) {
        if (selected_attr(type) < 0.0f) return;
        ImGui::SeparatorText(attr_label(type).c_str());
        wheel_selector(type, "Posición de la rueda", slots, 320.0f);
    }

    // --------------------------------------------------------------- Efectos (FX Engine)

    void draw_fx() {
        ImGui::SetNextWindowSize(ImVec2(640, 700), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(kFx, &show_fx)) {
            ImGui::End();
            return;
        }
        struct FxView {
            std::vector<core::EffectInstance> effects;
            std::array<float, core::FxEngine::kSpeedMasterCount> master_bpm;
            std::array<float, core::FxEngine::kSpeedMasterCount> multiplier;
            std::vector<core::CustomEffectDef> custom;
        };
        const FxView view = engine.with_state([](Engine::State& st) {
            const auto& fx = st.programmer.fx();
            FxView v{{fx.effects().begin(), fx.effects().end()}, {}, {}, {fx.custom_defs().begin(), fx.custom_defs().end()}};
            for (std::size_t i = 0; i < v.master_bpm.size(); ++i) {
                v.master_bpm[i] = fx.speed(i).bpm();
                v.multiplier[i] = fx.speed(i).multiplier();
            }
            return v;
        });
        const auto edit = [&](auto&& fn) {
            engine.with_state([&](Engine::State& st) {
                if (auto* e = st.programmer.fx().find(fx_edit_id)) fn(*e, st.programmer.fx());
            });
            engine.mark_dirty();
        };

        ImGui::TextColored(kDim, "Selección: %zu luminaria(s). Elige un efecto para aplicarlo a la selección.", selected_fixture_count());
        const auto preset_row = [&](const char* title, std::initializer_list<core::FxPreset> presets) {
            ImGui::TextColored(kDim, "%s", title);
            ImGui::SameLine(em(90));
            bool first = true;
            for (const auto preset : presets) {
                if (!first) ImGui::SameLine();
                first = false;
                const std::string label = std::string(core::fx_preset_label(preset));
                if (big_button((label + "##fx" + std::to_string(static_cast<int>(preset))).c_str(), ImVec2(em(124), em(34)), nullptr, 1.0f)) {
                    const std::size_t count = engine.apply_fx_preset(preset);
                    if (count == 0) {
                        fx_status = "Ningún fixture de la selección tiene los atributos de este efecto";
                    } else {
                        fx_status = std::string(core::fx_preset_label(preset)) + " aplicado a " + std::to_string(count) + " luminaria(s)";
                        fx_edit_id = engine.with_state([&](Engine::State& st) {
                            uint32_t id = 0;
                            for (const auto& e : st.programmer.fx().effects()) {
                                if (e.preset == preset) id = e.id;
                            }
                            return id;
                        });
                    }
                }
            }
        };
        using P = core::FxPreset;
        preset_row("Dimmer", {P::DimmerWave, P::DimmerChase, P::DimmerPulse});
        preset_row("Posición", {P::PanTiltCircle, P::PanTiltBallyhoo, P::PanWave, P::TiltSweep});
        preset_row("Color", {P::RgbRainbow, P::ColorChase});
        draw_fx_user_pool(view.custom);
        if (!fx_status.empty()) text_wrapped_colored(kDim, "%s", fx_status.c_str());

        // Efectos activos: el seleccionado es el que editan los controles de abajo.
        ImGui::SeparatorText("Efectos activos");
        if (view.effects.empty()) {
            ImGui::TextColored(kDim, "Sin efectos activos.");
        }
        if (fx_edit_id == 0 || !std::any_of(view.effects.begin(), view.effects.end(), [&](const auto& e) { return e.id == fx_edit_id; })) {
            fx_edit_id = view.effects.empty() ? 0 : view.effects.back().id;
        }
        uint32_t remove_id = 0;
        for (const auto& e : view.effects) {
            ImGui::PushID(static_cast<int>(e.id));
            const std::string label = std::string(core::fx_preset_label(e.preset)) + " · " + std::to_string(e.fixtures.size()) + " luminaria(s)";
            if (ImGui::Selectable(label.c_str(), e.id == fx_edit_id, 0, ImVec2(em(260), 0))) fx_edit_id = e.id;
            ImGui::SameLine();
            if (ImGui::SmallButton("Quitar")) remove_id = e.id;
            ImGui::PopID();
        }
        if (remove_id != 0) {
            engine.with_state([&](Engine::State& st) { st.programmer.remove_effect(remove_id); });
            engine.mark_dirty();
        }

        const auto it = std::find_if(view.effects.begin(), view.effects.end(), [&](const auto& e) { return e.id == fx_edit_id; });
        if (it != view.effects.end()) {
            const core::EffectInstance& e = *it;
            ImGui::SeparatorText("Velocidad");
            const std::size_t mi = std::min<std::size_t>(e.speed_master, core::FxEngine::kSpeedMasterCount - 1);
            float bpm = e.follow_master ? view.master_bpm[mi] : e.speed_bpm;
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::SliderFloat("Speed (BPM)", &bpm, core::kFxMinBpm, core::kFxMaxBpm, "%.0f", ImGuiSliderFlags_Logarithmic)) {
                edit([&](core::EffectInstance& ef, core::FxEngine& fx) {
                    if (ef.follow_master) fx.speed(ef.speed_master).set_bpm(bpm);
                    else ef.speed_bpm = std::clamp(bpm, core::kFxMinBpm, core::kFxMaxBpm);
                });
            }
            ImGui::SameLine();
            if (big_button("TAP", ImVec2(em(120), em(44)), &kAccent, 1.4f)) {
                const float tapped = engine.with_state([mi](Engine::State& st) { return st.programmer.fx().speed(mi).tap_tempo(); });
                edit([](core::EffectInstance& ef, core::FxEngine&) { ef.follow_master = true; });
                if (tapped > 0.0f) fx_status = "TAP: " + std::to_string(static_cast<int>(std::lround(tapped))) + " BPM";
            }
            ImGui::SetItemTooltip("Marca el pulso con la mano: el BPM sale del promedio de los últimos intervalos");
            field_label("Speed Master:");
            constexpr std::pair<float, const char*> kMultipliers[] = {{0.5f, "0.5x##mult"}, {1.0f, "1x##mult"}, {2.0f, "2x##mult"}};
            for (const auto& [m, label] : kMultipliers) {
                ImGui::SameLine();
                if (big_button(label, ImVec2(em(64), em(30)), std::fabs(view.multiplier[mi] - m) < 1e-3f ? &kAccent : nullptr, 1.0f)) {
                    engine.with_state([&](Engine::State& st) { st.programmer.fx().speed(mi).set_multiplier(m); });
                    engine.mark_dirty();
                }
            }
            {
                int pick = static_cast<int>(mi);
                ImGui::SetNextItemWidth(em(150));
                if (ImGui::Combo("Master de velocidad", &pick, "Velocidad 1\0Velocidad 2\0Velocidad 3\0Velocidad 4\0")) {
                    edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.speed_master = static_cast<uint8_t>(pick); });
                }
                ImGui::SetItemTooltip("Qué master de velocidad (ejecutor en modo Velocidad 1..4) gobierna este efecto");
            }
            bool follow = e.follow_master;
            if (ImGui::Checkbox("Seguir el Speed Master", &follow)) edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.follow_master = follow; });

            ImGui::SeparatorText("Forma");
            float size = e.size * 100.0f, center = e.center * 100.0f, phase = e.phase_delta;
            int wings = e.wings;
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::SliderFloat("Size (%)", &size, 0.0f, 100.0f, "%.0f")) edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.size = size / 100.0f; });
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::SliderFloat("Center (%)", &center, 0.0f, 100.0f, "%.0f")) edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.center = center / 100.0f; });
            if (e.component_count >= 2) {
                // Amplitud de cada eje (Pan/Tilt, R/G/B...). Enlazados conservan la proporción (Círculo: Pan:Tilt = 1:2).
                ImGui::Checkbox("Link / Proporción##fx_link", &fx_link_amplitudes);
                ImGui::SetItemTooltip("Activado: Size Pan y Size Tilt se mueven juntos conservando su proporción (1:2 en el Círculo, "
                                      "que compensa los 540° de Pan frente a 270° de Tilt).\nDesactivado: cada eje se ajusta libremente.");
                for (std::size_t c = 0; c < e.component_count; ++c) {
                    float amplitude = e.size * e.components[c].size_scale * 100.0f;
                    const std::string label = "Size " + std::string(core::attribute_label(e.components[c].attribute)) + " (%)##fxsize" + std::to_string(c);
                    ImGui::SetNextItemWidth(em(260));
                    if (ImGui::SliderFloat(label.c_str(), &amplitude, 0.0f, 100.0f, "%.0f")) {
                        const bool linked = fx_link_amplitudes;
                        edit([&](core::EffectInstance& ef, core::FxEngine&) { core::fx_set_component_amplitude(ef, c, amplitude / 100.0f, linked); });
                    }
                }
            }
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::SliderFloat("Phase (0-360°)", &phase, 0.0f, 360.0f, "%.0f")) edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.phase_delta = phase; });
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::SliderInt("Wings (1..4)", &wings, 1, core::kFxMaxWings)) edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.wings = wings; });
            int groups = e.groups;
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::SliderInt("Groups (0..16)", &groups, 0, core::kFxMaxGroups)) edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.groups = groups; });
            ImGui::SetItemTooltip("0 / 1: la fase avanza foco a foco.\nN: bloques de N luminarias (en orden de selección) con la misma fase.");
            bool has_pwm = false;
            for (std::size_t c = 0; c < e.component_count; ++c) has_pwm = has_pwm || e.components[c].wave == core::Waveform::Pwm;
            if (has_pwm) {
                float width = e.pulse_width * 100.0f;
                ImGui::SetNextItemWidth(em(260));
                if (ImGui::SliderFloat("Width / Duty Cycle (%)", &width, 5.0f, 95.0f, "%.0f")) edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.pulse_width = width / 100.0f; });
            }
            int direction = static_cast<int>(e.direction);
            ImGui::SetNextItemWidth(em(260));
            if (ImGui::Combo("Dirección", &direction, "Normal\0Invertida (Reverse)\0Rebote (Bounce)\0")) {
                edit([&](core::EffectInstance& ef, core::FxEngine&) { ef.direction = static_cast<core::FxDirection>(direction); });
            }

            draw_fx_preview(e);
        }

        ImGui::Spacing();
        ImGui::BeginDisabled(view.effects.empty());
        if (big_button("Detener / Clear FX", ImVec2(em(220), em(40)), &kError, 1.0f)) {
            engine.clear_effects();
            fx_status = "Efectos detenidos";
            fx_edit_id = 0;
        }
        ImGui::EndDisabled();
        ImGui::End();
    }

    static constexpr core::FxTarget kFxTargets[] = {core::FxTarget::Dimmer, core::FxTarget::Pan, core::FxTarget::Tilt,
                                                    core::FxTarget::PanTilt, core::FxTarget::ColorRgb};
    static constexpr core::Waveform kFxWaves[] = {core::Waveform::Sine, core::Waveform::Cosine, core::Waveform::Saw, core::Waveform::Pwm,
                                                   core::Waveform::Random};

    // Pool de efectos de usuario: botones del pool (clic: aplicar; clic derecho: renombrar / eliminar) y diálogo de creación.
    void draw_fx_user_pool(const std::vector<core::CustomEffectDef>& defs) {
        ImGui::SeparatorText("Efectos de Usuario");
        if (defs.empty()) text_wrapped_colored(kDim, "El pool está vacío: crea un efecto con + Crear Nuevo Efecto.");
        uint32_t remove_id = 0;
        bool first = true;
        for (const auto& d : defs) {
            const std::string label = d.name;
            const ImVec2 size(std::max(em(110), ImGui::CalcTextSize(label.c_str()).x + em(24)), em(34));
            if (!first) flow_same_line(size.x);
            first = false;
            ImGui::PushID(static_cast<int>(d.id));
            if (big_button(label.c_str(), size, nullptr, 1.0f)) {
                const std::size_t count = engine.apply_custom_fx(d.id);
                if (count == 0) {
                    fx_status = "La selección no tiene el atributo destino (" + std::string(core::fx_target_label(d.target)) + ")";
                } else {
                    fx_status = d.name + " aplicado a " + std::to_string(count) + " luminaria(s)";
                    fx_edit_id = engine.with_state([](Engine::State& st) {
                        const auto effects = st.programmer.fx().effects();
                        return effects.empty() ? 0u : effects.back().id;
                    });
                }
            }
            ImGui::SetItemTooltip("%s · %s · %.0f BPM\nClic derecho: renombrar / eliminar", std::string(core::fx_target_label(d.target)).c_str(),
                                  std::string(core::waveform_name(d.waveform)).c_str(), static_cast<double>(d.speed_bpm));
            if (ImGui::BeginPopupContextItem("fx_def_menu")) {
                if (ImGui::MenuItem("Renombrar...")) {
                    fx_rename_id = d.id;
                    std::snprintf(fx_rename_name.data(), fx_rename_name.size(), "%s", d.name.c_str());
                    ImGui::CloseCurrentPopup();
                    fx_open_rename = true;
                }
                if (ImGui::MenuItem("Eliminar")) remove_id = d.id;
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        if (remove_id != 0) {
            engine.with_state([&](Engine::State& st) { st.programmer.fx().remove_custom_def(remove_id); });
            engine.mark_dirty();
            fx_status = "Efecto de usuario eliminado";
        }
        if (!defs.empty()) ImGui::NewLine();
        if (ImGui::Button("+ Crear Nuevo Efecto")) fx_open_create = true;
        if (fx_open_create) {
            ImGui::OpenPopup("Crear efecto de usuario");
            fx_open_create = false;
        }
        if (fx_open_rename) {
            ImGui::OpenPopup("Renombrar efecto");
            fx_open_rename = false;
        }
        dialog_size_limits(420);
        if (ImGui::BeginPopupModal("Crear efecto de usuario", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::InputText("Nombre", fx_new_name.data(), fx_new_name.size());
            ImGui::Combo("Atributo destino", &fx_new_target, "Dimmer\0Pan\0Tilt\0Pan/Tilt\0Color RGB\0");
            ImGui::Combo("Forma de onda", &fx_new_wave, "Sinusoidal\0Coseno\0Rampa / Saw\0Cuadrada / PWM\0Aleatoria / Flicker\0");
            ImGui::SliderFloat("Speed (BPM)", &fx_new_bpm, core::kFxMinBpm, core::kFxMaxBpm, "%.0f", ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("Size (%)", &fx_new_size, 0.0f, 100.0f, "%.0f");
            ImGui::SliderFloat("Center (%)", &fx_new_center, 0.0f, 100.0f, "%.0f");
            ImGui::SliderFloat("Phase (0-360°)", &fx_new_spread, 0.0f, 360.0f, "%.0f");
            ImGui::SliderInt("Groups (0..16)", &fx_new_groups, 0, core::kFxMaxGroups);
            if (kFxWaves[fx_new_wave] == core::Waveform::Pwm) ImGui::SliderFloat("Width / Duty Cycle (%)", &fx_new_width, 5.0f, 95.0f, "%.0f");
            ImGui::Combo("Dirección", &fx_new_direction, "Normal\0Invertida (Reverse)\0Rebote (Bounce)\0");
            if (!fx_create_error.empty()) ImGui::TextColored(kError, "%s", fx_create_error.c_str());
            if (ImGui::Button("Guardar Efecto")) {
                core::CustomEffectDef def{.name = fx_new_name.data(), .target = kFxTargets[fx_new_target], .waveform = kFxWaves[fx_new_wave],
                                          .speed_bpm = fx_new_bpm, .size = fx_new_size / 100.0f, .center = fx_new_center / 100.0f,
                                          .phase_spread = fx_new_spread, .groups = fx_new_groups, .pulse_width = fx_new_width / 100.0f,
                                          .direction = static_cast<core::FxDirection>(fx_new_direction)};
                const std::string name = def.name;
                const uint32_t id = engine.with_state([&](Engine::State& st) { return st.programmer.fx().add_custom_def(std::move(def)); });
                if (id == 0) {
                    fx_create_error = name.empty() ? "Escribe un nombre" : "Nombre repetido o pool lleno";
                } else {
                    engine.mark_dirty();
                    fx_status = "Efecto de usuario «" + name + "» guardado";
                    fx_new_name[0] = '\0';
                    fx_create_error.clear();
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancelar")) {
                fx_create_error.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        dialog_size_limits(420);
        if (ImGui::BeginPopupModal("Renombrar efecto", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::InputText("Nombre", fx_rename_name.data(), fx_rename_name.size());
            if (ImGui::Button("Aceptar")) {
                const bool done = engine.with_state([&](Engine::State& st) { return st.programmer.fx().rename_custom_def(fx_rename_id, fx_rename_name.data()); });
                if (done) engine.mark_dirty();
                else fx_status = "No se pudo renombrar (nombre vacío o repetido)";
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancelar")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

    // Curva de cada componente en un ciclo y la posición actual de cada luminaria sobre ella.
    void draw_fx_preview(const core::EffectInstance& e) {
        ImGui::SeparatorText("Previsualización");
        const float width = std::max(200.0f, ImGui::GetContentRegionAvail().x - 8.0f), height = em(150);
        const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + width, p0.y + height);
        ImGui::InvisibleButton("##fx_preview", ImVec2(width, height));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, p1, ImGui::GetColorU32(ImGuiCol_MenuBarBg), 4.0f);
        const float pad = 8.0f;
        const auto to_screen = [&](float t, float v) {
            return ImVec2(p0.x + pad + t * (width - 2 * pad), p1.y - pad - std::clamp(v, 0.0f, 1.0f) * (height - 2 * pad));
        };
        dl->AddLine(to_screen(0.0f, e.center), to_screen(1.0f, e.center), IM_COL32(60, 66, 78, 255));
        const ImU32 colors[] = {IM_COL32(245, 184, 61, 255), IM_COL32(90, 200, 250, 255), IM_COL32(150, 230, 120, 255)};
        const auto level = [&](const core::EffectComponent& c, float t) {
            const float wave = core::waveform_value(c.wave, t * c.harmonic + c.phase_offset_deg / 360.0f, e.pulse_width);
            return e.center + wave * e.size * c.size_scale * 0.5f; // cada componente con su propia amplitud
        };
        for (std::size_t c = 0; c < e.component_count; ++c) {
            for (int i = 0; i <= 160; ++i) {
                const float t = static_cast<float>(i) / 160.0f;
                dl->PathLineTo(to_screen(t, level(e.components[c], t)));
            }
            dl->PathStroke(colors[c], 0, 2.0f);
        }
        // Luminarias: cada una en su fase actual (posición del ciclo + desfase del abanico y de las alas).
        const float position = core::fx_directed_position(e.cycle, e.direction);
        for (std::size_t k = 0; k < e.fixtures.size(); ++k) {
            const float phase = core::fx_fixture_phase(k, e.fixtures.size(), e.phase_delta, e.wings, e.groups) / 360.0f;
            float t = position + phase;
            t -= std::floor(t);
            for (std::size_t c = 0; c < e.component_count; ++c) {
                dl->AddCircleFilled(to_screen(t, level(e.components[c], t)), 4.0f, colors[c]);
                dl->AddCircle(to_screen(t, level(e.components[c], t)), 4.5f, IM_COL32(255, 255, 255, 200));
            }
        }
    }

    void draw_attribute_families() {
        min_panel_size(320, 200);
        if (!ImGui::Begin(kAttributeFamilies, &show_attributes)) {
            ImGui::End();
            return;
        }
        if (snap.selection.empty()) {
            text_wrapped_colored(kAccent, "Selecciona luminarias para editar sus atributos.");
        } else {
            ImGui::TextColored(kDim, "%zu luminaria(s) seleccionada(s) · los valores pasan al programador", selected_fixture_count());
        }
        draw_attribute_view_toggle();
        using T = core::AttributeType;
        if (ImGui::BeginTabBar("families")) {
            for (int fam = 0; fam < core::kAttributeFamilyCount; ++fam) {
                const auto family = static_cast<core::AttributeFamily>(fam);
                bool any = false;
                for (int a = 0; a < core::kAttributeTypeCount; ++a) {
                    const auto t = static_cast<T>(a);
                    any |= core::attribute_group(t) == family && selection_has(t);
                }
                const std::string label = std::string(core::attribute_family_label(family));
                if (!any) ImGui::PushStyleColor(ImGuiCol_Text, kDim);
                const bool open = ImGui::BeginTabItem(label.c_str());
                if (!any) ImGui::PopStyleColor();
                if (!open) continue;
                if (ImGui::BeginChild("family_body")) {
                    if (!any) text_wrapped_colored(kDim, "La selección no tiene atributos de la familia %s.", label.c_str());
                    switch (family) {
                    case core::AttributeFamily::Dimmer:
                        ImGui::Dummy(ImVec2(0.0f, 6.0f * ImGui::GetStyle().FontScaleMain)); // respiro bajo la pestaña
                        family_slider(T::Dimmer);
                        if (selection_has(T::Dimmer)) {
                            // El control (fader de relleno alto o perilla) manda la altura de la fila: los accesos van debajo, sin pisarlo.
                            const float row_bottom = ImGui::GetItemRectMax().y + ImGui::GetStyle().ItemSpacing.y;
                            if (ImGui::GetCursorScreenPos().y < row_bottom) {
                                ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, row_bottom));
                            }
                            const std::pair<const char*, float> levels[] = {{"0%", 0.0f}, {"50%", 0.5f}, {"FULL", 1.0f}};
                            for (std::size_t k = 0; k < std::size(levels); ++k) {
                                if (k) ImGui::SameLine();
                                if (ImGui::Button(levels[k].first, ImVec2(em(70), em(36)))) set_intensity(levels[k].second);
                            }
                        }
                        break;
                    case core::AttributeFamily::Position: {
                        const float pan = selected_attr(T::Pan), tilt = selected_attr(T::Tilt);
                        if (pan < 0.0f && tilt < 0.0f) break;
                        position_pad(pan, tilt);
                        ImGui::SameLine();
                        ImGui::BeginGroup();
                        if (pan >= 0.0f) fine_position_slider(T::Pan, pan);
                        if (tilt >= 0.0f) fine_position_slider(T::Tilt, tilt);
                        if (ImGui::Button("Centrar", ImVec2(em(120), 0))) set_position(0.5f, 0.5f);
                        if (selection_has(T::PanFine) || selection_has(T::TiltFine)) {
                            text_wrapped_colored(kDim, "Pan/Tilt Fine en canal aparte: se calcula del valor de 16 bits.");
                        }
                        ImGui::EndGroup();
                        break;
                    }
                    case core::AttributeFamily::Gobo:
                        gobo_wheel(T::Gobo, gobo_slots[0]);
                        rotation_control(T::GoboRotation);
                        gobo_wheel(T::Gobo2, gobo_slots[1]);
                        rotation_control(T::Gobo2Rotation);
                        break;
                    case core::AttributeFamily::Color:
                        for (const auto t : {T::Red, T::Green, T::Blue, T::White, T::Amber, T::UV, T::WarmWhite, T::ColdWhite, T::Cyan,
                                             T::Magenta, T::Yellow}) {
                            family_slider(t);
                        }
                        if (selection_has(T::ColorWheel)) {
                            ImGui::SeparatorText("Rueda de color");
                            wheel_selector(T::ColorWheel, "Posición de la rueda", color_slots, 320.0f);
                        }
                        break;
                    case core::AttributeFamily::Beam: {
                        for (const auto t : {T::Focus, T::Zoom, T::Iris, T::Frost}) family_slider(t);
                        if (const float shutter = selected_attr(T::Shutter); shutter >= 0.0f) {
                            ImGui::SeparatorText("Shutter");
                            family_slider(T::Shutter, "Obturador");
                            if (big_button("Abierto", ImVec2(em(100), em(36)), shutter >= 0.99f ? &kGo : nullptr, 1.0f)) set_selected_attr(T::Shutter, 1.0f);
                            ImGui::SameLine();
                            if (big_button("Strobe", ImVec2(em(100), em(36)), shutter > 0.01f && shutter < 0.99f ? &kAccent : nullptr, 1.0f)) {
                                set_selected_attr(T::Shutter, 0.5f);
                            }
                            ImGui::SetItemTooltip("Estrobo a velocidad media: ajusta con el deslizador (rango según el aparato)");
                            ImGui::SameLine();
                            if (big_button("Cerrado", ImVec2(em(100), em(36)), nullptr, 1.0f)) set_selected_attr(T::Shutter, 0.0f);
                        }
                        if (const float prism = selected_attr(T::Prism); prism >= 0.0f) {
                            // Tercios del rango: Abierto · Prisma 1 · Prisma 2.
                            ImGui::SeparatorText("Prisma");
                            const int current = prism < 1.0f / 3.0f ? 0 : (prism < 2.0f / 3.0f ? 1 : 2);
                            const std::pair<const char*, float> prisms[] = {{"Abierto", 0.0f}, {"Prisma 1", 0.5f}, {"Prisma 2", 0.83f}};
                            for (int k = 0; k < 3; ++k) {
                                if (k) ImGui::SameLine();
                                if (big_button(prisms[k].first, ImVec2(em(100), em(36)), current == k ? &kAccent : nullptr, 1.0f)) {
                                    set_selected_attr(T::Prism, prisms[k].second);
                                }
                            }
                            family_slider(T::Prism, "DMX prisma");
                        }
                        rotation_control(T::PrismRotation);
                        break;
                    }
                    case core::AttributeFamily::Control:
                        family_slider(T::Control);
                        family_slider(T::Speed, "Speed (vector)");
                        if (selection_has(T::Dummy)) {
                            text_wrapped_colored(kDim, "Dummy: canales de relleno con valor fijo (no se programan).");
                        }
                        break;
                    }
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Executors

    void copy_main_to_executor(int exec) {
        engine.with_state([&](Engine::State& st) {
            core::Cuelist copy;
            copy.restore_cues(std::vector<core::Cue>(st.cuelist.cues().begin(), st.cuelist.cues().end()));
            st.executors.assign(exec, std::move(copy), "Main (copia)", st.executors.level(exec));
            engine.mark_dirty();
        });
        history.push_back({"Lista de cues principal copiada al Ejecutor " + std::to_string(exec), HistoryEntry::Kind::Ok});
        invalidate();
    }

    void draw_executors() {
        min_panel_size(300, 200);
        if (!ImGui::Begin(kExecutors, &show_executors)) {
            ImGui::End();
            return;
        }
        // Página activa (faders 1..99, o P.1..P.99) y, dentro de ella, 8, 16 o 24 faders visibles a la vez.
        draw_exec_page_nav("fd_nav");
        ImGui::SameLine(0, 24);
        ImGui::SetNextItemWidth(70);
        if (ImGui::Combo("visibles", &faders_per_page_index, "8\0" "16\0" "24\0")) fader_page = 0;
        faders_per_page = 8 * (faders_per_page_index + 1);
        const int sub_pages = (core::kFadersPerPage + faders_per_page - 1) / faders_per_page;
        fader_page = std::clamp(fader_page, 0, sub_pages - 1);
        const int first_label = fader_page * faders_per_page + 1;
        const int last_label = std::min(core::kFadersPerPage, first_label + faders_per_page - 1);
        const std::string fader_prefix = exec_page_active > 1 ? std::to_string(exec_page_active) + "." : std::string();
        ImGui::SameLine();
        ImGui::BeginDisabled(fader_page <= 0);
        if (ImGui::Button("<##fd_prev")) --fader_page;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s%d..%s%d", fader_prefix.c_str(), first_label, fader_prefix.c_str(), last_label);
        ImGui::SameLine();
        ImGui::BeginDisabled(fader_page >= sub_pages - 1);
        if (ImGui::Button(">##fd_next")) ++fader_page;
        ImGui::EndDisabled();
        const int first = first_label;
        const int last = last_label;

        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const int visible = last - first + 1;
        const float column = std::max(54.0f, (ImGui::GetContentRegionAvail().x - spacing * static_cast<float>(visible - 1)) /
                                                 static_cast<float>(visible));
        const float height = ImGui::GetContentRegionAvail().y;
        // Alto disponible menos franja de color, cabecera, cue, SELECT, GO, PAUSE/OFF, porcentaje y FLASH.
        const float fader_h = std::max(50.0f, height - ImGui::GetFrameHeightWithSpacing() * 5.0f - 34.0f * 2 - 24.0f - 5.0f -
                                                  ImGui::GetStyle().ItemSpacing.y);
        for (int label = first; label <= last; ++label) {
            const int exec = core::executor_id(exec_page_active, label);
            const ExecutorView& e = exec_view(exec);
            ImGui::PushID(e.exec);
            if (label > first) ImGui::SameLine();
            ImGui::BeginGroup();
            begin_exec_block();
            const bool active = e.state != core::TransportState::Stopped;
            exec_color_stripe(e.color, column);

            // Cabecera: número, nombre y cue (destino de arrastre de la cuelist principal).
            char header[96];
            std::snprintf(header, sizeof(header), "%s  %s", exec_ref(e.exec).c_str(), e.name.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, active ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_Text));
            ImGui::Selectable(header, active, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(column, 0));
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) begin_exec_rename(e.exec, e.name);
            ImGui::SetItemTooltip("%s · doble clic: renombrar · clic derecho: más opciones", e.name.c_str());
            if (e.exec > 1 && ImGui::BeginDragDropTarget()) {
                if (ImGui::AcceptDragDropPayload(kCuelistPayload)) copy_main_to_executor(e.exec);
                ImGui::EndDragDropTarget();
            }
            draw_executor_context_menu(e);
            ImGui::TextColored(kDim, "%s/%zu %s", format_cue(e.cue).c_str(), e.cue_count,
                               e.cue_name.empty() ? "" : e.cue_name.c_str());
            ImGui::ProgressBar(e.fading ? e.progress : (active ? 1.0f : 0.0f), ImVec2(column, 4), "");

            // SELECT: vincula el ejecutor al transporte principal y a la Playback Sheet. ET: sigue Exec Time.
            const bool selected = snap.selected_exec == e.exec;
            const float select_w = column - ImGui::GetFrameHeight() - spacing;
            if (big_button("SELECC.", ImVec2(select_w, 0), selected ? &kAccent : nullptr, 0.9f)) {
                run("Select Exec " + exec_ref(e.exec));
            }
            ImGui::SameLine();
            bool et = e.exec_time;
            if (ImGui::Checkbox("##et", &et)) {
                engine.with_state([&](Engine::State& st) { st.executors.set_uses_exec_time(e.exec, et); });
                engine.mark_dirty();
                invalidate();
            }
            ImGui::SetItemTooltip("Seguir el Tiempo de Ejecutores (Masters Especiales)");

            // GO arriba; PAUSE y OFF debajo.
            if (big_button(go_label(e.awaiting_restart), ImVec2(column, 34), go_color(e.awaiting_restart), 1.1f)) {
                engine.with_state([&](Engine::State& st) { st.executors.go(e.exec); });
                invalidate();
            }
            const float half = (column - spacing) * 0.5f;
            if (ImGui::Button("||", ImVec2(half, 0))) {
                engine.with_state([&](Engine::State& st) { st.executors.pause(e.exec); });
                invalidate();
            }
            ImGui::SetItemTooltip("Pausa");
            ImGui::SameLine();
            if (ImGui::Button(("OFF##exec_kill_" + std::to_string(e.exec)).c_str(), ImVec2(half, 0))) {
                engine.with_state([&](Engine::State& st) { st.executors.off(e.exec); });
                invalidate();
            }

            // Fader de nivel (HTP sobre dimmer).
            const ImGuiID fid = ImGui::GetID("##level");
            float& level = float_edits[fid];
            if (ImGui::GetActiveID() != fid) level = e.level;
            const float slider_w = std::min(column, 56.0f);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (column - slider_w) * 0.5f);
            const int tint = push_fader_tint(e.color);
            if (with_wheel(ImGui::VSliderFloat("##level", ImVec2(slider_w, fader_h), &level, 0.0f, 1.0f, ""), level, 0.0f, 1.0f)) {
                const float v = level;
                engine.with_state([&](Engine::State& st) { st.executors.set_level(e.exec, v); });
                engine.mark_dirty();
                invalidate();
            }
            ImGui::PopStyleColor(tint);
            if (ImGui::BeginPopupContextItem("fader_menu")) {
                ImGui::TextDisabled("Ejecutor %d · %s", e.exec, e.name.c_str());
                draw_color_menu(e.exec, e.color);
                ImGui::EndPopup();
            }
            ImGui::Text("%3.0f%%", static_cast<double>((e.flash ? 1.0f : e.level) * 100.0f));

            // FLASH: al 100 % mientras se mantiene pulsado.
            big_button("FLASH", ImVec2(column, 34), e.flash ? &kAccent : nullptr, 1.0f);
            if (ImGui::IsItemActivated()) {
                engine.with_state([&](Engine::State& st) { st.executors.set_flash(e.exec, true); });
                invalidate();
            }
            if (ImGui::IsItemDeactivated()) {
                engine.with_state([&](Engine::State& st) { st.executors.set_flash(e.exec, false); });
                invalidate();
            }
            end_exec_block();
            ImGui::EndGroup();
            exec_select_target(e.exec);
            ImGui::PopID();
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Button Executors

    void draw_button_executors() {
        min_panel_size(240, 120);
        if (!ImGui::Begin(kButtonExecutors, &show_buttons)) {
            ImGui::End();
            return;
        }
        // Fila 1: página activa. Fila 2: bloques de la página (101..199, 201..299...) y «+ Bloque».
        draw_exec_page_nav("be_nav");
        clamp_exec_view();
        const int page = exec_page_active;
        const int blocks = exec_block_count(page);
        const std::string prefix = page > 1 ? std::to_string(page) + "." : std::string();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Bloque:");
        for (int blk = 1; blk <= blocks; ++blk) {
            char label[48];
            std::snprintf(label, sizeof label, "%d..%d##be_blk%d", blk * 100 + 1, blk * 100 + core::kButtonsPerBlock, blk);
            ImGui::SameLine();
            if (ImGui::GetContentRegionAvail().x < button_width(label) + 8.0f) ImGui::NewLine();
            if (big_button(label, ImVec2(0, 0), blk == exec_block_active ? &kAccent : nullptr, 1.0f)) exec_block_active = blk;
            ImGui::SetItemTooltip("Botones %s%d..%s%d", prefix.c_str(), blk * 100 + 1, prefix.c_str(), blk * 100 + core::kButtonsPerBlock);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(blocks >= core::kMaxButtonBlocks);
        if (ImGui::Button("+ Bloque##be_add")) add_button_block();
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Agregar otro bloque de 99 botones a esta página (301..399, 401..499...) sin borrar lo programado");
        text_wrapped_colored(kDim, "clic derecho: acción (Flash / Toggle / Temp / Go), destino (Cuelist/Cue/Macro), color y renombrar · CLI: Go Exec 101");

        const ImVec2 button(120.0f, 74.0f);
        float used = 0.0f;
        for (int i = 0; i < core::kButtonsPerBlock; ++i) {
            const int exec = core::executor_id(page, exec_block_active * 100 + i + 1);
            const ExecutorView& e = exec_view(exec);
            if (e.exec == 0) break;
            flow_next(static_cast<std::size_t>(i), button.x, 8.0f, used);
            char label[160];
            const std::string target = button_target_text(e);
            const std::string number = exec_ref(exec);
            if (e.fx_label.empty()) {
                std::snprintf(label, sizeof(label), "%s %s\n%s\n%s", number.c_str(), e.name.c_str(), button_mode_label(e.button_mode), target.c_str());
            } else {
                std::snprintf(label, sizeof(label), "%s %s\n%s · FX %s\n%s", number.c_str(), e.name.c_str(), button_mode_label(e.button_mode),
                              e.fx_label.c_str(), target.c_str());
            }
            exec_button(e, button, label, 0.9f);
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Special Masters

    void draw_special_masters() {
        min_panel_size(240, 140);
        if (!ImGui::Begin(kSpecialMasters, &show_masters)) {
            ImGui::End();
            return;
        }
        auto master = [&](const char* title, const char* help, bool enabled, float& seconds, auto&& apply) {
            ImGui::PushID(title);
            ImGui::TextUnformatted(title);
            ImGui::SameLine();
            ImGui::TextColored(kDim, "%s", help);
            if (big_button(enabled ? "ACTIVO" : "MANUAL", ImVec2(em(110), 0), enabled ? &kAccent : nullptr, 1.0f)) {
                apply(!enabled, seconds);
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (with_wheel(ImGui::SliderFloat("##time", &seconds, 0.0f, 10.0f, "%.1f s", ImGuiSliderFlags_AlwaysClamp), seconds, 0.0f, 10.0f) &&
                enabled) {
                apply(true, seconds);
            }
            ImGui::PopID();
        };
        if (!ImGui::IsAnyItemActive()) {
            if (snap.program_time_on) program_time_edit = snap.program_time;
            if (snap.exec_time_on) exec_time_edit = snap.exec_time;
        }
        master("Tiempo del Programador", "fundido de los valores del programador", snap.program_time_on, program_time_edit,
               [&](bool on, float t) {
                   engine.with_state([&](Engine::State& st) { st.programmer.set_program_time(on, t); });
                   invalidate();
               });
        ImGui::Spacing();
        master("Tiempo de Ejecutores", "tiempo de fundido para los ejecutores que lo siguen", snap.exec_time_on, exec_time_edit, [&](bool on, float t) {
            engine.with_state([&](Engine::State& st) { st.executors.set_exec_time(on, t); });
            invalidate();
        });
        ImGui::End();
    }

    // --------------------------------------------------------------- Programmer Sheet

    void draw_programmer_sheet() {
        if (!ImGui::Begin(kProgrammerSheet, &show_programmer)) {
            ImGui::End();
            return;
        }
        if (snap.programmer.empty()) {
            ImGui::TextColored(kDim, "El programador está vacío.");
            ImGui::End();
            return;
        }
        // Columnas: solo los atributos presentes en el programador.
        std::vector<core::AttributeType> types;
        for (const auto& v : snap.programmer) {
            if (std::find(types.begin(), types.end(), v.type) == types.end()) types.push_back(v.type);
        }
        std::sort(types.begin(), types.end(), [](auto a, auto b) { return static_cast<int>(a) < static_cast<int>(b); });
        ImGui::TextColored(kBlind, "%zu valor(es) activos%s%s", snap.programmer.size(), snap.blind ? " · CIEGO" : "",
                           snap.editing_cue ? (" · editando Cue " + format_cue(snap.editing_cue)).c_str() : "");
        // Columnas estiradas al ancho del panel; solo si no entran se pasa a anchos fijos con scroll horizontal.
        float needed = header_width("ID", 40.0f) + 140.0f;
        for (const auto t : types) needed += header_width(attr_label(t).c_str(), 80.0f);
        const bool fit = needed <= ImGui::GetContentRegionAvail().x;
        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                                      (fit ? ImGuiTableFlags_SizingStretchProp : ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit);
        const ImGuiTableColumnFlags sizing = fit ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed;
        if (ImGui::BeginTable("programmer", static_cast<int>(types.size()) + 2, flags)) {
            ImGui::TableSetupScrollFreeze(2, 1);
            ImGui::TableSetupColumn("ID", sizing, header_width("ID", 40.0f));
            ImGui::TableSetupColumn("Nombre", sizing, 140.0f);
            for (const auto t : types) ImGui::TableSetupColumn(attr_label(t).c_str(), sizing, header_width(attr_label(t).c_str(), 80.0f));
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < snap.programmer.size();) {
                const uint32_t id = snap.programmer[i].id;
                std::string name = "Fixture " + std::to_string(id);
                for (const auto& f : snap.fixtures) {
                    if (f.id == id) name = f.name;
                }
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%u", id);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name.c_str());
                for (const auto t : types) {
                    ImGui::TableNextColumn();
                    for (std::size_t j = i; j < snap.programmer.size() && snap.programmer[j].id == id; ++j) {
                        const auto& v = snap.programmer[j];
                        if (v.type != t) continue;
                        if (v.referenced) {
                            ImGui::TextColored(kAccent, "P%u %3.0f%%", v.preset, static_cast<double>(v.value * 100.0f));
                        } else {
                            ImGui::TextColored(kBlind, "%3.0f%%", static_cast<double>(v.value * 100.0f));
                        }
                    }
                }
                while (i < snap.programmer.size() && snap.programmer[i].id == id) ++i;
            }
            ImGui::EndTable();
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Tracking Sheet

    void rebuild_tracking() {
        tracking_cues.clear();
        tracking_cue_names.clear();
        tracking_rows.clear();
        engine.with_state([&](Engine::State& st) {
            const core::Cuelist& list = *st.executors.cuelist(st.executors.selected());
            std::map<uint64_t, std::size_t> row_of;
            for (const auto& cue : list.cues()) {
                for (const auto& [id, attrs] : cue.values) {
                    for (const auto& [type, v] : attrs) row_of.try_emplace(core::attribute_key(id, type), 0);
                }
            }
            for (const auto& [k, v] : st.programmer.values()) row_of.try_emplace(k, 0); // valores aún sin grabar
            for (auto& [k, index] : row_of) {
                index = tracking_rows.size();
                const auto* f = st.patch.get_fixture(core::key_fixture(k));
                tracking_rows.push_back({core::key_fixture(k), core::key_attribute(k),
                                         f ? f->name : "Fixture " + std::to_string(core::key_fixture(k)),
                                         std::vector<TrackingCell>(list.cues().size())});
            }
            // Recorrer la secuencia acumulando el estado (tracking) y clasificando cada celda. Con Cue Only no hay herencia:
            // lo no grabado en un cue vuelve a cero (celda vacía) y la comparación sube/baja parte de ahí.
            const bool tracks = list.tracking();
            std::vector<float> state(tracking_rows.size(), -1.0f);
            std::vector<float> prev_state = state;
            for (std::size_t c = 0; c < list.cues().size(); ++c) {
                const auto& cue = list.cues()[c];
                if (!tracks) {
                    prev_state.swap(state);
                    std::fill(state.begin(), state.end(), -1.0f);
                }
                tracking_cues.push_back(cue.number);
                tracking_cue_names.push_back(cue.name);
                for (std::size_t r = 0; r < tracking_rows.size(); ++r) {
                    TrackingCell& cell = tracking_rows[r].cells[c];
                    const auto f = cue.values.find(tracking_rows[r].id);
                    const auto a = f == cue.values.end() ? decltype(f->second.end()){} : f->second.find(tracking_rows[r].type);
                    if (f != cue.values.end() && a != f->second.end()) {
                        const float value = a->second.resolve(st.presets, tracking_rows[r].id, tracking_rows[r].type);
                        const float eps = 0.0005f;
                        const float before = tracks ? state[r] : prev_state[r];
                        const uint8_t kind = before < 0.0f || value > before + eps ? 5 : (value < before - eps ? 4 : 1);
                        cell = {value, kind};
                        state[r] = value;
                    } else if (state[r] >= 0.0f) {
                        cell = {state[r], 3};
                    }
                }
            }
        });
    }

    void draw_tracking_sheet() {
        if (!ImGui::Begin(kTrackingSheet, &show_tracking)) {
            ImGui::End();
            return;
        }
        if (clock::now() >= next_tracking) {
            rebuild_tracking();
            next_tracking = clock::now() + std::chrono::milliseconds(500);
        }
        const auto& sel = exec_view(snap.selected_exec);
        ImGui::Text("Ejecutor %d · %s", sel.exec, sel.name.c_str());
        flow_same_line(ImGui::CalcTextSize("cian: sube / cambia").x);
        ImGui::TextColored(hex_color(0x06B6D4), "cian: sube / cambia");
        flow_same_line(ImGui::CalcTextSize("verde: baja").x);
        ImGui::TextColored(hex_color(0x10B981), "verde: baja");
        flow_same_line(ImGui::CalcTextSize("magenta: tracking").x);
        ImGui::TextColored(hex_color(0xD946EF), "magenta: tracking");
        flow_same_line(ImGui::CalcTextSize("ámbar: explícito").x);
        ImGui::TextColored(hex_color(0xE5A93C), "ámbar: explícito");
        if (tracking_rows.empty()) {
            ImGui::TextColored(kDim, "La lista de cues no tiene valores.");
            ImGui::End();
            return;
        }
        // Matriz FOH: filas = luminaria / celda + atributo (primera columna fija), columnas = cues (cabecera congelada).
        // El cue activo y el próximo se resaltan con un fondo sutil en toda su columna.
        const auto row_label = [](const TrackingRow& row) {
            const uint32_t fixture = core::target_fixture(row.id), instance = core::target_instance(row.id);
            std::string label = row.name.empty() ? "Fixture " + std::to_string(fixture) : row.name;
            label += " [" + std::to_string(fixture);
            if (instance != 0) label += "." + std::to_string(instance);
            return label + "] " + attr_label(row.type);
        };
        const ImU32 active_bg = ImGui::GetColorU32(ImVec4(0.96f, 0.72f, 0.24f, 0.18f));
        const ImU32 next_bg = ImGui::GetColorU32(ImVec4(0.40f, 0.55f, 0.85f, 0.14f));
        const ImVec4 explicit_color = hex_color(0xE5A93C), up_color = hex_color(0x06B6D4), down_color = hex_color(0x10B981),
                     tracked_color = hex_color(0xD946EF);
        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit;
        if (ImGui::BeginTable("tracking", static_cast<int>(tracking_cues.size()) + 2, flags)) {
            ImGui::TableSetupScrollFreeze(1, 1);
            ImGui::TableSetupColumn("Fixture", ImGuiTableColumnFlags_WidthFixed, em(190.0f));
            for (std::size_t c = 0; c < tracking_cues.size(); ++c) {
                const std::string label = "Cue " + format_cue(tracking_cues[c]) + "##trk" + std::to_string(c);
                ImGui::TableSetupColumn(label.c_str(), ImGuiTableColumnFlags_WidthFixed, em(70.0f));
            }
            ImGui::TableSetupColumn("Programador##trkp", ImGuiTableColumnFlags_WidthFixed, em(90.0f));
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            ImGui::TableSetColumnIndex(0);
            ImGui::TableHeader("Fixture");
            for (std::size_t c = 0; c < tracking_cues.size(); ++c) {
                ImGui::TableSetColumnIndex(static_cast<int>(c) + 1);
                const bool running = snap.current && core::same_cue_number(*snap.current, tracking_cues[c]);
                const bool upcoming = snap.next && core::same_cue_number(*snap.next, tracking_cues[c]);
                const std::string label = std::string(running ? "> " : upcoming ? "+ " : "") + "Cue " + format_cue(tracking_cues[c]) + "##trkh" + std::to_string(c);
                ImGui::TableHeader(label.c_str());
                if (!tracking_cue_names[c].empty()) ImGui::SetItemTooltip("%s", tracking_cue_names[c].c_str());
            }
            ImGui::TableSetColumnIndex(static_cast<int>(tracking_cues.size()) + 1);
            ImGui::TableHeader("Programador##trkph");
            const auto percent = [](float v) { return static_cast<double>(v * 100.0f); };
            for (const auto& row : tracking_rows) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row_label(row).c_str());
                for (std::size_t c = 0; c < tracking_cues.size(); ++c) {
                    ImGui::TableNextColumn();
                    if (snap.current && core::same_cue_number(*snap.current, tracking_cues[c])) {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, active_bg);
                    } else if (snap.next && core::same_cue_number(*snap.next, tracking_cues[c])) {
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, next_bg);
                    }
                    const auto& cell = row.cells[c];
                    if (cell.kind == 0) {
                        ImGui::TextDisabled("-");
                        continue;
                    }
                    const ImVec4 color = cell.kind == 5 ? up_color : cell.kind == 4 ? down_color : cell.kind == 3 ? tracked_color : explicit_color;
                    ImGui::TextColored(color, "%3.0f%%", percent(cell.value));
                }
                // Valor activo en el programador (aún sin grabar).
                ImGui::TableNextColumn();
                const auto pv = std::find_if(snap.programmer.begin(), snap.programmer.end(),
                                             [&](const auto& v) { return v.id == row.id && v.type == row.type; });
                if (pv != snap.programmer.end()) ImGui::TextColored(hex_color(0xFFE633), "%3.0f%%", percent(pv->value));
                else ImGui::TextDisabled("-");
            }
            ImGui::EndTable();
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Manual

    void load_manual() {
        manual.push_back({"Introducción", {}});
        std::string_view text = kManualText;
        while (!text.empty()) {
            const auto nl = text.find('\n');
            std::string line(text.substr(0, nl));
            text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
            if (line.rfind("## ", 0) == 0) {
                manual.push_back({line.substr(3), {}});
            } else {
                manual.back().lines.push_back(std::move(line));
            }
        }
    }

    // Quita los marcadores **negrita** y `código` del Markdown en línea.
    static std::string plain(std::string_view line) {
        std::string out;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (line[i] == '`') continue;
            if (line[i] == '*' && i + 1 < line.size() && line[i + 1] == '*') {
                ++i;
                continue;
            }
            out.push_back(line[i]);
        }
        return out;
    }

    void draw_manual() {
        if (!show_manual) return;
        if (manual.empty()) load_manual();
        ImGui::SetNextWindowSize(ImVec2(980, 680), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(kManual, &show_manual)) {
            ImGui::End();
            return;
        }
        if (ImGui::BeginChild("topics", ImVec2(240, 0), ImGuiChildFlags_Borders)) {
            for (int i = 0; i < static_cast<int>(manual.size()); ++i) {
                if (ImGui::Selectable(manual[static_cast<std::size_t>(i)].title.c_str(), manual_topic == i)) manual_topic = i;
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        if (ImGui::BeginChild("content", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
            const auto& topic = manual[static_cast<std::size_t>(std::clamp(manual_topic, 0, static_cast<int>(manual.size()) - 1))];
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.5f);
            ImGui::TextColored(kAccent, "%s", topic.title.c_str());
            ImGui::PopFont();
            ImGui::Separator();
            bool code = false;
            std::string paragraph; // líneas consecutivas del Markdown forman un solo párrafo
            bool bullet = false;
            auto flush_paragraph = [&] {
                if (paragraph.empty()) return;
                if (bullet) {
                    ImGui::Bullet();
                    ImGui::TextWrapped("%s", paragraph.c_str());
                } else {
                    ImGui::TextWrapped("%s", paragraph.c_str());
                }
                paragraph.clear();
                bullet = false;
            };
            std::vector<std::vector<std::string>> table;
            auto flush_table = [&] {
                if (table.empty()) return;
                const int cols = static_cast<int>(table.front().size());
                if (ImGui::BeginTable("md_table", cols, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                    for (std::size_t r = 0; r < table.size(); ++r) {
                        ImGui::TableNextRow();
                        for (int c = 0; c < cols && c < static_cast<int>(table[r].size()); ++c) {
                            ImGui::TableNextColumn();
                            if (r == 0) {
                                ImGui::TextColored(kAccent, "%s", table[r][static_cast<std::size_t>(c)].c_str());
                            } else {
                                ImGui::TextWrapped("%s", table[r][static_cast<std::size_t>(c)].c_str());
                            }
                        }
                    }
                    ImGui::EndTable();
                }
                table.clear();
            };
            for (const auto& raw : topic.lines) {
                const std::string_view line = raw;
                if (!line.empty() && line.front() == '|') {
                    flush_paragraph();
                    if (line.find("---") != std::string_view::npos) continue; // separador de cabecera
                    std::vector<std::string> cells;
                    std::size_t start = 1;
                    while (start < line.size()) {
                        const auto bar = line.find('|', start);
                        if (bar == std::string_view::npos) break;
                        std::string cell = plain(line.substr(start, bar - start));
                        cell.erase(0, cell.find_first_not_of(' '));
                        cell.erase(cell.find_last_not_of(' ') + 1);
                        cells.push_back(std::move(cell));
                        start = bar + 1;
                    }
                    table.push_back(std::move(cells));
                    continue;
                }
                flush_table();
                if (line.rfind("```", 0) == 0) {
                    flush_paragraph();
                    code = !code;
                    continue;
                }
                if (code) {
                    ImGui::TextColored(kBlind, "    %s", raw.c_str());
                    continue;
                }
                // Continuación de un párrafo o de una viñeta (línea normal o sangrada que no abre otro bloque).
                const bool block = line.empty() || line.front() == '#' || line.rfind("- ", 0) == 0 ||
                                   line.rfind("  - ", 0) == 0 || (line.size() > 2 && std::isdigit(static_cast<unsigned char>(line[0])) && line[1] == '.');
                if (!block) {
                    std::string text = plain(line);
                    text.erase(0, text.find_first_not_of(' '));
                    if (!paragraph.empty()) paragraph += ' ';
                    paragraph += text;
                    continue;
                }
                flush_paragraph();
                if (line.rfind("- ", 0) == 0) {
                    paragraph = plain(line.substr(2));
                    bullet = true;
                    continue;
                }
                if (line.empty()) {
                    ImGui::Spacing();
                } else if (line.rfind("# ", 0) == 0) {
                    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
                    ImGui::TextWrapped("%s", plain(line.substr(2)).c_str());
                    ImGui::PopFont();
                } else if (line.rfind("### ", 0) == 0) {
                    ImGui::Spacing();
                    ImGui::SeparatorText(plain(line.substr(4)).c_str());
                } else if (line.rfind("  - ", 0) == 0) {
                    ImGui::Indent();
                    ImGui::Bullet();
                    ImGui::TextWrapped("%s", plain(line.substr(4)).c_str());
                    ImGui::Unindent();
                } else {
                    ImGui::TextWrapped("%s", plain(line).c_str()); // lista numerada
                }
            }
            flush_paragraph();
            flush_table();
        }
        ImGui::EndChild();
        ImGui::End();
    }

    void draw_about() {
        if (show_about) ImGui::OpenPopup(kAbout);
        ImGui::SetNextWindowSize(ImVec2(560, 0), ImGuiCond_FirstUseEver);
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal(kAbout, &show_about, ImGuiWindowFlags_AlwaysAutoResize)) return;

        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
        ImGui::TextColored(kAccent, "CueDMX %s", kVersion);
        ImGui::PopFont();
        ImGui::TextDisabled("Suite Cue");
        ImGui::TextUnformatted("Build C++20 - nucleo deterministico a 40 Hz (25 ms) via Art-Net");
        ImGui::Spacing();
        ImGui::TextWrapped(
            "Control de iluminacion escenica de codigo abierto para docencia y salas independientes.");
        ImGui::Separator();
        ImGui::Text("Autor y Desarrollador Original: Matías Alejandro Blaiotta");
        ImGui::Text("Contacto: contacto@matiasblaiotta.ar");
        ImGui::Spacing();
        ImGui::TextUnformatted("Licencia: GNU Affero General Public License v3.0 (AGPLv3)");
        ImGui::TextWrapped(
            "Este software es libre: podes redistribuirlo y/o modificarlo bajo los terminos de la "
            "Licencia Publica General Affero GNU v3 publicada por la Free Software Foundation.");
        ImGui::Spacing();

        if (ImGui::Button(show_license_text ? "Ocultar texto de la licencia" : "Ver texto resumido de la licencia")) {
            show_license_text = !show_license_text;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Texto completo en el archivo LICENSE del repositorio.");

        if (show_license_text) {
            ImGui::BeginChild("license_summary", ImVec2(520, 220), ImGuiChildFlags_Borders);
            ImGui::TextWrapped("%s", kLicenseSummary);
            ImGui::EndChild();
        }

        ImGui::Spacing();
        ImGui::Separator();
        constexpr float kButtonWidth = 120.0f;
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - kButtonWidth - ImGui::GetStyle().WindowPadding.x);
        if (ImGui::Button("Aceptar", ImVec2(kButtonWidth, 0))) {
            show_about = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // --------------------------------------------------------------- bloqueo Simple -> Pro

    void request_pro() {
        if (mode == Mode::Pro) return;
        pin_entry.clear();
        pin_error = false;
        open_pin = true;
    }

    void draw_pin_dialogs() {
        if (open_pin) ImGui::OpenPopup("PIN Modo Avanzado");
        open_pin = false;
        dialog_size_limits(420);
        if (ImGui::BeginPopupModal("PIN Modo Avanzado", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Introduce el PIN para pasar al Modo Avanzado:");
            std::string masked(pin_entry.size(), '*');
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 2.0f);
            ImGui::TextColored(pin_error ? kError : kAccent, "%s", masked.empty() ? "-" : masked.c_str());
            ImGui::PopFont();
            if (pin_error) ImGui::TextColored(kError, "PIN incorrecto");
            // Teclado numérico (también acepta dígitos del teclado físico).
            for (ImGuiKey k = ImGuiKey_0; k <= ImGuiKey_9; k = static_cast<ImGuiKey>(k + 1)) {
                if (ImGui::IsKeyPressed(k) && pin_entry.size() < 8) pin_entry += static_cast<char>('0' + (k - ImGuiKey_0));
            }
            for (ImGuiKey k = ImGuiKey_Keypad0; k <= ImGuiKey_Keypad9; k = static_cast<ImGuiKey>(k + 1)) {
                if (ImGui::IsKeyPressed(k) && pin_entry.size() < 8) pin_entry += static_cast<char>('0' + (k - ImGuiKey_Keypad0));
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !pin_entry.empty()) pin_entry.pop_back();
            const char* keys[] = {"7", "8", "9", "4", "5", "6", "1", "2", "3", "BORRAR", "0", "OK"};
            bool submit_pin = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
            for (int i = 0; i < 12; ++i) {
                if (i % 3) ImGui::SameLine();
                if (ImGui::Button(keys[i], ImVec2(em(64), em(48)))) {
                    if (i == 9) {
                        pin_entry.clear();
                    } else if (i == 11) {
                        submit_pin = true;
                    } else if (pin_entry.size() < 8) {
                        pin_entry += keys[i];
                    }
                    pin_error = false;
                }
            }
            if (submit_pin) {
                const auto pin = engine.with_state([](Engine::State& st) { return st.settings.pro_pin; });
                if (pin_entry == pin) {
                    mode = Mode::Pro;
                    ImGui::CloseCurrentPopup();
                } else {
                    pin_error = true;
                    pin_entry.clear();
                }
            }
            if (ImGui::Button("Cancelar", ImVec2(64 * 3 + ImGui::GetStyle().ItemSpacing.x * 2, 0)) ||
                ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (open_change_pin) ImGui::OpenPopup("Cambiar PIN de Seguridad");
        open_change_pin = false;
        dialog_size_limits(420);
        if (ImGui::BeginPopupModal("Cambiar PIN de Seguridad", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("PIN que protege el paso del Modo Simple al Modo Avanzado.");
            ImGui::TextColored(kDim, "El nuevo PIN debe tener entre 4 y 6 dígitos.");
            constexpr ImGuiInputTextFlags flags = ImGuiInputTextFlags_Password | ImGuiInputTextFlags_CharsDecimal;
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            constexpr float kLabel = 190.0f;
            field_label("PIN actual:", kLabel);
            ImGui::SetNextItemWidth(200);
            ImGui::InputText("##current_pin", &current_pin, flags);
            field_label("Nuevo PIN:", kLabel);
            ImGui::SetNextItemWidth(200);
            ImGui::InputText("##new_pin", &new_pin, flags);
            field_label("Confirmar nuevo PIN:", kLabel);
            ImGui::SetNextItemWidth(200);
            const bool enter = ImGui::InputText("##repeat_pin", &new_pin_repeat, flags | ImGuiInputTextFlags_EnterReturnsTrue);
            if (!pin_status.empty()) ImGui::TextColored(kError, "%s", pin_status.c_str());
            if (ImGui::Button("Cambiar PIN", ImVec2(em(140), 0)) || enter) {
                std::string error;
                const bool ok = engine.with_state(
                    [&](Engine::State& st) { return core::change_pro_pin(st.settings, current_pin, new_pin, new_pin_repeat, &error); });
                current_pin.clear();
                if (!ok) {
                    pin_status = error; // no se aplica ningún cambio
                } else {
                    engine.mark_dirty();
                    new_pin.clear();
                    new_pin_repeat.clear();
                    pin_status.clear();
                    ImGui::CloseCurrentPopup();
                    // Persistir en el showfile: el show actual si se conoce; si no, pedir nombre.
                    if (!current_show.empty()) {
                        submit("Save Show " + current_show);
                        history.push_back({"PIN actualizado y guardado en " + core::showfile_path(current_show), HistoryEntry::Kind::Ok});
                    } else {
                        history.push_back({"PIN actualizado: guarda el show para conservarlo", HistoryEntry::Kind::Ok});
                        open_save = true;
                    }
                    simple_status = "PIN de seguridad actualizado";
                    simple_status_ok = true;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                current_pin.clear();
                new_pin.clear();
                new_pin_repeat.clear();
                pin_status.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    // Cue sobre el que actúan IR A CUE / PREVER fuera del editor: la fila elegida, si no el activo, si no el primero.
    [[nodiscard]] std::optional<float> toolbar_cue() const {
        const auto exists = [&](std::optional<float> n) {
            return n && std::any_of(snap.cues.begin(), snap.cues.end(), [&](const CueView& c) { return core::same_cue_number(c.number, *n); });
        };
        if (exists(simple_cue)) return simple_cue;
        if (exists(snap.current)) return snap.current;
        return snap.cues.empty() ? std::nullopt : std::optional<float>(snap.cues.front().number);
    }

    // Botones Ir a cue + Prever (toggle) sobre un cue; compartidos por la lista del Modo Simple y el editor de cues.
    void draw_cue_goto_preview(float number, float w, float h) {
        const std::string goto_label = std::string(term(Term::Goto)) + "##goto_cue";
        if (big_button(goto_label.c_str(), ImVec2(w, h), &kGo, 1.0f)) run("Goto Cue " + format_cue(number));
        ImGui::SetItemTooltip("Salta directo al Cue %s con su estado acumulado (también: doble clic en la fila)", format_cue(number).c_str());
        ImGui::SameLine();
        const bool pv_on = preview_cue_num.has_value();
        const ImVec4 pv_color(0.03f, 0.57f, 0.70f, 1.0f);
        const std::string pv_label = std::string(term(Term::Preview)) + "##preview_cue";
        if (big_button(pv_label.c_str(), ImVec2(w, h), pv_on ? &pv_color : nullptr, 1.0f)) {
            run(pv_on ? "Preview Off" : "Preview Cue " + format_cue(number));
        }
        ImGui::SetItemTooltip("Muestra en la planta, como anillo fantasma, cómo quedaría la escena elegida sin cambiar el escenario");
    }

    // Pulsación sostenida sobre el último ítem: dibuja el relleno y devuelve true una sola vez al completar `seconds`.
    static bool hold_fill(HoldState& h, float seconds, ImU32 color) {
        const ImVec2 a = ImGui::GetItemRectMin();
        const ImVec2 b = ImGui::GetItemRectMax();
        if (!ImGui::IsItemActive()) {
            h = {};
            return false;
        }
        if (h.fired) return false;
        h.t += ImGui::GetIO().DeltaTime;
        const float f = std::min(1.0f, h.t / seconds);
        ImGui::GetWindowDrawList()->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * f, b.y), color, ImGui::GetStyle().FrameRounding);
        if (h.t < seconds) return false;
        h.fired = true;
        return true;
    }

    // Línea de resplandor fina en #FFB300 (halo tenue + borde de 2 px) sobre un rectángulo de pantalla.
    static void draw_blind_glow(ImDrawList* dl, ImVec2 a, ImVec2 b) {
        dl->AddRect(ImVec2(a.x + 1.0f, a.y + 1.0f), ImVec2(b.x - 1.0f, b.y - 1.0f), ImGui::GetColorU32(ImVec4(1.0f, 0.702f, 0.0f, 0.30f)), 3.0f, 0, 4.0f);
        dl->AddRect(ImVec2(a.x + 2.0f, a.y + 2.0f), ImVec2(b.x - 2.0f, b.y - 2.0f), ImGui::GetColorU32(kBlindWarning), 3.0f, 0, 2.0f);
    }

    // CIEGO: activar exige mantener pulsado kBlindHoldSeconds (relleno de progreso); salir basta con un clic.
    static constexpr float kBlindHoldSeconds = 1.5f;
    void draw_blind_button(ImVec2 size, float font_scale, bool compact = false) {
        const bool active = snap.blind;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? kBlindWarning : ImVec4(0.20f, 0.30f, 0.34f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? kBlindWarning : ImVec4(0.26f, 0.38f, 0.43f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, active ? kBlindWarning : ImVec4(0.30f, 0.45f, 0.50f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(0.0f, 0.0f, 0.0f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_Text));
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * font_scale);
        std::string label = active ? term(Term::BlindOn) : term(Term::Blind);
        if (!compact) std::replace(label.begin(), label.end(), '(', '\n'), label.erase(std::remove(label.begin(), label.end(), ')'), label.end());
        label += "##blind";
        const bool clicked = ImGui::Button(label.c_str(), size);
        ImGui::PopFont();
        ImGui::PopStyleColor(4);
        if (active) {
            blind_hold = {};
            if (clicked) run("Blind Off");
        } else if (hold_fill(blind_hold, kBlindHoldSeconds, ImGui::GetColorU32(ImVec4(1.0f, 0.70f, 0.0f, 0.60f)))) {
            run("Blind On"); // soltar antes de tiempo cancela: un clic accidental no activa Blind
        }
        ImGui::SetItemTooltip(active ? "Un toque: los valores preparados salen al escenario (respeta Prog Time)"
                                     : "Mantener pulsado 1,5 s: el programador deja de salir al escenario; sus valores se ven en cian");
    }

    void draw_command_keys() {
        min_panel_size(380, 180);
        if (!ImGui::Begin(kCommandKeys, &show_command_keys)) {
            ImGui::End();
            return;
        }
        if (snap.blind) {
            const ImVec2 wp = ImGui::GetWindowPos();
            draw_blind_glow(ImGui::GetForegroundDrawList(), wp, ImVec2(wp.x + ImGui::GetWindowSize().x, wp.y + ImGui::GetWindowSize().y));
        }
        ImGui::TextColored(kDim, "Línea:");
        ImGui::SameLine();
        ImGui::TextUnformatted(command.empty() ? "(vacía)" : command.c_str());
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 12.0f, ImGui::GetContentRegionMax().x - 110.0f));
        ImGui::Checkbox("Solo este Cue", &prefer_cue_only);
        ImGui::SetItemTooltip("ACTUALIZAR y el diálogo de grabación usan Cue Only (el cambio no se propaga por tracking)");

        // Botonera: 5 x 3, etiquetas cortas.
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float w = (ImGui::GetContentRegionAvail().x - spacing * 4) / 5.0f;
        const float h = std::clamp((ImGui::GetContentRegionAvail().y - ImGui::GetStyle().ItemSpacing.y * 2) / 3.0f, 32.0f, 84.0f);
        const ImVec2 size(w, h);
        constexpr float kKeyFont = 1.15f;
        const ImVec4 clear_color(0.55f, 0.20f, 0.20f, 1.0f);
        const ImVec4 update_color(0.45f, 0.30f, 0.12f, 1.0f);
        const ImVec4 edit_color(0.20f, 0.35f, 0.45f, 1.0f);
        const ImVec4 delete_color(0.35f, 0.14f, 0.14f, 1.0f);
        const ImVec4 oops_color(0.30f, 0.22f, 0.45f, 1.0f);

        draw_blind_button(size, kKeyFont);
        ImGui::SameLine();
        const bool clear_clicked = big_button((std::string(term(Term::Clear)) + "##clear").c_str(), size, &clear_color, kKeyFont);
        // Clic sostenido 2 s = Clear All inmediato (como mantener la tecla de CLEAR); el clic al soltar no repite Clear.
        const auto mouse_event = clear_mouse_hold.update(ImGui::IsItemActive() && !select_pending, ImGui::GetIO().DeltaTime);
        if (mouse_event == core::HoldTracker::Event::LongPress) {
            clear_mouse_long = true;
            clear_all_now();
        }
        draw_clear_hold_feedback();
        if (clear_clicked) {
            if (clear_mouse_long) {
                clear_mouse_long = false;
            } else if (select_pending) {
                select_pending = false; // solo cancela SELEC: el programador no se toca
            } else {
                run(clear_cmd("Clear")); // progresión de 3 pasos del motor
            }
        } else if (!clear_mouse_hold.holding()) {
            clear_mouse_long = false; // soltó fuera del botón
        }
        ImGui::SetItemTooltip(select_pending ? "Cancela SELEC (no borra el programador)"
                                             : "1º selección · 2º valores del programador · 3º patch a valores por defecto\n"
                                               "Mantener 2 s (clic o %s): Clear All inmediato",
                              shortcut_hint(core::ShortcutAction::Clear).c_str());
        ImGui::SameLine();
        if (big_button((std::string(term(Term::Highlight)) + "##hl").c_str(), size, snap.highlight ? &kAccent : nullptr, kKeyFont)) {
            run(snap.highlight ? "Highlight Off" : "Highlight On");
        }
        ImGui::SameLine();
        if (big_button("SOLO", size, snap.solo ? &kAccent : nullptr, kKeyFont)) run(snap.solo ? "Solo Off" : "Solo On");
        ImGui::SameLine();
        const std::string align_label = snap.align == "Off" ? "ALINEAR" : "ALINEAR " + snap.align;
        if (big_button(align_label.c_str(), size, snap.align != "Off" ? &kAccent : nullptr, kKeyFont)) run("Align");
        ImGui::SetItemTooltip("Cicla Off · < · > · >< · <> : reparte en abanico los valores sobre la selección");

        if (big_button((std::string(term(Term::Store)) + "##store").c_str(), size, kBtnRecord, kKeyFont)) append_command("Record Cue");
        ImGui::SetItemTooltip("Clic: Record Cue · Clic derecho: Cue / Preset / Ejecutor");
        if (ImGui::BeginPopupContextItem("rec_menu")) {
            if (ImGui::MenuItem("Grabar Cue (Record Cue)")) append_command("Record Cue");
            if (ImGui::MenuItem("Grabar Preset (Record Preset)")) append_command("Record Preset");
            if (ImGui::MenuItem("Grabar en Ejecutor (Record Exec)")) append_command("Record Exec");
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        if (big_button((std::string(term(Term::Update)) + "##update").c_str(), size, &update_color, kKeyFont)) run(prefer_cue_only ? "Update CueOnly" : "Update");
        ImGui::SetItemTooltip("Fusiona el programador en el cue en edición (o el activo)");
        ImGui::SameLine();
        if (big_button("EDITAR", size, &edit_color, kKeyFont)) append_command("Edit Cue");
        ImGui::SetItemTooltip("Edit Cue <n>: carga el cue en el programador");
        ImGui::SameLine();
        if (big_button("BORRAR", size, &delete_color, kKeyFont)) append_command("Delete");
        ImGui::SetItemTooltip("Delete Cue <n> | Delete Preset <id>");
        ImGui::SameLine();
        ImGui::BeginDisabled(snap.undo_depth == 0);
        if (big_button((std::string(term(Term::Undo)) + "##oops").c_str(), size, &oops_color, kKeyFont)) run("Oops");
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Deshace la última acción de programación o borrado (%zu disponible[s])", snap.undo_depth);

        if (big_button("ATRÁS", size, kBtnBack, kKeyFont)) run("Back");
        ImGui::SameLine();
        if (big_button("PAUSA", size, snap.transport == core::TransportState::Paused ? kBtnPaused : kBtnPause, kKeyFont)) run("Pause");
        ImGui::SameLine();
        if (big_button(go_label(snap.awaiting_restart), ImVec2(w * 2 + spacing, h), go_color(snap.awaiting_restart), kKeyFont)) run("Go");
        ImGui::SameLine();
        // SELEC: espera modal en ámbar parpadeante; el próximo clic en un ejecutor lo selecciona.
        const bool blink = std::fmod(ImGui::GetTime(), 0.6) < 0.3;
        const ImVec4 select_idle(0.28f, 0.24f, 0.14f, 1.0f);
        const ImVec4 select_dim(0.55f, 0.38f, 0.08f, 1.0f);
        if (big_button("SELEC", size, select_pending ? (blink ? &kAccent : &select_dim) : &select_idle, kKeyFont)) {
            select_pending = !select_pending;
        }
        ImGui::SetItemTooltip(select_pending ? "Toca un ejecutor (fader, botón o columna) para seleccionarlo.\n"
                                               "ESC, LIMPIAR o SELEC cancelan."
                                             : "Seleccionar ejecutor: el próximo clic sobre un ejecutor lo hace activo sin dispararlo");
        ImGui::End();
    }

    // --------------------------------------------------------------- Layout View

    // Guarda las zonas en el show (y en la copia local, para no ver un frame con las anteriores).
    void commit_zones(std::vector<core::StageZone> zones) {
        snap.settings.stage_zones = zones;
        engine.with_state([&](Engine::State& st) { st.settings.stage_zones = std::move(zones); });
        engine.mark_dirty();
        invalidate();
    }

    void delete_zone(int index) {
        auto zones = snap.settings.stage_zones;
        if (index < 0 || index >= static_cast<int>(zones.size())) return;
        zones.erase(zones.begin() + index);
        zone_selected = -1;
        commit_zones(std::move(zones));
    }

    void begin_zone_edit(int index) {
        if (index < 0 || index >= static_cast<int>(snap.settings.stage_zones.size())) return;
        zone_edit_index = index;
        zone_edit = snap.settings.stage_zones[static_cast<std::size_t>(index)];
        open_zone_edit = true;
    }

    // Alta de zonas; la edición (mover, redimensionar, menú contextual) es directa sobre el lienzo.
    void draw_stage_zone_toolbar() {
        if (ImGui::SmallButton("+ Zona")) {
            auto zones = snap.settings.stage_zones;
            zones.push_back({"Zona " + std::to_string(zones.size() + 1), 0.35f, 0.4f, 0.3f, 0.2f, core::kDefaultZoneColor});
            zone_selected = static_cast<int>(zones.size()) - 1;
            commit_zones(std::move(zones));
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Referencias típicas")) {
            zone_selected = -1;
            commit_zones({{"Foro", 0.02f, 0.03f, 0.96f, 0.12f, 0x5A78B4C8u},
                          {"Centro", 0.3f, 0.4f, 0.4f, 0.22f, core::kDefaultZoneColor},
                          {"Proscenio", 0.02f, 0.85f, 0.96f, 0.12f, 0xB4783CC8u}});
        }
        ImGui::SetItemTooltip("Reemplaza las zonas por Foro, Centro y Proscenio");
        ImGui::SameLine();
        text_wrapped_colored(kDim, "Zonas: clic seleccionar · arrastrar mover · esquinas redimensionar · clic derecho / doble clic: "
                                 "editar · Supr: eliminar");
    }

    void draw_zone_edit_dialog() {
        if (open_zone_edit) ImGui::OpenPopup("Editar Zona");
        open_zone_edit = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Editar Zona", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        field_label("Etiqueta:", 90.0f);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(280);
        const bool enter = ImGui::InputText("##zone_label", &zone_edit.label, ImGuiInputTextFlags_EnterReturnsTrue);
        ImVec4 color = rgba_to_vec(zone_edit.color);
        field_label("Color:", 90.0f);
        ImGui::SetNextItemWidth(280);
        if (ImGui::ColorEdit4("##zone_color", &color.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf)) {
            zone_edit.color = vec_to_rgba(color);
        }
        text_wrapped_colored(kDim, "Borde y etiqueta con este color; el fondo, el mismo color translúcido.");
        ImGui::Spacing();
        if (ImGui::Button("Aplicar", ImVec2(em(130), 0)) || enter) {
            auto zones = snap.settings.stage_zones;
            if (zone_edit_index >= 0 && zone_edit_index < static_cast<int>(zones.size())) {
                zones[static_cast<std::size_t>(zone_edit_index)] = zone_edit;
                commit_zones(std::move(zones));
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(130), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Candado dibujado (la fuente no trae emoji): cerrado con el arco apoyado en el cuerpo, abierto con el arco levantado.
    static void draw_padlock(ImVec2 min, ImVec2 max, float left, bool locked) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float h = (max.y - min.y) * 0.6f;
        const float w = h * 0.8f;
        const float cx = min.x + left + w * 0.5f;
        const float cy = (min.y + max.y) * 0.5f;
        const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
        const ImVec2 body_min(cx - w * 0.5f, cy - h * 0.05f), body_max(cx + w * 0.5f, cy + h * 0.5f);
        dl->AddRectFilled(body_min, body_max, col, 2.0f);
        const float r = w * 0.3f, leg = h * 0.18f, lift = locked ? 0.0f : h * 0.18f;
        const ImVec2 arc(cx, body_min.y - leg - lift);
        dl->PathLineTo(ImVec2(cx - r, locked ? body_min.y : arc.y + leg * 0.6f));
        dl->PathArcTo(arc, r, IM_PI, 2.0f * IM_PI, 12);
        dl->PathLineTo(ImVec2(cx + r, body_min.y));
        dl->PathStroke(col, ImDrawFlags_None, std::max(1.5f, h * 0.13f));
    }

    // [ BLOQUEADO ] / [ SETUP (EDITAR) ] y zoom [-] [100%] [+] del lienzo (modo Simple y Pro comparten el estado).
    void draw_layout_toolbar() {
        const ImVec4 locked_color(0.18f, 0.40f, 0.28f, 1.0f);
        const ImVec4 setup_color(0.75f, 0.42f, 0.08f, 1.0f);
        const float icon = ImGui::GetFrameHeight();
        const char* label = layout_locked ? "      BLOQUEADO##layout_lock" : "      SETUP (EDITAR)##layout_lock";
        if (big_button(label, ImVec2(0, 0), layout_locked ? &locked_color : &setup_color, 1.0f)) layout_locked = !layout_locked;
        draw_padlock(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetStyle().FramePadding.x + icon * 0.05f, layout_locked);
        ImGui::SetItemTooltip(layout_locked ? "Bloqueado: arrastrar no mueve las luminarias, solo selecciona.\nPulsa para pasar a SETUP."
                                            : "Setup: arrastrar mueve las luminarias; clic derecho en un nodo asigna su color.\n"
                                              "Pulsa para bloquear la planta.");
        const ImVec2 button(icon, icon);
        const float inner = ImGui::GetStyle().ItemInnerSpacing.x;
        const float pad2 = ImGui::GetStyle().FramePadding.x * 2.0f;
        // Zoom [ - ] [ % ] [ + ] [ Fit ]: un solo grupo, nunca se parte entre filas.
        const float fit_w = ImGui::CalcTextSize("Fit").x + pad2;
        flow_same_line(icon * 4.4f + fit_w + inner * 3.0f);
        ImGui::BeginGroup();
        if (ImGui::Button("-##zoom_out", button)) request_layout_zoom(layout_zoom - 0.10f);
        ImGui::SetItemTooltip("Alejar (Ctrl+rueda)");
        ImGui::SameLine(0, inner);
        char pct[24];
        std::snprintf(pct, sizeof(pct), "%.0f%%##zoom_reset", static_cast<double>(layout_zoom * 100.0f));
        if (ImGui::Button(pct, ImVec2(icon * 2.4f, icon))) {
            request_layout_zoom(1.0f);
            layout_pan_valid = false; // [ 100% ]: escala real y vista centrada
        }
        ImGui::SetItemTooltip("Clic: volver al 100%% y centrar");
        ImGui::SameLine(0, inner);
        if (ImGui::Button("+##zoom_in", button)) request_layout_zoom(layout_zoom + 0.10f);
        ImGui::SetItemTooltip("Acercar (Ctrl+rueda)");
        ImGui::SameLine(0, inner);
        if (ImGui::Button("Fit##layout_fit", ImVec2(0, icon))) layout_fit_request = true;
        ImGui::SetItemTooltip("Encuadra todas las luminarias (y objetos) en la vista");
        ImGui::EndGroup();
        flow_same_line(ImGui::CalcTextSize("Mano").x + pad2, inner);
        if (big_button("Mano##layout_hand", ImVec2(0, icon), layout_hand ? &kAccent : nullptr, 1.0f)) layout_hand = !layout_hand;
        ImGui::SetItemTooltip("Mano: arrastrar con el botón izquierdo desplaza la vista (también: botón central, rueda y Mayús+rueda)");
        flow_same_line(ImGui::CalcTextSize("Snap").x + pad2, inner);
        if (big_button("Snap##layout_snap", ImVec2(0, icon), layout_snap_on ? &kAccent : nullptr, 1.0f)) layout_snap_on = !layout_snap_on;
        ImGui::SetItemTooltip("Ajuste a rejilla al arrastrar luminarias.\nCtrl o Mayús mientras arrastras invierten el ajuste (posición libre).");
        const float snap_w = ImGui::CalcTextSize("0.00").x + pad2 + icon;
        flow_same_line(snap_w, inner);
        ImGui::SetNextItemWidth(snap_w);
        char grid_label[16];
        std::snprintf(grid_label, sizeof(grid_label), "%g", static_cast<double>(layout_snap_units));
        if (ImGui::BeginCombo("##layout_grid", grid_label)) {
            for (const float g : {0.25f, 0.5f, 1.0f, 1.5f, 2.0f}) {
                std::snprintf(grid_label, sizeof(grid_label), "%g", static_cast<double>(g));
                if (ImGui::Selectable(grid_label, g == layout_snap_units)) layout_snap_units = g;
            }
            ImGui::Separator();
            float custom = layout_snap_units;
            ImGui::SetNextItemWidth(ImGui::CalcTextSize("00000").x + pad2);
            if (ImGui::InputFloat("##layout_grid_custom", &custom, 0.0f, 0.0f, "%g", ImGuiInputTextFlags_EnterReturnsTrue) && custom > 0.0f) {
                layout_snap_units = std::clamp(custom, 0.05f, 20.0f);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Paso de la rejilla (unidades; 1 = %.0f px). Elige un valor o escribe uno libre (0.8, 1.25, 3...)", static_cast<double>(kLayoutPxPerUnit));
        if (!layout_locked && selected_layout_points().size() >= 2) {
            flow_same_line(ImGui::CalcTextSize("Alinear H").x + pad2, inner);
            if (ImGui::Button("Alinear H##layout_ah", ImVec2(0, icon))) align_selected_to_first(true);
            ImGui::SetItemTooltip("Iguala la Y de la selección a la del primer foco seleccionado");
            flow_same_line(ImGui::CalcTextSize("Alinear V").x + pad2, inner);
            if (ImGui::Button("Alinear V##layout_av", ImVec2(0, icon))) align_selected_to_first(false);
            ImGui::SetItemTooltip("Iguala la X de la selección a la del primer foco seleccionado");
            if (selected_layout_points().size() >= 3) {
                flow_same_line(ImGui::CalcTextSize("Distribuir").x + pad2, inner);
                if (ImGui::Button("Distribuir##layout_dist", ImVec2(0, icon))) distribute_selected_between_ends();
                ImGui::SetItemTooltip("Reparte la selección con espaciado homogéneo (en X o en Y, según su mayor extensión) entre los focos de los extremos");
            }
        }
        if (!layout_locked) {
            flow_same_line(ImGui::CalcTextSize("Herramientas...").x + pad2, inner);
            if (ImGui::Button("Herramientas...##layout_tools", ImVec2(0, icon))) ImGui::OpenPopup("layout_tools");
            ImGui::SetItemTooltip("Alinear, distribuir y agregar etiquetas, rectángulos y botones al mapa");
            if (ImGui::BeginPopup("layout_tools")) {
                draw_layout_tools_popup();
                ImGui::EndPopup();
            }
        }
    }

    // Ancho de draw_layout_toolbar (candado + zoom).
    float layout_toolbar_width() const {
        const ImGuiStyle& style = ImGui::GetStyle();
        const char* label = layout_locked ? "      BLOQUEADO" : "      SETUP (EDITAR)";
        const float extra = ImGui::CalcTextSize("Fit").x + ImGui::CalcTextSize("Mano").x + style.FramePadding.x * 6.0f +
                            (layout_locked ? 0.0f : ImGui::CalcTextSize("Herramientas...").x + style.FramePadding.x * 2.0f) +
                            style.ItemInnerSpacing.x * (layout_locked ? 2.0f : 3.0f);
        return ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f + ImGui::GetFrameHeight() * 4.4f + style.ItemSpacing.x +
               style.ItemInnerSpacing.x * 2.0f + extra;
    }

    // ---- Layout 2D: pool de layouts, encuadre, alineación y objetos del mapa ----

    // Layout visible. Siempre existe (el show normaliza el pool a al menos uno).
    [[nodiscard]] const core::LayoutView& current_layout() const {
        static const core::LayoutView fallback = core::make_default_layout();
        if (const auto* v = core::find_layout(snap.settings.layouts, layout_current)) return *v;
        return snap.settings.layouts.empty() ? fallback : snap.settings.layouts.front();
    }
    [[nodiscard]] uint32_t current_layout_id() const { return current_layout().id; }
    [[nodiscard]] const std::vector<core::LayoutObject>& layout_objects() const { return current_layout().objects; }
    // Un aparato aparece en el layout si éste muestra todo el patch (auto_place) o le dio una posición propia.
    [[nodiscard]] bool layout_shows(uint32_t fixture) const {
        const auto& view = current_layout();
        return view.auto_place || view.positions.contains(fixture);
    }

    template <typename Fn>
    void edit_current_layout(Fn&& fn, bool dirty = true) {
        const uint32_t id = current_layout_id();
        engine.with_state([&](Engine::State& st) {
            if (auto* view = core::find_layout(st.settings.layouts, id)) fn(*view);
        });
        if (dirty) engine.mark_dirty();
        invalidate();
    }

    // [ Fit ]: rectángulo envolvente de las luminarias del layout (y de sus objetos) -> zoom y desplazamiento que lo
    // centran en el espacio disponible.
    void fit_layout_view(ImVec2 view) {
        float min_x = FLT_MAX, min_y = FLT_MAX, max_x = -FLT_MAX, max_y = -FLT_MAX;
        const auto include = [&](float x0, float y0, float x1, float y1) {
            min_x = std::min(min_x, x0);
            min_y = std::min(min_y, y0);
            max_x = std::max(max_x, x1);
            max_y = std::max(max_y, y1);
        };
        for (const auto& f : snap.fixtures) {
            if (!layout_shows(f.id)) continue;
            const auto it = layout_pos.find(f.id);
            if (it != layout_pos.end()) include(it->second.x, it->second.y, it->second.x, it->second.y);
        }
        for (const auto& o : layout_objects()) {
            const float hw = o.kind == core::LayoutObjectKind::Label ? 0.0f : o.w * 0.5f, hh = o.kind == core::LayoutObjectKind::Label ? 0.0f : o.h * 0.5f;
            include(o.x - hw, o.y - hh, o.x + hw, o.y + hh);
        }
        if (min_x > max_x) { // nada que encuadrar: vista por defecto
            layout_zoom = 1.0f;
            layout_pan_valid = false;
            return;
        }
        constexpr float kMargin = 70.0f; // px libres alrededor: radio del nodo + etiquetas
        const core::LayoutFit fit = core::layout_fit(min_x, min_y, max_x, max_y, view.x, view.y, kMargin, kLayoutZoomMin, kLayoutZoomMax, 2.0f);
        layout_zoom = fit.zoom;
        layout_pan = ImVec2(fit.pan_x, fit.pan_y);
        layout_pan_valid = true;
    }

    // Aparatos seleccionados (una vez cada uno aunque haya varias celdas) con posición en el layout visible.
    [[nodiscard]] std::vector<core::LayoutPoint> selected_layout_points() const {
        std::vector<core::LayoutPoint> out;
        for (const uint32_t target : snap.selection) {
            const uint32_t id = core::target_fixture(target);
            if (!layout_shows(id) || std::any_of(out.begin(), out.end(), [&](const core::LayoutPoint& p) { return p.id == id; })) continue;
            if (const auto it = layout_pos.find(id); it != layout_pos.end()) out.push_back({id, it->second.x, it->second.y});
        }
        return out;
    }

    // Guarda posiciones en el layout visible (el resto de layouts no se toca).
    void store_layout_positions(const std::vector<core::LayoutPoint>& points) {
        edit_current_layout([&](core::LayoutView& view) {
            for (const auto& p : points) {
                view.positions[p.id] = core::LayoutPosition{std::clamp(p.x, -core::kLayoutObjectLimit, core::kLayoutObjectLimit),
                                                            std::clamp(p.y, -core::kLayoutObjectLimit, core::kLayoutObjectLimit)};
            }
        });
        for (const auto& p : points) layout_pos[p.id] = ImVec2(p.x, p.y);
    }

    void align_selected(core::LayoutAlign align_mode) {
        auto points = selected_layout_points();
        core::layout_align(points, align_mode);
        store_layout_positions(points);
    }

    [[nodiscard]] static float style_arrow_w() { return ImGui::GetFrameHeight(); }

    void align_selected_to_first(bool match_y) {
        auto points = selected_layout_points();
        core::layout_align_to_first(points, match_y);
        store_layout_positions(points);
    }

    // [ Distribuir ]: espaciado homogéneo por el eje de mayor extensión, entre las luminarias de los extremos.
    void distribute_selected_between_ends() {
        auto points = selected_layout_points();
        core::layout_distribute_auto(points);
        store_layout_positions(points);
    }

    // Espaciado fijo: la primera luminaria (por posición) no se mueve y el resto queda a `layout_space_units` unidades de grilla.
    void space_selected_by_step(bool horizontal) {
        auto points = selected_layout_points();
        const float step = layout_space_units * kLayoutPxPerUnit / (horizontal ? layout_last_view.x : layout_last_view.y);
        core::layout_space_by_step(points, step, horizontal);
        store_layout_positions(points); // marca el show como modificado
    }

    void distribute_selected(bool along_x) {
        auto points = selected_layout_points();
        core::layout_distribute(points, along_x);
        store_layout_positions(points);
    }

    // Agrega la selección al layout visible (en su posición actual) o la quita de él.
    void add_selection_to_layout() {
        const auto points = selected_layout_points_any();
        store_layout_positions(points);
    }

    void remove_selection_from_layout() {
        std::vector<uint32_t> ids;
        for (const uint32_t target : snap.selection) {
            const uint32_t id = core::target_fixture(target);
            if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        }
        edit_current_layout([&](core::LayoutView& view) {
            for (const uint32_t id : ids) view.positions.erase(id);
        });
        for (const uint32_t id : ids) {
            if (!layout_shows(id)) layout_pos.erase(id);
        }
    }

    // Selección con posición actual o, si el aparato no está en este layout, junto al centro de la vista.
    [[nodiscard]] std::vector<core::LayoutPoint> selected_layout_points_any() const {
        std::vector<core::LayoutPoint> out;
        float offset = 0.0f;
        for (const uint32_t target : snap.selection) {
            const uint32_t id = core::target_fixture(target);
            if (std::any_of(out.begin(), out.end(), [&](const core::LayoutPoint& p) { return p.id == id; })) continue;
            if (const auto it = layout_pos.find(id); it != layout_pos.end() && layout_shows(id)) {
                out.push_back({id, it->second.x, it->second.y});
            } else {
                out.push_back({id, layout_view_center.x + offset, layout_view_center.y});
                offset += 0.06f;
            }
        }
        return out;
    }

    void add_layout_object(core::LayoutObjectKind kind, uint32_t preset_id = 0) {
        core::LayoutObject o;
        o.kind = kind;
        o.x = layout_view_center.x;
        o.y = layout_view_center.y;
        switch (kind) {
        case core::LayoutObjectKind::Label: o.text = "Etiqueta"; o.color = 0xE6E6EBFFu; break;
        case core::LayoutObjectKind::Rect: o.text = "Escenario"; o.w = 0.4f; o.h = 0.25f; break;
        case core::LayoutObjectKind::GroupButton:
            o.fixtures = snap.selection; // destinos: pueden ser aparatos enteros o celdas sueltas
            o.text = "Grupo (" + std::to_string(o.fixtures.size()) + ")";
            o.color = 0x2E7D5BFFu;
            break;
        case core::LayoutObjectKind::PresetButton:
            o.preset_id = preset_id;
            for (const auto& p : snap.presets) {
                if (p.id == preset_id) o.text = p.name;
            }
            o.color = 0xC9822BFFu;
            break;
        }
        bool ok = false;
        edit_current_layout([&](core::LayoutView& view) {
            if (view.objects.size() >= core::kMaxLayoutObjects) return;
            view.objects.push_back(std::move(o));
            ok = true;
        });
        if (!ok) {
            layout_status = "Se alcanzó el máximo de objetos del layout";
            return;
        }
        layout_obj_selected = static_cast<int>(layout_objects().size()); // el nuevo: último
    }

    template <typename Fn>
    void edit_layout_object(int index, Fn&& fn) {
        edit_current_layout([&](core::LayoutView& view) {
            if (index >= 0 && static_cast<std::size_t>(index) < view.objects.size()) fn(view.objects[static_cast<std::size_t>(index)]);
        });
    }

    // El destino (aparato o celda) sigue existiendo en el patch.
    [[nodiscard]] bool target_exists(uint32_t target) const {
        return std::any_of(snap.fixtures.begin(), snap.fixtures.end(), [&](const FixtureView& f) {
            return f.id == core::target_fixture(target) && static_cast<int>(core::target_instance(target)) <= f.cell_count;
        });
    }

    // Fin de un clic / arrastre sobre un objeto: guarda su nueva posición, o (bloqueado) ejecuta el botón.
    void finish_layout_object_click(int index) {
        const auto& objects = layout_objects();
        if (index < 0 || static_cast<std::size_t>(index) >= objects.size()) return;
        if (drag_moved) {
            if (layout_locked || static_cast<std::size_t>(index) >= layout_obj_work.size()) return;
            const core::LayoutObject moved = layout_obj_work[static_cast<std::size_t>(index)];
            edit_layout_object(index, [&](core::LayoutObject& o) {
                o.x = moved.x;
                o.y = moved.y;
            });
            return;
        }
        if (!layout_locked) return; // en SETUP un clic solo selecciona
        const core::LayoutObject& o = objects[static_cast<std::size_t>(index)];
        if (o.kind == core::LayoutObjectKind::GroupButton) {
            std::vector<uint32_t> ids;
            for (const uint32_t id : o.fixtures) {
                if (target_exists(id)) ids.push_back(id);
            }
            if (ids.empty()) {
                layout_status = "Este grupo ya no tiene luminarias parcheadas";
            } else {
                apply_selection(ids, "Grupo");
            }
        } else if (o.kind == core::LayoutObjectKind::PresetButton) {
            if (snap.selection.empty()) {
                layout_status = "Selecciona luminarias para aplicar el preset";
            } else {
                run("Preset " + std::to_string(o.preset_id));
            }
        }
    }

    void draw_layout_object_menu() {
        const auto& objects = layout_objects();
        const int index = layout_obj_menu;
        if (index < 0 || static_cast<std::size_t>(index) >= objects.size()) {
            ImGui::TextDisabled("(objeto eliminado)");
            return;
        }
        const core::LayoutObject o = objects[static_cast<std::size_t>(index)];
        const char* kind_name = o.kind == core::LayoutObjectKind::Label ? "Etiqueta" : o.kind == core::LayoutObjectKind::Rect ? "Rectángulo escénico"
                                : o.kind == core::LayoutObjectKind::GroupButton ? "Botón de grupo" : "Botón de preset";
        ImGui::TextDisabled("%s", kind_name);
        std::string text = o.text;
        ImGui::SetNextItemWidth(em(240));
        if (ImGui::InputText("Texto##obj_text", &text)) edit_layout_object(index, [&](core::LayoutObject& e) { e.text = text; });
        ImVec4 color = rgba_to_vec(o.color);
        ImGui::SetNextItemWidth(em(240));
        if (ImGui::ColorEdit4("Color##obj_color", &color.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar)) {
            const uint32_t rgba = vec_to_rgba(color);
            edit_layout_object(index, [&](core::LayoutObject& e) { e.color = rgba; });
        }
        if (o.kind != core::LayoutObjectKind::Label) {
            float w = o.w, h = o.h;
            ImGui::SetNextItemWidth(em(240));
            if (ImGui::SliderFloat("Ancho##obj_w", &w, 0.02f, 1.5f, "%.2f")) edit_layout_object(index, [&](core::LayoutObject& e) { e.w = w; });
            ImGui::SetNextItemWidth(em(240));
            if (ImGui::SliderFloat("Alto##obj_h", &h, 0.02f, 1.5f, "%.2f")) edit_layout_object(index, [&](core::LayoutObject& e) { e.h = h; });
        }
        if (o.kind == core::LayoutObjectKind::PresetButton) {
            int preset = static_cast<int>(o.preset_id);
            if (stepper_int("Preset", preset, 0, 999999)) edit_layout_object(index, [&](core::LayoutObject& e) { e.preset_id = static_cast<uint32_t>(preset); });
        }
        if (o.kind == core::LayoutObjectKind::GroupButton) {
            ImGui::TextColored(kDim, "%zu luminaria(s)", o.fixtures.size());
            if (ImGui::MenuItem("Reemplazar por la selección actual", nullptr, false, !snap.selection.empty())) {
                const auto ids = snap.selection;
                edit_layout_object(index, [&](core::LayoutObject& e) { e.fixtures = ids; });
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Eliminar objeto")) {
            edit_current_layout([&](core::LayoutView& view) {
                if (static_cast<std::size_t>(index) < view.objects.size()) view.objects.erase(view.objects.begin() + index);
            });
            layout_obj_menu = layout_obj_selected = -1;
            ImGui::CloseCurrentPopup();
        }
    }

    // Selector del Layout Pool: combo con los layouts y, con `full`, [ + ] nuevo / duplicar, renombrar y eliminar.
    void draw_layout_selector(bool full) {
        const auto& layouts = snap.settings.layouts;
        const core::LayoutView& current = current_layout();
        const std::string label = "Layout " + std::to_string(current.id) + ": " + current.name;
        ImGui::SetNextItemWidth(em(230));
        if (ImGui::BeginCombo("##layout_pool", label.c_str())) {
            for (const auto& view : layouts) {
                const std::string item = "Layout " + std::to_string(view.id) + ": " + view.name;
                if (ImGui::Selectable(item.c_str(), view.id == current.id)) layout_current = view.id;
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("Vista de planta: cada layout tiene sus propias posiciones, cámara y objetos");
        if (!full) return;

        ImGui::SameLine();
        if (ImGui::Button("+##layout_add")) ImGui::OpenPopup("layout_add_menu");
        ImGui::SetItemTooltip("Nuevo layout (vacío o copia del actual)");
        if (ImGui::BeginPopup("layout_add_menu")) {
            const auto create = [&](bool copy) {
                uint32_t created = 0;
                engine.with_state([&](Engine::State& st) {
                    created = core::add_layout(st.settings.layouts, "", copy ? std::optional<uint32_t>(current.id) : std::nullopt);
                });
                if (created == 0) {
                    layout_status = "Se alcanzó el máximo de layouts";
                } else {
                    layout_current = created;
                    engine.mark_dirty();
                    invalidate();
                }
            };
            if (ImGui::MenuItem("Layout vacío")) create(false);
            if (ImGui::MenuItem("Duplicar el actual")) create(true);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Renombrar##layout_rename_btn")) {
            layout_name_edit = current.name;
            ImGui::OpenPopup("layout_rename");
        }
        if (ImGui::BeginPopup("layout_rename")) {
            ImGui::TextDisabled("Nombre del layout %u", current.id);
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            const bool enter = ImGui::InputText("##layout_name", &layout_name_edit, ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::Button("Aceptar") || enter) {
                bool renamed = false;
                engine.with_state([&](Engine::State& st) { renamed = core::rename_layout(st.settings.layouts, current.id, layout_name_edit); });
                if (renamed) {
                    engine.mark_dirty();
                    invalidate();
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(layouts.size() <= 1);
        if (ImGui::Button("X##layout_remove")) ImGui::OpenPopup("layout_remove_confirm");
        ImGui::EndDisabled();
        ImGui::SetItemTooltip(layouts.size() <= 1 ? "Siempre queda al menos un layout" : "Eliminar este layout");
        if (ImGui::BeginPopup("layout_remove_confirm")) {
            ImGui::Text("¿Eliminar el layout «%s»?", current.name.c_str());
            text_wrapped_colored(kDim, "Pierde sus posiciones, cámara y objetos (las luminarias no se tocan).");
            if (big_button("ELIMINAR", ImVec2(em(120), em(34)), &kError, 1.0f)) {
                const uint32_t id = current.id;
                engine.with_state([&](Engine::State& st) { core::remove_layout(st.settings.layouts, id); });
                layout_current = 0;
                engine.mark_dirty();
                invalidate();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancelar", ImVec2(em(100), em(34)))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

    // Herramientas de SETUP: alineación, distribución y objetos del mapa.
    void draw_layout_tools_popup() {
        const std::size_t n = selected_layout_points().size();
        ImGui::TextDisabled("Alinear (%zu seleccionadas)", n);
        const bool can_align = n >= 2;
        ImGui::BeginDisabled(!can_align);
        ImGui::TextUnformatted("Horizontal (misma fila):");
        if (ImGui::Button("Arriba")) align_selected(core::LayoutAlign::Top);
        ImGui::SameLine();
        if (ImGui::Button("Centro##h")) align_selected(core::LayoutAlign::MiddleY);
        ImGui::SameLine();
        if (ImGui::Button("Abajo")) align_selected(core::LayoutAlign::Bottom);
        ImGui::TextUnformatted("Vertical (misma columna):");
        if (ImGui::Button("Izquierda")) align_selected(core::LayoutAlign::Left);
        ImGui::SameLine();
        if (ImGui::Button("Centro##v")) align_selected(core::LayoutAlign::MiddleX);
        ImGui::SameLine();
        if (ImGui::Button("Derecha")) align_selected(core::LayoutAlign::Right);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(n < 2);
        ImGui::TextUnformatted("Espaciar por paso fijo:");
        {
            char step_label[16];
            std::snprintf(step_label, sizeof(step_label), "%g", static_cast<double>(layout_space_units));
            ImGui::SetNextItemWidth(em(80));
            if (ImGui::BeginCombo("Paso##space_step", step_label)) {
                for (const float g : {0.25f, 0.5f, 1.0f, 1.5f, 2.0f}) {
                    char l[16];
                    std::snprintf(l, sizeof(l), "%g", static_cast<double>(g));
                    if (ImGui::Selectable(l, g == layout_space_units)) layout_space_units = g;
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("Separación entre luminarias consecutivas, en unidades de grilla (1 = %.0f px)", static_cast<double>(kLayoutPxPerUnit));
            if (ImGui::Button("Espaciar H")) space_selected_by_step(true);
            ImGui::SetItemTooltip("La primera (de izquierda a derecha) queda fija; el resto en fila a ese paso");
            ImGui::SameLine();
            if (ImGui::Button("Espaciar V")) space_selected_by_step(false);
            ImGui::SetItemTooltip("La primera (de arriba a abajo) queda fija; el resto en columna a ese paso");
        }
        ImGui::EndDisabled();
        ImGui::BeginDisabled(n < 3);
        ImGui::TextUnformatted("Distribuir (espaciado homogéneo):");
        if (ImGui::Button("En X")) distribute_selected(true);
        ImGui::SameLine();
        if (ImGui::Button("En Y")) distribute_selected(false);
        ImGui::EndDisabled();
        if (!can_align) ImGui::TextColored(kDim, "Selecciona 2 o más luminarias.");

        ImGui::Separator();
        ImGui::TextDisabled("Luminarias en este layout");
        ImGui::BeginDisabled(snap.selection.empty());
        if (ImGui::MenuItem("Agregar la selección a este layout")) add_selection_to_layout();
        if (ImGui::MenuItem("Quitar la selección de este layout")) remove_selection_from_layout();
        ImGui::EndDisabled();
        if (current_layout().auto_place) text_wrapped_colored(kDim, "Este layout muestra todo el patch: quitar vuelve a la rejilla.");
        ImGui::Separator();
        ImGui::TextDisabled("Agregar al mapa");
        if (ImGui::MenuItem("Etiqueta de texto")) add_layout_object(core::LayoutObjectKind::Label);
        if (ImGui::MenuItem("Rectángulo escénico")) add_layout_object(core::LayoutObjectKind::Rect);
        if (ImGui::MenuItem("Botón de grupo (selección actual)", nullptr, false, !snap.selection.empty())) {
            add_layout_object(core::LayoutObjectKind::GroupButton);
        }
        if (ImGui::BeginMenu("Botón de preset", !snap.presets.empty())) {
            for (const auto& p : snap.presets) {
                if (ImGui::MenuItem((std::to_string(p.id) + " · " + p.name).c_str())) add_layout_object(core::LayoutObjectKind::PresetButton, p.id);
            }
            ImGui::EndMenu();
        }
        if (snap.presets.empty()) text_wrapped_colored(kDim, "Sin presets: grábalos para crear botones de preset.");
        if (!layout_status.empty()) ImGui::TextColored(kError, "%s", layout_status.c_str());
    }

    void request_layout_zoom(float zoom, ImVec2 anchor = ImVec2(-1, -1)) {
        layout_zoom_request = std::clamp(std::round(zoom * 100.0f) / 100.0f, kLayoutZoomMin, kLayoutZoomMax);
        layout_zoom_anchor = anchor;
    }

    void set_fixture_colors(const std::vector<uint32_t>& ids, uint32_t rgba) {
        engine.with_state([&](Engine::State& st) {
            for (const uint32_t id : ids) st.patch.set_layout_color(id, rgba);
        });
        engine.mark_dirty();
        invalidate();
    }

    // Contenido del menú de color identificador (planta y tabla de patch).
    void fixture_color_menu(const std::vector<uint32_t>& ids, uint32_t current) {
        if (ids.size() == 1) {
            ImGui::TextDisabled("Color identificador · luminaria %u", ids.front());
        } else {
            ImGui::TextDisabled("Color identificador · %zu luminarias", ids.size());
        }
        for (std::size_t k = 0; k < std::size(kIdColors); ++k) {
            if (k > 0) ImGui::SameLine();
            ImGui::PushID(static_cast<int>(k));
            if (ImGui::ColorButton("##id_color", rgba_to_vec(kIdColors[k].rgba), ImGuiColorEditFlags_NoTooltip, ImVec2(26, 26))) {
                set_fixture_colors(ids, kIdColors[k].rgba);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SetItemTooltip("%s", kIdColors[k].name);
            ImGui::PopID();
        }
        ImVec4 custom = current != 0 ? rgba_to_vec(current) : ImVec4(0.5f, 0.5f, 0.5f, 1.0f);
        ImGui::SetNextItemWidth(26.0f * static_cast<float>(std::size(kIdColors)));
        if (ImGui::ColorEdit3("Otro##id_custom", &custom.x, ImGuiColorEditFlags_NoInputs)) {
            custom.w = 1.0f;
            set_fixture_colors(ids, vec_to_rgba(custom));
        }
        if (ImGui::MenuItem("Sin color", nullptr, false, current != 0 || ids.size() > 1)) set_fixture_colors(ids, 0);
    }

    void draw_layout_view() {
        if (!ImGui::Begin(kLayoutView, &show_layout)) {
            ImGui::End();
            return;
        }
        draw_layout_selector(true);
        draw_selection_bar();
        flow_same_line(ImGui::CalcTextSize("Mostrar referencias de escenario").x + ImGui::GetFrameHeight() * 1.5f);
        if (bool refs = snap.settings.show_stage_references; ImGui::Checkbox("Mostrar referencias de escenario", &refs)) {
            engine.with_state([&](Engine::State& st) { st.settings.show_stage_references = refs; });
            engine.mark_dirty();
            invalidate();
        }
        flow_same_line(em(150));
        draw_layout_toolbar();
        const bool edit_zones = snap.settings.show_stage_references && !layout_locked;
        if (edit_zones) draw_stage_zone_toolbar();
        if (layout_locked) {
            text_wrapped_colored(kDim, "Clic: seleccionar · Ctrl+clic: añadir/quitar · arrastrar: caja · Ctrl+rueda: zoom · rueda / botón central: mover la vista · "
                                     "SETUP para mover luminarias y editar zonas");
        } else {
            text_wrapped_colored(kDim, "Clic: seleccionar · arrastrar nodo: mover (los seleccionados juntos) · arrastrar en el fondo: caja · "
                                     "clic derecho en un nodo: color identificador · en un objeto: editarlo · Ctrl+rueda: zoom · rueda / botón central: mover la vista");
        }
        if (!layout_status.empty()) ImGui::TextColored(kError, "%s", layout_status.c_str());
        draw_layout_canvas("canvas", ImGui::GetContentRegionAvail(), edit_zones);
        draw_zone_edit_dialog();
        ImGui::End();
    }

    // Planta 2D: luminarias (ID, nombre, intensidad y color reales), selección por clic / Ctrl+clic / caja y arrastre de
    // nodos. Con `edit_zones`, las zonas de escenario se seleccionan, mueven, redimensionan por las esquinas, se editan
    // con clic derecho o doble clic y se borran con Supr.
    // Color e intensidad proyectados por el cue en previsualización (blanco cálido si el aparato es solo dimmer).
    [[nodiscard]] static ImVec4 ghost_light(const FixtureView& f) {
        const float level = f.ghost_dimmer >= 0.0f ? f.ghost_dimmer : (f.has_rgb ? 1.0f : 0.0f);
        float r = 1.0f, g = 0.85f, b = 0.6f;
        if (f.has_rgb) {
            const float w = std::max(f.ghost_white, 0.0f);
            r = std::min(1.0f, f.ghost_red + w);
            g = std::min(1.0f, f.ghost_green + w);
            b = std::min(1.0f, f.ghost_blue + w);
        }
        return ImVec4(r * level, g * level, b * level, 1.0f);
    }

    void draw_layout_canvas(const char* id, ImVec2 view, bool edit_zones) {
        view = ImVec2(std::max(view.x, 200.0f), std::max(view.y, 150.0f));
        const ImGuiIO& io = ImGui::GetIO();
        // El lienzo mide view * zoom y se coloca con un desplazamiento propio (`layout_pan`): la vista se puede mover a
        // cualquier punto del plano libre (rueda, botón central, herramienta mano) sin barras de desplazamiento.
        if (!ImGui::BeginChild(id, view, ImGuiChildFlags_None, kFixedChild)) {
            ImGui::EndChild();
            return;
        }
        const ImVec2 win = ImGui::GetWindowPos();
        const core::LayoutView& layout = current_layout();
        layout_last_view = view;
        if (layout_camera_loaded != layout.id) { // cambió el layout visible: su cámara y sus posiciones
            layout_camera_loaded = layout.id;
            layout_pos.clear();
            layout_fit_request = false;
            layout_zoom_request = 0.0f;
            layout_obj_selected = -1;
            if (layout.camera_set) {
                layout_zoom = std::clamp(layout.zoom, kLayoutZoomMin, kLayoutZoomMax);
                layout_pan = ImVec2(layout.pan_x * view.x, layout.pan_y * view.y);
                layout_pan_valid = true;
            } else {
                layout_zoom = 1.0f;
                layout_pan_valid = false;
            }
        }
        if (layout_fit_request) {
            layout_fit_request = false;
            fit_layout_view(view);
        } else if (layout_zoom_request > 0.0f) {
            // Zoom alrededor de un punto: el mismo punto del lienzo queda bajo el ratón (o en el centro de la vista).
            const ImVec2 anchor = layout_zoom_anchor.x >= 0.0f ? layout_zoom_anchor : ImVec2(win.x + view.x * 0.5f, win.y + view.y * 0.5f);
            if (layout_pan_valid) {
                const ImVec2 old_origin(win.x + layout_pan.x, win.y + layout_pan.y);
                const float k = layout_zoom_request / layout_zoom;
                layout_pan = ImVec2(anchor.x - (anchor.x - old_origin.x) * k - win.x, anchor.y - (anchor.y - old_origin.y) * k - win.y);
            }
            layout_zoom = layout_zoom_request;
            layout_zoom_request = 0.0f;
        }
        const float zoom = layout_zoom;
        const ImVec2 size(view.x * zoom, view.y * zoom);
        if (!layout_pan_valid) {
            layout_pan = ImVec2((view.x - size.x) * 0.5f, (view.y - size.y) * 0.5f);
            layout_pan_valid = true;
        }
        const ImVec2 origin(win.x + layout_pan.x, win.y + layout_pan.y);
        layout_view_center = ImVec2((win.x + view.x * 0.5f - origin.x) / size.x, (win.y + view.y * 0.5f - origin.y) / size.y);
        // El botón cubre todo el panel: se puede arrastrar y seleccionar en cualquier punto visible.
        ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
        ImGui::InvisibleButton("##layout_canvas", view);
        const bool hovered_canvas = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        if (hovered_canvas) {
            ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
            if (io.MouseWheel != 0.0f) {
                if (io.KeyCtrl) {
                    request_layout_zoom(zoom * std::pow(1.15f, io.MouseWheel), io.MousePos); // Ctrl+rueda: zoom
                } else if (io.KeyShift) {
                    layout_pan.x += io.MouseWheel * 48.0f; // Mayús+rueda: desplazamiento horizontal
                } else {
                    layout_pan.y += io.MouseWheel * 48.0f;
                }
            }
        }
        // Desplazar la vista: botón central o, con la herramienta mano, el izquierdo.
        const bool hand_pan = layout_hand && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f);
        if ((hovered_canvas && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) || hand_pan) {
            layout_pan.x += io.MouseDelta.x;
            layout_pan.y += io.MouseDelta.y;
        }
        const bool interactive = !layout_hand; // con la mano no se selecciona ni se mueve nada
        if (layout_hand && hovered_canvas) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        // Nodos y textos crecen con el zoom (la fuente se rasteriza al tamaño pedido: sigue nítida) y se achican en
        // proporción cuando hay muchas luminarias para el espacio útil (~150 px de lado por nodo a escala completa).
        const float per_node = std::sqrt(size.x * size.y / static_cast<float>(std::max<std::size_t>(snap.fixtures.size(), 1)));
        const float density = std::clamp(per_node / 150.0f, 0.45f, 1.0f);
        const float node_scale = std::clamp(zoom, 0.6f, 2.5f) * density;
        const float radius = em(22.0f) * node_scale;
        ImFont* font = ImGui::GetFont();
        const float font_size = ImGui::GetFontSize() * std::clamp(zoom, 0.8f, 1.8f) * std::max(density, 0.8f);
        const auto text_size = [&](const char* text) { return font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text); };
        constexpr float kHandle = 6.0f;   // medio lado del tirador de esquina
        constexpr float kMinZone = 0.03f; // lado mínimo de una zona (fracción del lienzo)
        const bool show_zones = snap.settings.show_stage_references;
        if (!edit_zones || zone_selected >= static_cast<int>(snap.settings.stage_zones.size())) zone_selected = -1;

        // Aparatos del layout visible: los que tienen posición propia y, si muestra todo el patch (auto_place), el resto en
        // una rejilla por defecto en el orden del patch (repartida a lo ancho, mín. 150 px entre nodos).
        std::vector<const FixtureView*> shown;
        for (const auto& f : snap.fixtures) {
            if (layout.auto_place || layout.positions.contains(f.id)) shown.push_back(&f);
        }
        const auto columns = std::clamp<std::size_t>(static_cast<std::size_t>(view.x / 150.0f), 1, std::max<std::size_t>(shown.size(), 1));
        for (std::size_t i = 0; i < shown.size(); ++i) {
            const uint32_t fixture = shown[i]->id;
            // La posición guardada en el layout manda (salvo durante un arrastre).
            if (const auto it = layout.positions.find(fixture); it != layout.positions.end() && drag_id == 0) {
                layout_pos[fixture] = ImVec2(it->second.x, it->second.y);
                continue;
            }
            if (layout_pos.contains(fixture)) continue;
            const auto col = static_cast<float>(i % columns);
            const auto row = static_cast<float>(i / columns);
            const float row_step = std::max(0.2f, 110.0f / view.y); // nombre e intensidad bajo el nodo sin solaparse
            layout_pos[fixture] = ImVec2((col + 0.5f) / static_cast<float>(columns), std::min(0.95f, 0.25f + row * row_step));
        }
        auto screen = [&](uint32_t fixture) {
            const ImVec2 p = layout_pos[fixture];
            return ImVec2(origin.x + p.x * size.x, origin.y + p.y * size.y);
        };
        // Geometría en pantalla: círculo (aparato simple) o bloque contenedor con sus celdas dentro (multizona).
        struct NodeGeom {
            ImVec2 half{0, 0};
            int cols = 1, rows = 1;
            float cell = 0.0f;
        };
        const auto geom_of = [&](const FixtureView& f) {
            NodeGeom g;
            if (f.cell_count <= 0) {
                g.half = ImVec2(radius, radius);
                return g;
            }
            g.cols = f.cell_count <= 16 ? f.cell_count : static_cast<int>(std::ceil(std::sqrt(static_cast<float>(f.cell_count))));
            g.rows = (f.cell_count + g.cols - 1) / g.cols;
            g.cell = std::max(radius * 0.85f, 9.0f);
            const float pad = std::max(6.0f, radius * 0.3f);
            g.half = ImVec2(static_cast<float>(g.cols) * g.cell * 0.5f + pad, static_cast<float>(g.rows) * g.cell * 0.5f + pad);
            return g;
        };
        const auto cell_rect = [&](ImVec2 c, const NodeGeom& g, int k) { // k = 1..N
            const int i = k - 1, col = i % g.cols, row = i / g.cols;
            const float x0 = c.x - static_cast<float>(g.cols) * g.cell * 0.5f + static_cast<float>(col) * g.cell;
            const float y0 = c.y - static_cast<float>(g.rows) * g.cell * 0.5f + static_cast<float>(row) * g.cell;
            return std::pair<ImVec2, ImVec2>(ImVec2(x0 + 1.0f, y0 + 1.0f), ImVec2(x0 + g.cell - 1.0f, y0 + g.cell - 1.0f));
        };
        // Destino bajo el cursor: la celda (1.x) si se pulsa dentro de una; el aparato entero (1) en el borde del bloque o
        // en un aparato simple; 0 si no hay nada.
        auto hit = [&](ImVec2 mouse) -> uint32_t {
            for (auto it = shown.rbegin(); it != shown.rend(); ++it) {
                const FixtureView& f = **it;
                const ImVec2 c = screen(f.id);
                const NodeGeom g = geom_of(f);
                const float dx = mouse.x - c.x, dy = mouse.y - c.y;
                if (f.cell_count <= 0) {
                    if (dx * dx + dy * dy <= radius * radius) return f.id;
                    continue;
                }
                if (std::fabs(dx) > g.half.x || std::fabs(dy) > g.half.y) continue;
                for (int k = 1; k <= f.cell_count; ++k) {
                    const auto [a, b] = cell_rect(c, g, k);
                    if (mouse.x >= a.x && mouse.x <= b.x && mouse.y >= a.y && mouse.y <= b.y) return core::target_id(f.id, static_cast<uint32_t>(k));
                }
                return f.id;
            }
            return 0;
        };
        auto zone_min = [&](const core::StageZone& z) { return ImVec2(origin.x + z.x * size.x, origin.y + z.y * size.y); };
        auto zone_max = [&](const core::StageZone& z) {
            return ImVec2(origin.x + (z.x + z.w) * size.x, origin.y + (z.y + z.h) * size.y);
        };
        auto hit_zone = [&](ImVec2 mouse) {
            if (!edit_zones) return -1;
            const auto& zones = snap.settings.stage_zones;
            for (int i = static_cast<int>(zones.size()) - 1; i >= 0; --i) {
                const ImVec2 a = zone_min(zones[static_cast<std::size_t>(i)]), b = zone_max(zones[static_cast<std::size_t>(i)]);
                if (mouse.x >= a.x && mouse.x <= b.x && mouse.y >= a.y && mouse.y <= b.y) return i;
            }
            return -1;
        };
        auto corners = [&](const core::StageZone& z) {
            const ImVec2 a = zone_min(z), b = zone_max(z);
            return std::array<std::pair<ImVec2, ZoneDrag>, 4>{{{a, ZoneDrag::TopLeft},
                                                               {ImVec2(b.x, a.y), ZoneDrag::TopRight},
                                                               {ImVec2(a.x, b.y), ZoneDrag::BottomLeft},
                                                               {b, ZoneDrag::BottomRight}}};
        };
        auto hit_handle = [&](ImVec2 mouse) {
            if (zone_selected < 0) return ZoneDrag::None;
            for (const auto& [c, kind] : corners(snap.settings.stage_zones[static_cast<std::size_t>(zone_selected)])) {
                if (std::fabs(mouse.x - c.x) <= kHandle + 2.0f && std::fabs(mouse.y - c.y) <= kHandle + 2.0f) return kind;
            }
            return ZoneDrag::None;
        };

        // Objetos del layout: caja en pantalla (las etiquetas y botones tienen un mínimo legible) y prueba de impacto.
        auto object_bounds = [&](const core::LayoutObject& o) {
            const ImVec2 c(origin.x + o.x * size.x, origin.y + o.y * size.y);
            const ImVec2 ts = text_size(o.text.empty() ? "?" : o.text.c_str());
            ImVec2 half(o.w * size.x * 0.5f, o.h * size.y * 0.5f);
            if (o.kind == core::LayoutObjectKind::Label) {
                half = ImVec2(ts.x * 0.5f + 6.0f, ts.y * 0.5f + 3.0f);
            } else if (o.kind != core::LayoutObjectKind::Rect) {
                half = ImVec2(std::max(half.x, ts.x * 0.5f + 10.0f), std::max(half.y, ts.y * 0.5f + 6.0f));
            } else {
                half = ImVec2(std::max(half.x, 6.0f), std::max(half.y, 6.0f));
            }
            return std::pair<ImVec2, ImVec2>(ImVec2(c.x - half.x, c.y - half.y), ImVec2(c.x + half.x, c.y + half.y));
        };
        auto hit_object = [&](ImVec2 m) -> int {
            const auto& objects = layout.objects;
            for (int i = static_cast<int>(objects.size()) - 1; i >= 0; --i) {
                const core::LayoutObject& o = objects[static_cast<std::size_t>(i)];
                const bool passive = o.kind == core::LayoutObjectKind::Label || o.kind == core::LayoutObjectKind::Rect;
                if (passive && layout_locked) continue; // etiquetas y rectángulos solo se tocan en SETUP
                const auto [a, b] = object_bounds(o);
                const bool inside = m.x >= a.x && m.x <= b.x && m.y >= a.y && m.y <= b.y;
                if (!inside) continue;
                if (o.kind == core::LayoutObjectKind::Rect) { // solo el borde: dentro se sigue pudiendo seleccionar con caja
                    constexpr float kBand = 8.0f;
                    if (m.x > a.x + kBand && m.x < b.x - kBand && m.y > a.y + kBand && m.y < b.y - kBand) continue;
                }
                return i;
            }
            return -1;
        };

        // Interacción: clic/arrastre sobre el lienzo. Prioridad: tirador de la zona seleccionada, luminaria, objeto, zona, fondo.
        auto is_selected = [&](uint32_t fixture) {
            return std::find(snap.selection.begin(), snap.selection.end(), fixture) != snap.selection.end();
        };
        if (interactive && ImGui::IsItemActivated()) {
            drag_moved = false;
            marquee = false;
            marquee_start = io.MousePos;
            zone_drag = hit_handle(io.MousePos);
            drag_id = zone_drag == ZoneDrag::None ? hit(io.MousePos) : 0;
            layout_obj_drag = -1;
            if (zone_drag == ZoneDrag::None && drag_id == 0) {
                layout_obj_drag = hit_object(io.MousePos);
                layout_obj_selected = layout_obj_drag;
                if (layout_obj_drag >= 0) {
                    layout_obj_work = layout.objects;
                    layout_obj_origin = ImVec2(layout_obj_work[static_cast<std::size_t>(layout_obj_drag)].x,
                                               layout_obj_work[static_cast<std::size_t>(layout_obj_drag)].y);
                }
            }
            if (zone_drag == ZoneDrag::None && drag_id == 0 && layout_obj_drag < 0) {
                zone_selected = hit_zone(io.MousePos);
                if (zone_selected >= 0) {
                    zone_drag = ZoneDrag::Move;
                    if (io.MouseClickedCount[ImGuiMouseButton_Left] == 2) begin_zone_edit(zone_selected);
                }
            }
            if (zone_drag != ZoneDrag::None) {
                zone_work = snap.settings.stage_zones;
                zone_drag_start = zone_work[static_cast<std::size_t>(zone_selected)];
            }
        }
        if (interactive && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
            drag_moved = true;
            if (layout_obj_drag >= 0) {
                if (!layout_locked && static_cast<std::size_t>(layout_obj_drag) < layout_obj_work.size()) {
                    core::LayoutObject& o = layout_obj_work[static_cast<std::size_t>(layout_obj_drag)];
                    o.x = std::clamp(layout_obj_origin.x + (io.MousePos.x - marquee_start.x) / size.x, -core::kLayoutObjectLimit, core::kLayoutObjectLimit);
                    o.y = std::clamp(layout_obj_origin.y + (io.MousePos.y - marquee_start.y) / size.y, -core::kLayoutObjectLimit, core::kLayoutObjectLimit);
                }
            } else if (zone_drag != ZoneDrag::None) {
                // Desde la zona inicial y el desplazamiento total: los bordes del lienzo no acumulan deriva.
                const auto clampf = [](float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); };
                const core::StageZone& s0 = zone_drag_start;
                const float dx = (io.MousePos.x - marquee_start.x) / size.x;
                const float dy = (io.MousePos.y - marquee_start.y) / size.y;
                float left = s0.x, top = s0.y, right = s0.x + s0.w, bottom = s0.y + s0.h;
                const bool move_left = zone_drag == ZoneDrag::TopLeft || zone_drag == ZoneDrag::BottomLeft;
                const bool move_top = zone_drag == ZoneDrag::TopLeft || zone_drag == ZoneDrag::TopRight;
                if (zone_drag == ZoneDrag::Move) {
                    left = clampf(s0.x + dx, 0.0f, 1.0f - s0.w);
                    top = clampf(s0.y + dy, 0.0f, 1.0f - s0.h);
                    right = left + s0.w;
                    bottom = top + s0.h;
                } else {
                    if (move_left) {
                        left = clampf(left + dx, 0.0f, right - kMinZone);
                    } else {
                        right = clampf(right + dx, left + kMinZone, 1.0f);
                    }
                    if (move_top) {
                        top = clampf(top + dy, 0.0f, bottom - kMinZone);
                    } else {
                        bottom = clampf(bottom + dy, top + kMinZone, 1.0f);
                    }
                }
                core::StageZone& z = zone_work[static_cast<std::size_t>(zone_selected)];
                z.x = left;
                z.y = top;
                z.w = right - left;
                z.h = bottom - top;
            } else if (drag_id && !layout_locked) {
                // Mover el nodo; si está seleccionado, mover toda la selección.
                const bool snapping = layout_snap_on != (io.KeyCtrl || io.KeyShift); // Ctrl/Mayús invierten el ajuste
                auto move = [&](uint32_t fixture) {
                    ImVec2& p = layout_pos[fixture];
                    ImVec2& raw = layout_drag_raw.try_emplace(fixture, p).first->second;
                    raw.x += io.MouseDelta.x / size.x; // plano libre: sin topes en 0..1
                    raw.y += io.MouseDelta.y / size.y;
                    p = raw;
                    if (snapping) { // la rejilla se mide en px del lienzo al 100 %: independiente del zoom
                        p.x = core::layout_snap(raw.x, layout_snap_units * kLayoutPxPerUnit / view.x);
                        p.y = core::layout_snap(raw.y, layout_snap_units * kLayoutPxPerUnit / view.y);
                    }
                };
                for (const uint32_t fixture : drag_fixtures(drag_id, is_selected(drag_id))) move(fixture);
            } else {
                marquee = true;
            }
        }
        if (interactive && ImGui::IsItemDeactivated()) {
            if (layout_obj_drag >= 0) {
                finish_layout_object_click(layout_obj_drag);
            } else if (zone_drag != ZoneDrag::None) {
                if (drag_moved) commit_zones(zone_work);
            } else if (!drag_moved) {
                if (drag_id) {
                    select(drag_id); // respeta Ctrl para multiselección
                } else if (!snap.selection.empty()) {
                    apply_selection({}, "Deseleccionar");
                }
            } else if (drag_id && !layout_locked) {
                // Guardar posiciones en el show.
                std::vector<core::LayoutPoint> moved;
                for (const uint32_t fixture : drag_fixtures(drag_id, is_selected(drag_id))) {
                    moved.push_back({fixture, layout_pos[fixture].x, layout_pos[fixture].y});
                }
                store_layout_positions(moved);
            } else if (marquee) {
                const ImVec2 a(std::min(marquee_start.x, io.MousePos.x), std::min(marquee_start.y, io.MousePos.y));
                const ImVec2 b(std::max(marquee_start.x, io.MousePos.x), std::max(marquee_start.y, io.MousePos.y));
                std::vector<uint32_t> ids = io.KeyCtrl ? snap.selection : std::vector<uint32_t>{};
                for (const FixtureView* fp : shown) {
                    const FixtureView& f = *fp;
                    const ImVec2 c = screen(f.id);
                    if (!(c.x >= a.x && c.x <= b.x && c.y >= a.y && c.y <= b.y)) continue;
                    for (const uint32_t t : fixture_targets(f.id)) { // el aparato entero: Master y celdas
                        if (std::find(ids.begin(), ids.end(), t) == ids.end()) ids.push_back(t);
                    }
                }
                apply_selection_exact(ids, "Selección por caja");
            }
            drag_id = 0;
            layout_drag_raw.clear();
            marquee = false;
            zone_drag = ZoneDrag::None;
            layout_obj_drag = -1;
        }
        if (!layout_locked && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            if (const uint32_t node = hit(io.MousePos)) {
                fixture_menu = core::target_fixture(node);
                ImGui::OpenPopup("fixture_color_menu");
            }
        }
        if (!layout_locked && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hit(io.MousePos) == 0) {
            if (const int o = hit_object(io.MousePos); o >= 0) {
                layout_obj_menu = o;
                layout_obj_selected = o;
                ImGui::OpenPopup("layout_obj_menu");
            }
        }
        if (edit_zones && ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hit(io.MousePos) == 0) {
            if (const int z = hit_zone(io.MousePos); z >= 0) {
                zone_selected = z;
                zone_menu = z;
                ImGui::OpenPopup("zone_menu");
            }
        }
        if (zone_selected >= 0 && zone_drag == ZoneDrag::None && ImGui::IsWindowFocused() && !io.WantTextInput &&
            ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            clear_key_hold.cancel(); // Supr borra la zona: no es un CLEAR del programador
            delete_zone(zone_selected);
        }
        // Cursor: flechas de redimensionado sobre los tiradores y de mover sobre la zona.
        if (edit_zones && (ImGui::IsItemHovered() || zone_drag != ZoneDrag::None)) {
            const ZoneDrag over = zone_drag != ZoneDrag::None ? zone_drag : hit_handle(io.MousePos);
            if (over == ZoneDrag::TopLeft || over == ZoneDrag::BottomRight) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
            } else if (over == ZoneDrag::TopRight || over == ZoneDrag::BottomLeft) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
            } else if (over == ZoneDrag::Move || (over == ZoneDrag::None && hit(io.MousePos) == 0 && hit_zone(io.MousePos) >= 0)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            }
        }
        if (!layout_locked && (drag_id != 0 || (ImGui::IsItemHovered() && hit(io.MousePos) != 0))) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }

        // Escenario: fondo, rejilla y línea de proscenio.
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 end(origin.x + size.x, origin.y + size.y);
        // Fondo y rejilla cubren todo el panel visible (también con zoom < 100 %); el paso escala con el zoom y las
        // líneas quedan ancladas al origen del lienzo.
        const ImVec2 vis_min = ImGui::GetWindowPos();
        const ImVec2 vis_max(vis_min.x + ImGui::GetWindowSize().x, vis_min.y + ImGui::GetWindowSize().y);
        dl->AddRectFilled(vis_min, vis_max, ImGui::GetColorU32(ImGuiCol_MenuBarBg));
        float grid = layout_snap_units * kLayoutPxPerUnit * zoom; // mismo paso que el Snap; se espacia si queda demasiado denso
        while (grid < 8.0f) grid *= 2.0f;
        const ImU32 grid_color = layout_snap_on ? IM_COL32(44, 50, 60, 255) : IM_COL32(30, 34, 40, 255);
        for (float x = origin.x - std::ceil((origin.x - vis_min.x) / grid) * grid; x < vis_max.x; x += grid) {
            dl->AddLine(ImVec2(x, vis_min.y), ImVec2(x, vis_max.y), grid_color);
        }
        for (float y = origin.y - std::ceil((origin.y - vis_min.y) / grid) * grid; y < vis_max.y; y += grid) {
            dl->AddLine(ImVec2(vis_min.x, y), ImVec2(vis_max.x, y), grid_color);
        }
        // Referencias de escenario configurables por el usuario (zonas con etiqueta y color).
        if (show_zones) {
            const auto& zones = zone_drag != ZoneDrag::None ? zone_work : snap.settings.stage_zones;
            for (std::size_t i = 0; i < zones.size(); ++i) {
                const auto& z = zones[i];
                const ImVec2 a = zone_min(z), b = zone_max(z);
                const ImVec4 c = rgba_to_vec(z.color);
                const bool selected = static_cast<int>(i) == zone_selected;
                dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * 0.2f)), 4.0f);
                dl->AddRect(a, b, ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, selected ? 1.0f : c.w)), 4.0f, 0, selected ? 2.5f : 1.0f);
                dl->AddText(ImVec2(a.x + 6, a.y + 4), ImGui::GetColorU32(shade(c, 1.3f)), z.label.c_str());
                if (!selected) continue;
                for (const auto& [p, kind] : corners(z)) {
                    dl->AddRectFilled(ImVec2(p.x - kHandle, p.y - kHandle), ImVec2(p.x + kHandle, p.y + kHandle), IM_COL32(235, 235, 240, 255), 2.0f);
                    dl->AddRect(ImVec2(p.x - kHandle, p.y - kHandle), ImVec2(p.x + kHandle, p.y + kHandle), ImGui::GetColorU32(kAccent), 2.0f);
                }
            }
        }
        // Objetos del layout: rectángulos escénicos, etiquetas y botones de show (bajo los nodos de las luminarias).
        {
            const auto& objects = layout_obj_drag >= 0 && drag_moved ? layout_obj_work : layout.objects;
            for (std::size_t i = 0; i < objects.size(); ++i) {
                const core::LayoutObject& o = objects[i];
                const auto [a, b] = object_bounds(o);
                const ImVec4 c = rgba_to_vec(o.color);
                const bool selected = !layout_locked && static_cast<int>(i) == layout_obj_selected;
                const ImVec2 ts = text_size(o.text.c_str());
                const ImVec2 mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
                switch (o.kind) {
                case core::LayoutObjectKind::Rect:
                    dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * 0.18f)), 4.0f);
                    dl->AddRect(a, b, ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, selected ? 1.0f : c.w)), 4.0f, 0, selected ? 2.5f : 1.5f);
                    if (!o.text.empty()) dl->AddText(font, font_size, ImVec2(a.x + 6.0f, a.y + 4.0f), ImGui::GetColorU32(shade(c, 1.3f)), o.text.c_str());
                    break;
                case core::LayoutObjectKind::Label:
                    if (selected) dl->AddRect(a, b, ImGui::GetColorU32(kAccent), 3.0f);
                    dl->AddText(font, font_size, ImVec2(mid.x - ts.x * 0.5f, mid.y - ts.y * 0.5f), ImGui::GetColorU32(shade(c, 1.2f)), o.text.c_str());
                    break;
                case core::LayoutObjectKind::GroupButton:
                case core::LayoutObjectKind::PresetButton: {
                    bool active = false;
                    if (o.kind == core::LayoutObjectKind::GroupButton) {
                        active = !o.fixtures.empty() && std::all_of(o.fixtures.begin(), o.fixtures.end(), [&](uint32_t f) {
                            return std::find(snap.selection.begin(), snap.selection.end(), f) != snap.selection.end();
                        });
                    }
                    const bool over = ImGui::IsItemHovered() && io.MousePos.x >= a.x && io.MousePos.x <= b.x && io.MousePos.y >= a.y && io.MousePos.y <= b.y;
                    const ImVec4 fill = active ? shade(c, 1.0f) : shade(c, over ? 0.55f : 0.38f);
                    dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(fill.x, fill.y, fill.z, 0.95f)), 6.0f);
                    dl->AddRect(a, b, ImGui::GetColorU32(selected || active ? ImVec4(1, 1, 1, 0.9f) : ImVec4(c.x, c.y, c.z, 0.9f)), 6.0f, 0, selected ? 2.5f : 1.5f);
                    const std::string caption = o.text.empty() ? (o.kind == core::LayoutObjectKind::PresetButton ? "Preset " + std::to_string(o.preset_id) : std::string("Grupo")) : o.text;
                    const ImVec2 cs = text_size(caption.c_str());
                    dl->AddText(font, font_size, ImVec2(mid.x - cs.x * 0.5f, mid.y - cs.y * 0.5f),
                                is_bright(fill) ? IM_COL32(15, 15, 15, 255) : IM_COL32(245, 245, 245, 255), caption.c_str());
                    break;
                }
                }
            }
        }
        if (marquee) {
            const ImVec2 m = io.MousePos;
            dl->AddRectFilled(marquee_start, m, ImGui::GetColorU32(ImVec4(0.96f, 0.72f, 0.24f, 0.12f)));
            dl->AddRect(marquee_start, m, ImGui::GetColorU32(kAccent));
        }

        // LOD de etiquetas: cada nodo dispone del ancho que no pisa a sus vecinos. Dos etiquetas centradas en la misma
        // franja comparten la distancia horizontal entre nodos; un nodo dentro de la franja de etiquetas de otro la limita
        // a lo que queda hasta su borde.
        const float line_h = text_size("0").y;
        const float label_top = radius + 4.0f; // la etiqueta empieza bajo el aro (más el anillo de color, si lo hay)
        const float label_gap = font_size * 0.5f;
        layout_label_room.assign(shown.size(), FLT_MAX);
        for (std::size_t i = 0; i < shown.size(); ++i) {
            const ImVec2 a = screen(shown[i]->id);
            for (std::size_t j = i + 1; j < shown.size(); ++j) {
                const ImVec2 b = screen(shown[j]->id);
                const float dx = std::fabs(b.x - a.x), dy = b.y - a.y;
                if (std::fabs(dy) < line_h * 2.0f) {
                    const float room = dx - label_gap;
                    layout_label_room[i] = std::min(layout_label_room[i], room);
                    layout_label_room[j] = std::min(layout_label_room[j], room);
                }
                // Nodo de abajo dentro de las etiquetas del de arriba: solo hasta su borde.
                if (std::fabs(dy) >= radius && std::fabs(dy) < label_top + line_h * 2.0f + radius) {
                    float& room = layout_label_room[dy > 0.0f ? i : j];
                    room = std::min(room, 2.0f * std::max(0.0f, dx - radius) - label_gap);
                }
            }
        }
        // Fin del tramo de `text` que, seguido de "...", cabe en `max_w` (sin reservar memoria; respeta UTF-8).
        const float dots_w = text_size("...").x;
        const auto elide_end = [&](const char* text, const char* end, float max_w) {
            while (end > text) {
                do --end;
                while (end > text && (static_cast<unsigned char>(*end) & 0xC0) == 0x80);
                if (font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text, end).x + dots_w <= max_w) break;
            }
            return end;
        };

        const uint32_t hovered = ImGui::IsItemHovered() ? hit(io.MousePos) : 0;
        const uint32_t hovered_fixture = core::target_fixture(hovered);
        for (std::size_t fi = 0; fi < shown.size(); ++fi) {
            const FixtureView& f = *shown[fi];
            const ImVec2 c = screen(f.id);
            if (f.cell_count > 0) { // aparato multizona: bloque contenedor con sus celdas dentro
                const NodeGeom g = geom_of(f);
                const ImVec2 a(c.x - g.half.x, c.y - g.half.y), b(c.x + g.half.x, c.y + g.half.y);
                const float master = f.master_dimmer >= 0.0f ? f.master_dimmer : 1.0f; // el Master Dimmer escala a todas
                float ring = 0.0f;
                if (f.layout_color != 0) {
                    ring = 4.0f * node_scale;
                    dl->AddRect(ImVec2(a.x - ring, a.y - ring), ImVec2(b.x + ring, b.y + ring), ImGui::GetColorU32(rgba_to_vec(f.layout_color)), 8.0f, 0, 3.0f * node_scale);
                }
                dl->AddRectFilled(a, b, IM_COL32(28, 30, 36, 255), 6.0f);
                for (int k = 1; k <= f.cell_count; ++k) {
                    const CellView& cell = f.cells[static_cast<std::size_t>(k - 1)];
                    const auto [ca, cb] = cell_rect(c, g, k);
                    const float level = (cell.dimmer >= 0.0f ? cell.dimmer : 1.0f) * master;
                    float r = 1.0f, gr = 0.85f, bl = 0.6f; // celda de dimmer: blanco cálido
                    if (cell.has_rgb()) {
                        const float w = std::max(cell.white, 0.0f);
                        r = std::min(1.0f, cell.red + w);
                        gr = std::min(1.0f, cell.green + w);
                        bl = std::min(1.0f, cell.blue + w);
                    }
                    dl->AddRectFilled(ca, cb, ImGui::GetColorU32(ImVec4(r * level, gr * level, bl * level, 1.0f)), 3.0f);
                    const bool cell_hover = hovered != 0 && hovered == core::target_id(f.id, static_cast<uint32_t>(k));
                    dl->AddRect(ca, cb, cell.selected ? ImGui::GetColorU32(kAccent) : cell_hover ? IM_COL32(200, 200, 210, 255) : IM_COL32(60, 64, 72, 255),
                                3.0f, 0, cell.selected ? 2.5f : 1.0f);
                }
                dl->AddRect(a, b, f.master_selected ? ImGui::GetColorU32(kAccent) : f.id == hovered_fixture && hovered == f.id ? IM_COL32(200, 200, 210, 255) : IM_COL32(90, 95, 105, 255),
                            6.0f, 0, (f.master_selected ? 3.5f : 1.5f) * node_scale);
                if (f.blind_mask) dl->AddRect(ImVec2(a.x - ring - 4.0f, a.y - ring - 4.0f), ImVec2(b.x + ring + 4.0f, b.y + ring + 4.0f), ImGui::GetColorU32(kBlind), 8.0f, 0, 1.5f * node_scale);
                if (f.ghost && snap.preview_cue) {
                    const ImVec4 gl = ghost_light(f);
                    const float gglow = std::max({gl.x, gl.y, gl.z});
                    const float pad = ring + 9.0f * node_scale;
                    dl->AddRect(ImVec2(a.x - pad, a.y - pad), ImVec2(b.x + pad, b.y + pad),
                                gglow > 0.02f ? ImGui::GetColorU32(ImVec4(gl.x, gl.y, gl.z, 0.95f)) : IM_COL32(110, 114, 122, 150), 8.0f, 0, 4.0f * node_scale);
                }
                char id_text[24];
                std::snprintf(id_text, sizeof(id_text), "%u", f.id);
                dl->AddText(font, font_size, ImVec2(a.x + 3.0f, a.y - text_size(id_text).y - 2.0f), IM_COL32(235, 235, 240, 255), id_text);
                const float room = layout_label_room[fi];
                const float name_w = text_size(f.name.c_str()).x;
                if (name_w <= std::max(room, g.half.x * 2.0f)) {
                    dl->AddText(font, font_size, ImVec2(c.x - name_w * 0.5f, b.y + ring + 3.0f), IM_COL32(200, 202, 208, 255), f.name.c_str());
                }
                continue;
            }
            // Brillo y color reales del escenario (no el programador en Blind).
            const float level = f.stage_dimmer >= 0.0f ? f.stage_dimmer : 1.0f;
            float r = 1.0f, g = 0.85f, b = 0.6f; // dimmer convencional: blanco cálido
            if (f.has_rgb) {
                const float w = std::max(f.stage_white, 0.0f);
                r = std::min(1.0f, f.stage_red + w);
                g = std::min(1.0f, f.stage_green + w);
                b = std::min(1.0f, f.stage_blue + w);
            }
            const ImVec4 light(r * level, g * level, b * level, 1.0f);
            const float glow = std::max({light.x, light.y, light.z});
            if (glow > 0.02f) dl->AddCircleFilled(c, radius * 1.7f, ImGui::GetColorU32(ImVec4(light.x, light.y, light.z, 0.25f * glow)), 32);
            dl->AddCircleFilled(c, radius, IM_COL32(28, 30, 36, 255), 32);
            dl->AddCircleFilled(c, radius - 3.0f, ImGui::GetColorU32(light), 32);
            const ImU32 border = f.selected ? ImGui::GetColorU32(kAccent)
                                 : f.id == hovered_fixture ? IM_COL32(200, 200, 210, 255)
                                                           : IM_COL32(90, 95, 105, 255);
            dl->AddCircle(c, radius, border, 32, (f.selected ? 3.5f : 1.5f) * node_scale);
            // Color identificador: anillo exterior (independiente de la salida DMX).
            float ring = radius;
            if (f.layout_color != 0) {
                ring += 5.0f * node_scale;
                dl->AddCircle(c, ring, ImGui::GetColorU32(rgba_to_vec(f.layout_color)), 32, 3.5f * node_scale);
            }
            if (f.blind_mask) dl->AddCircle(c, ring + 5.0f * node_scale, ImGui::GetColorU32(kBlind), 32, 1.5f * node_scale);
            if (f.ghost && snap.preview_cue) {
                // Anillo fantasma: color e intensidad de la escena previsualizada; el núcleo sigue mostrando el escenario real.
                const ImVec4 gl = ghost_light(f);
                const float gglow = std::max({gl.x, gl.y, gl.z});
                const ImU32 gcol = gglow > 0.02f ? ImGui::GetColorU32(ImVec4(gl.x, gl.y, gl.z, 0.95f)) : IM_COL32(110, 114, 122, 150);
                dl->AddCircle(c, ring + 10.0f * node_scale, gcol, 32, 4.0f * node_scale);
            }

            // ID dentro del aro; con nodos chicos la letra se reduce para no salirse.
            char id_text[16];
            std::snprintf(id_text, sizeof(id_text), "%u", f.id);
            const float id_w = text_size(id_text).x;
            const float id_font = font_size * std::min(1.0f, (radius - 3.0f) * 1.8f / std::max(id_w, 1.0f));
            const ImVec2 id_size = font->CalcTextSizeA(id_font, FLT_MAX, 0.0f, id_text);
            const float luminance = 0.3f * light.x + 0.59f * light.y + 0.11f * light.z;
            dl->AddText(font, id_font, ImVec2(c.x - id_size.x * 0.5f, c.y - id_size.y * 0.5f),
                        luminance > 0.55f ? IM_COL32(10, 10, 10, 255) : IM_COL32(235, 235, 240, 255), id_text);
            // Nombre completo si cabe; si no, recortado con "..."; sin sitio ni para eso, LOD reducido: solo ID (en el
            // aro) e intensidad. El nombre completo sigue en el tooltip.
            const float room = layout_label_room[fi];
            float text_y = c.y + ring + 4.0f;
            const char* name = f.name.c_str();
            const char* name_end = name + f.name.size();
            const float name_w = text_size(name).x;
            // LOD 2 (< 35 px): sin nombre. LOD 1 (35..59 px): nombre con elipsis. Normal (>= 60 px): nombre completo.
            constexpr float kLodCompact = 35.0f, kLodFull = 60.0f;
            if (room < kLodCompact) {
                // solo ID en el aro e intensidad centrada debajo
            } else if (name_w <= room && (room >= kLodFull || name_w <= kLodFull)) {
                dl->AddText(font, font_size, ImVec2(c.x - name_w * 0.5f, text_y), IM_COL32(200, 202, 208, 255), name, name_end);
                text_y += line_h;
            } else if (const char* cut = elide_end(name, name_end, room); cut - name >= 3) {
                const float cut_w = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, name, cut).x;
                const float x = c.x - (cut_w + dots_w) * 0.5f;
                dl->AddText(font, font_size, ImVec2(x, text_y), IM_COL32(200, 202, 208, 255), name, cut);
                dl->AddText(font, font_size, ImVec2(x + cut_w, text_y), IM_COL32(200, 202, 208, 255), "...");
                text_y += line_h;
            }
            // Intensidad real debajo del nombre (dimmer o, sin dimmer, el canal de color más alto).
            const float intensity = f.stage_dimmer >= 0.0f ? f.stage_dimmer : (f.has_rgb ? std::max({r, g, b}) : -1.0f);
            if (intensity >= 0.0f) {
                char pct[16];
                std::snprintf(pct, sizeof(pct), "%.0f%%", static_cast<double>(intensity * 100.0f));
                const float pct_w = text_size(pct).x;
                dl->AddText(font, font_size, ImVec2(c.x - pct_w * 0.5f, text_y), ImGui::GetColorU32(kDim), pct);
            }
        }
        if (hovered && drag_id == 0) {
            for (const auto& f : snap.fixtures) {
                if (f.id != hovered_fixture) continue;
                ImGui::BeginTooltip();
                const uint32_t cell_index = core::target_instance(hovered);
                if (cell_index > 0 && cell_index <= f.cells.size()) { // celda de un aparato multizona
                    const CellView& cell = f.cells[cell_index - 1u];
                    ImGui::Text("%u.%u · %s", f.id, cell_index, f.name.c_str());
                    if (cell.dimmer >= 0.0f) ImGui::Text("Dimmer %.0f%%", static_cast<double>(cell.dimmer * 100.0f));
                    if (cell.has_rgb()) {
                        ImGui::Text("RGB %.0f / %.0f / %.0f%%", static_cast<double>(cell.red * 100.0f), static_cast<double>(cell.green * 100.0f),
                                    static_cast<double>(cell.blue * 100.0f));
                    }
                    text_wrapped_colored(kDim, "Clic: esta celda · borde del bloque: el aparato entero");
                    ImGui::EndTooltip();
                    continue;
                }
                ImGui::Text("%u · %s", f.id, f.name.c_str());
                ImGui::TextColored(kDim, "%s · U%u.%u", f.model.c_str(), f.universe + 1u, f.address + 1u);
                if (f.cell_count > 0) ImGui::TextColored(kDim, "%d celdas (1.1 a 1.%d)", f.cell_count, f.cell_count);
                if (f.stage_dimmer >= 0.0f) ImGui::Text("Dimmer %.0f%%", static_cast<double>(f.stage_dimmer * 100.0f));
                if (f.has_rgb) {
                    ImGui::Text("RGB %.0f / %.0f / %.0f%%", static_cast<double>(f.stage_red * 100.0f),
                                static_cast<double>(f.stage_green * 100.0f), static_cast<double>(f.stage_blue * 100.0f));
                }
                ImGui::EndTooltip();
            }
        }

        if (ImGui::BeginPopup("zone_menu")) {
            const auto& zones = snap.settings.stage_zones;
            if (zone_menu >= 0 && zone_menu < static_cast<int>(zones.size())) {
                ImGui::TextDisabled("Zona: %s", zones[static_cast<std::size_t>(zone_menu)].label.c_str());
                if (ImGui::MenuItem("Editar Zona...")) begin_zone_edit(zone_menu);
                if (ImGui::MenuItem("Eliminar Zona", "Supr")) delete_zone(zone_menu);
            }
            ImGui::EndPopup();
        }
        if (ImGui::BeginPopup("layout_obj_menu")) {
            draw_layout_object_menu();
            ImGui::EndPopup();
        }
        if (ImGui::BeginPopup("fixture_color_menu")) {
            // Sobre un nodo seleccionado se colorea toda la selección.
            std::vector<uint32_t> ids;
            if (is_selected(fixture_menu)) {
                for (const uint32_t t : snap.selection) {
                    if (std::find(ids.begin(), ids.end(), core::target_fixture(t)) == ids.end()) ids.push_back(core::target_fixture(t));
                }
            } else {
                ids.push_back(fixture_menu);
            }
            const auto f = std::find_if(snap.fixtures.begin(), snap.fixtures.end(), [&](const FixtureView& v) { return v.id == fixture_menu; });
            fixture_color_menu(ids, f != snap.fixtures.end() ? f->layout_color : 0);
            ImGui::EndPopup();
        }
        // La cámara (zoom y desplazamiento) se guarda en el layout para recuperarla al volver; no cuenta como cambio del show.
        if (layout_camera_loaded == layout.id && layout_pan_valid && view.x > 1.0f && view.y > 1.0f) {
            const float px = layout_pan.x / view.x, py = layout_pan.y / view.y;
            if (!layout.camera_set || std::fabs(layout.zoom - layout_zoom) > 1e-3f || std::fabs(layout.pan_x - px) > 1e-4f ||
                std::fabs(layout.pan_y - py) > 1e-4f) {
                const float zoom_now = layout_zoom;
                edit_current_layout(
                    [&](core::LayoutView& v) {
                        v.camera_set = true;
                        v.zoom = zoom_now;
                        v.pan_x = px;
                        v.pan_y = py;
                    },
                    false);
            }
        }
        if (snap.preview_cue) {
            char text[160];
            std::snprintf(text, sizeof(text), "%s: Cue %s%s%s", term(Term::PreviewPill), format_cue(snap.preview_cue).c_str(), snap.preview_name.empty() ? "" : " - ",
                          snap.preview_name.c_str());
            const ImVec2 ts = ImGui::CalcTextSize(text);
            const ImVec2 a(win.x + 10.0f, win.y + 10.0f);
            ImDrawList* pdl = ImGui::GetWindowDrawList();
            pdl->AddRectFilled(a, ImVec2(a.x + ts.x + 20.0f, a.y + ts.y + 10.0f), IM_COL32(8, 145, 178, 235), 12.0f);
            pdl->AddText(ImVec2(a.x + 10.0f, a.y + 5.0f), IM_COL32(255, 255, 255, 255), text);
        }
        ImGui::EndChild();
    }

    // --------------------------------------------------------------- Pools (estilo consola profesional)

    struct PoolCell {
        std::string name;
        uint32_t color = 0; // 0xRRGGBBAA; 0: sin color
        bool active = false;
        bool locked = false; // ocupada por otro tipo: se dibuja apagada y no responde
        std::string tooltip;
    };

    // Controles de paginación `[ < ] Pág X / Y [ > ]` + tamaño de página. Devuelve true si cambió la página visible.
    bool draw_pager(const char* id, core::PoolPager& pager, uint32_t max_slot) {
        ImGui::PushID(id);
        const uint32_t before = pager.page * 1000 + pager.page_size;
        pager.clamp(max_slot);
        ImGui::BeginDisabled(pager.page <= 1);
        if (ImGui::SmallButton("<<")) pager.page = std::max<uint32_t>(1, pager.page > 10 ? pager.page - 10 : 1);
        ImGui::SameLine();
        if (ImGui::SmallButton("<")) pager.prev();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Text("Pág %u / %u", pager.page, pager.page_count(max_slot));
        ImGui::SetItemTooltip("Celdas %u - %u", pager.first_slot(), pager.last_slot());
        ImGui::SameLine();
        ImGui::BeginDisabled(pager.page >= pager.page_count(max_slot));
        if (ImGui::SmallButton(">")) pager.next(max_slot);
        ImGui::SameLine();
        if (ImGui::SmallButton(">>")) pager.page = std::min(pager.page + 10, pager.page_count(max_slot));
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(em(64.0f));
        const uint32_t first = pager.first_slot();
        if (ImGui::BeginCombo("##page_size", (std::to_string(pager.page_size) + " por pág.").c_str())) {
            for (const uint32_t size : {16u, 24u, 32u, 48u, 64u}) {
                if (ImGui::Selectable((std::to_string(size) + " por pág.").c_str(), pager.page_size == size)) {
                    pager.page_size = size;
                    pager.go_to_slot(first, max_slot); // conserva a la vista la primera celda
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        pager.clamp(max_slot);
        return before != pager.page * 1000 + pager.page_size;
    }

    // Rejilla de celdas cuadradas reutilizable (Grupos, Presets). `cell_at(index)` devuelve la celda asignada o nullopt si
    // está vacía; se dibujan los índices first..first+count-1 (una página de un `core::PoolPager`). Clic en una asignada -> on_click(index); clic derecho ->
    // on_menu(index, assigned) dentro del popup de la celda. Las vacías se dibujan con borde punteado.
    template <typename CellAt, typename OnClick, typename OnMenu>
    void render_pool_grid(const char* id, std::size_t first, std::size_t count, float cell_size, CellAt&& cell_at, OnClick&& on_click,
                          OnMenu&& on_menu) {
        ImGui::PushID(id);
        const float spacing = 6.0f;
        float used = 0.0f;
        for (std::size_t index = first; index < first + count; ++index) {
            flow_next(index - first, cell_size, spacing, used);
            const std::optional<PoolCell> cell = cell_at(static_cast<uint32_t>(index));
            ImGui::PushID(static_cast<int>(index));
            const ImVec2 min = ImGui::GetCursorScreenPos();
            const ImVec2 max(min.x + cell_size, min.y + cell_size);
            ImGui::InvisibleButton("##cell", ImVec2(cell_size, cell_size));
            const bool hovered = ImGui::IsItemHovered();
            const bool usable = cell && !cell->locked;
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && usable) on_click(static_cast<uint32_t>(index));
            if (cell && !cell->tooltip.empty()) ImGui::SetItemTooltip("%s", cell->tooltip.c_str());
            if (!cell) ImGui::SetItemTooltip("Libre · clic derecho: guardar aquí");

            ImDrawList* dl = ImGui::GetWindowDrawList();
            char number[24];
            std::snprintf(number, sizeof(number), "%zu", index);
            if (cell) {
                const bool colored = cell->color != 0;
                const ImVec4 tint = colored ? rgba_to_vec(cell->color) : ImVec4(0.30f, 0.32f, 0.36f, 1.0f);
                dl->AddRectFilled(min, max, ImGui::GetColorU32(cell->locked ? ImVec4(0.09f, 0.10f, 0.12f, 1.0f)
                                                                : hovered ? ImVec4(0.20f, 0.22f, 0.27f, 1.0f) : ImVec4(0.14f, 0.16f, 0.20f, 1.0f)), 4.0f);
                // Barra inferior con el color asignado (más alta si está activa).
                const float bar = cell->active ? 10.0f : 6.0f;
                dl->AddRectFilled(ImVec2(min.x + 3, max.y - bar - 3), ImVec2(max.x - 3, max.y - 3),
                                  ImGui::GetColorU32(ImVec4(tint.x, tint.y, tint.z, 1.0f)), 2.0f);
                dl->AddRect(min, max, cell->active ? IM_COL32(255, 255, 255, 235) : ImGui::GetColorU32(ImVec4(tint.x, tint.y, tint.z, 0.55f)),
                            4.0f, 0, cell->active ? 2.5f : 1.0f);
                dl->AddText(ImVec2(min.x + 5, min.y + 3), ImGui::GetColorU32(kDim), number);
                // Nombre centrado en el área sobre la barra, recortado a la celda.
                const float text_w = cell_size - 8.0f;
                const ImVec2 size = ImGui::CalcTextSize(cell->name.c_str(), nullptr, false, text_w);
                const float area_top = min.y + ImGui::GetTextLineHeight() + 4.0f;
                const float area_bottom = max.y - 14.0f;
                const ImVec2 pos(min.x + 4.0f + std::max(0.0f, (text_w - size.x) * 0.5f),
                                 area_top + std::max(0.0f, (area_bottom - area_top - size.y) * 0.5f));
                dl->PushClipRect(ImVec2(min.x + 2, area_top), ImVec2(max.x - 2, area_bottom), true);
                dl->AddText(nullptr, 0.0f, pos, ImGui::GetColorU32(cell->locked ? kDim : ImGui::GetStyleColorVec4(ImGuiCol_Text)), cell->name.c_str(), nullptr, text_w);
                dl->PopClipRect();
            } else {
                // Libre: fondo apagado y borde punteado.
                dl->AddRectFilled(min, max, ImGui::GetColorU32(hovered ? ImVec4(0.14f, 0.15f, 0.18f, 1.0f) : ImVec4(0.09f, 0.10f, 0.12f, 1.0f)), 4.0f);
                const ImU32 dash = ImGui::GetColorU32(ImVec4(0.40f, 0.42f, 0.48f, 0.8f));
                for (float t = 0.0f; t < cell_size; t += 8.0f) {
                    const float e = std::min(t + 4.0f, cell_size);
                    dl->AddLine(ImVec2(min.x + t, min.y), ImVec2(min.x + e, min.y), dash);
                    dl->AddLine(ImVec2(min.x + t, max.y), ImVec2(min.x + e, max.y), dash);
                    dl->AddLine(ImVec2(min.x, min.y + t), ImVec2(min.x, min.y + e), dash);
                    dl->AddLine(ImVec2(max.x, min.y + t), ImVec2(max.x, min.y + e), dash);
                }
                dl->AddText(ImVec2(min.x + 5, min.y + 3), ImGui::GetColorU32(ImVec4(0.45f, 0.47f, 0.52f, 1.0f)), number);
            }
            if (!cell || !cell->locked) {
                if (ImGui::BeginPopupContextItem("pool_cell")) {
                    on_menu(static_cast<uint32_t>(index), cell.has_value());
                    ImGui::EndPopup();
                }
            }
            ImGui::PopID();
        }
        ImGui::PopID();
    }

    // Menú compacto de color (paleta + libre + sin color). Devuelve el color elegido (0 = sin color).
    [[nodiscard]] std::optional<uint32_t> color_choice_menu(uint32_t current, const char* menu_label = "Cambiar color") {
        std::optional<uint32_t> chosen;
        const float font_scale = ImGui::GetStyle().FontScaleMain;
        ImGui::SetNextWindowSizeConstraints(ImVec2(260.0f * font_scale, 0.0f), ImVec2(360.0f * font_scale, 800.0f));
        // El submenú hereda WindowPadding 0 de la zona de vistas (hijo sin relleno): se fija aquí, antes de abrirse.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * font_scale, 8.0f * font_scale));
        const bool menu_open = ImGui::BeginMenu(menu_label);
        ImGui::PopStyleVar();
        if (!menu_open) return chosen;
        for (std::size_t i = 0; i < std::size(kTheatreColors); ++i) {
            const auto& c = kTheatreColors[i];
            ImGui::PushID(static_cast<int>(i)); // la muestra y la opción comparten texto: IDs propios para que no choquen
            ImGui::ColorButton("##view_col", rgba_to_vec(c.rgba), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoBorder,
                               ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()));
            ImGui::SameLine();
            if (ImGui::MenuItem(c.name, nullptr, current == c.rgba)) chosen = c.rgba;
            ImGui::PopID();
        }
        ImGui::Separator();
        ImVec4 custom = current == 0 ? ImVec4(0.5f, 0.5f, 0.5f, 1.0f) : rgba_to_vec(current);
        ImGui::SetNextItemWidth(100.0f * font_scale);
        if (ImGui::ColorEdit3("##custom_col", &custom.x, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoLabel)) {
            custom.w = 1.0f;
            chosen = vec_to_rgba(custom);
        }
        ImGui::SameLine(0.0f, 8.0f * font_scale);
        ImGui::TextUnformatted("Libre");
        ImGui::SameLine(0.0f, 16.0f * font_scale);
        ImGui::Dummy(ImVec2(10.0f * font_scale, 0.0f)); // empuja el límite derecho de la ventana del menú
        ImGui::Separator();
        if (ImGui::MenuItem("Sin color", nullptr, current == 0)) chosen = 0u;
        ImGui::Dummy(ImVec2(0.0f, 4.0f * font_scale));
        ImGui::EndMenu();
        return chosen;
    }

    static std::string button_target_text(const ExecutorView& e) {
        switch (e.button_target) {
        case core::ButtonTarget::Cuelist: return std::to_string(e.cue_count) + " cue(s)";
        case core::ButtonTarget::Cue: return "-> Cue " + format_cue(e.button_cue);
        case core::ButtonTarget::Macro: return "Macro: " + e.button_macro;
        }
        return {};
    }

    void begin_button_target(const ExecutorView& e) {
        bt_exec = e.exec;
        bt_target = static_cast<int>(e.button_target);
        bt_cue = e.button_cue > 0.0f ? e.button_cue : 1.0f;
        bt_macro = e.button_macro;
        bt_error.clear();
        open_button_target = true;
    }

    void draw_button_target_dialog() {
        if (open_button_target) ImGui::OpenPopup("Destino del botón");
        open_button_target = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Destino del botón", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Botón del Ejecutor %d: ¿qué dispara?", bt_exec);
        ImGui::RadioButton("Cuelist del ejecutor", &bt_target, static_cast<int>(core::ButtonTarget::Cuelist));
        ImGui::RadioButton("Un Cue concreto", &bt_target, static_cast<int>(core::ButtonTarget::Cue));
        if (bt_target == static_cast<int>(core::ButtonTarget::Cue)) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(em(90));
            ImGui::InputFloat("##bt_cue", &bt_cue, 1.0f, 0.1f, "%g");
        }
        ImGui::RadioButton("Macro (línea de comandos)", &bt_target, static_cast<int>(core::ButtonTarget::Macro));
        if (bt_target == static_cast<int>(core::ButtonTarget::Macro)) {
            ImGui::SetNextItemWidth(em(360));
            ImGui::InputTextWithHint("##bt_macro", "p. ej. Group 1 At 100", &bt_macro);
        }
        if (!bt_error.empty()) ImGui::TextColored(kError, "%s", bt_error.c_str());
        if (ImGui::Button("Aceptar", ImVec2(em(120), 0))) {
            const bool ok = engine.with_state([&](Engine::State& st) {
                return st.executors.set_button_target(bt_exec, static_cast<core::ButtonTarget>(bt_target), bt_cue, bt_macro);
            });
            if (ok) {
                engine.mark_dirty();
                invalidate();
                ImGui::CloseCurrentPopup();
            } else {
                bt_error = bt_target == static_cast<int>(core::ButtonTarget::Cue) ? "El número de cue debe ser > 0"
                                                                                  : "El macro no puede estar vacío (máx. 256 caracteres)";
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void begin_pool_rename(std::string command_prefix, const std::string& current) {
        pool_rename_cmd = std::move(command_prefix);
        pool_rename_text = current;
        open_pool_rename = true;
    }

    void draw_pool_rename_dialog() {
        if (open_pool_rename) ImGui::OpenPopup("Renombrar");
        open_pool_rename = false;
        dialog_size_limits(420);
        if (!ImGui::BeginPopupModal("Renombrar", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::TextUnformatted("Nuevo nombre:");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(320);
        const bool enter = ImGui::InputText("##pool_rename", &pool_rename_text, ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::Button("Aceptar", ImVec2(em(120), 0)) || enter) {
            std::string name = pool_rename_text;
            name.erase(0, name.find_first_not_of(' '));
            name.erase(name.find_last_not_of(' ') + 1);
            if (!name.empty() && pool_rename_cmd.rfind("@view ", 0) == 0) {
                const auto index = static_cast<std::size_t>(std::stoul(pool_rename_cmd.substr(6)));
                engine.with_state([&](Engine::State& st) {
                    if (index < st.settings.views.size()) st.settings.views[index].name = name;
                });
                engine.mark_dirty();
                invalidate();
            } else if (!name.empty()) {
                run(pool_rename_cmd + " " + name);
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // --------------------------------------------------------------- Pool de Grupos

    void draw_groups() {
        if (!ImGui::Begin(kGroups, &show_groups)) {
            ImGui::End();
            return;
        }
        const auto& groups = snap.settings.groups;
        if (snap.selection.empty()) {
            ImGui::TextColored(kDim, "Clic: seleccionar el grupo · clic derecho en una celda libre: guardar la selección.");
        } else {
            ImGui::TextColored(kDim, "%zu luminaria(s) seleccionada(s) · clic derecho en una celda libre: guardarlas como grupo.",
                               selected_fixture_count());
        }
        // Paginación sin tope fijo de celdas: cada página es contigua hasta kMaxGroupId.
        draw_pager("groups_pager", groups_pager, core::kMaxGroupId);
        ImGui::Separator();
        const float cell = em(76.0f);
        const auto cell_at = [&](uint32_t id) -> std::optional<PoolCell> {
            const core::FixtureGroup* g = core::find_group(groups, id);
            if (!g) return std::nullopt;
            std::vector<uint32_t> sorted = g->fixtures;
            std::sort(sorted.begin(), sorted.end());
            PoolCell c;
            c.name = g->name;
            c.color = g->color;
            c.active = !snap.selection.empty() && snap.selection.size() == sorted.size() &&
                       std::is_permutation(snap.selection.begin(), snap.selection.end(), sorted.begin());
            c.tooltip = "Grupo " + std::to_string(g->id) + " · " + std::to_string(g->fixtures.size()) + " luminaria(s)";
            return c;
        };
        render_pool_grid(
            "groups", groups_pager.first_slot(), groups_pager.visible(core::kMaxGroupId), cell, cell_at, [&](uint32_t id) { run("Group " + std::to_string(id)); },
            [&](uint32_t id, bool assigned) {
                const std::string n = std::to_string(id);
                if (!assigned) {
                    ImGui::TextDisabled("Grupo %u (libre)", id);
                    if (ImGui::MenuItem("Guardar selección aquí", nullptr, false, !snap.selection.empty())) run("Store Group " + n);
                    return;
                }
                const core::FixtureGroup* g = core::find_group(groups, id);
                ImGui::TextDisabled("Grupo %u · %s", id, g->name.c_str());
                if (ImGui::MenuItem("Seleccionar")) run("Group " + n);
                if (ImGui::MenuItem("Renombrar...")) begin_pool_rename("Label Group " + n, g->name);
                if (const auto color = color_choice_menu(g->color)) run("Color Group " + n + " " + (*color ? core::format_color_hex(*color) : "off"));
                if (ImGui::MenuItem("Actualizar con la selección actual", nullptr, false, !snap.selection.empty())) run("Update Group " + n);
                ImGui::Separator();
                if (ImGui::MenuItem("Borrar grupo...")) confirm_delete("Delete Group " + n, "el Grupo " + n + " '" + g->name + "'");
            });
        ImGui::End();
    }

    // --------------------------------------------------------------- Presets

    void draw_preset_menu_items(const PresetView& p) {
        ImGui::TextDisabled("Preset %u · %s", p.id, p.name.c_str());
        if (ImGui::MenuItem("Aplicar a la selección")) run("Preset " + std::to_string(p.id));
        if (ImGui::MenuItem("Editar Preset (volcar al programador)")) {
            run("Edit Preset " + std::to_string(p.id));
            editing_preset = p.id;
        }
        if (ImGui::MenuItem("Actualizar Preset con el programador", nullptr, false, !snap.programmer.empty())) {
            run("Update Preset " + std::to_string(p.id));
            if (editing_preset == p.id) editing_preset = 0;
        }
        if (ImGui::MenuItem("Renombrar...")) begin_pool_rename("Label Preset " + std::to_string(p.id), p.name);
        if (const auto color = color_choice_menu(p.color_rgba)) {
            run("Color Preset " + std::to_string(p.id) + " " + (*color ? core::format_color_hex(*color) : "off"));
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Eliminar Preset...")) {
            confirm_delete("Delete Preset " + std::to_string(p.id), "el Preset " + std::to_string(p.id) + " '" + p.name + "'");
        }
    }

    // Pool de presets: la celda n es el Preset n (sin tope fijo: se pagina hasta kMaxPresetSlot). Con `filter` solo responden
    // los presets de ese tipo (los demás ocupan la celda pero aparecen apagados) y se graba solo esa familia de atributos.
    static constexpr uint32_t kMaxPresetSlot = 9999;
    void draw_preset_pool(const char* id, core::PoolPager& pager, std::optional<core::PresetType> filter = std::nullopt) {
        draw_pager(id, pager, kMaxPresetSlot);
        ImGui::Separator();
        const auto find = [&](uint32_t slot) {
            return std::find_if(snap.presets.begin(), snap.presets.end(), [&](const auto& p) { return p.id == slot; });
        };
        const auto cell_at = [&](uint32_t slot) -> std::optional<PoolCell> {
            const auto it = find(slot);
            if (it == snap.presets.end()) return std::nullopt;
            PoolCell c;
            c.name = it->name;
            c.color = it->color_rgba != 0 ? it->color_rgba : it->has_color ? vec_to_rgba(ImVec4(it->color[0], it->color[1], it->color[2], 1.0f)) : 0u;
            c.active = slot == editing_preset;
            c.locked = filter && it->type != *filter;
            c.tooltip = std::string(preset_type_label(it->type)) + " · " + std::to_string(it->values) + " valor(es)";
            return c;
        };
        render_pool_grid(
            id, pager.first_slot(), pager.visible(kMaxPresetSlot), em(76.0f), cell_at,
            [&](uint32_t slot) { run("Preset " + std::to_string(slot)); },
            [&](uint32_t slot, bool assigned) {
                if (assigned) {
                    draw_preset_menu_items(*find(slot));
                    return;
                }
                ImGui::TextDisabled("Preset %u (libre)", slot);
                std::string command = "Record Preset " + std::to_string(slot);
                if (filter) command += std::string(" Type ") + std::string(core::preset_type_name(*filter));
                if (ImGui::MenuItem("Grabar el programador aquí", nullptr, false, !snap.programmer.empty())) run(command);
            });
    }

    void draw_typed_pool(const char* title, bool& open, core::PoolPager& pager, core::PresetType type, const char* hint) {
        if (!ImGui::Begin(title, &open)) {
            ImGui::End();
            return;
        }
        ImGui::TextColored(kDim, "%s", hint);
        draw_preset_pool(title, pager, type);
        ImGui::End();
    }

    // Pool de efectos: catálogo de fábrica + efectos de usuario; clic = aplicar a la selección actual.
    struct FxPoolItem {
        std::string label;
        std::optional<core::FxPreset> preset;
        uint32_t custom_id = 0;
    };

    void draw_fx_pool() {
        if (!ImGui::Begin(kPoolFx, &show_pool_fx)) {
            ImGui::End();
            return;
        }
        std::vector<FxPoolItem> items;
        engine.with_state([&](Engine::State& st) {
            for (int p = 0; p < static_cast<int>(core::FxPreset::Custom); ++p) {
                const auto preset = static_cast<core::FxPreset>(p);
                items.push_back({std::string(core::fx_preset_label(preset)), preset, 0});
            }
            for (const auto& def : st.programmer.fx().custom_defs()) items.push_back({def.name, std::nullopt, def.id});
        });
        ImGui::TextColored(kDim, "Clic: aplicar el efecto a la selección · clic derecho: parar (STOMP). Los de usuario se crean en Efectos.");
        draw_pager("fx_pager", fx_pager, static_cast<uint32_t>(std::max<std::size_t>(items.size(), 1)));
        ImGui::Separator();
        const auto cell_at = [&](uint32_t slot) -> std::optional<PoolCell> {
            if (slot > items.size()) return std::nullopt;
            const FxPoolItem& item = items[slot - 1];
            PoolCell c;
            c.name = item.label;
            c.color = item.preset ? 0x4A90D9FFu : 0x9B59B6FFu;
            c.tooltip = item.preset ? "Efecto de fábrica" : "Efecto de usuario";
            return c;
        };
        const auto fire = [&](uint32_t slot) {
            const FxPoolItem& item = items[slot - 1];
            const std::size_t n = item.preset ? engine.apply_fx_preset(*item.preset) : engine.apply_custom_fx(item.custom_id);
            simple_status = n ? item.label + " aplicado a " + std::to_string(n) + " luminaria(s)" : "Selecciona luminarias compatibles con " + item.label;
            simple_status_ok = n != 0;
            invalidate();
        };
        render_pool_grid(
            "fx", fx_pager.first_slot(), fx_pager.visible(static_cast<uint32_t>(std::max<std::size_t>(items.size(), 1))), em(76.0f), cell_at, fire,
            [&](uint32_t slot, bool assigned) {
                if (!assigned) {
                    ImGui::TextDisabled("Celda libre");
                    return;
                }
                ImGui::TextDisabled("%s", items[slot - 1].label.c_str());
                if (ImGui::MenuItem("Aplicar a la selección")) fire(slot);
                if (ImGui::MenuItem("Parar efectos de la selección (STOMP)")) {
                    engine.stomp();
                    invalidate();
                }
            });
        ImGui::End();
    }

    // Pool de macros: clic = encola sus comandos para el ciclo de 40 Hz.
    void begin_macro_edit(uint32_t id) {
        macro_edit_id = id;
        macro_edit_error.clear();
        const auto it = std::find_if(snap.settings.macros.begin(), snap.settings.macros.end(), [&](const auto& m) { return m.id == id; });
        macro_edit_name = it != snap.settings.macros.end() ? it->name : std::string{};
        macro_edit_lines = it != snap.settings.macros.end() ? core::macro_lines_from_text(it->text) : std::vector<core::MacroLine>{};
        if (macro_edit_lines.empty()) macro_edit_lines.push_back({});
        open_macro_edit = true;
    }

    // Primer ID libre del pool del usuario (0 si está lleno).
    [[nodiscard]] uint32_t next_free_macro_id() const {
        for (uint32_t id = 1; id <= core::kMaxMacroId; ++id) {
            if (!core::find_macro(snap.settings.macros, id)) return id;
        }
        return 0;
    }

    // Editor de líneas: un comando por fila con su espera (Delay) opcional, reordenable.
    void draw_macro_edit_dialog() {
        if (open_macro_edit) ImGui::OpenPopup("Editar Macro");
        open_macro_edit = false;
        ImGui::SetNextWindowSizeConstraints(ImVec2(em(560), 0), ImVec2(ImGui::GetMainViewport()->WorkSize.x * 0.95f, ImGui::GetMainViewport()->WorkSize.y * 0.9f));
        if (!ImGui::BeginPopupModal("Editar Macro", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::Text("Macro %u", macro_edit_id);
        ImGui::SetNextItemWidth(em(360));
        ImGui::InputTextWithHint("##macro_name", "Nombre", &macro_edit_name);
        ImGui::TextColored(kDim, "Una línea por comando; «Espera» pausa N segundos antes de la línea siguiente (Delay <s>).");
        if (ImGui::BeginTable("macro_lines", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, em(28));
            ImGui::TableSetupColumn("Comando", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Espera (s)", ImGuiTableColumnFlags_WidthFixed, em(96));
            ImGui::TableSetupColumn("##acciones", ImGuiTableColumnFlags_WidthFixed, em(120));
            ImGui::TableHeadersRow();
            int move_from = -1, move_to = -1, remove = -1;
            for (std::size_t i = 0; i < macro_edit_lines.size(); ++i) {
                core::MacroLine& line = macro_edit_lines[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%zu", i + 1);
                ImGui::TableNextColumn();
                const bool bad = !line.command.empty() && !core::parse_command(line.command).ok;
                if (bad) ImGui::PushStyleColor(ImGuiCol_Text, kError);
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::InputTextWithHint("##cmd", "Fixture 1 Thru 4 At 50", &line.command);
                if (bad) {
                    ImGui::PopStyleColor();
                    ImGui::SetItemTooltip("%s", core::parse_command(line.command).error.c_str());
                }
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputFloat("##delay", &line.delay_after, 0.0f, 0.0f, "%.1f")) line.delay_after = std::clamp(line.delay_after, 0.0f, 3600.0f);
                ImGui::TableNextColumn();
                if (ImGui::SmallButton("^") && i > 0) { move_from = static_cast<int>(i); move_to = static_cast<int>(i) - 1; }
                ImGui::SameLine();
                if (ImGui::SmallButton("v") && i + 1 < macro_edit_lines.size()) { move_from = static_cast<int>(i); move_to = static_cast<int>(i) + 1; }
                ImGui::SameLine();
                if (ImGui::SmallButton("Quitar")) remove = static_cast<int>(i);
                ImGui::PopID();
            }
            ImGui::EndTable();
            if (move_from >= 0) std::swap(macro_edit_lines[static_cast<std::size_t>(move_from)], macro_edit_lines[static_cast<std::size_t>(move_to)]);
            if (remove >= 0 && macro_edit_lines.size() > 1) macro_edit_lines.erase(macro_edit_lines.begin() + remove);
        }
        if (macro_edit_lines.size() < core::kMaxMacroCommands && ImGui::Button("+ Añadir línea")) macro_edit_lines.push_back({});
        text_wrapped_colored(kDim, "Las líneas «Macro n» se ignoran (evitan bucles).");
        if (!macro_edit_error.empty()) ImGui::TextColored(kError, "%s", macro_edit_error.c_str());
        const auto save = [&]() {
            const std::string text = core::macro_text_from_lines(macro_edit_lines);
            const bool ok = engine.with_state([&](Engine::State& st) { return core::store_macro(st.settings.macros, macro_edit_id, macro_edit_name, text); });
            if (!ok) macro_edit_error = "El macro necesita al menos un comando (los que empiezan por Macro se ignoran)";
            else {
                engine.mark_dirty();
                invalidate();
            }
            return ok;
        };
        ImGui::Spacing();
        if (ImGui::Button("Guardar", ImVec2(em(120), 0)) && save()) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if (ImGui::Button("Guardar y ejecutar", ImVec2(em(160), 0)) && save()) {
            run("Macro " + std::to_string(macro_edit_id));
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Vincula un macro (usuario o de fábrica) al botón de un ejecutor: al pulsarlo se dispara "Macro <id>".
    void bind_macro_menu(uint32_t macro_id) {
        if (!ImGui::BeginMenu("Vincular a Ejecutor")) return;
        ImGui::SetNextItemWidth(em(110));
        exec_ref_input("Ejecutor", macro_bind_exec, macro_bind_text);
        if (ImGui::MenuItem("Vincular al botón")) {
            const bool ok = engine.with_state([&](Engine::State& st) {
                return st.executors.set_button_target(macro_bind_exec, core::ButtonTarget::Macro, 0.0f, "Macro " + std::to_string(macro_id));
            });
            if (ok) engine.mark_dirty();
            history.push_back({ok ? "Macro " + std::to_string(macro_id) + " vinculado al botón del Ejecutor " + exec_ref(macro_bind_exec)
                                  : "No se pudo vincular el macro al ejecutor",
                               ok ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
            invalidate();
        }
        ImGui::EndMenu();
    }

    void draw_factory_macros() {
        if (!ImGui::CollapsingHeader("Macros de fábrica")) return;
        text_wrapped_colored(kDim, "Siempre disponibles (no se guardan en el show). Copiar al pool permite editarlas.");
        if (ImGui::BeginTable("factory_macros", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Macro", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Comandos", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("##acciones", ImGuiTableColumnFlags_WidthFixed, em(190));
            for (const core::FactoryMacro& m : core::factory_macros()) {
                ImGui::PushID(static_cast<int>(m.id));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(m.name);
                ImGui::SetItemTooltip("%s", m.description);
                ImGui::TableNextColumn();
                ImGui::TextColored(kDim, "%s", m.text);
                ImGui::TableNextColumn();
                if (ImGui::SmallButton("Ejecutar")) run("Macro " + std::to_string(m.id));
                ImGui::SameLine();
                if (ImGui::SmallButton("Copiar al pool")) {
                    const uint32_t id = engine.with_state([&](Engine::State& st) { return core::install_factory_macro(st.settings.macros, m.id); });
                    if (id != 0) engine.mark_dirty();
                    history.push_back({id != 0 ? std::string("Macro '") + m.name + "' copiado al pool como Macro " + std::to_string(id)
                                               : std::string("No hay un hueco libre en el pool de macros"),
                                       id != 0 ? HistoryEntry::Kind::Ok : HistoryEntry::Kind::Error});
                    invalidate();
                }
                if (ImGui::BeginPopupContextItem("factory_menu")) {
                    bind_macro_menu(m.id);
                    ImGui::EndPopup();
                }
                ImGui::SetItemTooltip("Clic derecho: vincular a un ejecutor");
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    void draw_macro_pool() {
        if (!ImGui::Begin(kPoolMacros, &show_pool_macros)) {
            ImGui::End();
            return;
        }
        const auto& macros = snap.settings.macros;
        ImGui::TextColored(kDim, "Clic: ejecutar · clic derecho: editar, color, vincular a un ejecutor, borrar o crear en una celda libre.");
        if (const uint32_t free_id = next_free_macro_id(); ImGui::Button("+ Nueva macro") && free_id != 0) begin_macro_edit(free_id);
        draw_pager("macro_pager", macro_pager, core::kMaxMacroId);
        ImGui::Separator();
        const auto cell_at = [&](uint32_t slot) -> std::optional<PoolCell> {
            const core::MacroDef* m = core::find_macro(macros, slot);
            if (!m) return std::nullopt;
            PoolCell c;
            c.name = m->name;
            c.color = m->color;
            c.tooltip = m->text;
            return c;
        };
        render_pool_grid(
            "macros", macro_pager.first_slot(), macro_pager.visible(core::kMaxMacroId), em(76.0f), cell_at,
            [&](uint32_t slot) { run("Macro " + std::to_string(slot)); },
            [&](uint32_t slot, bool assigned) {
                if (!assigned) {
                    ImGui::TextDisabled("Macro %u (libre)", slot);
                    if (ImGui::MenuItem("Crear macro aquí...")) begin_macro_edit(slot);
                    return;
                }
                const core::MacroDef* m = core::find_macro(macros, slot);
                ImGui::TextDisabled("Macro %u · %s", slot, m->name.c_str());
                if (ImGui::MenuItem("Ejecutar")) run("Macro " + std::to_string(slot));
                if (ImGui::MenuItem("Editar...")) begin_macro_edit(slot);
                bind_macro_menu(slot);
                if (const auto color = color_choice_menu(m->color)) {
                    engine.with_state([&](Engine::State& st) {
                        if (auto* macro = core::find_macro(st.settings.macros, slot)) macro->color = *color;
                    });
                    engine.mark_dirty();
                    invalidate();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Borrar macro")) {
                    engine.with_state([&](Engine::State& st) { core::remove_macro(st.settings.macros, slot); });
                    engine.mark_dirty();
                    invalidate();
                }
            });
        ImGui::Spacing();
        draw_factory_macros();
        ImGui::End();
    }

    void draw_presets() {
        if (!ImGui::Begin(kPresets, &show_presets)) {
            ImGui::End();
            return;
        }
        if (snap.selection.empty()) {
            text_wrapped_colored(kAccent, "Selecciona luminarias para aplicar un preset.");
        } else {
            ImGui::TextColored(kDim, "Clic: aplicar a %zu luminaria(s) seleccionada(s).", selected_fixture_count());
        }
        ImGui::SameLine();
        uint32_t next_id = 1;
        for (const auto& p : snap.presets) next_id = std::max(next_id, p.id + 1);
        char record_label[48];
        std::snprintf(record_label, sizeof(record_label), "+ Grabar preset %u", next_id);
        if (ImGui::SmallButton(record_label)) run("Record Preset " + std::to_string(next_id));
        ImGui::SetItemTooltip("Graba los valores del programador como Preset %u", next_id);
        if (editing_preset != 0) {
            const auto it = std::find_if(snap.presets.begin(), snap.presets.end(), [&](const auto& p) { return p.id == editing_preset; });
            if (it == snap.presets.end()) {
                editing_preset = 0;
            } else {
                ImGui::TextColored(kAccent, "Editando Preset %u · %s", it->id, it->name.c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Actualizar Preset")) {
                    run("Update Preset " + std::to_string(it->id));
                    editing_preset = 0;
                }
                ImGui::SetItemTooltip("Sobrescribe el preset con los valores actuales del programador");
                ImGui::SameLine();
                if (ImGui::SmallButton("Cancelar edición")) editing_preset = 0;
            }
        }

        struct Tab {
            const char* label;
            std::optional<core::PresetType> type; // vacío = todos
        };
        static constexpr Tab kTabs[] = {{"Todos", std::nullopt},
                                        {"Color", core::PresetType::Color},
                                        {"Posición", core::PresetType::Position},
                                        {"Haz", core::PresetType::Beam},
                                        {"Intensidad", core::PresetType::Intensity},
                                        {"Mixtos", core::PresetType::All}};
        if (ImGui::BeginTabBar("preset_tabs")) {
            if (ImGui::BeginTabItem("Pool")) {
                draw_preset_pool("presets_pool", presets_pager);
                ImGui::EndTabItem();
            }
            for (const auto& tab : kTabs) {
                if (!ImGui::BeginTabItem(tab.label)) continue;
                const ImVec2 button(118.0f, 64.0f);
                float used = 0.0f;
                std::size_t shown = 0;
                for (const auto& p : snap.presets) {
                    if (tab.type && p.type != *tab.type) continue;
                    flow_next(shown++, button.x, 8.0f, used);
                    ImGui::PushID(static_cast<int>(p.id));
                    char label[96];
                    std::snprintf(label, sizeof(label), "%u\n%s", p.id, p.name.c_str());
                    if (ImGui::Button(label, button)) run("Preset " + std::to_string(p.id));
                    if (p.color_rgba != 0 || p.has_color) {
                        // Franja con el color asignado (o, si no hay, el RGB del preset) al pie del botón.
                        const ImVec2 min = ImGui::GetItemRectMin();
                        const ImVec2 max = ImGui::GetItemRectMax();
                        const ImVec4 stripe = p.color_rgba != 0 ? rgba_to_vec(p.color_rgba) : ImVec4(p.color[0], p.color[1], p.color[2], 1.0f);
                        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(min.x + 4, max.y - 8), ImVec2(max.x - 4, max.y - 4),
                                                                  ImGui::GetColorU32(ImVec4(stripe.x, stripe.y, stripe.z, 1.0f)), 2.0f);
                    }
                    if (p.id == editing_preset) {
                        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(255, 255, 255, 235), 3.0f, 0, 2.5f);
                    }
                    ImGui::SetItemTooltip("%s · %zu valor(es) · clic derecho: más opciones",
                                          preset_type_label(p.type), p.values);
                    if (ImGui::BeginPopupContextItem("preset_menu")) {
                        draw_preset_menu_items(p);
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
                if (shown == 0) ImGui::TextDisabled("Sin presets de este tipo.");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Color Picker

    void apply_color_to_selection() {
        const float r = picker_rgb[0], g = picker_rgb[1], b = picker_rgb[2], w = picker_white;
        engine.with_state([&](Engine::State& st) {
            for (const auto& f : snap.fixtures) {
                if (!f.selected) continue;
                if (!f.has_rgb) {
                    // Mezcla sustractiva (CMY): cada filtro quita su complementario.
                    if (f.has_cmy()) {
                        set_attr_targets(st, f, core::AttributeType::Cyan, 1.0f - std::min(1.0f, r + w));
                        set_attr_targets(st, f, core::AttributeType::Magenta, 1.0f - std::min(1.0f, g + w));
                        set_attr_targets(st, f, core::AttributeType::Yellow, 1.0f - std::min(1.0f, b + w));
                    }
                    continue;
                }
                if (f.has_white) {
                    set_attr_targets(st, f, core::AttributeType::White, w);
                    set_attr_targets(st, f, core::AttributeType::Red, r);
                    set_attr_targets(st, f, core::AttributeType::Green, g);
                    set_attr_targets(st, f, core::AttributeType::Blue, b);
                } else {
                    // Sin canal W: el blanco se suma a RGB.
                    set_attr_targets(st, f, core::AttributeType::Red, std::min(1.0f, r + w));
                    set_attr_targets(st, f, core::AttributeType::Green, std::min(1.0f, g + w));
                    set_attr_targets(st, f, core::AttributeType::Blue, std::min(1.0f, b + w));
                }
            }
        });
        invalidate();
    }

    // Al cambiar la selección, partir del color actual del primer fixture seleccionado con mezcla RGB o CMY.
    void sync_picker_to_selection() {
        if (snap.selection == picker_selection) return;
        picker_selection = snap.selection;
        for (const auto& f : snap.fixtures) {
            if (!f.selected || (!f.has_rgb && !f.has_cmy())) continue;
            if (f.has_rgb) {
                picker_rgb[0] = f.red;
                picker_rgb[1] = f.green;
                picker_rgb[2] = f.blue;
                picker_white = std::max(f.white, 0.0f);
            } else {
                picker_rgb[0] = 1.0f - f.attr(core::AttributeType::Cyan);
                picker_rgb[1] = 1.0f - f.attr(core::AttributeType::Magenta);
                picker_rgb[2] = 1.0f - f.attr(core::AttributeType::Yellow);
                picker_white = 0.0f;
            }
            break;
        }
    }

    void draw_color_picker() {
        if (!ImGui::Begin(kColorPicker, &show_color_picker)) {
            ImGui::End();
            return;
        }
        sync_picker_to_selection();
        const auto targets = std::count_if(snap.fixtures.begin(), snap.fixtures.end(),
                                           [](const FixtureView& f) { return f.selected && f.has_rgb; });
        if (targets == 0) {
            text_wrapped_colored(kAccent, "Selecciona luminarias con canales de color (RGB/RGBW).");
        } else {
            ImGui::TextColored(kDim, "En vivo sobre %td luminaria(s) con color.", targets);
        }
        ImGui::BeginDisabled(targets == 0);
        bool changed = false;
        const float picker_w = std::min(260.0f, ImGui::GetContentRegionAvail().x * 0.5f);
        ImGui::SetNextItemWidth(picker_w);
        changed |= ImGui::ColorPicker3("##picker", picker_rgb,
                                       ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview |
                                           ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
        ImGui::SameLine();
        ImGui::BeginGroup();
        const char* names[] = {"R", "G", "B"};
        for (int c = 0; c < 3; ++c) {
            float pct = picker_rgb[c] * 100.0f;
            ImGui::SetNextItemWidth(160);
            if (with_wheel(ImGui::SliderFloat(names[c], &pct, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp), pct, 0.0f, 100.0f)) {
                picker_rgb[c] = pct / 100.0f;
                changed = true;
            }
        }
        float white = picker_white * 100.0f;
        ImGui::SetNextItemWidth(160);
        if (with_wheel(ImGui::SliderFloat("W", &white, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp), white, 0.0f, 100.0f)) {
            picker_white = white / 100.0f;
            changed = true;
        }
        ImGui::Spacing();
        for (std::size_t k = 0; k < std::size(kSwatches); ++k) {
            const auto& sw = kSwatches[k];
            if (k % 5) ImGui::SameLine();
            if (ImGui::ColorButton(sw.name, sw.preview(), ImGuiColorEditFlags_NoBorder, ImVec2(30, 30))) {
                picker_rgb[0] = sw.r;
                picker_rgb[1] = sw.g;
                picker_rgb[2] = sw.b;
                picker_white = sw.w;
                changed = true;
            }
        }
        ImGui::EndGroup();
        ImGui::EndDisabled();
        if (changed && targets > 0) apply_color_to_selection();
        // Ámbar, UV y blancos: solo si alguna luminaria seleccionada tiene ese canal (con o sin RGB).
        bool extras_header = false;
        for (const auto t : kExtraColors) {
            const float current = selected_attr(t);
            if (current < 0.0f) continue;
            if (!extras_header) ImGui::SeparatorText("Ámbar / UV / Blancos");
            extras_header = true;
            if (float v = 0.0f; attr_slider((attr_label(t) + "##extra").c_str(), current, v, picker_w)) set_selected_attr(t, v);
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Reloj y cronómetro

    [[nodiscard]] std::chrono::duration<double> timer_elapsed() const {
        return timer_accum + (timer_running ? clock::now() - timer_start : clock::duration::zero());
    }

    void draw_clock() {
        if (!ImGui::Begin(kClock, &show_clock)) {
            ImGui::End();
            return;
        }
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        char clock_text[16];
        char date_text[32];
        std::strftime(clock_text, sizeof(clock_text), "%H:%M:%S", &local);
        std::strftime(date_text, sizeof(date_text), "%d/%m/%Y", &local);

        const double total = timer_elapsed().count();
        const auto seconds = static_cast<long long>(total);
        char timer_text[32];
        std::snprintf(timer_text, sizeof(timer_text), "%02lld:%02lld:%02lld.%d", seconds / 3600, (seconds / 60) % 60,
                      seconds % 60, static_cast<int>((total - static_cast<double>(seconds)) * 10.0));

        const float big = ImGui::GetStyle().FontSizeBase * 2.6f;
        if (ImGui::BeginTable("clock", 2, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextColumn();
            ImGui::TextColored(kDim, "HORA · %s", date_text);
            ImGui::PushFont(nullptr, big);
            ImGui::TextUnformatted(clock_text);
            ImGui::PopFont();
            ImGui::TableNextColumn();
            ImGui::TextColored(kDim, "CRONÓMETRO");
            ImGui::PushFont(nullptr, big);
            ImGui::TextColored(timer_running ? kAccent : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s", timer_text);
            ImGui::PopFont();
            ImGui::EndTable();
        }
        const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3.0f;
        ImGui::BeginDisabled(timer_running);
        if (big_button("INICIAR", ImVec2(bw, 0), &kGo, 1.0f)) {
            timer_start = clock::now();
            timer_running = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!timer_running);
        if (big_button("PAUSA", ImVec2(bw, 0), nullptr, 1.0f)) {
            timer_accum = timer_elapsed();
            timer_running = false;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (big_button("REINICIAR", ImVec2(bw, 0), nullptr, 1.0f)) {
            timer_accum = std::chrono::duration<double>(0.0);
            timer_start = clock::now();
        }
        if (snap.current) {
            ImGui::TextColored(kDim, "Cue %s activo desde hace %s", format_cue(snap.current).c_str(),
                               core::format_duration(static_cast<double>(snap.cue_elapsed)).c_str());
        }
        ImGui::End();
    }

    // --------------------------------------------------------------- Gestor de Patch

    // Colisión de la huella (universo/dirección en base 1) con el universo o con otro fixture; vacío si cabe.
    std::string patch_conflict(uint32_t id, int universe, int address, int footprint, bool& out_of_range) const {
        out_of_range = address + footprint - 1 > 512;
        if (out_of_range) {
            return "Fuera del universo: " + std::to_string(footprint) + " canal(es) desde " + std::to_string(address) +
                   " terminan en " + std::to_string(address + footprint - 1) + " (máximo 512)";
        }
        for (const auto& o : snap.fixtures) {
            if (o.id == id || o.universe + 1 != universe) continue;
            const int start = o.address + 1, end = start + std::max<int>(o.footprint, 1) - 1;
            if (address <= end && start <= address + footprint - 1) {
                return "Colisión con el fixture " + std::to_string(o.id) + " \"" + o.name + "\" (canales " +
                       std::to_string(start) + "-" + std::to_string(end) + ")";
            }
        }
        return {};
    }

    // Primer ID libre y la dirección siguiente al último aparato del universo elegido (base 1).
    void suggest_patch_slot() {
        uint32_t id = 1;
        int address = 1;
        for (const auto& f : snap.fixtures) {
            id = std::max(id, f.id + 1);
            if (f.universe + 1 == patch_universe) address = std::max(address, f.address + std::max<int>(f.footprint, 1) + 1);
        }
        patch_id = static_cast<int>(id);
        patch_address = std::min(address, 512);
    }

    // Contenido de un combo de perfiles: librería (fixtures/, releída al abrir) y perfiles ya usados en el show.
    // Devuelve el perfil elegido en este frame (null si ninguno).
    std::shared_ptr<const core::FixtureProfile> profile_picker_items() {
        if (ImGui::IsWindowAppearing()) {
            patch_library = core::scan_fixture_library(kFixtureLibraryDir);
            patch_filter.clear();
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter_profile", "Buscar fabricante o modelo...", &patch_filter);
        // Coincidencia sin distinguir mayúsculas contra modelo, fabricante y modo (la etiqueta los incluye).
        const auto matches = [&](const core::FixtureProfile& p, const std::string& label) {
            if (patch_filter.empty()) return true;
            const auto lower = [](std::string s) {
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return s;
            };
            const std::string needle = lower(patch_filter);
            return lower(label).find(needle) != std::string::npos || lower(p.manufacturer).find(needle) != std::string::npos ||
                   lower(p.model).find(needle) != std::string::npos;
        };
        std::shared_ptr<const core::FixtureProfile> picked;
        ImGui::SeparatorText("Librería (fixtures/)");
        if (patch_library.empty()) ImGui::TextDisabled("Sin perfiles: créalos en Herramientas > Editor de Luminarias");
        for (std::size_t i = 0; i < patch_library.size(); ++i) {
            if (!matches(patch_library[i].profile, patch_library[i].label)) continue;
            ImGui::PushID(static_cast<int>(i));
            const bool clicked = ImGui::Selectable(patch_library[i].label.c_str());
            ImGui::SetItemTooltip("%s", patch_library[i].path.c_str());
            ImGui::PopID();
            if (clicked) picked = std::make_shared<const core::FixtureProfile>(patch_library[i].profile);
        }
        ImGui::SeparatorText("En el show");
        const auto used = engine.with_state([](Engine::State& st) {
            std::vector<std::shared_ptr<const core::FixtureProfile>> out;
            for (const auto& f : st.patch.fixtures()) {
                if (f.profile && std::find(out.begin(), out.end(), f.profile) == out.end()) out.push_back(f.profile);
            }
            return out;
        });
        for (std::size_t i = 0; i < used.size(); ++i) {
            if (!matches(*used[i], core::profile_display_name(*used[i], true))) continue;
            ImGui::PushID(static_cast<int>(i + patch_library.size()));
            if (ImGui::Selectable(core::profile_display_name(*used[i], true).c_str())) picked = used[i];
            ImGui::SetItemTooltip("%u canal(es)", used[i]->footprint);
            ImGui::PopID();
        }
        return picked;
    }

    // Alta de luminarias: perfil de la librería (fixtures/) o uno ya usado en el show -> IDs, universo y dirección.
    void draw_patch_add() {
        ImGui::SeparatorText("Agregar luminarias");
        field_label("Perfil:");
        ImGui::SetNextItemWidth(320);
        if (ImGui::BeginCombo("##patch_profile", patch_profile ? patch_profile_label.c_str() : "Elegir perfil...", ImGuiComboFlags_HeightLarge)) {
            if (auto picked = profile_picker_items()) {
                patch_profile = std::move(picked);
                patch_profile_label = core::profile_display_name(*patch_profile, true);
                patch_name = core::default_fixture_name(*patch_profile); // el modelo, nunca el fabricante
            }
            ImGui::EndCombo();
        }
        if (patch_profile) {
            ImGui::SameLine();
            ImGui::TextColored(kDim, "%u canal(es)", patch_profile->footprint);
        }
        // Orden natural: "Etiqueta: [-] [valor] [+]".
        stepper_int("ID inicial", patch_id, 0, 999999, 80.0f);
        ImGui::SameLine(0, 24);
        stepper_int("Cantidad", patch_count, 1, 512);
        ImGui::SameLine(0, 24);
        stepper_int("Offset / Intervalo", patch_step, 0, 512);
        ImGui::SetItemTooltip("Canales entre el inicio de una luminaria y la siguiente. 0 (o menor que la huella del perfil): "
                              "contiguas, una tras otra. Ej.: dirección 10 e intervalo 10 -> 10, 20, 30...");
        stepper_int("Universo", patch_universe, 1, 256);
        ImGui::SameLine(0, 24);
        stepper_int("Dirección", patch_address, 1, 512);
        ImGui::SameLine();
        if (ImGui::Button("Siguiente libre")) suggest_patch_slot();
        ImGui::SetItemTooltip("Primer ID y primera dirección libres para la cantidad indicada");
        field_label("Nombre:");
        ImGui::SetNextItemWidth(260);
        ImGui::InputText("##patch_name", &patch_name);
        ImGui::SameLine();
        ImGui::BeginDisabled(!patch_profile);
        if (ImGui::Button("Parchear") && patch_profile) {
            const auto profile = patch_profile;
            const int footprint = std::max<int>(profile->footprint, 1);
            const int step = std::max(patch_step, footprint); // 0 o menor que la huella: contiguas
            bool overflow = false;
            const int patched = engine.with_state([&](Engine::State& st) {
                int ok = 0;
                for (int i = 0; i < patch_count; ++i) {
                    const auto id = static_cast<uint32_t>(patch_id + i);
                    const int address = patch_address - 1 + i * step;
                    const std::string name = patch_count > 1 ? patch_name + " " + std::to_string(i + 1) : patch_name;
                    if (address + footprint > 512) {
                        overflow = true; // se detiene: no se parchea nada más allá del canal 512
                        break;
                    }
                    if (!st.patch.patch_fixture(id, name, profile, static_cast<uint16_t>(patch_universe - 1), static_cast<uint16_t>(address))) break;
                    ++ok;
                }
                return ok;
            });
            if (patched > 0) engine.mark_dirty();
            status_patch_error = patched != patch_count;
            status_patch = patched == patch_count
                               ? "Parcheados " + std::to_string(patched) + " fixture(s) en el universo " + std::to_string(patch_universe)
                               : "Parcheados " + std::to_string(patched) + " de " + std::to_string(patch_count) +
                                     (overflow ? ": la siguiente supera el canal 512 del universo"
                                               : ": ID repetido o colisión de canales con otra luminaria");
            patch_id += patched;
            patch_address = std::min(512, patch_address + patched * step);
            invalidate();
        }
        ImGui::EndDisabled();
    }

    void draw_patch_manager() {
        if (!show_patch_manager) return;
        ImGui::SetNextWindowSize(ImVec2(1080, 480), ImGuiCond_FirstUseEver);
        dialog_size_limits(480);
        if (!ImGui::Begin(kPatchManager, &show_patch_manager)) {
            ImGui::End();
            return;
        }
        if (ImGui::IsWindowAppearing()) suggest_patch_slot();
        draw_patch_add();
        ImGui::SeparatorText("Luminarias asignadas");
        ImGui::TextColored(kDim, "%zu luminaria(s) asignada(s). Universo y dirección en base 1.", snap.fixtures.size());

        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV;
        const float footer = status_patch.empty() ? 0.0f : ImGui::GetTextLineHeightWithSpacing() + 4.0f;
        // Anchos mínimos garantizados: "[-] [valor] [+]" y la fila de acciones más ancha (normal o confirmando).
        const ImGuiStyle& style = ImGui::GetStyle();
        const float stepper_w = ImGui::GetFrameHeight() * 2.0f + em(44.0f) + style.ItemInnerSpacing.x * 2.0f;
        const float actions_w = std::max(button_width("Aplicar") + button_width("Deshacer") + button_width("Quitar"),
                                         button_width("¿Seguro?") + button_width("Cancelar")) +
                                style.ItemSpacing.x * 2.0f;
        const float id_w = header_width("0000", em(48.0f)), color_w = header_width("Color", ImGui::GetFrameHeight() * 1.4f);
        const float channels_w = header_width("Canales", 0.0f), range_w = header_width("000-000", em(72.0f));
        const float min_width = id_w + color_w + channels_w + stepper_w * 2.0f + range_w + actions_w + em(120.0f) * 2.0f +
                                style.CellPadding.x * 18.0f;
        bool confirm_hovered = false;
        if (begin_fit_table("patch", 9, flags, min_width, ImVec2(0, -footer))) {
            ImGui::TableSetupScrollFreeze(1, 1);
            ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, id_w);
            ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch, 1.3f);
            ImGui::TableSetupColumn("Color", ImGuiTableColumnFlags_WidthFixed, color_w);
            ImGui::TableSetupColumn("Perfil", ImGuiTableColumnFlags_WidthStretch, 1.6f);
            ImGui::TableSetupColumn("Canales", ImGuiTableColumnFlags_WidthFixed, channels_w);
            ImGui::TableSetupColumn("Universo", ImGuiTableColumnFlags_WidthFixed, std::max(stepper_w, header_width("Universo", 0.0f)));
            ImGui::TableSetupColumn("Dirección", ImGuiTableColumnFlags_WidthFixed, std::max(stepper_w, header_width("Dirección", 0.0f)));
            ImGui::TableSetupColumn("Rango", ImGuiTableColumnFlags_WidthFixed, range_w);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, actions_w);
            ImGui::TableHeadersRow();

            for (const auto& f : snap.fixtures) {
                auto& edit = patch_edits[f.id];
                if (!edit.dirty) {
                    edit.universe = f.universe + 1;
                    edit.address = f.address + 1;
                    edit.profile.reset();
                }
                const int footprint = std::max<int>(edit.profile ? edit.profile->footprint : f.footprint, 1);
                bool out_of_range = false;
                const std::string conflict = patch_conflict(f.id, edit.universe, edit.address, footprint, out_of_range);
                ImGui::PushID(static_cast<int>(f.id));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                if (renumber_id == f.id) {
                    // Edición del Fixture ID: Enter aplica, Escape cancela. Valida > 0 y que no esté en uso.
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (renumber_focus) ImGui::SetKeyboardFocusHere();
                    renumber_focus = false;
                    const bool entered = ImGui::InputInt("##fid", &renumber_value, 0, 0,
                                                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                    const bool taken = renumber_value != static_cast<int>(f.id) &&
                                       std::any_of(snap.fixtures.begin(), snap.fixtures.end(),
                                                   [&](const auto& o) { return static_cast<int>(o.id) == renumber_value; });
                    const bool invalid = renumber_value <= 0 || renumber_value > static_cast<int>(core::kMaxFixtureId);
                    if (invalid || taken) {
                        ImGui::SetItemTooltip("%s", invalid ? "El ID debe ser un entero positivo" : "Ese Fixture ID ya está en uso");
                        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(kError), 0, 0, 2.0f);
                    }
                    if (entered) {
                        std::string error;
                        if (invalid || taken) {
                            status_patch_error = true;
                            status_patch = invalid ? "El Fixture ID debe ser un entero positivo" : "El Fixture ID " + std::to_string(renumber_value) + " ya está en uso";
                        } else if (engine.renumber_fixture(f.id, static_cast<uint32_t>(renumber_value), &error)) {
                            patch_edits.erase(f.id);
                            status_patch_error = false;
                            status_patch = "Fixture " + std::to_string(f.id) + " ahora es el " + std::to_string(renumber_value);
                            renumber_id = 0;
                        } else {
                            status_patch_error = true;
                            status_patch = error;
                        }
                        invalidate();
                    } else if (ImGui::IsKeyPressed(ImGuiKey_Escape) || (!ImGui::IsItemActive() && !ImGui::IsItemFocused() && ImGui::IsMouseClicked(0))) {
                        renumber_id = 0;
                    }
                } else {
                    ImGui::Text("%u", f.id);
                    ImGui::SetItemTooltip("Doble clic: cambiar el Fixture ID");
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        renumber_id = f.id;
                        renumber_value = static_cast<int>(f.id);
                        renumber_focus = true;
                    }
                }
                ImGui::TableNextColumn();
                if (std::string name; edit_text("##fname", f.name, name)) {
                    if (!engine.rename_fixture(f.id, name)) {
                        status_patch_error = true;
                        status_patch = "El nombre no puede estar vacío";
                    }
                    invalidate();
                }
                ImGui::TableNextColumn();
                // Color identificador en la planta (no afecta a la salida DMX).
                const ImVec4 id_color = f.layout_color != 0 ? rgba_to_vec(f.layout_color) : ImVec4(0, 0, 0, 0);
                if (ImGui::ColorButton("##layout_color", id_color, ImGuiColorEditFlags_AlphaPreview | ImGuiColorEditFlags_NoTooltip,
                                       ImVec2(ImGui::GetFrameHeight() * 1.4f, ImGui::GetFrameHeight()))) {
                    ImGui::OpenPopup("patch_color_menu");
                }
                ImGui::SetItemTooltip(f.layout_color != 0 ? "Color identificador en la planta (clic: cambiar)"
                                                          : "Sin color identificador (clic: asignar)");
                if (ImGui::BeginPopup("patch_color_menu")) {
                    fixture_color_menu({f.id}, f.layout_color);
                    ImGui::EndPopup();
                }
                ImGui::TableNextColumn();
                // Fixture Swap: el combo ocupa la columna; un cambio pendiente (no cabe o hay otra edición) va en ámbar.
                const std::string profile_label = edit.profile ? core::profile_display_name(*edit.profile, true)
                                                               : f.manufacturer.empty() ? f.model : f.model + " · " + f.manufacturer;
                if (edit.profile) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, ImGui::GetColorU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.25f)));
                }
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##profile", profile_label.c_str(), ImGuiComboFlags_HeightLarge)) {
                    if (const auto picked = profile_picker_items()) {
                        if (picked == f.profile) {
                            edit.profile.reset();
                        } else {
                            bool picked_out = false;
                            const bool fits = patch_conflict(f.id, edit.universe, edit.address, std::max<int>(picked->footprint, 1), picked_out).empty();
                            if (!edit.dirty && fits &&
                                engine.repatch_fixture(f.id, picked, static_cast<uint16_t>(f.universe), static_cast<uint16_t>(f.address))) {
                                edit.profile.reset();
                                status_patch_error = false;
                                status_patch = "Fixture " + std::to_string(f.id) + ": perfil cambiado a " +
                                               core::profile_display_name(*picked, true) + " (" + std::to_string(picked->footprint) +
                                               " canal(es)); la programación se conserva";
                                invalidate();
                            } else {
                                edit.profile = picked;
                                edit.dirty = true;
                                status_patch_error = !fits;
                                status_patch = "Fixture " + std::to_string(f.id) + ": cambio de perfil pendiente" +
                                               (fits ? "; pulsa Aplicar" : "; corrige la dirección y pulsa Aplicar");
                            }
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip(edit.profile ? "Cambio de perfil pendiente (Aplicar / Deshacer)"
                                                   : "Cambiar el perfil (Fixture Swap): cues y presets se conservan");
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                if (edit.profile) ImGui::TextColored(kAccent, "%d", footprint);
                else ImGui::Text("%d", footprint);
                ImGui::TableNextColumn();
                // Sin etiqueta propia (la da la cabecera de la columna): "[-] [valor] [+]".
                if (stepper_int("##u", edit.universe, 1, 256, em(44.0f))) edit.dirty = true;
                ImGui::TableNextColumn();
                if (stepper_int("##a", edit.address, 1, 512, em(44.0f))) edit.dirty = true;
                ImGui::TableNextColumn();
                const ImVec4 range_color = conflict.empty() ? kDim : out_of_range ? kError : kAccent;
                if (!conflict.empty()) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg,
                                           ImGui::GetColorU32(ImVec4(range_color.x, range_color.y, range_color.z, 0.25f)));
                }
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(range_color, "%d-%d", edit.address, edit.address + footprint - 1);
                if (!conflict.empty()) ImGui::SetItemTooltip("%s", conflict.c_str());

                ImGui::TableNextColumn();
                if (confirm_unpatch == f.id) {
                    // Confirmación en la misma celda: "¿Seguro?" + "Cancelar" (Esc o clic afuera también cancelan).
                    ImGui::PushStyleColor(ImGuiCol_Button, kError);
                    if (ImGui::Button("¿Seguro?")) {
                        const bool ok = engine.unpatch_fixture(f.id);
                        status_patch_error = !ok;
                        status_patch = ok ? "Fixture " + std::to_string(f.id) + " eliminado del patch"
                                          : "No se pudo eliminar el fixture " + std::to_string(f.id);
                        patch_edits.erase(f.id);
                        confirm_unpatch = 0;
                        invalidate();
                    }
                    ImGui::PopStyleColor();
                    confirm_hovered |= ImGui::IsItemHovered();
                    ImGui::SameLine();
                    if (ImGui::Button("Cancelar")) confirm_unpatch = 0;
                    confirm_hovered |= ImGui::IsItemHovered();
                    if (confirm_unpatch_scroll) ImGui::SetScrollHereX(1.0f); // con scroll horizontal, a la vista
                    confirm_unpatch_scroll = false;
                    ImGui::PopID();
                    continue;
                }
                ImGui::BeginDisabled(!edit.dirty || !conflict.empty());
                if (ImGui::Button("Aplicar")) {
                    const auto universe = static_cast<uint16_t>(edit.universe - 1), address = static_cast<uint16_t>(edit.address - 1);
                    const bool ok = edit.profile ? engine.repatch_fixture(f.id, edit.profile, universe, address)
                                                 : engine.move_fixture(f.id, universe, address);
                    status_patch_error = !ok;
                    status_patch = ok ? "Fixture " + std::to_string(f.id) + (edit.profile ? " con perfil nuevo en " : " movido a ") +
                                            std::to_string(edit.universe) + "." + std::to_string(edit.address)
                                      : "Fixture " + std::to_string(f.id) +
                                            ": la nueva posición colisiona o se sale del universo";
                    if (ok) edit.dirty = false;
                    invalidate();
                }
                ImGui::EndDisabled();
                if (!conflict.empty()) ImGui::SetItemTooltip("%s", conflict.c_str());
                ImGui::SameLine();
                if (edit.dirty && ImGui::Button("Deshacer")) edit.dirty = false;
                ImGui::SameLine();
                if (ImGui::Button("Quitar")) {
                    confirm_unpatch = f.id;
                    confirm_unpatch_scroll = true;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        // Abortar la confirmación pendiente: Esc o clic fuera de sus botones.
        if (confirm_unpatch != 0 && !confirm_hovered &&
            ((ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape)) ||
             ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) {
            confirm_unpatch = 0;
        }
        if (!status_patch.empty()) ImGui::TextColored(status_patch_error ? kError : kGo, "%s", status_patch.c_str());
        ImGui::End();
    }

    // --------------------------------------------------------------- Red / nodos Art-Net

    void load_nodes() {
        node_edits.clear();
        for (const auto& n : engine.artnet_nodes()) {
            node_edits.push_back({n.name, n.ip, n.port, net::format_universe_list(n.universes), n.enabled});
        }
        applied_nodes = engine.artnet_nodes();
        nodes_dirty = false;
    }

    // Aplica la tabla editada al motor en caliente (y al show actual). Con universos inválidos no se aplica nada.
    void apply_nodes() {
        std::vector<net::ArtNetNode> nodes;
        std::string error;
        bool ok = true;
        for (const auto& e : node_edits) {
            net::ArtNetNode n{.name = e.name, .ip = e.ip, .port = static_cast<uint16_t>(e.port), .enabled = e.enabled};
            if (!net::parse_universe_list(e.universes, n.universes)) {
                error = (e.name.empty() ? std::string("Nodo") : e.name) + ": lista de universos inválida";
                ok = false;
                break;
            }
            nodes.push_back(std::move(n));
        }
        if (ok) ok = engine.set_artnet_nodes(std::move(nodes), &error);
        status_network_error = !ok;
        if (!ok) {
            status_network = "Sin aplicar: " + error;
            nodes_dirty = true;
            return;
        }
        load_nodes();
        status_network = "Red aplicada (" + std::to_string(applied_nodes.size()) + " nodo(s))";
        if (!current_show.empty()) {
            const auto result = engine.execute("Save Show " + current_show);
            status_network += result.ok ? " y guardada en " + core::showfile_path(current_show) : " · " + result.text;
        } else {
            status_network += " · se guarda con el show";
        }
    }

    // Modo de red (Art-Net / sACN / ambos) y universos sACN. El universo n del motor sale como universo sACN n.
    void draw_network_mode_section() {
        ImGui::SeparatorText("Salida de red");
        field_label("Modo de red:");
        int net_mode_idx = prefs.network_mode == "sacn" ? 1 : prefs.network_mode == "both" ? 2 : 0;
        bool changed = false;
        for (int i = 0; i < 3; ++i) {
            constexpr const char* kLabels[] = {"Solo Art-Net", "Solo sACN", "Ambos (Art-Net + sACN)"};
            if (i) ImGui::SameLine(0, 16);
            if (ImGui::RadioButton(kLabels[i], net_mode_idx == i)) {
                net_mode_idx = i;
                changed = true;
            }
        }
        ImGui::SetItemTooltip("sACN (ANSI E1.31): multicast 239.255.x.x puerto 5568. Va a 40 Hz como Art-Net");
        if (changed) {
            prefs.network_mode = net_mode_idx == 1 ? "sacn" : net_mode_idx == 2 ? "both" : "artnet";
            prefs_edit.network_mode = prefs.network_mode;
            apply_network_prefs();
            save_prefs_now();
        }
        ImGui::BeginDisabled(net_mode_idx == 0);
        field_label("Universos sACN (ej: \"1-2, 5\" o vacío = todos):");
        ImGui::SetNextItemWidth(em(160));
        ImGui::InputText("##sacn_universes", &sacn_universes_edit);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            std::string error;
            if (engine.set_sacn_universes(sacn_universes_edit, &error)) {
                prefs.sacn_universes = prefs_edit.sacn_universes = sacn_universes_edit;
                sacn_universes_error.clear();
                save_prefs_now();
            } else {
                sacn_universes_error = error;
            }
        }
        ImGui::EndDisabled();
        if (!sacn_universes_error.empty()) ImGui::TextColored(kError, "%s", sacn_universes_error.c_str());
    }

    // Anuncio de presencia en la LAN (CueRemote y la Suite): baliza/consulta UDP 47800 y mDNS _cuesuite._tcp.
    void draw_discovery_section() {
        ImGui::SeparatorText("Anuncio en la red local (CueRemote)");
        bool enabled = prefs.discovery_enabled;
        if (ImGui::Checkbox("Anunciar CueDMX en la red local", &enabled)) {
            std::string error;
            prefs.discovery_enabled = prefs_edit.discovery_enabled = enabled;
            const bool ok = engine.set_discovery_enabled(enabled, &error);
            discovery_error = ok ? std::string() : error;
            save_prefs_now();
        }
        ImGui::SetItemTooltip("CueRemote encuentra CueDMX solo. No afecta a la salida DMX; si tu red bloquea\n"
                              "broadcast o multicast, conecta a mano con IP y puerto.");
        ImGui::SameLine(0, 16);
        ImGui::TextColored(kDim, "%s", engine.discovery_summary().c_str());
        if (!discovery_error.empty()) text_wrapped_colored(kError, "%s", discovery_error.c_str());
    }

    // Guía anti-bloqueo (español simple): motivo del fallo y pasos por sistema operativo.
    void draw_usb_help() {
        const bool no_ports = serial_ports.empty();
        if (!no_ports && usb_diag.reason == net::UsbDmxError::None) return;
        if (no_ports && usb_diag.reason == net::UsbDmxError::None) {
            usb_diag = net::usb_dmx_make_diagnostic(net::UsbDmxError::NotFound, "", 0, net::usb_dmx_current_platform());
        }
        if (!usb_diag.message.empty()) text_wrapped_colored(kError, "%s", usb_diag.message.c_str());
        const bool win = net::usb_dmx_current_platform() == net::UsbDmxPlatform::Windows;
        if (ImGui::CollapsingHeader("¿Cómo activar puerto COM en Windows?", win ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
            ImGui::PushStyleColor(ImGuiCol_Text, kDim);
            ImGui::TextWrapped("1. Conecta el adaptador USB-DMX y abre el Administrador de dispositivos.\n"
                               "2. Despliega «Controladoras de bus serie universal» y haz doble clic en «USB Serial Converter».\n"
                               "3. Abre la pestaña «Avanzadas» y marca «Cargar VCP» (Virtual COM Port). Acepta.\n"
                               "4. Desconecta el cable USB, vuelve a conectarlo y pulsa «Escanear / Refrescar».\n"
                               "Si el puerto aparece pero no abre, cierra otros programas DMX (QLC+, Freestyler...).");
            ImGui::PopStyleColor();
        }
        if (ImGui::CollapsingHeader("Notas para Linux y macOS")) {
            ImGui::PushStyleColor(ImGuiCol_Text, kDim);
            ImGui::TextWrapped("Linux: el adaptador aparece como /dev/ttyUSB0 o /dev/ttyACM0. Si falla por permisos, añade tu usuario al grupo "
                               "uucp o dialout (sudo usermod -a -G uucp $USER) o ejecuta scripts/install_udev_rules.sh, y vuelve a iniciar sesión.\n"
                               "macOS: busca /dev/cu.usbserial-... o /dev/cu.usbmodem... Si no aparece, instala el driver FTDI VCP del fabricante "
                               "y reconecta el USB. Cierra cualquier otro programa que use el adaptador.");
            ImGui::PopStyleColor();
        }
    }

    // Selector rápido de salida: Automático / Nodo USB / Red (Art-Net + sACN).
    void draw_output_mode_selector() {
        ImGui::SeparatorText("Salida DMX");
        constexpr const char* kModes[] = {"auto", "usb", "network"};
        constexpr const char* kLabels[] = {"Automático", "Nodo USB", "Red (Art-Net / sACN)"};
        constexpr const char* kTips[] = {"Usa la red configurada y conecta solo el nodo USB si lo detecta",
                                         "Salida por adaptador USB-DMX (Enttec Pro / Open DMX)", "Solo Art-Net y/o sACN; libera el puerto USB"};
        int idx = prefs.output_mode == "usb" ? 1 : prefs.output_mode == "network" ? 2 : 0;
        int picked = idx;
        for (int i = 0; i < 3; ++i) {
            if (i) ImGui::SameLine(0, 16);
            if (ImGui::RadioButton(kLabels[i], idx == i)) picked = i;
            ImGui::SetItemTooltip("%s", kTips[i]);
        }
        if (picked != idx) {
            prefs.output_mode = prefs_edit.output_mode = kModes[picked];
            if (picked == 1) prefs.usb_enabled = prefs_edit.usb_enabled = true;
            usb_diag = {};
            usb_status.clear();
            scan_serial_ports_now();
            apply_usb_prefs(true);
            save_prefs_now();
        }
        if (prefs.output_mode == "auto") {
            auto* usb = engine.usb_dmx();
            const bool on = usb && usb->is_open();
            ImGui::TextColored(on ? kGo : kDim, "● %s", on ? ("Nodo USB conectado · " + net::usb_dmx_display_port(usb->port()) + " · además de la red").c_str()
                                                           : "Sin nodo USB: se usa la salida de red");
            ImGui::SameLine();
            if (ImGui::Button("Buscar nodo USB")) {
                scan_serial_ports_now(true);
                usb_diag = {};
                auto_connect_usb();
            }
            if (!usb_status.empty()) text_wrapped_colored(usb_status_error ? kError : kDim, "%s", usb_status.c_str());
            draw_usb_help();
        }
    }

    // Nodo USB: protocolo, puerto detectado, universo y Conectar / Desconectar con estado claro.
    void draw_usb_dmx_section() {
        auto* usb = engine.usb_dmx();
        if (!usb) return;
        ImGui::SeparatorText("Nodo USB");
        bool changed = ImGui::Checkbox("Habilitar", &prefs.usb_enabled);
        ImGui::SameLine(0, 24);
        int proto = prefs.usb_protocol == "open" ? 1 : 0;
        ImGui::SetNextItemWidth(em(150));
        if (ImGui::Combo("##usb_proto", &proto, "Enttec Pro\0Open DMX\0")) {
            prefs.usb_protocol = proto == 1 ? "open" : "pro";
            changed = true;
        }
        ImGui::SetItemTooltip("Enttec DMX USB Pro (trama 0x7E) u Open DMX / FTDI (250 kbaud, 8N2, BREAK por hardware)");
        ImGui::SameLine();
        // Puertos serie detectados; si no hay ninguno (o se elige «Escribir manualmente») se edita el nombre a mano.
        if (!serial_ports_scanned) scan_serial_ports_now();
        bool port_edited = false;
        ImGui::SetNextItemWidth(em(180));
        if (!usb_port_manual && !serial_ports.empty()) {
            const char* shown = prefs.usb_port.empty() ? "Elegir puerto..." : prefs.usb_port.c_str();
            if (ImGui::BeginCombo("##usb_port", shown)) {
                for (const auto& p : serial_ports) {
                    const std::string label = net::usb_dmx_display_port(p);
                    if (ImGui::Selectable(label.c_str(), net::usb_dmx_normalize_port(p) == net::usb_dmx_normalize_port(prefs.usb_port))) {
                        prefs.usb_port = label;
                        port_edited = true;
                    }
                }
                ImGui::Separator();
                if (ImGui::Selectable("Escribir manualmente...")) usb_port_manual = true;
                ImGui::EndCombo();
            }
        } else {
            ImGui::InputTextWithHint("##usb_port", "COM3, /dev/ttyUSB0 o /dev/cu.usbserial-...", &prefs.usb_port);
            port_edited = ImGui::IsItemDeactivatedAfterEdit();
        }
        ImGui::SameLine();
        if (ImGui::Button("Escanear / Refrescar")) {
            scan_serial_ports_now(true);
            usb_port_manual = false;
            usb_diag = {};
        }
        ImGui::SetItemTooltip("Busca puertos serie (COM en Windows, /dev/ttyUSB*, /dev/ttyACM* en Linux, /dev/cu.usb* en macOS)");
        if (serial_ports.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kDim, "(ningún puerto detectado)");
        }
        ImGui::SameLine();
        if (stepper_int("Universo", prefs.usb_universe, 1, 256)) changed = true;
        const bool connected = usb->is_open();
        ImGui::SameLine();
        if (big_button(connected ? "Desconectar" : "Conectar", ImVec2(em(130), 0), connected ? &kError : &kGo, 1.0f)) {
            if (connected) {
                usb->close();
                prefs.usb_enabled = false;
                usb->set_enabled(false);
                usb_status = "USB DMX desconectado";
                usb_status_error = false;
            } else {
                prefs.usb_enabled = true;
                usb->set_enabled(true);
                if (try_open_usb(prefs.usb_port)) usb_diag = {};
            }
            changed = true;
        }
        if (changed || port_edited) {
            // Cambiar protocolo o puerto con el puerto abierto exige reconectar.
            if (usb->is_open() && (net::usb_dmx_normalize_port(usb->port()) != net::usb_dmx_normalize_port(prefs.usb_port) ||
                                   usb->protocol() != (prefs.usb_protocol == "open" ? net::UsbDmxProtocol::Open : net::UsbDmxProtocol::Pro))) {
                usb->close();
                usb_status = "USB DMX desconectado: pulsa Conectar para aplicar el cambio";
                usb_status_error = false;
            }
            apply_usb_prefs(false);
            save_prefs_now();
        }
        const bool ready = usb->is_open();
        ImGui::TextColored(ready ? kGo : kDim, "● %s", ready ? ("Conectado · " + net::usb_dmx_display_port(usb->port()) + (usb->enabled() ? " · transmitiendo Universo " + std::to_string(usb->universe() + 1) : " · deshabilitado")).c_str() : "Desconectado");
        if (!usb_status.empty()) text_wrapped_colored(usb_status_error ? kError : kDim, "%s", usb_status.c_str());
        draw_usb_help();
        ImGui::TextColored(kDim, "La salida de red sigue activa según el modo de red (elige «Red» para ajustarlo).");
    }

    // Entradas físicas: controladora MIDI USB, monitor de actividad y asignaciones con MIDI Learn.
    void draw_midi() {
        auto& map = engine.midi_mapper();
        auto& input = engine.midi_input();
        // Las asignaciones (editadas aquí o aprendidas en el hilo de 40 Hz) se guardan en config_local.json.
        if (const uint64_t revision = map.revision(); revision != midi_saved_revision) {
            midi_saved_revision = revision;
            prefs.midi_bindings = map.bindings();
            save_prefs_now();
        }
        if (!show_midi) return;
        ImGui::SetNextWindowSize(ImVec2(760, 520), ImGuiCond_FirstUseEver);
        dialog_size_limits(420);
        if (!ImGui::Begin(kMidi, &show_midi)) {
            ImGui::End();
            return;
        }
        if (ImGui::IsWindowAppearing()) midi_devices = io::MidiInput::get_input_devices();

        // Dispositivo.
        field_label("Dispositivo:");
        const std::string current = input.is_open() ? input.device_name() : std::string("(desconectado)");
        ImGui::SetNextItemWidth(em(380));
        if (ImGui::BeginCombo("##midi_device", current.c_str())) {
            if (midi_devices.empty()) ImGui::TextDisabled("No se detectó ninguna controladora MIDI");
            for (int i = 0; i < static_cast<int>(midi_devices.size()); ++i) {
                const auto& name = midi_devices[static_cast<std::size_t>(i)];
                if (ImGui::Selectable(name.c_str(), input.is_open() && name == input.device_name())) {
                    connect_midi(name);
                    if (input.is_open()) {
                        prefs.midi_device = name;
                        save_prefs_now();
                    }
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Refrescar")) midi_devices = io::MidiInput::get_input_devices();
        ImGui::SetItemTooltip("Vuelve a buscar controladoras MIDI USB");
        ImGui::SameLine();
        ImGui::BeginDisabled(!input.is_open());
        if (ImGui::Button("Desconectar")) {
            input.close();
            prefs.midi_device.clear();
            save_prefs_now();
            midi_status = "MIDI desconectado";
            midi_status_error = false;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Restablecer")) {
            map.cancel_learn();
            map.clear();
            midi_status = "Asignaciones MIDI restablecidas";
            midi_status_error = false;
        }
        ImGui::SetItemTooltip("Borra todas las asignaciones MIDI (la controladora sigue conectada)");
        ImGui::TextColored(input.is_open() ? kGo : kDim, "● %s", input.is_open() ? "Conectado" : "Sin controladora");
        if (!midi_status.empty()) ImGui::TextColored(midi_status_error ? kError : kDim, "%s", midi_status.c_str());

        // Salida (feedback): LEDs de pads / botones y faders motorizados reflejan el estado de los ejecutores asignados.
        ImGui::SeparatorText("Salida MIDI (feedback)");
        io::MidiOutput& output = engine.midi_output();
        if (ImGui::IsWindowAppearing()) midi_out_devices = io::MidiOutput::get_output_devices();
        field_label("Salida:");
        ImGui::SetNextItemWidth(em(380));
        if (ImGui::BeginCombo("##midi_out_device", output.is_open() ? output.device_name().c_str() : "(desconectada)")) {
            if (midi_out_devices.empty()) ImGui::TextDisabled("No se detectó ninguna salida MIDI");
            for (const auto& name : midi_out_devices) {
                if (ImGui::Selectable(name.c_str(), output.is_open() && name == output.device_name())) {
                    connect_midi_output(name);
                    if (output.is_open()) {
                        prefs.midi_out_device = name;
                        save_prefs_now();
                    }
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Refrescar##out")) midi_out_devices = io::MidiOutput::get_output_devices();
        ImGui::SameLine();
        ImGui::BeginDisabled(!output.is_open());
        if (ImGui::Button("Desconectar##out")) {
            output.close();
            prefs.midi_out_device.clear();
            save_prefs_now();
            midi_out_status = "MIDI salida desconectada";
            midi_out_status_error = false;
        }
        ImGui::EndDisabled();
        if (!midi_out_status.empty()) ImGui::TextColored(midi_out_status_error ? kError : kDim, "%s", midi_out_status.c_str());
        bool page_changed = stepper_int("Página de la superficie", prefs.midi_page, 1, 99);
        ImGui::SameLine(0, 24);
        page_changed |= stepper_int("Ejecutores por página", prefs.midi_page_size, 1, 32);
        if (page_changed) {
            engine.set_midi_page(prefs.midi_page, prefs.midi_page_size);
            save_prefs_now();
        }
        ImGui::SetItemTooltip("Los faders y botones asignados controlan los ejecutores (asignado + (página-1) × ejecutores por página); al cambiar de página los faders motorizados se reposicionan");

        // Monitor.
        ImGui::SeparatorText("Actividad MIDI");
        if (const auto last = map.last_message()) {
            if (last->type == io::MidiType::PitchBend) {
                ImGui::Text("Canal %u · %s · valor %u", static_cast<unsigned>(last->channel), std::string(io::midi_type_name(last->type)).c_str(),
                            static_cast<unsigned>(last->value));
            } else {
                ImGui::Text("Canal %u · %s · %s %u · valor %u", static_cast<unsigned>(last->channel), std::string(io::midi_type_name(last->type)).c_str(),
                            last->type == io::MidiType::ControlChange ? "CC" : "Nota", static_cast<unsigned>(last->number),
                            static_cast<unsigned>(last->value));
            }
            ImGui::SameLine();
            ImGui::TextColored(kDim, "(%llu mensajes)", static_cast<unsigned long long>(map.message_count()));
        } else {
            text_wrapped_colored(kDim, "Sin mensajes todavía: mueve un fader o pulsa un botón de la controladora.");
        }

        // Asignaciones.
        ImGui::SeparatorText("Asignaciones");
        const auto learning = map.learning();
        if (learning) {
            ImGui::TextColored(kAccent, "Esperando un mensaje MIDI para «%s»%s...", std::string(io::midi_target_label(learning->target)).c_str(),
                               io::midi_target_uses_exec(learning->target) ? (" " + exec_ref(learning->exec)).c_str() : "");
            ImGui::SameLine();
            if (ImGui::Button("Cancelar")) map.cancel_learn();
        }
        const auto bindings = map.bindings();
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY;
        if (ImGui::BeginTable("midi_bindings", 4, flags, ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 2.5f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Función", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("Ejecutor", ImGuiTableColumnFlags_WidthFixed, em(70));
            ImGui::TableSetupColumn("Entrada MIDI", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em(190));
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < bindings.size(); ++i) {
                const auto& b = bindings[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(std::string(io::midi_target_label(b.target)).c_str());
                ImGui::TableNextColumn();
                if (io::midi_target_uses_exec(b.target)) ImGui::TextUnformatted(exec_ref(b.exec).c_str());
                else ImGui::TextDisabled("-");
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(io::describe_midi_source(b).c_str());
                ImGui::TableNextColumn();
                if (ImGui::Button("Aprender")) map.start_learn(b.target, b.exec);
                ImGui::SetItemTooltip("Mueve o pulsa un control de la controladora para reasignar");
                ImGui::SameLine();
                if (ImGui::Button("Quitar")) map.remove_binding(b.target, b.exec);
                ImGui::PopID();
            }
            if (bindings.empty()) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                text_wrapped_colored(kDim, "Sin asignaciones: elige una función abajo y pulsa «Aprender».");
            }
            ImGui::EndTable();
        }

        // Nueva asignación.
        std::string labels;
        for (int t = 0; t < io::kMidiTargetCount; ++t) {
            labels += io::midi_target_label(static_cast<io::MidiTarget>(t));
            labels.push_back('\0');
        }
        field_label("Nueva:");
        ImGui::SetNextItemWidth(em(220));
        ImGui::Combo("##midi_new_target", &midi_new_target, labels.c_str());
        const auto target = static_cast<io::MidiTarget>(std::clamp(midi_new_target, 0, io::kMidiTargetCount - 1));
        if (io::midi_target_uses_exec(target)) {
            ImGui::SameLine(0, 16);
            exec_ref_input("Ejecutor", midi_new_exec, midi_new_exec_text);
        }
        ImGui::SameLine(0, 16);
        if (ImGui::Button("Aprender (Learn)")) map.start_learn(target, midi_new_exec);
        ImGui::SetItemTooltip(io::midi_target_is_continuous(target) ? "Mueve un fader o potenciómetro (CC o Pitch Bend)"
                                                                    : "Pulsa un botón (nota) o envía un CC");
        ImGui::End();
    }

    void draw_network() {
        if (!show_network) return;
        if (!node_edits_loaded) {
            load_nodes();
            node_edits_loaded = true;
        }
        ImGui::SetNextWindowSize(ImVec2(860, 460), ImGuiCond_FirstUseEver);
        dialog_size_limits(420);
        if (!ImGui::Begin(kNetwork, &show_network)) {
            ImGui::End();
            return;
        }
        ImGui::Text("IP local de este equipo: %s", local_ip.c_str());
        if (!remote_url.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kDim, "· CueDMX Remote: %s", remote_url.c_str());
        }
        if (ImGui::IsWindowAppearing()) {
            scan_serial_ports_now();
            if (prefs.output_mode == "auto") auto_connect_usb();
        }
        draw_output_mode_selector();
        if (prefs.output_mode == "usb") draw_usb_dmx_section();
        else draw_network_mode_section();
        draw_discovery_section();
        ImGui::PushStyleColor(ImGuiCol_Text, kDim);
        ImGui::TextWrapped("Destinos Art-Net (puerto estándar 6454). Universos en base 1: \"1-2, 5\"; vacío = todos. "
                           "Los cambios se aplican al momento y se guardan con el show.");
        ImGui::PopStyleColor();

        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;
        std::size_t remove = node_edits.size();
        bool apply = false;
        // Alto justo de las filas (+ barra horizontal): con scroll X la tabla no se come el resto de la ventana.
        const ImGuiStyle& style = ImGui::GetStyle();
        const float nodes_h = static_cast<float>(node_edits.size() + 1) * (ImGui::GetFrameHeight() + style.CellPadding.y * 2.0f) +
                              style.ScrollbarSize;
        const float nodes_min_w = em(52 + 110) + button_width("Quitar") + em(120) * 3.0f + style.CellPadding.x * 12.0f;
        if (begin_fit_table("nodes", 6, flags, nodes_min_w, ImVec2(0, nodes_h))) {
            ImGui::TableSetupColumn("Activo", ImGuiTableColumnFlags_WidthFixed, header_width("Activo", em(52)));
            ImGui::TableSetupColumn("Nombre", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("IP destino", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("Puerto", ImGuiTableColumnFlags_WidthFixed, em(110));
            ImGui::TableSetupColumn("Universos", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, button_width("Quitar"));
            ImGui::TableHeadersRow();
            // Casillas al instante; textos y puerto al terminar de editar (sin enviar a IPs a medio escribir).
            for (std::size_t i = 0; i < node_edits.size(); ++i) {
                auto& n = node_edits[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                apply |= ImGui::Checkbox("##on", &n.enabled);
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                nodes_dirty |= ImGui::InputText("##name", &n.name);
                apply |= ImGui::IsItemDeactivatedAfterEdit();
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                nodes_dirty |= ImGui::InputTextWithHint("##ip", "2.0.0.15 / 2.255.255.255", &n.ip);
                apply |= ImGui::IsItemDeactivatedAfterEdit();
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputInt("##port", &n.port, 0)) {
                    n.port = std::clamp(n.port, 1, 65535);
                    nodes_dirty = true;
                }
                apply |= ImGui::IsItemDeactivatedAfterEdit();
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                std::vector<uint16_t> parsed;
                const bool valid = net::parse_universe_list(n.universes, parsed);
                if (!valid) ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.45f, 0.12f, 0.12f, 1.0f));
                nodes_dirty |= ImGui::InputTextWithHint("##univ", "todos", &n.universes);
                apply |= ImGui::IsItemDeactivatedAfterEdit();
                if (!valid) ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                if (ImGui::Button("Quitar")) remove = i;
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (remove < node_edits.size()) {
            node_edits.erase(node_edits.begin() + static_cast<std::ptrdiff_t>(remove));
            apply = true;
        }
        if (ImGui::Button("+ Agregar nodo")) {
            node_edits.push_back({"Nodo " + std::to_string(node_edits.size() + 1), "2.0.0.15",
                                  static_cast<int>(net::kArtNetPort), "1", true});
            apply = true;
        }
        if (apply) apply_nodes();
        if (nodes_dirty) {
            ImGui::SameLine();
            ImGui::BeginDisabled(ImGui::IsAnyItemActive());
            if (ImGui::Button("Aplicar")) apply_nodes();
            ImGui::SameLine();
            if (ImGui::Button("Revertir")) {
                load_nodes();
                status_network.clear();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextColored(kAccent, "Edición en curso");
        }

        ImGui::Spacing();
        const ImVec4 save_color(0.18f, 0.40f, 0.55f, 1.0f);
        if (big_button("Guardar como red predeterminada de este equipo", ImVec2(0, em(36)), &save_color, 1.0f)) {
            std::string error;
            const bool ok = engine.save_network_defaults(&error);
            status_network_error = !ok;
            status_network = ok ? "Red predeterminada guardada en " + engine.network_defaults_path() +
                                      ": se usará al abrir CueDMX y en cada Show nuevo"
                                : "Error al guardar la red predeterminada: " + error;
        }
        ImGui::SetItemTooltip("Se aplica automáticamente al iniciar sin show y al crear un Show nuevo");
        ImGui::SameLine();
        if (ImGui::Button("Cargar red predeterminada", ImVec2(0, em(36)))) {
            std::string error;
            const bool ok = engine.load_network_defaults(&error);
            status_network_error = !ok;
            status_network = ok ? "Red predeterminada aplicada" : "No se pudo cargar: " + error;
            if (ok) load_nodes();
        }

        // Universos con fixtures y nodos que los reciben (según la configuración aplicada).
        ImGui::SeparatorText("Enrutado de universos con luminarias");
        std::vector<uint16_t> used;
        for (const auto& f : snap.fixtures) used.push_back(f.universe);
        std::sort(used.begin(), used.end());
        used.erase(std::unique(used.begin(), used.end()), used.end());
        for (const uint16_t u : used) {
            std::string targets;
            for (const auto& n : applied_nodes) {
                if (!n.enabled) continue;
                if (!n.universes.empty() && std::find(n.universes.begin(), n.universes.end(), u) == n.universes.end()) continue;
                if (!targets.empty()) targets += ", ";
                targets += (n.name.empty() ? n.ip : n.name) + " (" + n.ip + ":" + std::to_string(n.port) + ")";
            }
            if (targets.empty()) {
                ImGui::TextColored(kError, "Universo %u: ningún nodo lo recibe", u + 1u);
            } else {
                ImGui::Text("Universo %u -> %s", u + 1u, targets.c_str());
            }
        }
        if (!status_network.empty()) ImGui::TextColored(status_network_error ? kError : kGo, "%s", status_network.c_str());
        ImGui::End();
    }
};

namespace {

void glfw_error(int code, const char* description) { std::fprintf(stderr, "GLFW %d: %s\n", code, description); }

} // namespace

GuiApp::GuiApp(Engine& engine, GuiOptions options) : impl_(std::make_unique<Impl>(engine, std::move(options))) {}

GuiApp::~GuiApp() = default;

int GuiApp::run() {
    Impl& app = *impl_;
    glfwSetErrorCallback(glfw_error);
#if defined(__linux__) && defined(GLFW_PLATFORM_X11)
    // En Wayland el backend de ImGui desactiva los viewports múltiples; --x11 permite usar XWayland a cambio.
    if (app.options.force_x11 && glfwPlatformSupported(GLFW_PLATFORM_X11)) glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif
    if (!glfwInit()) return 1;

#if defined(__APPLE__)
    // Cocoa/NSGL solo ofrece contextos Core Profile con Forward Compat (3.2+); sin ello falla "Failed to find a suitable pixel format".
    const char* glsl_version = "#version 330 core";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
    glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_TRUE);
#else
    const char* glsl_version = "#version 130";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif
    glfwWindowHint(GLFW_SAMPLES, 0); // sin multisampling: formatos de píxel no soportados en drivers genéricos

#if defined(GLFW_WAYLAND_APP_ID)
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "cuedmx"); // enlaza la ventana con cuedmx.desktop
#endif
#if defined(GLFW_X11_CLASS_NAME)
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "cuedmx");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "cuedmx");
#endif
    app.window = glfwCreateWindow(1440, 900, "CueDMX", nullptr, nullptr);
    if (!app.window) {
        glfwTerminate();
        return 1;
    }
    set_window_icon(app.window);
    glfwMakeContextCurrent(app.window);
    glfwSwapInterval(1); // vsync: limita el uso de CPU del hilo gráfico

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    // Sin navegación por teclado de ImGui: Espacio (GO) y Esc solo los atiende la aplicación, nunca un botón con foco.
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigNavCursorVisibleAuto = false;
    io.ConfigNavCursorVisibleAlways = false;
    if (app.options.viewports) io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable; // paneles fuera de la ventana
    io.IniFilename = "cuedmx-gui.ini";

    float xscale = 1.0f, yscale = 1.0f;
    glfwGetWindowContentScale(app.window, &xscale, &yscale);
    app.dpi_scale = std::max(1.0f, xscale);
    const bool system_font = load_fonts(*io.Fonts);
    ImGui::GetStyle().FontSizeBase = system_font ? 15.0f : 16.0f; // la sans proporcional se lee igual de grande a 15 px
    app.apply_appearance();

    ImGui_ImplGlfw_InitForOpenGL(app.window, true);
    ImGui_ImplOpenGL3_Init(glsl_version);
    app.icon_texture = make_icon_texture(32);

    app.local_ip = net::local_ipv4();
    if (app.engine.web_running()) {
        app.remote_url = "http://" + app.local_ip + ":" + std::to_string(app.engine.config().http_port);
    }
    app.history.push_back({"CueDMX · escribe comandos como en la consola (Fixture 1 At Full, Go, List Cues...)",
                           HistoryEntry::Kind::Ok});
    for (const auto& n : app.engine.artnet_nodes()) {
        app.history.push_back({"Red: " + n.name + " -> " + n.ip + " (universos " +
                                   (n.universes.empty() ? std::string("todos") : net::format_universe_list(n.universes)) + ")",
                               HistoryEntry::Kind::Ok});
    }

    if (app.options.welcome) app.begin_startup();
    for (const auto& line : app.options.startup_commands) app.submit(line);
    if (app.options.open_editor) app.editor.open();
    app.show_patch_manager = app.options.open_patch;
    app.show_network = app.options.open_network;
    if (app.options.open_pin) app.request_pro();
    app.show_manual = app.options.open_manual;
    app.open_simple_record = app.options.open_dialog == "record";
    app.open_change_pin = app.options.open_dialog == "change_pin";
    app.open_save = app.options.open_dialog == "save";
    app.open_load = app.options.open_dialog == "load";
    app.open_new_show = app.options.open_dialog == "new_show";
    app.open_preferences = app.options.open_dialog == "preferences";
    app.show_cue_monitor = app.options.open_cue_monitor;
    app.show_fx = app.options.open_fx;

    int frames = 0;
    while (!app.should_exit()) {
        // Sin foco en ninguna ventana propia (ni en las flotantes de otros viewports, p. ej. el Monitor de Cues) o
        // minimizada: dormir hasta un evento (o 100 ms) en vez de redibujar a 60 fps. Con el Monitor abierto no se
        // frena nunca: suele estar en una pantalla secundaria sin foco y debe seguir el fundido en vivo.
        bool focused = glfwGetWindowAttrib(app.window, GLFW_FOCUSED) != 0;
        if (!focused && (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)) {
            for (const ImGuiViewport* vp : ImGui::GetPlatformIO().Viewports) {
                auto* w = static_cast<GLFWwindow*>(vp->PlatformHandle);
                if (w && w != app.window && glfwGetWindowAttrib(w, GLFW_FOCUSED)) focused = true;
            }
        }
        const bool idle = !app.show_cue_monitor && (glfwGetWindowAttrib(app.window, GLFW_ICONIFIED) || !focused);
        if (idle) {
            glfwWaitEventsTimeout(0.1);
        } else {
            glfwPollEvents();
        }

        app.refresh();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        app.handle_shortcuts();
        app.draw_menu();
        if (app.mode == Mode::Pro) {
            app.simple_cue_only_applied = false; // al volver a la Vista Simple, los ejecutores vacíos arrancan en Cue Only
            app.draw_pro();
        } else {
            app.draw_simple();
        }
        if (frames == 2 && !app.options.focus_window.empty()) ImGui::SetWindowFocus(app.options.focus_window.c_str());
        app.editor.draw();
        app.draw_patch_manager();
        app.draw_network();
        app.draw_midi();
        app.draw_show_dialogs();
        app.draw_store_dialog();
        app.draw_delete_dialog();
        app.draw_pool_rename_dialog();
        app.draw_button_target_dialog();
        app.draw_macro_edit_dialog();
        app.draw_pin_dialogs();
        app.draw_exec_rename_popup();
        app.draw_new_show_dialog();
        app.draw_exit_dialog();
        app.update_window_title();
        app.draw_manual();
        app.draw_about();
        app.draw_cue_monitor();
        app.draw_preferences();
        app.draw_appearance();
        app.draw_shortcuts_window();
        app.draw_control_master();
        app.draw_script_window();
        app.draw_converter();
        app.draw_welcome();
        app.tick_autosave();
        app.draw_toast();

        ImGui::Render();
        int width = 0, height = 0;
        glfwGetFramebufferSize(app.window, &width, &height);
        glViewport(0, 0, width, height);
        glClearColor(0.04f, 0.045f, 0.055f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        ++frames;
        const bool last = app.options.max_frames > 0 && frames >= app.options.max_frames;
        if (last && !app.options.screenshot_path.empty()) write_ppm(app.options.screenshot_path, width, height);
        if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
            GLFWwindow* backup = glfwGetCurrentContext();
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
            glfwMakeContextCurrent(backup);
        }
        glfwSwapBuffers(app.window);
        if (last) break;
    }

    glDeleteTextures(1, &app.icon_texture);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(app.window);
    glfwTerminate();
    return 0;
}

} // namespace cuedmx::gui
