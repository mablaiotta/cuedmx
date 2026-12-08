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
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/fx_engine.hpp"
#include "cuedmx/core/notes.hpp"

namespace cuedmx::core {

class PresetManager;
class Programmer;

struct CueChannelValue {
    float raw_value = 0.0f;     // valor plano (o copia del preset al grabar, usada como respaldo)
    bool is_referenced = false;
    uint32_t preset_id = 0;

    // Valor efectivo: el del preset si existe todavía, si no `raw_value`.
    [[nodiscard]] float resolve(const PresetManager& presets, uint32_t fixture_id, AttributeType type) const noexcept;
};

// Disparo del cue (pertenece al cue que se dispara).
enum class TriggerType : uint8_t {
    Go,     // manual
    Follow, // automático al terminar el fade del cue anterior
    Time,   // automático `trigger_time` segundos después de que arrancó el cue anterior
};

[[nodiscard]] const char* trigger_type_name(TriggerType type) noexcept; // "Go" / "Follow" / "Time"
[[nodiscard]] std::optional<TriggerType> trigger_type_from_name(std::string_view name) noexcept; // insensible a mayúsculas

inline constexpr std::size_t kMaxCueCmdLength = 256; // = kMaxMacroLength de los botones ejecutores

inline constexpr float kDefaultMibTime = 2.0f; // s de reposicionamiento Move In Black

// Move In Black del cue entrante: Auto hereda el de la cuelist, Enabled lo fuerza y Disabled lo anula.
enum class MibMode : uint8_t { Auto, Enabled, Disabled };

[[nodiscard]] const char* mib_mode_name(MibMode mode) noexcept; // "Auto" / "On" / "Off"
[[nodiscard]] std::optional<MibMode> mib_mode_from_name(std::string_view name) noexcept; // insensible a mayúsculas

// Grabar sobre un cue existente: fusionar con lo que tiene o reemplazarlo por completo.
enum class RecordMode : uint8_t { Merge, Overwrite };

struct Cue {
    float number = 0.0f;
    std::string name{};
    std::string notes{};   // indicación para el operador ("Entra cuando el actor sale")
    // Línea de comandos que se ejecuta sola al disparar el cue (Go, Time o Follow): "Go Exec 2; Macro 4". Separador ';'.
    std::string cmd{};
    std::string prompt_text{}; // pie del guion teatral ("Entra la actriz -> GO al portazo"); ver notes.hpp
    float fade_in = 0.0f;  // s: subidas de Dimmer y atributos LTP
    float fade_out = 0.0f; // s: bajadas de Dimmer
    float delay = 0.0f;    // s
    TriggerType trigger_type = TriggerType::Go;
    float trigger_time = 0.0f; // s (solo TriggerType::Time)
    MibMode mib_mode = MibMode::Auto;
    std::optional<float> mib_fade_time{}; // s; sin valor, el tiempo MIB de la cuelist
    std::map<uint32_t, std::map<AttributeType, CueChannelValue>> values{};
    // Efectos que arrancan en este cue (siguen por tracking hasta un STOMP o un efecto que module lo mismo).
    std::vector<ActiveEffect> effects{};
    // Frenos que ejecuta este cue; el valor estático queda en `values`.
    std::vector<StompCommand> stomps{};

    [[nodiscard]] std::size_t value_count() const noexcept;
};

class Cuelist {
public:
    // Graba los valores del programador en `number` (crea el cue o, si existe, fusiona/reemplaza según `mode`).
    // Con `cue_only` en una lista con tracking, el cue siguiente recibe los valores que heredaba antes del cambio para
    // que este no se propague. En una lista Cue Only (`tracking() == false`) nada se propaga y el cue siguiente no se
    // toca. nullptr si `number` <= 0.
    const Cue* record_cue(float number, const Programmer& programmer, float fade_in, float fade_out, float delay,
                          bool cue_only, RecordMode mode = RecordMode::Merge);
    bool remove_cue(float number);
    // Cambio de ID de fixture: remapea valores, efectos y stomps de todos los cues (conserva la instancia de las celdas).
    void remap_fixture(uint32_t from, uint32_t to);
    // Inserta un cue completo (reemplaza si el número existe). false si el número es inválido.
    bool insert_cue(Cue cue);
    // Sustituye todos los cues (carga de show).
    void replace_all(Cuelist&& other);
    // Deshacer: restaura una copia previa de los cues.
    void restore_cues(std::vector<Cue> cues);

    // Renumber: numera los cues en orden como start, start+step, ... conservando datos, nombres, tiempos y
    // triggers. Devuelve el mapeo (antiguo, nuevo); vacío si start/step no son > 0.
    std::vector<std::pair<float, float>> renumber(float start, float step);

    // Renumber Cue <from> Thru <to> [At <start>] Step <step>: renumera atómicamente solo los cues con número en
    // [from, to] (start, start+step, ...). Rechaza (false, sin cambios) rangos vacíos, start/step <= 0 o un nuevo
    // número que choque con un cue fuera del rango. Conserva todos los datos; reordena si hace falta. `mapping`
    // recibe los pares (antiguo, nuevo).
    bool renumber_cues(float from_cue, float to_cue, float start_cue, float step,
                       std::vector<std::pair<float, float>>* mapping = nullptr,
                       float* collision = nullptr); // collision: cue existente con el que chocó (si lo hubo)

    // Edición en vivo. false si el cue no existe o los valores no son válidos.
    bool set_cue_name(float number, std::string name);
    bool set_cue_notes(float number, std::string notes);
    bool set_cue_prompt(float number, std::string prompt_text);
    bool set_cue_cmd(float number, std::string cmd);
    bool set_cue_times(float number, float fade_in, float fade_out, float delay);
    bool set_cue_trigger(float number, TriggerType type, float trigger_time = 0.0f);
    bool set_cue_mib(float number, MibMode mode, std::optional<float> fade_time = std::nullopt);

    [[nodiscard]] const Cue* find(float number) const noexcept;
    // Cues con al menos un canal referenciado a `preset_id` (se actualizan solos al cambiar el preset).
    [[nodiscard]] std::size_t count_cues_referencing(uint32_t preset_id) const noexcept;
    [[nodiscard]] std::span<const Cue> cues() const noexcept { return cues_; }
    [[nodiscard]] const Cue* next_after(std::optional<float> number) const noexcept;
    // Como next_after, pero tras el último cue vuelve al primero (Go cíclico).
    [[nodiscard]] const Cue* next_cyclic(std::optional<float> number) const noexcept;
    [[nodiscard]] const Cue* previous_before(float number) const noexcept;

    // Estado resultante en `target_cue` acumulando desde el primer cue (Tracking), con presets resueltos.
    [[nodiscard]] AttributeState get_tracked_state(float target_cue, const PresetManager& presets) const;
    // Igual, sin resolver: conserva las referencias a preset (cargar un cue completo al programador).
    [[nodiscard]] std::unordered_map<uint64_t, CueChannelValue> tracked_look(float target_cue) const {
        return tracked_values(target_cue, true);
    }
    // Solo los valores grabados explícitamente en `target_cue`, con presets resueltos (foto aislada, Cue Only).
    [[nodiscard]] AttributeState get_cue_state(float target_cue, const PresetManager& presets) const;
    // Estado en escena de `target_cue` según el modo de la lista: acumulado (Tracking) o solo el cue (Cue Only).
    // Lo usan la reproducción a 40 Hz, Preview y Move In Black.
    [[nodiscard]] AttributeState get_playback_state(float target_cue, const PresetManager& presets) const {
        return tracking_ ? get_tracked_state(target_cue, presets) : get_cue_state(target_cue, presets);
    }
    // Igual, sin resolver (cargar el look del cue al programador).
    [[nodiscard]] std::unordered_map<uint64_t, CueChannelValue> playback_look(float target_cue) const;

    // Tracking (por defecto): un cue hereda lo grabado en los anteriores. Cue Only: cada cue es una foto aislada; lo no
    // grabado en el cue vuelve a su valor por defecto. Rige desde la siguiente transición (Go / Goto / Back).
    [[nodiscard]] bool tracking() const noexcept { return tracking_; }
    void set_tracking(bool enabled) noexcept { tracking_ = enabled; }

    // Move In Black: con el cue en escena terminado, las luminarias apagadas que se encienden en el cue siguiente
    // se reposicionan (Pan/Tilt, color, gobos...) en `mib_time` s mientras siguen a oscuras.
    [[nodiscard]] bool mib_enabled() const noexcept { return mib_enabled_; }
    [[nodiscard]] float mib_time() const noexcept { return mib_time_; }
    void set_mib(bool enabled, float seconds = kDefaultMibTime) noexcept;
    // MIB efectivo al preparar `cue` (entrante): su modo sobre el de la cuelist y su tiempo o el de la lista.
    [[nodiscard]] bool mib_applies(const Cue& cue) const noexcept;
    [[nodiscard]] float mib_time_for(const Cue& cue) const noexcept { return cue.mib_fade_time.value_or(mib_time_); }

    [[nodiscard]] uint64_t revision() const noexcept { return revision_; }

private:
    [[nodiscard]] Cue* find_mutable(float number) noexcept;
    [[nodiscard]] std::unordered_map<uint64_t, CueChannelValue> tracked_values(float target_cue,
                                                                             bool inclusive) const;

    std::vector<Cue> cues_; // ordenados por número
    uint64_t revision_ = 0;
    bool mib_enabled_ = false;
    float mib_time_ = kDefaultMibTime;
    bool tracking_ = true; // ajuste del ejecutor: no lo copian replace_all / restore_cues
};

[[nodiscard]] bool same_cue_number(float a, float b) noexcept;

} // namespace cuedmx::core
