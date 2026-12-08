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
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"

// Motor de efectos matemáticos (phasers): ondas periódicas que modulan atributos de un grupo de fixtures con desfase
// entre aparatos, alas (simetría), dirección y velocidad sincronizable (Speed Master / Tap Tempo).
namespace cuedmx::core {

enum class Waveform : uint8_t {
    Sine,   // sin(2πx)
    Cosine, // cos(2πx): en cuadratura con Sine (círculos)
    Saw,    // rampa ascendente -1 -> 1
    Ramp,   // rampa descendente 1 -> -1
    Pwm,    // pulso cuadrado: +1 durante `pulse_width` del ciclo, -1 el resto (SQUARE = 0.5)
    Random, // ruido de valor determinista y suave (velas, fuego, relámpagos); periódico cada 4 ciclos
};

enum class FxDirection : uint8_t { Normal, Reverse, Bounce };

enum class FxPreset : uint8_t {
    PanTiltCircle,
    PanTiltBallyhoo, // figura en 8
    PanWave,
    TiltSweep,
    DimmerWave,
    DimmerChase,
    DimmerPulse,
    RgbRainbow,
    ColorChase,
    Custom,
};

// Qué atributos frena STOMP.
enum class FxStompScope : uint8_t { Dimmer, Position, Color, All };

inline constexpr int kFxMaxEffects = 16;
inline constexpr int kFxMaxComponents = 3;
inline constexpr float kFxMinBpm = 1.0f, kFxMaxBpm = 600.0f;
inline constexpr int kFxMaxWings = 4;
inline constexpr int kFxMaxGroups = 16;
inline constexpr float kFxMaxSizeScale = 2.0f;
// Relación Pan:Tilt de los cabezales móviles típicos (540° / 270°): a igual recorrido angular, Pan se mueve la mitad en valor normalizado.
inline constexpr float kFxPanTiltAspect = 0.5f;

[[nodiscard]] std::string_view waveform_name(Waveform wave) noexcept;
[[nodiscard]] bool waveform_from_name(std::string_view name, Waveform& out) noexcept;
[[nodiscard]] std::string_view fx_direction_name(FxDirection direction) noexcept;
[[nodiscard]] bool fx_direction_from_name(std::string_view name, FxDirection& out) noexcept;
[[nodiscard]] std::string_view fx_stomp_scope_name(FxStompScope scope) noexcept; // "dimmer" | "position" | "color" | "all"
[[nodiscard]] bool fx_stomp_scope_from_name(std::string_view name, FxStompScope& out) noexcept;
[[nodiscard]] bool fx_scope_contains(FxStompScope scope, AttributeType attribute) noexcept; // familias Dimmer / Position / Color
[[nodiscard]] FxStompScope fx_preset_scope(FxPreset preset) noexcept; // familia que modula el efecto de fábrica
[[nodiscard]] std::string_view fx_preset_name(FxPreset preset) noexcept;  // "pan_tilt_circle"...
[[nodiscard]] std::string_view fx_preset_label(FxPreset preset) noexcept; // etiqueta en español
[[nodiscard]] bool fx_preset_from_name(std::string_view name, FxPreset& out) noexcept;

// Valor de la onda en [-1, 1] para la posición `x` (en ciclos; cualquier real). `pulse_width` solo afecta a Pwm.
[[nodiscard]] float waveform_value(Waveform wave, float x, float pulse_width = 0.5f) noexcept;

// Desfase (grados) del fixture `index` de `count` en un abanico `phase_delta` (0..360 grados repartidos por el grupo) con
// `wings` alas: el grupo se parte en `wings` tramos y los tramos impares se recorren en espejo (2 alas: simétrico,
// del centro hacia afuera o al revés). Con `groups` > 1 (MATricks Groups) los fixtures se agrupan de a `groups` en el
// orden dado, cada bloque comparte la misma fase y los bloques se reparten de 0 a `phase_delta` inclusive
// (10 fixtures, groups 5, 180°: 0..4 a 0° y 5..9 a 180°); las alas actúan sobre los bloques.
[[nodiscard]] float fx_fixture_phase(std::size_t index, std::size_t count, float phase_delta, int wings, int groups = 0) noexcept;

// Posición (ciclos) usada por las ondas según la dirección: Normal = ciclo, Reverse = -ciclo, Bounce = ida y vuelta.
[[nodiscard]] float fx_directed_position(float cycle, FxDirection direction) noexcept;

// Convierte un valor normalizado a DMX 0..255 con clamp seguro (NaN -> 0).
[[nodiscard]] uint8_t fx_to_dmx(float value) noexcept;

// Speed Master global: BPM base + multiplicador (0.5x / 1x / 2x) y Tap Tempo.
class SpeedMaster {
public:
    void set_bpm(float bpm) noexcept;
    [[nodiscard]] float bpm() const noexcept { return bpm_; }
    void set_multiplier(float multiplier) noexcept;
    [[nodiscard]] float multiplier() const noexcept { return multiplier_; }
    [[nodiscard]] float effective_bpm() const noexcept { return bpm_ * multiplier_; }

    // Registra un golpe en `now_seconds` y fija el BPM con el promedio de los últimos intervalos (hasta 8). Un intervalo
    // de más de 2 s reinicia la secuencia; menos de 0,1 s se ignora. Devuelve el BPM resultante, o 0 si aún no hay
    // intervalo (primer golpe).
    float tap_tempo(double now_seconds) noexcept;
    float tap_tempo() noexcept; // con el reloj monotónico del sistema
    void reset_taps() noexcept { tap_count_ = 0; has_last_ = false; }

private:
    float bpm_ = 120.0f;
    float multiplier_ = 1.0f;
    std::array<double, 8> intervals_{};
    std::size_t tap_count_ = 0; // intervalos válidos (ring de 8)
    std::size_t tap_next_ = 0;
    double last_tap_ = 0.0;
    bool has_last_ = false;
};

struct EffectComponent {
    AttributeType attribute = AttributeType::Dimmer;
    Waveform wave = Waveform::Sine;
    float harmonic = 1.0f;         // múltiplo de la frecuencia (Ballyhoo: Tilt a 2x)
    float phase_offset_deg = 0.0f; // desfase propio del componente (arcoíris: 0 / 120 / 240)
    float size_scale = 1.0f;       // amplitud relativa a EffectInstance::size (0..2); Círculo: Pan 0.5 (compensa 540°/270°)

    bool operator==(const EffectComponent&) const = default;
};

struct EffectInstance {
    uint32_t id = 0;
    FxPreset preset = FxPreset::Custom;
    std::array<EffectComponent, kFxMaxComponents> components{};
    uint8_t component_count = 0;
    std::vector<uint32_t> fixtures; // en orden: el índice define el desfase

    float speed_bpm = 60.0f;      // 1..600; con follow_master se usa el BPM del Speed Master
    bool follow_master = true;
    uint8_t speed_master = 0;     // con follow_master: Speed Master 0..3 (Velocidad 1..4) que sigue
    float size = 0.4f;            // amplitud 0..1 (× size_scale de cada componente): la onda recorre center ± size/2
    float center = 0.5f;          // punto medio 0..1
    float phase_delta = 0.0f;     // grados repartidos entre los fixtures (0..360)
    int wings = 1;                // 1..4
    float pulse_width = 0.5f;     // ciclo de trabajo de las ondas Pwm (la GUI lo limita a 0.05..0.95)
    int groups = 0;               // 0 / 1: foco a foco; N: bloques de N fixtures con la misma fase (0..kFxMaxGroups)
    FxDirection direction = FxDirection::Normal;

    float cycle = 0.0f;           // posición acumulada (ciclos); estado de ejecución, no se guarda
    uint32_t cue_owner = 0;       // reproductor que lo lanzó desde un cue (0: lo creó el programador); no se guarda

    // Fundido entre cues (estado de ejecución, no se guarda): +1 entra (peso 0 -> 1), -1 sale (1 -> 0), 0 estable.
    float weight = 1.0f;
    int8_t fade = 0;
    std::vector<uint32_t> fade_targets; // efecto saliente: solo estos fixtures se apagan (vacío: todos)
};

// Efecto iniciado por un cue: se reproduce y sigue corriendo por tracking en los cues siguientes.
using ActiveEffect = EffectInstance;

// Orden de freno de un cue: detiene la modulación de `scope` en el destino `target` (fixture o celda).
struct StompCommand {
    uint32_t target = 0;
    FxStompScope scope = FxStompScope::All;

    bool operator==(const StompCommand&) const = default;
};

// Fija la amplitud absoluta (0..1) de un componente. Las amplitudes son size × size_scale de cada componente:
//  - linked: todos los componentes se escalan por el mismo factor (se conserva la proporción entre ejes, p. ej. Pan:Tilt 1:2);
//  - sin enlace: solo cambia ese componente.
// Después se normaliza: `size` pasa a ser la mayor amplitud y los size_scale quedan en 0..1.
void fx_set_component_amplitude(EffectInstance& effect, std::size_t component, float amplitude, bool linked) noexcept;

// Qué modula un efecto de usuario.
enum class FxTarget : uint8_t {
    Dimmer,
    Pan,
    Tilt,
    PanTilt, // Pan y Tilt en cuadratura (círculo / elipse)
    ColorRgb, // Rojo / Verde / Azul desfasados 0 / 120 / 240 grados
};

[[nodiscard]] std::string_view fx_target_name(FxTarget target) noexcept;  // "dimmer" | "pan" | "tilt" | "pan_tilt" | "color_rgb"
[[nodiscard]] std::string_view fx_target_label(FxTarget target) noexcept; // etiqueta en español
[[nodiscard]] bool fx_target_from_name(std::string_view name, FxTarget& out) noexcept;

inline constexpr std::size_t kFxMaxCustomDefs = 64;
inline constexpr std::size_t kFxMaxCustomNameLength = 48;

// Definición de un efecto de usuario del pool del show: plantilla con atributo destino, forma de onda y parámetros base.
struct CustomEffectDef {
    uint32_t id = 0;
    std::string name{};
    FxTarget target = FxTarget::Dimmer;
    Waveform waveform = Waveform::Sine;
    float speed_bpm = 60.0f;   // 1..600
    float size = 0.4f;         // 0..1
    float center = 0.5f;       // 0..1
    float phase_spread = 0.0f; // grados repartidos entre los fixtures (0..360)
    int groups = 0;            // bloques de N fixtures con la misma fase (0 / 1: foco a foco)
    float pulse_width = 0.5f;  // ciclo de trabajo de la onda Pwm
    FxDirection direction = FxDirection::Normal;

    bool operator==(const CustomEffectDef&) const = default;
};

// Efecto listo para `FxEngine::add_effect` (sin fixtures) a partir de la definición.
[[nodiscard]] EffectInstance fx_instance_from_def(const CustomEffectDef& def);

// Valor estático de un (fixture, atributo) justo antes de que STOMP detuviera su modulación.
struct StompedValue {
    uint64_t key;
    float base;
};

class FxEngine {
public:
    FxEngine();

    // Crea un efecto de la fábrica sobre `fixtures` (orden = desfase). Sustituye lo que ya modulaba los mismos
    // atributos en esos fixtures. Devuelve el id del efecto, o 0 si no hay sitio / no hay fixtures.
    uint32_t add_preset(FxPreset preset, std::span<const uint32_t> fixtures);
    // Efecto personalizado (componentes y parámetros ya rellenos en `instance`; se le asigna id nuevo).
    uint32_t add_effect(EffectInstance instance);
    bool remove_effect(uint32_t id);
    // Quita los efectos lanzados por el reproductor `owner` (EffectInstance::cue_owner != 0); los demás siguen.
    void remove_cue_effects(uint32_t owner);
    // Vínculo de velocidad de un reproductor: link 1..4 fuerza el BPM (y multiplicador) de la Velocidad N en todos los
    // efectos que lanzó (`cue_owner == owner`); 0 lo quita. Estado de ejecución: no se guarda en `fx`.
    void set_owner_speed_link(uint32_t owner, uint8_t link);
    [[nodiscard]] uint8_t owner_speed_link(uint32_t owner) const noexcept;
    // STOMP: detiene de inmediato la modulación de los atributos de `scope` en `fixtures` (los demás atributos de esos
    // fixtures, y todos los de otros fixtures, siguen). Un efecto mixto se divide: los fixtures frenados conservan solo
    // los componentes fuera del ámbito. Devuelve los atributos frenados con su valor estático.
    // Con `owner` != 0 solo se frenan los efectos lanzados por ese reproductor (STOMP grabado en un cue).
    std::vector<StompedValue> stomp(std::span<const uint32_t> fixtures, FxStompScope scope, uint32_t owner = 0);
    // Fundido de efectos de cue: con el modo activo, los efectos de cue que se añaden entran con peso 0 y los que se
    // frenan, pisan o quitan siguen modulando como "salientes" hasta que `set_fade_progress` los lleva a 0.
    void set_fade_mode(bool on) noexcept { fade_mode_ = on; }
    void set_fade_progress(float in, float out); // 0..1; entrantes: peso = in, salientes: peso = 1 - out
    void finish_fades();                         // entrantes a peso 1, salientes eliminados
    [[nodiscard]] bool fading() const noexcept;
    void remap_fixture(uint32_t from, uint32_t to); // cambio de ID de fixture
    void clear() noexcept; // detiene y limpia toda la modulación (el pool de efectos de usuario se conserva)

    // Pool de efectos de usuario (se guarda con el show en `custom_effects`).
    // Añade la definición (id nuevo); 0 si el nombre está vacío / repetido o el pool está lleno. El nombre se recorta.
    uint32_t add_custom_def(CustomEffectDef def);
    bool remove_custom_def(uint32_t id);
    void clear_custom_defs() noexcept { custom_defs_.clear(); next_custom_id_ = 1; } // Show nuevo
    bool rename_custom_def(uint32_t id, std::string name); // false si no existe, vacío o repetido
    [[nodiscard]] std::span<const CustomEffectDef> custom_defs() const noexcept { return custom_defs_; }
    [[nodiscard]] const CustomEffectDef* find_custom_def(uint32_t id) const noexcept;
    // Aplica la definición `id` sobre `fixtures` (como add_preset). 0 si no existe / sin fixtures / sin sitio.
    uint32_t apply_custom(uint32_t id, std::span<const uint32_t> fixtures);

    [[nodiscard]] std::span<const EffectInstance> effects() const noexcept { return effects_; }
    [[nodiscard]] EffectInstance* find(uint32_t id) noexcept;
    [[nodiscard]] const EffectInstance* find(uint32_t id) const noexcept;
    [[nodiscard]] bool active() const noexcept { return !effects_.empty(); }

    static constexpr std::size_t kSpeedMasterCount = 4; // Velocidad 1..4; `speed()` sin índice es la Velocidad 1
    SpeedMaster& speed(std::size_t index = 0) noexcept { return speeds_[std::min(index, kSpeedMasterCount - 1)]; }
    [[nodiscard]] const SpeedMaster& speed(std::size_t index = 0) const noexcept { return speeds_[std::min(index, kSpeedMasterCount - 1)]; }

    // Avanza las fases y recalcula las salidas. Sin reservas de memoria: las claves se fijan al crear / cambiar efectos.
    void update(float dt_seconds) noexcept;
    // Para el render: si un efecto modula (fixture, atributo), recuerda `value` como valor estático y lo sustituye por el
    // modulado. false si ningún efecto lo controla.
    bool modulate(uint32_t fixture, AttributeType attribute, float& value) noexcept;
    // Algún efecto tiene salida sobre el aparato `fixture` (cualquiera de sus celdas): permite saltarse modulate() en el resto.
    [[nodiscard]] bool touches(uint32_t fixture) const noexcept {
        return fixture / 64 < touched_.size() && (touched_[fixture / 64] >> (fixture % 64) & 1);
    }
    // Valor 0..1 modulado de (fixture, atributo), si algún efecto lo controla.
    [[nodiscard]] const float* output(uint32_t fixture, AttributeType attribute) const noexcept;

    // Valor (0..1) del componente `component` del efecto para el fixture de índice `index`, en la fase actual.
    [[nodiscard]] float sample(const EffectInstance& effect, std::size_t component, std::size_t index) const noexcept;

    // Reconstruye la tabla de salidas tras editar parámetros de efectos obtenidos con find() (fixtures / componentes).
    void rebuild();

private:
    struct Output {
        uint64_t key;
        float value;
        float base = 0.0f; // valor estático visto por el render antes de modular
        float weight = 1.0f; // 0..1: cuánto manda el efecto sobre el valor base (fundido entre cues)
        float acc = 0.0f;    // acumuladores de update(): suma ponderada de muestras y de pesos
        float wsum = 0.0f;
    };
    [[nodiscard]] float effective_bpm(const EffectInstance& effect) const noexcept;
    [[nodiscard]] static bool lane_live(const EffectInstance& effect, uint32_t fixture) noexcept;

    std::vector<EffectInstance> effects_;
    bool fade_mode_ = false;
    std::vector<CustomEffectDef> custom_defs_;
    uint32_t next_custom_id_ = 1;
    std::vector<Output> outputs_; // ordenado por clave
    std::vector<uint64_t> touched_; // un bit por aparato (target_fixture) con alguna salida: descarta rápido en modulate()
    std::array<SpeedMaster, kSpeedMasterCount> speeds_;
    std::vector<std::pair<uint32_t, uint8_t>> owner_links_; // (owner, link 1..4); solo vínculos activos
    uint32_t next_id_ = 1;
};

} // namespace cuedmx::core
