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
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/fx_engine.hpp"
#include "cuedmx/core/attribute_mix.hpp"
#include "cuedmx/core/sub_fixture.hpp"

namespace cuedmx::core {

class PatchManager;
class UniverseBuffer;
struct Preset;

// ALIGN: reparte en abanico un valor entre los fixtures seleccionados, en orden de selección.
//  - Intensidad y color: peso w en 0..1 sobre el valor (Off: todos iguales).
//      <  sube de 0 al valor · >  baja del valor a 0 · ><  bordes al valor, centro a 0 · <>  centro al valor
//  - Pan/Tilt: abanico simétrico alrededor del centro (0.5): < y > van de -x a +x (y al revés).
enum class AlignMode : uint8_t { Off, Left, Right, Out, In };

[[nodiscard]] const char* align_mode_name(AlignMode mode) noexcept; // "Off", "<", ">", "><", "<>"
[[nodiscard]] std::optional<AlignMode> align_mode_from_name(std::string_view name) noexcept;

struct ProgrammerValue {
    float value = 0.0f;
    bool is_referenced = false; // true: proviene de un preset
    uint32_t preset_id = 0;
};

struct ProgrammerSnapshot;

// Capa de programación en vivo sobre el patch. No thread-safe: proteger externamente si se comparte entre hilos.
class Programmer {
public:
    enum class ClearStep : uint8_t {
        Deselected,    // paso 1: había selección
        ValuesCleared, // paso 2: había valores activos
        Reset,         // paso 3: patch a valores default
    };

    explicit Programmer(PatchManager& patch) noexcept;

    // Solo se seleccionan IDs parcheados. Conserva el orden de selección. La selección guarda destinos (ver
    // sub_fixture.hpp): un ID de fixture simple selecciona el aparato entero (Master + todas sus celdas); un destino
    // `fixture.celda` (target_id) selecciona solo esa celda.
    bool select_fixture(uint32_t id);
    bool select_target(uint32_t target); // exactamente ese destino (la instancia 0 es solo el Master)
    std::size_t select_range(uint32_t from, uint32_t to);
    // Celdas `from`..`to` (0 = Master) del aparato `fixture`. Devuelve cuántos destinos se agregaron.
    std::size_t select_instances(uint32_t fixture, int from, int to);
    void deselect_fixture(uint32_t id);
    void deselect_range(uint32_t from, uint32_t to);
    void deselect_instances(uint32_t fixture, int from, int to);
    void deselect_all() noexcept;
    [[nodiscard]] bool is_selected(uint32_t id) const noexcept; // destino exacto (el ID simple es el Master)
    [[nodiscard]] bool is_fixture_selected(uint32_t fixture) const noexcept; // Master o cualquiera de sus celdas
    [[nodiscard]] std::span<const uint32_t> selection() const noexcept { return selected_fixtures_; }

    // Devuelve cuántos fixtures seleccionados tienen el atributo (y por tanto recibieron el valor).
    std::size_t set_attribute_for_selected(AttributeType type, float value);
    // Asigna un valor a un fixture concreto sin alterar la selección. false si no existe o no tiene el atributo.
    bool set_attribute(uint32_t id, AttributeType type, float value);
    // Aplica los valores del preset a los seleccionados, guardando la referencia. Devuelve valores aplicados.
    std::size_t apply_preset_to_selected(const Preset& preset);
    [[nodiscard]] std::optional<float> get_value(uint32_t id, AttributeType type) const noexcept;
    [[nodiscard]] const std::unordered_map<uint64_t, ProgrammerValue>& values() const noexcept { return values_; }
    [[nodiscard]] bool has_values() const noexcept { return !values_.empty(); }
    // Hay algo que Record Cue pueda capturar: valores, atributos frenados o efectos propios sobre la selección.
    [[nodiscard]] bool has_recordable() const noexcept;

    // Captura los valores activos en un preset. Tipo inferido: familia común o All si se mezclan.
    [[nodiscard]] Preset to_preset(uint32_t id, std::string name) const;
    void clear_values() noexcept {
        stomped_.clear();
        values_.clear();
        fades_.clear();
        editing_cue_.reset();
    }
    // Carga un valor (p. ej. desde un cue con Edit) conservando su referencia a preset.
    bool set_value(uint32_t id, AttributeType type, const ProgrammerValue& value);

    // Cue cargado con Edit: destino por defecto de Update. Se olvida al borrar los valores.
    void set_editing_cue(std::optional<float> number) noexcept { editing_cue_ = number; }
    [[nodiscard]] std::optional<float> editing_cue() const noexcept { return editing_cue_; }

    // Con Prog Time > 0 los valores se liberan con un crossfade hacia la salida subyacente (cues/ejecutores);
    // `immediate` fuerza el corte a cuchilla (doble clic de pánico).
    ClearStep clear(bool immediate = false);
    void clear_values_faded(bool immediate = false);
    // Clear All inmediato (pulsación larga de CLEAR, LIMPIAR TODO): selección, valores y efectos fuera, Highlight y Solo
    // apagados y patch a valores por defecto.
    void clear_all(bool immediate = false);
    // Knockout: quita los valores del programador (y sus fundidos y frenos) de los destinos seleccionados sin tocar el
    // resto ni la selección. Devuelve cuántos valores quitó.
    std::size_t clear_selected_values();
    // Se queda con los destinos de la selección en las posiciones (base 1, en orden de selección) p tales que
    // (p - 1) % step == offset: Odd = (2, 0), Even = (2, 1), Thirds n = (3, n - 1). Devuelve cuántos quedan.
    std::size_t keep_every(std::size_t step, std::size_t offset);
    // Invert: v -> 1 - v para `type` en los destinos seleccionados, partiendo del valor del programador o de la salida del
    // patch. Devuelve cuántos destinos cambian.
    std::size_t invert_selected(AttributeType type);
    // Park: congela la salida DMX actual de los fixtures seleccionados por encima de playback, programador, efectos y
    // maestros hasta Unpark. Transitorio: no se guarda en el show. Devuelven cuántos fixtures cambian.
    std::size_t park_selected();
    std::size_t unpark_selected();
    std::size_t unpark_all() noexcept;
    [[nodiscard]] bool parked(uint32_t fixture) const noexcept { return parked_.contains(fixture); }
    [[nodiscard]] std::size_t parked_count() const noexcept { return parked_.size(); }

    // Highlight: highlight_value en los seleccionados, sin tocar los valores del programador.
    void set_highlight(bool enable) noexcept { highlight_ = enable; }
    [[nodiscard]] bool highlight() const noexcept { return highlight_; }
    // Foco (prueba de lámpara / enfoque): fuerza el fixture a intensidad plena en blanco abierto (colores
    // sustractivos, ámbar, UV, rueda y gobos a 0; obturador abierto) por encima de playback, programador, Grand
    // Master y Blackout. No toca los valores del programador: al quitarlo vuelve al instante a lo que había.
    // Es transitorio: no entra en deshacer ni en el show.
    void set_focus(uint32_t id, bool enable);
    [[nodiscard]] bool focused(uint32_t id) const noexcept;
    void clear_focus() noexcept { focus_.clear(); }
    // Solo: con selección activa, la intensidad de los no seleccionados sale a 0.
    void set_solo(bool enable) noexcept { solo_ = enable; }
    [[nodiscard]] bool solo() const noexcept { return solo_; }
    // Blind: los valores del programador (y Highlight/Solo) no salen al escenario; se editan a ciegas.
    // Al salir de Blind, los valores preparados entran al escenario con Prog Time (corte si es 0 o está apagado).
    void set_blind(bool enable);
    [[nodiscard]] bool blind() const noexcept { return blind_; }

    void set_align(AlignMode mode) noexcept { align_ = mode; }
    [[nodiscard]] AlignMode align() const noexcept { return align_; }
    AlignMode cycle_align() noexcept; // Off -> < -> > -> >< -> <> -> Off

    // Estado completo (selección, valores y modos) para deshacer.
    [[nodiscard]] ProgrammerSnapshot snapshot() const;
    void restore(const ProgrammerSnapshot& snapshot);

    // Program Time: con tiempo > 0 y activado, los valores nuevos del programador hacen crossfade desde la
    // salida actual en lugar de aplicarse al instante.
    void set_program_time(bool enabled, float seconds) noexcept;
    [[nodiscard]] bool program_time_enabled() const noexcept { return program_time_enabled_; }
    [[nodiscard]] float program_time() const noexcept { return program_time_; }
    void advance(float dt_seconds); // avanza los crossfades del Program Time

    // Efectos (FX Engine): modulan atributos de los fixtures por encima de playback y programador. Se avanzan con
    // advance() desde el hilo de 40 Hz.
    // Aplica un efecto de fábrica a la selección actual (solo a los fixtures que tienen el atributo principal del
    // efecto, en orden de selección). Devuelve cuántos fixtures lo reciben.
    std::size_t apply_fx_preset_to_selected(FxPreset preset);
    // Efecto de usuario del pool (`FxEngine::custom_defs`) sobre la selección que tenga su atributo destino.
    std::size_t apply_custom_fx_to_selected(uint32_t def_id);
    // Fixtures seleccionados que pueden recibir `preset` (tienen su atributo principal), en orden de selección.
    [[nodiscard]] std::vector<uint32_t> fx_targets(FxPreset preset) const;
    // Detiene y limpia toda la modulación. Los efectos que vienen de un cue (tracking) se frenan como un STOMP: el
    // siguiente cue grabado guarda la orden y los fixtures recuperan su valor estático.
    void clear_effects();
    // Quita un efecto; si lo lanzó un cue, equivale a un STOMP de sus luminarias (queda grabable).
    bool remove_effect(uint32_t id);
    // Cambio de ID de fixture: remapea selección, valores, frenos, fundidos, foco y efectos.
    void remap_fixture(uint32_t from, uint32_t to);
    // STOMP: frena de inmediato la modulación de los atributos de `scope` en los fixtures seleccionados (o en
    // `fixtures`). La salida vuelve a su valor estático. Queda marcado en el programador: al grabar un cue, esos
    // atributos se graban explícitamente con su valor estático para que el cue interrumpa el tracking del efecto.
    // Devuelve cuántos atributos se frenaron.
    std::size_t stomp_selected(FxStompScope scope);
    std::size_t stomp_fixtures(std::span<const uint32_t> fixtures, FxStompScope scope);
    // (fixture, atributo) frenados por STOMP con su valor estático, desde el último borrado del programador.
    [[nodiscard]] const std::unordered_map<uint64_t, float>& stomped() const noexcept { return stomped_; }
    [[nodiscard]] FxEngine& fx() noexcept { return fx_; }
    [[nodiscard]] const FxEngine& fx() const noexcept { return fx_; }

    // Mezcla patch -> playback (opcional) -> programador (Dimmer HTP, resto LTP) + modos y renderiza.
    // `grand_master` escala la intensidad final (Dimmer; o RGB/W/A/UV en aparatos sin Dimmer).
    void apply(UniverseBuffer& buffer, const AttributeState* playback = nullptr, float grand_master = 1.0f);
    // Igual con la mezcla plana de los ejecutores (ciclo de 40 Hz sin asignaciones).
    void apply(UniverseBuffer& buffer, const AttributeMix& playback, float grand_master = 1.0f);

private:
    // Valores de playback por canal (en el orden de recorrido del patch; NaN = sin valor) de la última mezcla vista: mientras
    // ni la mezcla ni el patch cambian, el render los lee en secuencia en lugar de buscarlos uno a uno.
    std::vector<float> playback_cache_;
    const AttributeMix* playback_cache_mix_ = nullptr;
    uint64_t playback_cache_mix_rev_ = 0;
    uint64_t playback_cache_patch_rev_ = 0;
    // `lookup(clave)` devuelve el valor de playback o nullptr; `has_playback` false = sin capa de playback.
    template <typename Lookup>
    void apply_impl(UniverseBuffer& buffer, bool has_playback, Lookup&& lookup, float grand_master, float* cache = nullptr,
                    bool cache_valid = false);

    PatchManager& patch_;
    std::vector<uint32_t> selected_fixtures_;
    std::unordered_set<uint32_t> selected_set_;
    std::unordered_map<uint64_t, ProgrammerValue> values_;
    std::vector<float> scratch_;
    std::vector<uint32_t> focus_;
    bool highlight_ = false;
    bool solo_ = false;
    bool blind_ = false;
    AlignMode align_ = AlignMode::Off;
    FxEngine fx_;
    std::unordered_map<uint64_t, float> stomped_;
    struct Parked {
        std::vector<float> values; // salida congelada, paralela a los canales del perfil
        bool captured = false;     // se captura en el primer apply() tras Park
    };
    std::unordered_map<uint32_t, Parked> parked_;

    struct ProgramFade {
        float from; // NaN: arrancar desde la salida subyacente en el primer render
        float to;
        float elapsed;
        float duration;
    };
    void write_value(uint64_t key, const ProgrammerValue& value);
    bool program_time_enabled_ = false;
    float program_time_ = 0.0f;
    std::unordered_map<uint64_t, ProgramFade> fades_;
    std::optional<float> editing_cue_;
};

struct ProgrammerSnapshot {
    std::vector<uint32_t> selection;
    std::unordered_map<uint64_t, ProgrammerValue> values;
    bool highlight = false;
    bool solo = false;
    bool blind = false;
    AlignMode align = AlignMode::Off;
    std::optional<float> editing_cue;
};

} // namespace cuedmx::core
