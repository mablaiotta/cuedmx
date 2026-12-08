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

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/attribute_mix.hpp"
#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/fx_engine.hpp"
#include "cuedmx/core/playback_engine.hpp"

namespace cuedmx::core {

class PatchManager;
class PresetManager;
class Programmer;
class UniverseBuffer;

// Memoria física separada: faders y botones tienen cada uno su cuelist, nombre y configuración (un botón nunca pisa un
// fader). Direccionamiento por página, con la página 1 sin prefijo:
//   Página 1:  faders 1..99 · botones 101..199 y 201..299 (bloques base) + bloques extra 301..399 ... 901..999.
//   Página P>1: faders P.1..P.99 · botones P.101..P.199, P.201..P.299 ... (los mismos bloques, por página).
// Número interno (el que usan la API, el showfile y MIDI): (página-1)*1000 + etiqueta. Así la página 1 conserva su
// número visible y agregar páginas o bloques nunca renumera ni pisa lo ya programado. Todos los ejecutores habilitados
// se reservan al agregar la página o el bloque (acción de la GUI), nunca en el ciclo de 40 Hz.
inline constexpr int kFadersPerPage = 99;      // etiquetas 1..99
inline constexpr int kButtonsPerBlock = 99;    // bloque h: etiquetas h*100+1 .. h*100+99
inline constexpr int kDefaultButtonBlocks = 2; // 101..199 y 201..299
inline constexpr int kMaxButtonBlocks = 9;     // hasta 901..999
inline constexpr int kMaxPages = 10;
inline constexpr int kPageStride = 1000;
inline constexpr int kMaxExecId = kMaxPages * kPageStride - 1;

[[nodiscard]] constexpr int executor_id(int page, int label) noexcept { return (page - 1) * kPageStride + label; }
[[nodiscard]] constexpr int executor_page(int id) noexcept { return id / kPageStride + 1; }
[[nodiscard]] constexpr int executor_label(int id) noexcept { return id % kPageStride; }
// Etiquetas válidas: 1..99 (fader) o h*100+n con h = 1..9 y n = 1..99 (botón).
[[nodiscard]] constexpr bool executor_label_valid(int label) noexcept {
    if (label >= 1 && label <= kFadersPerPage) return true;
    return label / 100 >= 1 && label / 100 <= kMaxButtonBlocks && label % 100 >= 1 && label <= 999;
}
[[nodiscard]] constexpr bool executor_is_button(int id) noexcept { return executor_label(id) > 100; }
[[nodiscard]] constexpr int executor_block(int id) noexcept { return executor_is_button(id) ? executor_label(id) / 100 : 0; } // 1..9
// Texto como lo escribe el usuario: "5", "101", "2.5", "2.101".
[[nodiscard]] std::string format_executor_id(int id);
// "5", "101", "2.5", "2.101" -> número interno; nullopt si el formato o la etiqueta no son válidos (no mira qué páginas existen).
[[nodiscard]] std::optional<int> parse_executor_ref(std::string_view text) noexcept;

// Shows y asignaciones MIDI anteriores: ejecutores 1..96 = faders, 97..192 = botones 101..132, 201..232, 301..332.
// Devuelve el número interno actual (0 si no era válido).
[[nodiscard]] constexpr int legacy_executor_to_id(int old_exec) noexcept {
    if (old_exec >= 1 && old_exec <= 96) return old_exec;
    if (old_exec >= 97 && old_exec <= 192) {
        const int b = old_exec - 97;
        return (b / 32 + 1) * 100 + b % 32 + 1;
    }
    return 0;
}

// Comportamiento como botón ejecutor (ventana Button Executors).
enum class ButtonMode : uint8_t {
    Toggle, // pulsar: arranca / apaga
    Flash,  // mientras se mantiene: arrancado al 100 %
    Temp,   // mientras se mantiene: arrancado a su nivel de fader
    Go,     // pulsar: Go (siguiente cue) sin apagar; con destino Cue, salta a ese cue
};

// Qué dispara el botón: la cuelist del ejecutor, un cue concreto de ella o un macro (línea de comandos).
enum class ButtonTarget : uint8_t { Cuelist, Cue, Macro };
inline constexpr std::size_t kMaxMacroLength = 256;

[[nodiscard]] const char* button_target_name(ButtonTarget target) noexcept;
[[nodiscard]] std::optional<ButtonTarget> button_target_from_name(std::string_view name) noexcept;

[[nodiscard]] const char* button_mode_name(ButtonMode mode) noexcept;
[[nodiscard]] std::optional<ButtonMode> button_mode_from_name(std::string_view name) noexcept;

// Cómo mezcla el Dimmer de un ejecutor con los demás.
enum class DimmerMixMode : uint8_t {
    HTP,          // mezclar: gana el nivel más alto; nunca apaga a otro ejecutor
    LTP_Override, // pisar: sus Dimmer sustituyen a los de ejecutores activados antes
};

[[nodiscard]] const char* dimmer_mix_mode_name(DimmerMixMode mode) noexcept; // "HTP" / "LTP_Override"
[[nodiscard]] std::optional<DimmerMixMode> dimmer_mix_mode_from_name(std::string_view name) noexcept;

// Segundos que tarda en apagarse un ejecutor con auto_off_on_overwritten al ser pisado por completo.
inline constexpr float kAutoOffFadeSeconds = 1.0f;

// Función del ejecutor: cuelist con nivel, o fader de un master del motor (Modo Simple).
enum class ExecutorMode : uint8_t {
    Playback,   // reproductor de Cuelist / Chaser (con nivel HTP)
    Velocidad1, // Master de Velocidad 1: BPM (20..240) de los efectos que lo siguen
    Velocidad2,
    Velocidad3,
    Velocidad4,
    RateMaster, // factor de tiempo de las cuelists (0.25x..4.0x)
    ExecTime,   // tiempo forzado de fade de los ejecutores (0..10 s)
    ProgTime,   // tiempo de transición del programador / presets (0..10 s)
};
inline constexpr int kSpeedMasterSlots = 4;
// Índice 0..3 del Master de Velocidad del modo, o -1 si no es un master de velocidad.
[[nodiscard]] constexpr int speed_master_index(ExecutorMode mode) noexcept {
    const int v = static_cast<int>(mode) - static_cast<int>(ExecutorMode::Velocidad1);
    return v >= 0 && v < kSpeedMasterSlots ? v : -1;
}

[[nodiscard]] const char* executor_mode_name(ExecutorMode mode) noexcept; // "Playback" / "Velocidad1".."Velocidad4" / "RateMaster" / "ExecTime" / "ProgTime"
[[nodiscard]] std::optional<ExecutorMode> executor_mode_from_name(std::string_view name) noexcept;

inline constexpr float kSpeedMasterMinBpm = 20.0f;
inline constexpr float kSpeedMasterMaxBpm = 240.0f;
inline constexpr float kRateMasterMin = 0.25f;
inline constexpr float kRateMasterMax = 4.0f;
inline constexpr float kExecTimeMaxSeconds = 10.0f;
inline constexpr float kProgTimeMaxSeconds = 10.0f;
// Mapeo fader (0..1) -> valor del master. Rate: 0.5 = 1.0x (escala logarítmica 0.25x..4x).
[[nodiscard]] float speed_bpm_from_fader(float fader) noexcept;
[[nodiscard]] float rate_from_fader(float fader) noexcept;
[[nodiscard]] float exec_time_from_fader(float fader) noexcept;
[[nodiscard]] float prog_time_from_fader(float fader) noexcept;

// Color de ejecutor 0xRRGGBBAA; kNoExecutorColor (0) = neutro, sin color asignado.
inline constexpr uint32_t kNoExecutorColor = 0;
[[nodiscard]] std::string format_color_hex(uint32_t rgba); // "#RRGGBBAA"
// Acepta "#RRGGBB" (alfa FF) y "#RRGGBBAA", sin distinguir mayúsculas.
[[nodiscard]] std::optional<uint32_t> parse_color_hex(std::string_view text) noexcept;

// Efecto de fábrica asignado a un botón ejecutor, con los fixtures a los que se aplica.
struct ExecutorFx {
    FxPreset preset = FxPreset::DimmerWave;
    std::vector<uint32_t> fixtures;

    bool operator==(const ExecutorFx&) const = default;
};

// Página de ejecutores . El ejecutor 1 es la cuelist principal; los 2..32 tienen su propia
// cuelist. El ejecutor seleccionado recibe el transporte principal (Go/Pause/Back) y las operaciones de cue.
// Cada uno aporta su salida con un fader de nivel:
//  - Dimmer: HTP por defecto, escalado por el fader (o al 100 % con FLASH). Un ejecutor en LTP_Override (Pisar)
//    sustituye el Dimmer de las luminarias que graba. Con auto_off_on_overwritten, al arrancar un ejecutor en
//    Pisar cuyas luminarias cubren todas las del ejecutor, este se apaga con un fade de kAutoOffFadeSeconds.
//  - Resto de atributos: LTP; gana el ejecutor activado más recientemente con nivel > 0.
// La salida final de intensidad se escala por el Grand Master (Blackout = 0).
// No thread-safe: se usa bajo el mutex del motor.
class ExecutorPool {
public:
    ExecutorPool(Cuelist& main_cuelist, PlaybackEngine& main_playback, const PresetManager& presets, PatchManager& patch,
                 Programmer& programmer);

    // Número interno con etiqueta posible (sin mirar qué páginas y bloques están habilitados).
    [[nodiscard]] static bool valid_id(int exec) noexcept {
        return exec >= 1 && exec <= kMaxExecId && executor_label_valid(executor_label(exec));
    }
    // Ejecutor existente: su página y su bloque están habilitados.
    [[nodiscard]] bool valid(int exec) const noexcept {
        return exec >= 1 && exec <= kMaxExecId && slots_[static_cast<std::size_t>(exec - 1)] != nullptr;
    }
    [[nodiscard]] static bool is_button_slot(int exec) noexcept { return valid_id(exec) && executor_is_button(exec); }
    // Nombre de fábrica: "Main" (1), "Exec n" / "Exec p.n" (faders) o "Sin asignar" (botones).
    [[nodiscard]] static std::string default_name(int exec);

    // Páginas y bloques habilitados. Solo crecen (agregar no borra ni pisa nada); reset() vuelve a la base.
    [[nodiscard]] int page_count() const noexcept;
    [[nodiscard]] int button_blocks(int page) const noexcept; // 0 si la página no existe
    bool add_page();                                          // false al llegar a kMaxPages
    bool add_button_block(int page);                          // false si la página no existe o ya tiene kMaxButtonBlocks
    // Bloques de botones por página (1..kMaxPages páginas, cada una con 1..kMaxButtonBlocks). Carga de un show: sustituye
    // el esquema y libera lo que quede fuera. false si el esquema no es válido.
    bool set_layout(const std::vector<uint8_t>& blocks_per_page);
    [[nodiscard]] std::vector<uint8_t> layout() const;
    // Ejecutores habilitados en orden ascendente (para recorrerlos sin tocar los huecos del esquema).
    [[nodiscard]] const std::vector<int>& ids() const noexcept { return ids_; }

    [[nodiscard]] Cuelist* cuelist(int exec) noexcept;
    [[nodiscard]] const Cuelist* cuelist(int exec) const noexcept;
    [[nodiscard]] PlaybackEngine* playback(int exec) noexcept;
    [[nodiscard]] const PlaybackEngine* playback(int exec) const noexcept;

    // Ejecutor seleccionado (Select Exec): destino de Go/Pause/Back/Goto y de Record/Update/Edit/Delete Cue.
    bool select(int exec) noexcept;
    [[nodiscard]] int selected() const noexcept { return selected_; }

    [[nodiscard]] const std::string& name(int exec) const noexcept;
    void set_name(int exec, std::string name);
    [[nodiscard]] float level(int exec) const noexcept;
    void set_level(int exec, float level) noexcept;
    [[nodiscard]] bool flash(int exec) const noexcept;
    // Pulsar FLASH: nivel al 100 % (y arranca el ejecutor si estaba parado); soltar: vuelve al fader.
    void set_flash(int exec, bool pressed);

    // Modo del ejecutor. Fuera de Playback su fader gobierna un master (ver update) y no mezcla ninguna cuelist.
    [[nodiscard]] ExecutorMode mode(int exec) const noexcept;
    void set_mode(int exec, ExecutorMode mode) noexcept;
    [[nodiscard]] ExecutorMode get_mode(int exec) const noexcept { return mode(exec); }
    // Valor del master que gobierna el fader del ejecutor según su modo (Playback: el nivel).
    [[nodiscard]] float mode_value(int exec) const noexcept;
    // Factor de velocidad de cues vigente (1.0 sin Rate Master).
    [[nodiscard]] float rate_master() const noexcept { return rate_master_; }

    // Vínculo de velocidad (0 = sin vínculo, 1..4 = Velocidad 1..4): los efectos de los cues de este ejecutor (y su
    // efecto de botón) corren al BPM de ese master. `exec` es 1..kExecutorCount, como en el resto de la API.
    [[nodiscard]] uint8_t get_speed_master_link(int exec) const noexcept;
    void set_speed_master_link(int exec, uint8_t link);
    // Reaplica vínculos y faders de modo sobre el motor de efectos (tras sustituirlo, p. ej. al cargar un show).
    void sync_engine_masters();

    // Color de identificación (Color Coding) que la interfaz muestra en faders y botones.
    [[nodiscard]] uint32_t color(int exec) const noexcept;
    void set_color(int exec, uint32_t rgba) noexcept;

    [[nodiscard]] ButtonMode button_mode(int exec) const noexcept;
    void set_button_mode(int exec, ButtonMode mode) noexcept;
    // Destino del botón. Cue: `cue` es el número al que salta; Macro: `macro` es la línea de comandos que se encola al pulsar
    // (el motor la ejecuta en el siguiente ciclo, ver take_macros). false si el cue es <= 0 o el macro está vacío / es largo.
    bool set_button_target(int exec, ButtonTarget target, float cue = 0.0f, std::string macro = {});
    [[nodiscard]] ButtonTarget button_target(int exec) const noexcept;
    [[nodiscard]] float button_cue(int exec) const noexcept;
    [[nodiscard]] const std::string& button_macro(int exec) const noexcept;
    // Macros pulsados desde la última llamada (vacía la cola).
    [[nodiscard]] std::vector<std::string> take_macros();
    // Encola una línea de comandos para el próximo ciclo (la usan los botones, el pool de macros y el comando "Macro <n>").
    void queue_macro(std::string line) {
        if (pending_macros_.size() < 64) pending_macros_.push_back(std::move(line));
    }
    // Botón ejecutor según su modo (Toggle actúa al pulsar; Flash/Temp al pulsar y al soltar).
    void press_button(int exec, bool pressed);

    // Efecto en el botón: Toggle lo arranca / frena con cada pulsación; Flash y Temp lo mantienen mientras se
    // pulsa. Se suma al comportamiento del cue del ejecutor (que puede estar vacío). false si faltan fixtures.
    bool assign_fx(int exec, FxPreset preset, std::vector<uint32_t> fixtures);
    void clear_fx(int exec);
    [[nodiscard]] const ExecutorFx* fx(int exec) const noexcept;
    [[nodiscard]] bool fx_running(int exec) const noexcept; // el efecto asignado está activo ahora
    void set_fx_running(int exec, bool on);

    [[nodiscard]] DimmerMixMode dimmer_mix_mode(int exec) const noexcept;
    void set_dimmer_mix_mode(int exec, DimmerMixMode mode) noexcept;
    [[nodiscard]] bool auto_off_on_overwritten(int exec) const noexcept;
    void set_auto_off_on_overwritten(int exec, bool enabled) noexcept;

    // Exec Time: tiempo maestro que sustituye los fades de los ejecutores que lo siguen.
    [[nodiscard]] bool uses_exec_time(int exec) const noexcept;
    void set_uses_exec_time(int exec, bool enabled) noexcept;

    // Tracking (por defecto) o Cue Only de la cuelist del ejecutor: rige la reproducción (salida, Preview, MIB) y la grabación.
    [[nodiscard]] bool tracking(int exec) const noexcept;
    void set_tracking(int exec, bool enabled) noexcept;
    void set_exec_time(bool enabled, float seconds) noexcept;
    [[nodiscard]] bool exec_time_enabled() const noexcept { return exec_time_enabled_; }
    [[nodiscard]] float exec_time() const noexcept { return exec_time_; }

    // Grand Master (0..1) y Blackout sobre la intensidad de salida.
    void set_grand_master(float level) noexcept;
    [[nodiscard]] float grand_master() const noexcept { return grand_master_; }
    void set_blackout(bool enabled) noexcept { blackout_ = enabled; }
    [[nodiscard]] bool blackout() const noexcept { return blackout_; }

    bool go(int exec);
    bool pause(int exec);
    void off(int exec);
    [[nodiscard]] bool running(int exec) const noexcept;

    // Sustituye la cuelist de un ejecutor 2..32 (copia / carga de show).
    bool assign(int exec, Cuelist&& cuelist, std::string name, float level = 1.0f);
    // Vacía el ejecutor: lo detiene, descarta su cuelist y su efecto de botón (el 1 conserva su nombre; 2..32 recuperan "Exec n").
    bool clear(int exec);
    // Cambio de ID de fixture: remapea los efectos de botón y las cuelists de todos los ejecutores.
    void remap_fixture(uint32_t from, uint32_t to);
    void reset(); // para todos, vacía los 2..32 y restablece maestros y selección

    // Avanza todos los ejecutores, mezcla sus salidas y renderiza junto al programador.
    void update(float dt_seconds, UniverseBuffer& buffer);
    [[nodiscard]] const AttributeMix& mix() const noexcept { return mix_; }

private:
    struct Slot {
        std::string name;
        std::unique_ptr<Cuelist> own_cuelist;       // ejecutores 2..32
        std::unique_ptr<PlaybackEngine> own_playback;
        Cuelist* cuelist = nullptr;
        PlaybackEngine* playback = nullptr;
        float level = 1.0f;
        ExecutorMode mode = ExecutorMode::Playback;
        uint8_t speed_link = 0;
        bool flash = false;
        bool flash_started = false; // arrancado por FLASH/Temp: se apaga al soltar
        ButtonMode button_mode = ButtonMode::Toggle;
        ButtonTarget button_target = ButtonTarget::Cuelist;
        float button_cue = 0.0f;
        std::string button_macro{};
        std::optional<ExecutorFx> fx;
        uint32_t color = kNoExecutorColor;
        bool use_exec_time = false;
        DimmerMixMode mix_mode = DimmerMixMode::HTP;
        bool auto_off = false;
        float release_left = -1.0f; // s restantes del apagado automático (< 0: no se está apagando)
        uint64_t activation = 0; // orden LTP
        std::optional<float> last_cue;
        TransportState last_state = TransportState::Stopped;
    };

    Slot& slot(int exec) noexcept { return *slots_[static_cast<std::size_t>(exec - 1)]; }
    const Slot& slot(int exec) const noexcept { return *slots_[static_cast<std::size_t>(exec - 1)]; }
    void enable_slot(int exec);
    void disable_slot(int exec);
    void apply_layout(const std::array<uint8_t, kMaxPages>& blocks);
    void apply_time_override(Slot& s) noexcept;
    void release_mode_master(ExecutorMode previous) noexcept;
    void apply_mode_masters() noexcept; // fader -> Speed / Rate / Exec Time
    void auto_off_overwritten(const Slot& winner);

    Programmer& programmer_;
    Cuelist& main_cuelist_;
    PlaybackEngine& main_playback_;
    const PresetManager& presets_;
    PatchManager& patch_;
    std::vector<std::unique_ptr<Slot>> slots_; // índice = número interno - 1; nullptr = página / bloque no habilitado
    std::array<uint8_t, kMaxPages> blocks_{};   // bloques de botones por página; 0 = página no habilitada
    std::vector<int> ids_;                      // ejecutores habilitados (ascendente)
    struct ActiveEntry {
        const Slot* slot;
        float level;
    };
    std::vector<Slot*> order_;         // memoria del ciclo de 40 Hz: reservada al inicio, sin asignaciones por cuadro
    std::vector<ActiveEntry> active_;
    int selected_ = 1;
    uint64_t activation_counter_ = 0;
    std::vector<std::string> pending_macros_;
    bool exec_time_enabled_ = false;
    float exec_time_ = 0.0f;
    float rate_master_ = 1.0f;
    float grand_master_ = 1.0f;
    bool blackout_ = false;
    AttributeMix mix_; // reutilizada entre ciclos (sin asignaciones en régimen estable)
    uint64_t mix_signature_ = 0;
    bool mix_valid_ = false;
};

} // namespace cuedmx::core
