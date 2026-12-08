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
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"

namespace cuedmx::core {

class Cuelist;
class PatchManager;
class PresetManager;
class Programmer;
class UniverseBuffer;
struct Cue;

enum class TransportState : uint8_t { Stopped, Playing, Paused };

// Reproductor de una cuelist con crossfade temporal. Se avanza con tick(dt) desde el hilo de 40 Hz.
// No thread-safe: comandos y tick deben serializarse externamente.
//  - Dimmer: lineal; usa fade_in al subir y fade_out al bajar.
//  - LTP: curva suave (smoothstep) con fade_in.
//  - `delay` retrasa el inicio de todos los atributos.
//  - Triggers: si el cue siguiente es Follow, arranca solo `delay` s después de terminar el fade del actual
//    (y entonces su fade empieza sin delay); si es Time, a los `trigger_time` s de haber arrancado el actual.
//    Se arman con Go/Goto y se desarman con Back/Stop.
//  - Move In Black (Cuelist::mib_applies): al terminar el fade de un cue, mira el siguiente (look-ahead, cíclico); las
//    luminarias con Dimmer en 0 que se encienden en él mueven ya sus atributos no de intensidad (Pan/Tilt, color,
//    gobos, haz) hacia los valores de ese cue en Cuelist::mib_time_for s, a oscuras. El cue siguiente parte de ahí.
//    El modo MIB del cue entrante decide: Auto hereda el de la cuelist, Enabled lo fuerza, Disabled lo anula.
class PlaybackEngine {
public:
    PlaybackEngine(Cuelist& cuelist, const PresetManager& presets, PatchManager& patch, Programmer& programmer) noexcept;

    // Siguiente cue (o reanuda si está en pausa). En el último cue, el primer Go solo entra en fin de lista
    // (awaiting_restart, sin tocar la salida) y el segundo reinicia en el primer cue.
    bool go();
    bool back();     // cue anterior con sus tiempos (en fin de lista solo cancela la espera de reinicio)
    // Estado de destino de cada transición: Cuelist::get_playback_state (acumulado con Tracking; con Cue Only solo lo
    // grabado en el cue, y lo demás vuelve a su valor por defecto con el fade del cue entrante).
    // Salto directo al estado del cue. `fade_time` explícito (también 0 = corte) sustituye
    // los tiempos y el delay del cue solo en este salto; sin él se respeta el tiempo propio del cue.
    bool goto_cue(float number, std::optional<float> fade_time = std::nullopt);
    // Previsualización: estado en escena (según Tracking / Cue Only) de cualquier cue, sin tocar programador, salida ni transporte.
    // nullopt si el cue no existe.
    [[nodiscard]] std::optional<AttributeState> preview_cue(float cue_number) const;
    bool pause();    // congela el crossfade en curso (y cancela la espera de reinicio)
    void stop();     // libera la salida de playback

    void tick(float dt_seconds);

    // Identificador con el que sus cues marcan los efectos que lanzan (`EffectInstance::cue_owner`).
    [[nodiscard]] uint32_t fx_owner() const noexcept { return fx_owner_; }

    // Exec Time: si hay valor, los fades de las siguientes transiciones usan este tiempo (in y out).
    void set_time_override(std::optional<float> seconds) noexcept { time_override_ = seconds; }
    // Renumber: actualiza los números de cue activo/previo según el mapeo (antiguo, nuevo).
    void remap_cues(const std::vector<std::pair<float, float>>& mapping) noexcept;
    // Cruza manual: la mano del operador fija el avance del crossfade con un fader (0..1) en lugar del tiempo.
    // Cada recorrido completo del fader (0 -> 1 o 1 -> 0) es una transición al cue siguiente: al salir del extremo
    // en reposo arranca y al llegar al opuesto la completa (respetando delay y fades del cue como proporción; un
    // cue de tiempo 0 cruza linealmente). Los triggers Follow/Time no se disparan durante el recorrido.
    // Al activarla, `position` es la posición actual del fader. Al desactivarla a mitad, el fade sigue por tiempo.
    void set_manual_crossfade(bool enabled, float position = 0.0f) noexcept;
    [[nodiscard]] bool manual_crossfade() const noexcept { return manual_; }
    // Mueve el fader de la cruza manual. false si arrancar el recorrido no es posible (no hay cue siguiente).
    bool set_manual_position(float position);
    [[nodiscard]] float manual_position() const noexcept { return manual_position_; }
    // 0..1 del recorrido en curso (0 si no hay transición bajo la mano).
    [[nodiscard]] float manual_stroke() const noexcept;
    // tick + mezcla con el programador y render al buffer.
    void update(float dt_seconds, UniverseBuffer& buffer);

    // Líneas CMD de los cues disparados desde la última llamada (vacía la lista). El ExecutorPool las encola para que el
    // hilo de 40 Hz las ejecute con el parser; el reproductor no conoce el parser.
    [[nodiscard]] std::vector<std::string> take_cue_commands() { return std::exchange(cue_commands_, {}); }

    [[nodiscard]] TransportState state() const noexcept { return state_; }
    [[nodiscard]] std::optional<float> current_cue() const noexcept { return current_; }
    [[nodiscard]] std::optional<float> previous_cue() const noexcept { return previous_; }
    [[nodiscard]] bool fading() const noexcept { return fading_; }
    // Fin de lista: un Go más reinicia en el primer cue.
    [[nodiscard]] bool awaiting_restart() const noexcept;
    [[nodiscard]] float elapsed() const noexcept { return elapsed_; }
    [[nodiscard]] float cue_elapsed() const noexcept { return cue_elapsed_; } // s desde que arrancó el cue activo
    [[nodiscard]] float progress() const noexcept; // 0..1 del crossfade en curso (1 si no hay)
    [[nodiscard]] bool mib_active() const noexcept { return !mib_channels_.empty(); } // reposicionando a oscuras
    [[nodiscard]] const AttributeState& output() const noexcept { return output_; }
    // Aumenta cada vez que `output()` puede haber cambiado (fades, saltos, edición en vivo); estable en régimen fijo.
    [[nodiscard]] uint64_t output_revision() const noexcept { return output_revision_; }
    [[nodiscard]] std::optional<float> output_value(uint32_t fixture_id, AttributeType type) const noexcept;

private:
    struct FadeChannel {
        uint64_t key;
        float from;
        float to;
        float* out; // apunta a output_ (estable ante rehash)
        bool is_dimmer;
        bool release; // sin valor en destino: vuelve al patch y se elimina al terminar
    };

    void start_transition(const Cue& cue, bool follow_trigger = false);
    void finish_transition();
    void sync_revisions() noexcept;
    void check_auto_trigger();
    void advance_fade(float dt_seconds);
    void apply_fade();
    void refresh_on_revision();
    void start_mib();
    // Efectos de los cues (tracking): un Go al cue siguiente solo aplica los frenos y efectos de ese cue (los demás
    // siguen corriendo con su fase); cualquier otro salto reconstruye lo acumulado desde el primer cue.
    void apply_cue_fx(const Cue& cue, bool sequential);
    void advance_mib(float dt_seconds);
    [[nodiscard]] float base_value(uint64_t key) const noexcept;

    Cuelist& cuelist_;
    const PresetManager& presets_;
    PatchManager& patch_;
    Programmer& programmer_;
    uint32_t fx_owner_;

    TransportState state_ = TransportState::Stopped;
    std::optional<float> current_;
    std::optional<float> previous_;

    AttributeState output_;
    AttributeState target_;
    std::vector<FadeChannel> channels_;
    std::vector<FadeChannel> mib_channels_; // reposicionamiento Move In Black en curso
    float mib_elapsed_ = 0.0f;
    float mib_duration_ = 0.0f;
    bool fading_ = false;
    float elapsed_ = 0.0f;
    float fade_in_ = 0.0f;
    float fade_out_ = 0.0f;
    float delay_ = 0.0f;
    float duration_ = 0.0f;
    float cue_elapsed_ = 0.0f;
    bool auto_follow_ = false; // triggers Follow/Time armados
    bool in_trigger_ = false;  // evita disparos encadenados dentro del mismo tick
    bool awaiting_restart_ = false; // Go en el último cue: el próximo Go vuelve al primero
    std::optional<float> time_override_;
    std::optional<float> goto_time_; // tiempo explícito de un Goto, consumido por start_transition
    bool manual_ = false;
    bool manual_active_ = false; // transición en curso bajo el fader manual
    float manual_position_ = 0.0f;
    float manual_rest_ = 0.0f; // posición desde la que empezó el recorrido

    std::vector<std::string> cue_commands_;
    uint64_t seen_preset_revision_ = 0;
    uint64_t seen_cuelist_revision_ = 0;
    uint64_t output_revision_ = 0;
};

} // namespace cuedmx::core
