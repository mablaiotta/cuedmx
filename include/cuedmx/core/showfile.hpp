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
#include <ctime>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/notes.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/fx_engine.hpp"
#include "cuedmx/core/group_pool.hpp"
#include "cuedmx/core/macro_pool.hpp"
#include "cuedmx/core/layout_view.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/net/artnet_sender.hpp"

namespace cuedmx::core {

class Cuelist;
class ExecutorPool;
class PatchManager;
class PresetManager;

// Zona de referencia en la Layout View (coordenadas normalizadas 0..1 del lienzo).
struct StageZone {
    std::string label;
    float x = 0.1f, y = 0.8f, w = 0.8f, h = 0.1f;
    uint32_t color = kDefaultZoneColor; // 0xRRGGBBAA: borde y etiqueta; el fondo usa una fracción del alfa
};

// Vista del modo Pro: disposición de ventanas guardada, con nombre y color de acento. `ini` es el texto de ajustes de
// Dear ImGui (posición, tamaño y acoplado de cada ventana) y `open_panels` los paneles que estaban abiertos. Sin `ini`
// la entrada está vacía (no se muestra). Las vistas son una lista dinámica de hasta kMaxViews.
inline constexpr std::size_t kMaxViews = 64;
inline constexpr std::size_t kMaxViewIniSize = 256 * 1024;

// Color de acento de una ventana del modo Pro (clave = título de la ventana). Sin entrada se usa el predeterminado.
struct WindowTheme {
    std::string window{};
    uint32_t color = 0; // 0xRRGGBBAA; 0: sin acento (estilo neutro)

    bool operator==(const WindowTheme&) const = default;
};

struct SavedView {
    std::string name{};
    std::string ini{};
    std::vector<std::string> open_panels{};
    uint32_t color = 0; // acento del botón, 0xRRGGBBAA (0: sin color)

    [[nodiscard]] bool empty() const noexcept { return ini.empty(); }
    bool operator==(const SavedView&) const = default;
};

// Escena frecuente del modo Simple: foto con nombre del programador, recuperable con un toque. Vinculada a un preset
// `All` del pool: los cues grabados con ella guardan la referencia y se actualizan al reemplazar la escena.
struct QuickSceneValue {
    uint32_t fixture = 0;
    AttributeType type = AttributeType::Dimmer;
    float value = 0.0f;
    uint32_t preset_id = 0; // > 0: referencia a preset (con `value` como respaldo)
};

struct QuickScene {
    std::string name;
    std::vector<QuickSceneValue> values;
    uint32_t preset_id = 0; // preset `All` vinculado (0: sin vincular, escenas anteriores a la vinculación)

    [[nodiscard]] bool empty() const noexcept { return values.empty(); }
};

inline constexpr int kQuickSceneCount = 16;

// Vincula la escena a un preset `All` con sus valores: actualiza su preset (o lo recrea con el mismo ID si se borró)
// o crea uno con el siguiente ID libre, y apunta todas sus referencias a él. Devuelve el ID del preset.
uint32_t link_quick_scene(QuickScene& scene, PresetManager& presets);

inline constexpr std::string_view kDefaultProPin = "1234";

// PIN válido: solo dígitos, entre 4 y `max_digits`.
[[nodiscard]] bool is_valid_pin(std::string_view pin, std::size_t max_digits = 6) noexcept;

// Ajustes del show que no pertenecen al patch/presets/cues.
struct ShowSettings {
    ShowScript script{}; // libreto y notas de cabina (notes.hpp)
    std::string pro_pin{kDefaultProPin}; // PIN para pasar del modo Simple al Pro (bloqueo docente, no es seguridad)
    bool show_stage_references = false;
    std::vector<StageZone> stage_zones{};
    // Layout Pool: vistas de planta con su cámara, posiciones y objetos. Siempre hay al menos una.
    std::vector<LayoutView> layouts{make_default_layout()};
    // Nodos Art-Net de salida. Un show sin sección "network" conserva los nodos actuales al cargarse.
    std::vector<net::ArtNetNode> network_nodes{};
    // Escenas frecuentes: índice = ranura (0..kQuickSceneCount-1); las ranuras vacías del final pueden faltar.
    std::vector<QuickScene> quick_scenes{};
    // Pool de grupos (selecciones con nombre y color), ordenado por ID.
    std::vector<FixtureGroup> groups{};
    // Pool de macros (secuencias de comandos CLI), ordenado por ID.
    std::vector<MacroDef> macros{};
    // Acentos cromáticos de las ventanas del modo Pro (solo los personalizados).
    std::vector<WindowTheme> window_themes{};
    // Vistas del modo Pro, en orden de aparición en la barra (hasta kMaxViews).
    std::vector<SavedView> views{};

    // Cambio de ID de fixture: remapea posiciones y botones de grupo de los layouts y los valores de las escenas.
    void remap_fixture(uint32_t from, uint32_t to);
};

// Partes opcionales del show: si el puntero es nulo, no se guardan ni se cargan.
struct ShowExtras {
    ExecutorPool* executors = nullptr;
    ShowSettings* settings = nullptr;
    FxEngine* fx = nullptr; // efectos activos (FX Engine): se guardan con el show
};

inline constexpr std::string_view kShowfileExtension = ".candileja.json";
// Carpeta única de shows (relativa al directorio de trabajo, junto a fixtures/): Save/Load Show solo usan esta.
inline constexpr std::string_view kShowsDir = "shows";
inline constexpr int kShowfileVersion = 1;
// Perfil de fixture: .cdjf (CueDMX Fixture) es el formato actual; .candileja-fixture.json y .json se siguen leyendo.
inline constexpr std::string_view kFixtureProfileExtension = ".cdjf";
inline constexpr std::string_view kLegacyFixtureProfileExtension = ".candileja-fixture.json";
[[nodiscard]] inline bool is_fixture_profile_name(std::string_view name) noexcept {
    return name.ends_with(kFixtureProfileExtension) || name.ends_with(kLegacyFixtureProfileExtension);
}
// Red predeterminada del equipo (directorio de trabajo, junto a cuedmx-gui.ini): se aplica al iniciar y en
// "Show nuevo".
inline constexpr std::string_view kNetworkDefaultsFile = "config_red_default.json";

struct FixtureProfile;

// Cambio de PIN: exige el PIN actual y que el nuevo (4 a 6 dígitos) coincida con su confirmación.
// Si algo falla, `settings` no cambia y `error` explica el motivo.
bool change_pro_pin(ShowSettings& settings, std::string_view current, std::string_view new_pin, std::string_view confirm,
                    std::string* error = nullptr);

// Nombre de show -> ruta dentro de kShowsDir ("" -> "shows/show.candileja.json"). Se descarta cualquier carpeta
// del nombre ("../x" -> "shows/x.candileja.json"); un nombre terminado en ".json" se respeta tal cual.
[[nodiscard]] std::string showfile_path(std::string_view name);

struct ShowFileInfo {
    std::string file;       // nombre de archivo dentro de kShowsDir (lo que acepta Load Show)
    std::string name;       // sin extensión, para mostrar
    std::time_t modified = 0;
    std::uintmax_t size = 0; // bytes
};

// Shows (*.json) de kShowsDir, del más reciente al más antiguo. Vacío si la carpeta no existe.
[[nodiscard]] std::vector<ShowFileInfo> list_shows();
// Nombre para mostrar de un archivo o nombre de show ("gira.candileja.json" -> "gira").
[[nodiscard]] std::string show_display_name(std::string_view file);

[[nodiscard]] json::Value serialize_show(const PatchManager& patch, const PresetManager& presets,
                                         const Cuelist& cuelist, const ShowExtras& extras = {});

// Carga transaccional: valida todo antes de sustituir el estado; si falla, el estado actual queda intacto.
bool deserialize_show(const json::Value& root, PatchManager& patch, PresetManager& presets, Cuelist& cuelist,
                      std::string* error = nullptr, const ShowExtras& extras = {});

// Escritura atómica (archivo temporal + rename).
bool save_to_file(const std::string& path, const PatchManager& patch, const PresetManager& presets,
                  const Cuelist& cuelist, std::string* error = nullptr, const ShowExtras& extras = {});
bool load_from_file(const std::string& path, PatchManager& patch, PresetManager& presets, Cuelist& cuelist,
                    std::string* error = nullptr, const ShowExtras& extras = {});

// JSON genérico a disco (escritura atómica con sangría 2) y lectura con parseo. Si falla, `error` explica el motivo.
bool write_json_file(const std::string& path, const json::Value& root, std::string* error = nullptr);
[[nodiscard]] std::optional<json::Value> read_json_file(const std::string& path, std::string* error = nullptr);

// Nodos Art-Net <-> JSON ({"name", "ip", "port", "universes": [base 0], "enabled"}). La IP la valida
// ArtNetSender::set_nodes al aplicarlos. Si falla, `out` no se modifica.
[[nodiscard]] json::Value nodes_to_json(const std::vector<net::ArtNetNode>& nodes);
bool nodes_from_json(const json::Value& value, std::vector<net::ArtNetNode>& out, std::string* error = nullptr);
bool save_network_defaults(const std::string& path, const std::vector<net::ArtNetNode>& nodes, std::string* error = nullptr);
bool load_network_defaults(const std::string& path, std::vector<net::ArtNetNode>& out, std::string* error = nullptr);

// Perfiles de fixture en el mismo formato que el showfile (reutilizables entre shows).
[[nodiscard]] json::Value profile_to_json(const FixtureProfile& profile);
// Valida estructura y coherencia (validate_profile). Si falla, `out` no se modifica.
bool profile_from_json(const json::Value& value, FixtureProfile& out, std::string* error = nullptr);
bool save_profile_to_file(const std::string& path, const FixtureProfile& profile, std::string* error = nullptr);
bool load_profile_from_file(const std::string& path, FixtureProfile& out, std::string* error = nullptr);

// Perfil de la librería de fixtures: un .cdjf (o .candileja-fixture.json) o un modo DMX de un .gdtf (parseado en memoria).
struct LibraryEntry {
    std::string path;    // archivo de origen
    std::string label;   // "Modelo · Marca"
    FixtureProfile profile;
};
// Escanea `dir` (orden alfabético): *.cdjf (prioritario), *.candileja-fixture.json, *.json y *.gdtf (una entrada por modo DMX). Los archivos
// ilegibles se omiten y se describen en `errors` si se pasa.
[[nodiscard]] std::vector<LibraryEntry> scan_fixture_library(const std::string& dir, std::vector<std::string>* errors = nullptr);

} // namespace cuedmx::core
