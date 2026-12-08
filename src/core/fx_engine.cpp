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


#include "cuedmx/core/sub_fixture.hpp"
#include "cuedmx/core/fx_engine.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <numbers>

namespace cuedmx::core {

namespace {

constexpr float kTwoPi = 2.0f * std::numbers::pi_v<float>;
constexpr float kCycleWrap = 4.0f; // múltiplo común de las armónicas enteras (1..4) y del periodo de rebote (2)

float frac(float x) noexcept { return x - std::floor(x); }

constexpr int kNoisePerCycle = 4;                              // puntos de la malla de ruido por ciclo
constexpr int kNoisePeriod = kNoisePerCycle * static_cast<int>(kCycleWrap); // la malla se repite al envolver el ciclo

// Hash entero determinista -> [-1, 1].
float noise_lattice(int i) noexcept {
    uint32_t h = static_cast<uint32_t>(i) * 0x9E3779B1u;
    h ^= h >> 15;
    h *= 0x85EBCA77u;
    h ^= h >> 13;
    h *= 0xC2B2AE3Du;
    h ^= h >> 16;
    return static_cast<float>(h & 0xFFFFu) / 32767.5f - 1.0f;
}

// Ruido de valor con interpolación suave, periódico (sin salto al envolver el ciclo).
float smooth_noise(float x) noexcept {
    const float p = x * static_cast<float>(kNoisePerCycle);
    const float f = std::floor(p);
    const float t = p - f;
    const int i = ((static_cast<int>(f) % kNoisePeriod) + kNoisePeriod) % kNoisePeriod;
    const float a = noise_lattice(i), b = noise_lattice((i + 1) % kNoisePeriod);
    return a + (b - a) * (t * t * (3.0f - 2.0f * t));
}

} // namespace

std::string_view waveform_name(Waveform wave) noexcept {
    switch (wave) {
    case Waveform::Sine: return "sine";
    case Waveform::Cosine: return "cosine";
    case Waveform::Saw: return "saw";
    case Waveform::Ramp: return "ramp";
    case Waveform::Pwm: return "pwm";
    case Waveform::Random: return "random";
    }
    return "sine";
}

bool waveform_from_name(std::string_view name, Waveform& out) noexcept {
    for (const auto w : {Waveform::Sine, Waveform::Cosine, Waveform::Saw, Waveform::Ramp, Waveform::Pwm, Waveform::Random}) {
        if (waveform_name(w) == name) {
            out = w;
            return true;
        }
    }
    if (name == "square") {
        out = Waveform::Pwm;
        return true;
    }
    return false;
}

std::string_view fx_direction_name(FxDirection direction) noexcept {
    return direction == FxDirection::Reverse ? "reverse" : direction == FxDirection::Bounce ? "bounce" : "normal";
}

bool fx_direction_from_name(std::string_view name, FxDirection& out) noexcept {
    for (const auto d : {FxDirection::Normal, FxDirection::Reverse, FxDirection::Bounce}) {
        if (fx_direction_name(d) == name) {
            out = d;
            return true;
        }
    }
    return false;
}

std::string_view fx_stomp_scope_name(FxStompScope scope) noexcept {
    switch (scope) {
    case FxStompScope::Dimmer: return "dimmer";
    case FxStompScope::Position: return "position";
    case FxStompScope::Color: return "color";
    case FxStompScope::All: return "all";
    }
    return "all";
}

bool fx_stomp_scope_from_name(std::string_view name, FxStompScope& out) noexcept {
    for (const auto s : {FxStompScope::Dimmer, FxStompScope::Position, FxStompScope::Color, FxStompScope::All}) {
        if (fx_stomp_scope_name(s) == name) {
            out = s;
            return true;
        }
    }
    return false;
}

bool fx_scope_contains(FxStompScope scope, AttributeType attribute) noexcept {
    switch (scope) {
    case FxStompScope::All: return true;
    case FxStompScope::Dimmer: return attribute_group(attribute) == AttributeFamily::Dimmer;
    case FxStompScope::Position: return attribute_group(attribute) == AttributeFamily::Position;
    case FxStompScope::Color: return attribute_group(attribute) == AttributeFamily::Color;
    }
    return false;
}

FxStompScope fx_preset_scope(FxPreset preset) noexcept {
    switch (preset) {
    case FxPreset::PanTiltCircle:
    case FxPreset::PanTiltBallyhoo:
    case FxPreset::PanWave:
    case FxPreset::TiltSweep: return FxStompScope::Position;
    case FxPreset::RgbRainbow:
    case FxPreset::ColorChase: return FxStompScope::Color;
    default: return FxStompScope::Dimmer;
    }
}

std::string_view fx_preset_name(FxPreset preset) noexcept {
    switch (preset) {
    case FxPreset::PanTiltCircle: return "pan_tilt_circle";
    case FxPreset::PanTiltBallyhoo: return "pan_tilt_ballyhoo";
    case FxPreset::PanWave: return "pan_wave";
    case FxPreset::TiltSweep: return "tilt_sweep";
    case FxPreset::DimmerWave: return "dimmer_wave";
    case FxPreset::DimmerChase: return "dimmer_chase";
    case FxPreset::DimmerPulse: return "dimmer_pulse";
    case FxPreset::RgbRainbow: return "rgb_rainbow";
    case FxPreset::ColorChase: return "color_chase";
    case FxPreset::Custom: return "custom";
    }
    return "custom";
}

std::string_view fx_preset_label(FxPreset preset) noexcept {
    switch (preset) {
    case FxPreset::PanTiltCircle: return "Círculo";
    case FxPreset::PanTiltBallyhoo: return "Figura 8";
    case FxPreset::PanWave: return "Pan Wave";
    case FxPreset::TiltSweep: return "Tilt Sweep";
    case FxPreset::DimmerWave: return "Wave";
    case FxPreset::DimmerChase: return "Chase";
    case FxPreset::DimmerPulse: return "Pulse";
    case FxPreset::RgbRainbow: return "Rainbow RGB";
    case FxPreset::ColorChase: return "Color Chase";
    case FxPreset::Custom: return "Personalizado";
    }
    return "?";
}

bool fx_preset_from_name(std::string_view name, FxPreset& out) noexcept {
    for (int i = 0; i <= static_cast<int>(FxPreset::Custom); ++i) {
        if (fx_preset_name(static_cast<FxPreset>(i)) == name) {
            out = static_cast<FxPreset>(i);
            return true;
        }
    }
    return false;
}

float waveform_value(Waveform wave, float x, float pulse_width) noexcept {
    switch (wave) {
    case Waveform::Sine: return std::sin(kTwoPi * x);
    case Waveform::Cosine: return std::cos(kTwoPi * x);
    case Waveform::Saw: return 2.0f * frac(x) - 1.0f;
    case Waveform::Ramp: return 1.0f - 2.0f * frac(x);
    case Waveform::Pwm: return frac(x) < std::clamp(pulse_width, 0.0f, 1.0f) ? 1.0f : -1.0f;
    case Waveform::Random: return smooth_noise(x);
    }
    return 0.0f;
}

float fx_fixture_phase(std::size_t index, std::size_t count, float phase_delta, int wings, int groups) noexcept {
    if (count == 0) return 0.0f;
    const std::size_t w = static_cast<std::size_t>(std::clamp(wings, 1, kFxMaxWings));
    if (groups > 1) {
        const std::size_t g = static_cast<std::size_t>(std::min(groups, kFxMaxGroups));
        const std::size_t blocks = (count + g - 1) / g;
        const std::size_t block = index / g;
        const std::size_t span = (blocks + w - 1) / w; // bloques por ala
        const std::size_t wing = std::min(block / span, w - 1);
        std::size_t i = block - wing * span;
        const std::size_t in_wing = std::min(span, blocks - wing * span);
        if (wing % 2 == 1) i = in_wing - 1 - std::min(i, in_wing - 1);
        return in_wing > 1 ? phase_delta * static_cast<float>(i) / static_cast<float>(in_wing - 1) : 0.0f;
    }
    const std::size_t group = (count + w - 1) / w; // tamaño de cada ala
    const std::size_t wing = std::min(index / group, w - 1);
    std::size_t i = index - wing * group;
    if (wing % 2 == 1) i = group - 1 - std::min(i, group - 1); // alas impares en espejo
    return phase_delta * static_cast<float>(i) / static_cast<float>(group);
}

void fx_set_component_amplitude(EffectInstance& effect, std::size_t component, float amplitude, bool linked) noexcept {
    const std::size_t n = std::min<std::size_t>(effect.component_count, kFxMaxComponents);
    if (component >= n || !std::isfinite(amplitude)) return;
    amplitude = std::clamp(amplitude, 0.0f, 1.0f);
    std::array<float, kFxMaxComponents> a{};
    for (std::size_t i = 0; i < n; ++i) a[i] = effect.size * effect.components[i].size_scale;
    if (linked && a[component] > 1e-6f) {
        const float factor = amplitude / a[component];
        for (std::size_t i = 0; i < n; ++i) a[i] *= factor;
        const float peak = *std::max_element(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(n));
        if (peak > 1.0f) {
            for (std::size_t i = 0; i < n; ++i) a[i] /= peak; // sin pasar de 100 %
        }
    } else {
        a[component] = amplitude;
    }
    const float peak = *std::max_element(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(n));
    effect.size = peak;
    if (peak <= 1e-6f) return; // todo a cero: se conservan las proporciones
    for (std::size_t i = 0; i < n; ++i) effect.components[i].size_scale = a[i] / peak;
}

uint8_t fx_to_dmx(float value) noexcept {
    if (!(value > 0.0f)) return 0; // también NaN
    if (value >= 1.0f) return 255;
    return static_cast<uint8_t>(std::lround(value * 255.0f));
}

// --- SpeedMaster ------------------------------------------------------------------------------------------------

void SpeedMaster::set_bpm(float bpm) noexcept { bpm_ = std::isfinite(bpm) ? std::clamp(bpm, kFxMinBpm, kFxMaxBpm) : bpm_; }

void SpeedMaster::set_multiplier(float multiplier) noexcept {
    multiplier_ = std::isfinite(multiplier) ? std::clamp(multiplier, 0.25f, 4.0f) : multiplier_;
}

float SpeedMaster::tap_tempo(double now_seconds) noexcept {
    if (has_last_) {
        const double interval = now_seconds - last_tap_;
        if (interval < 0.1) return tap_count_ > 0 ? bpm_ : 0.0f; // rebote del botón
        if (interval > 2.0) {
            tap_count_ = 0; // pausa larga: nueva secuencia
        } else {
            intervals_[tap_next_] = interval;
            tap_next_ = (tap_next_ + 1) % intervals_.size();
            tap_count_ = std::min(tap_count_ + 1, intervals_.size());
        }
    }
    last_tap_ = now_seconds;
    has_last_ = true;
    if (tap_count_ == 0) return 0.0f;
    double sum = 0.0;
    for (std::size_t i = 0; i < tap_count_; ++i) sum += intervals_[(tap_next_ + intervals_.size() - 1 - i) % intervals_.size()];
    set_bpm(static_cast<float>(60.0 / (sum / static_cast<double>(tap_count_))));
    return bpm_;
}

float SpeedMaster::tap_tempo() noexcept {
    using clock = std::chrono::steady_clock;
    return tap_tempo(std::chrono::duration<double>(clock::now().time_since_epoch()).count());
}

// --- FxEngine ---------------------------------------------------------------------------------------------------

FxEngine::FxEngine() { effects_.reserve(kFxMaxEffects); }

EffectInstance* FxEngine::find(uint32_t id) noexcept {
    const auto it = std::find_if(effects_.begin(), effects_.end(), [&](const EffectInstance& e) { return e.id == id; });
    return it == effects_.end() ? nullptr : &*it;
}

const EffectInstance* FxEngine::find(uint32_t id) const noexcept {
    const auto it = std::find_if(effects_.begin(), effects_.end(), [&](const EffectInstance& e) { return e.id == id; });
    return it == effects_.end() ? nullptr : &*it;
}

namespace {

EffectInstance make_preset(FxPreset preset, std::size_t fixture_count) {
    EffectInstance e;
    e.preset = preset;
    const auto set = [&](std::initializer_list<EffectComponent> components) {
        for (const auto& c : components) e.components[e.component_count++] = c;
    };
    using A = AttributeType;
    using W = Waveform;
    switch (preset) {
    case FxPreset::PanTiltCircle:
        // Cuadratura (Pan = cos, Tilt = sin, ambos a 1x). Pan recorre la mitad en valor normalizado porque su rango físico
        // es el doble (540° frente a 270°): así el recorrido angular es el mismo en ambos ejes y el trazo es un círculo real.
        set({{A::Pan, W::Cosine, 1.0f, 0.0f, kFxPanTiltAspect}, {A::Tilt, W::Sine, 1.0f, 0.0f, 1.0f}});
        e.speed_bpm = 30.0f;
        e.size = 0.4f;
        break;
    case FxPreset::PanTiltBallyhoo:
        set({{A::Pan, W::Sine, 1.0f, 0.0f}, {A::Tilt, W::Sine, 2.0f, 0.0f}}); // Lissajous 1:2 (figura en 8)
        e.speed_bpm = 30.0f;
        e.size = 0.4f;
        break;
    case FxPreset::PanWave:
        set({{A::Pan, W::Sine, 1.0f, 0.0f}});
        e.speed_bpm = 30.0f;
        e.size = 0.4f;
        e.phase_delta = 360.0f;
        break;
    case FxPreset::TiltSweep:
        set({{A::Tilt, W::Saw, 1.0f, 0.0f}});
        e.speed_bpm = 30.0f;
        e.size = 0.5f;
        e.direction = FxDirection::Bounce;
        break;
    case FxPreset::DimmerWave:
        set({{A::Dimmer, W::Sine, 1.0f, 0.0f}});
        e.speed_bpm = 60.0f;
        e.size = 1.0f;
        e.phase_delta = 360.0f;
        break;
    case FxPreset::DimmerChase:
        set({{A::Dimmer, W::Pwm, 1.0f, 0.0f}});
        e.speed_bpm = 120.0f;
        e.size = 1.0f;
        e.phase_delta = 360.0f;
        e.pulse_width = 1.0f / static_cast<float>(std::max<std::size_t>(fixture_count, 2)); // uno encendido a la vez
        break;
    case FxPreset::DimmerPulse:
        set({{A::Dimmer, W::Pwm, 1.0f, 0.0f}});
        e.speed_bpm = 120.0f;
        e.size = 1.0f;
        e.pulse_width = 0.5f;
        break;
    case FxPreset::RgbRainbow:
        set({{A::Red, W::Sine, 1.0f, 0.0f}, {A::Green, W::Sine, 1.0f, 120.0f}, {A::Blue, W::Sine, 1.0f, 240.0f}});
        e.speed_bpm = 20.0f;
        e.size = 1.0f;
        e.phase_delta = 360.0f;
        break;
    case FxPreset::ColorChase:
        set({{A::Red, W::Pwm, 1.0f, 0.0f}, {A::Green, W::Pwm, 1.0f, 120.0f}, {A::Blue, W::Pwm, 1.0f, 240.0f}});
        e.speed_bpm = 60.0f;
        e.size = 1.0f;
        e.pulse_width = 1.0f / 3.0f; // un primario a la vez: R -> G -> B
        break;
    case FxPreset::Custom: break;
    }
    return e;
}

} // namespace

std::string_view fx_target_name(FxTarget target) noexcept {
    switch (target) {
    case FxTarget::Dimmer: return "dimmer";
    case FxTarget::Pan: return "pan";
    case FxTarget::Tilt: return "tilt";
    case FxTarget::PanTilt: return "pan_tilt";
    case FxTarget::ColorRgb: return "color_rgb";
    }
    return "dimmer";
}

std::string_view fx_target_label(FxTarget target) noexcept {
    switch (target) {
    case FxTarget::Dimmer: return "Dimmer";
    case FxTarget::Pan: return "Pan";
    case FxTarget::Tilt: return "Tilt";
    case FxTarget::PanTilt: return "Pan/Tilt";
    case FxTarget::ColorRgb: return "Color RGB";
    }
    return "Dimmer";
}

bool fx_target_from_name(std::string_view name, FxTarget& out) noexcept {
    for (const FxTarget t : {FxTarget::Dimmer, FxTarget::Pan, FxTarget::Tilt, FxTarget::PanTilt, FxTarget::ColorRgb}) {
        if (fx_target_name(t) == name) {
            out = t;
            return true;
        }
    }
    return false;
}

EffectInstance fx_instance_from_def(const CustomEffectDef& def) {
    EffectInstance e;
    e.preset = FxPreset::Custom;
    e.speed_bpm = def.speed_bpm;
    e.size = def.size;
    e.center = def.center;
    e.phase_delta = def.phase_spread;
    e.groups = def.groups;
    e.pulse_width = def.pulse_width;
    e.direction = def.direction;
    const auto add = [&](AttributeType a, float phase) {
        e.components[e.component_count++] = EffectComponent{.attribute = a, .wave = def.waveform, .phase_offset_deg = phase};
    };
    switch (def.target) {
    case FxTarget::Dimmer: add(AttributeType::Dimmer, 0.0f); break;
    case FxTarget::Pan: add(AttributeType::Pan, 0.0f); break;
    case FxTarget::Tilt: add(AttributeType::Tilt, 0.0f); break;
    case FxTarget::PanTilt:
        add(AttributeType::Pan, 0.0f);
        add(AttributeType::Tilt, 90.0f);
        e.components[0].size_scale = kFxPanTiltAspect; // compensa 540° / 270°
        break;
    case FxTarget::ColorRgb:
        add(AttributeType::Red, 0.0f);
        add(AttributeType::Green, 120.0f);
        add(AttributeType::Blue, 240.0f);
        break;
    }
    return e;
}

namespace {
bool custom_name_taken(std::span<const CustomEffectDef> defs, const std::string& name, uint32_t except) {
    return std::any_of(defs.begin(), defs.end(), [&](const CustomEffectDef& d) { return d.id != except && d.name == name; });
}
} // namespace

uint32_t FxEngine::add_custom_def(CustomEffectDef def) {
    if (def.name.size() > kFxMaxCustomNameLength) def.name.resize(kFxMaxCustomNameLength);
    if (def.name.empty() || custom_defs_.size() >= kFxMaxCustomDefs || custom_name_taken(custom_defs_, def.name, 0)) return 0;
    def.speed_bpm = std::isfinite(def.speed_bpm) ? std::clamp(def.speed_bpm, kFxMinBpm, kFxMaxBpm) : 60.0f;
    def.size = std::isfinite(def.size) ? std::clamp(def.size, 0.0f, 1.0f) : 0.4f;
    def.center = std::isfinite(def.center) ? std::clamp(def.center, 0.0f, 1.0f) : 0.5f;
    def.phase_spread = std::isfinite(def.phase_spread) ? std::clamp(def.phase_spread, 0.0f, 360.0f) : 0.0f;
    def.groups = std::clamp(def.groups, 0, kFxMaxGroups);
    def.pulse_width = std::isfinite(def.pulse_width) ? std::clamp(def.pulse_width, 0.0f, 1.0f) : 0.5f;
    def.id = next_custom_id_++;
    custom_defs_.push_back(std::move(def));
    return custom_defs_.back().id;
}

bool FxEngine::remove_custom_def(uint32_t id) {
    return std::erase_if(custom_defs_, [&](const CustomEffectDef& d) { return d.id == id; }) > 0;
}

bool FxEngine::rename_custom_def(uint32_t id, std::string name) {
    if (name.size() > kFxMaxCustomNameLength) name.resize(kFxMaxCustomNameLength);
    const auto it = std::find_if(custom_defs_.begin(), custom_defs_.end(), [&](const CustomEffectDef& d) { return d.id == id; });
    if (it == custom_defs_.end() || name.empty() || custom_name_taken(custom_defs_, name, id)) return false;
    it->name = std::move(name);
    return true;
}

const CustomEffectDef* FxEngine::find_custom_def(uint32_t id) const noexcept {
    const auto it = std::find_if(custom_defs_.begin(), custom_defs_.end(), [&](const CustomEffectDef& d) { return d.id == id; });
    return it == custom_defs_.end() ? nullptr : &*it;
}

uint32_t FxEngine::apply_custom(uint32_t id, std::span<const uint32_t> fixtures) {
    const CustomEffectDef* def = find_custom_def(id);
    if (!def) return 0;
    EffectInstance e = fx_instance_from_def(*def);
    e.fixtures.assign(fixtures.begin(), fixtures.end());
    return add_effect(std::move(e));
}

uint32_t FxEngine::add_preset(FxPreset preset, std::span<const uint32_t> fixtures) {
    EffectInstance e = make_preset(preset, fixtures.size());
    e.fixtures.assign(fixtures.begin(), fixtures.end());
    return add_effect(std::move(e));
}

uint32_t FxEngine::add_effect(EffectInstance instance) {
    if (instance.fixtures.empty() || instance.component_count == 0 || instance.component_count > kFxMaxComponents) return 0;
    instance.speed_bpm = std::clamp(instance.speed_bpm, kFxMinBpm, kFxMaxBpm);
    instance.size = std::clamp(instance.size, 0.0f, 1.0f);
    instance.center = std::clamp(instance.center, 0.0f, 1.0f);
    instance.phase_delta = std::clamp(instance.phase_delta, 0.0f, 360.0f);
    instance.wings = std::clamp(instance.wings, 1, kFxMaxWings);
    instance.pulse_width = std::isfinite(instance.pulse_width) ? std::clamp(instance.pulse_width, 0.0f, 1.0f) : 0.5f;
    instance.groups = std::clamp(instance.groups, 0, kFxMaxGroups);
    for (std::size_t i = 0; i < instance.component_count; ++i) {
        float& scale = instance.components[i].size_scale;
        scale = std::isfinite(scale) ? std::clamp(scale, 0.0f, kFxMaxSizeScale) : 1.0f;
    }

    // Un fixture no tiene dos efectos sobre el mismo atributo: el nuevo reemplaza al anterior en esos fixtures.
    std::vector<EffectInstance> leaving; // con fundido, lo reemplazado sigue como saliente en vez de cortarse
    const bool fading_in = fade_mode_ && instance.cue_owner != 0;
    for (auto& other : effects_) {
        if (other.fade < 0) continue;
        const auto shares = [&](AttributeType a) {
            return std::any_of(instance.components.begin(), instance.components.begin() + instance.component_count,
                               [&](const EffectComponent& c) { return c.attribute == a; });
        };
        bool overlap = false;
        for (std::size_t i = 0; i < other.component_count; ++i) overlap = overlap || shares(other.components[i].attribute);
        if (!overlap) continue;
        if (fading_in && other.fade == 0) {
            EffectInstance ghost = other;
            ghost.component_count = 0;
            for (std::size_t i = 0; i < other.component_count; ++i) {
                if (shares(other.components[i].attribute)) ghost.components[ghost.component_count++] = other.components[i];
            }
            for (const uint32_t f : other.fixtures) {
                if (std::find(instance.fixtures.begin(), instance.fixtures.end(), f) != instance.fixtures.end()) ghost.fade_targets.push_back(f);
            }
            if (!ghost.fade_targets.empty()) {
                ghost.fade = -1;
                ghost.weight = 1.0f;
                leaving.push_back(std::move(ghost));
            }
        }
        std::erase_if(other.fixtures, [&](uint32_t f) { return std::find(instance.fixtures.begin(), instance.fixtures.end(), f) != instance.fixtures.end(); });
    }
    std::erase_if(effects_, [](const EffectInstance& e) { return e.fixtures.empty(); });
    if (static_cast<int>(effects_.size()) >= kFxMaxEffects) return 0;
    for (auto& ghost : leaving) {
        if (static_cast<int>(effects_.size()) + 1 < kFxMaxEffects) effects_.push_back(std::move(ghost));
    }

    instance.id = next_id_++;
    instance.cycle = 0.0f;
    instance.fade = 0;
    instance.weight = 1.0f;
    instance.fade_targets.clear();
    if (fade_mode_ && instance.cue_owner != 0) {
        instance.fade = 1;
        instance.weight = 0.0f;
    }
    effects_.push_back(std::move(instance));
    rebuild();
    return effects_.back().id;
}

bool FxEngine::remove_effect(uint32_t id) {
    const auto removed = std::erase_if(effects_, [&](const EffectInstance& e) { return e.id == id; });
    if (removed == 0) return false;
    rebuild();
    return true;
}

void FxEngine::remove_cue_effects(uint32_t owner) {
    if (owner == 0) return;
    if (fade_mode_) {
        bool changed = false;
        for (auto& e : effects_) {
            if (e.cue_owner != owner || e.fade < 0) continue;
            e.fade = -1; // el efecto se apaga en el fundido (los que entraban a medias salen desde su peso actual)
            e.fade_targets.clear();
            changed = true;
        }
        if (changed) rebuild();
        return;
    }
    if (std::erase_if(effects_, [&](const EffectInstance& e) { return e.cue_owner == owner; }) != 0) rebuild();
}

std::vector<StompedValue> FxEngine::stomp(std::span<const uint32_t> fixtures, FxStompScope scope, uint32_t owner) {
    std::vector<StompedValue> stomped;
    const auto targeted = [&](uint32_t f) { return std::find(fixtures.begin(), fixtures.end(), f) != fixtures.end(); };
    const std::size_t original = effects_.size(); // los clones que se añadan no se vuelven a procesar
    std::vector<EffectInstance> ghosts;
    for (std::size_t i = 0; i < original; ++i) {
        EffectInstance& e = effects_[i];
        if (owner != 0 && e.cue_owner != owner) continue;
        if (e.fade < 0) continue;
        std::array<bool, kFxMaxComponents> in_scope{};
        std::size_t in_count = 0;
        for (std::size_t c = 0; c < e.component_count; ++c) {
            in_scope[c] = fx_scope_contains(scope, e.components[c].attribute);
            in_count += in_scope[c] ? 1 : 0;
        }
        if (in_count == 0) continue;

        std::vector<uint32_t> targets;
        for (const uint32_t f : e.fixtures) {
            if (targeted(f)) targets.push_back(f);
        }
        if (targets.empty()) continue;
        for (const uint32_t f : targets) {
            for (std::size_t c = 0; c < e.component_count; ++c) {
                if (!in_scope[c]) continue;
                const uint64_t key = attribute_key(f, e.components[c].attribute);
                const auto it = std::lower_bound(outputs_.begin(), outputs_.end(), key, [](const Output& o, uint64_t v) { return o.key < v; });
                stomped.push_back({key, it != outputs_.end() && it->key == key ? it->base : 0.0f});
            }
        }

        if (in_count < e.component_count && static_cast<int>(effects_.size()) < kFxMaxEffects) {
            // Efecto mixto: los fixtures frenados siguen con los componentes que no están en el ámbito.
            EffectInstance rest = e;
            rest.id = next_id_++;
            rest.fixtures = targets;
            rest.component_count = 0;
            for (std::size_t c = 0; c < e.component_count; ++c) {
                if (!in_scope[c]) rest.components[rest.component_count++] = e.components[c];
            }
            effects_.push_back(std::move(rest));
        }
        if (fade_mode_ && owner != 0 && effects_[i].fade == 0) {
            // STOMP grabado en un cue: lo frenado se funde a 0 en vez de cortarse (conserva el índice de fase).
            EffectInstance ghost = effects_[i];
            ghost.component_count = 0;
            for (std::size_t c = 0; c < effects_[i].component_count; ++c) {
                if (in_scope[c]) ghost.components[ghost.component_count++] = effects_[i].components[c];
            }
            ghost.fade = -1;
            ghost.fade_targets = targets;
            ghost.id = next_id_++;
            ghosts.push_back(std::move(ghost));
        }
        EffectInstance& original_effect = effects_[i]; // push_back pudo recolocar el vector
        std::erase_if(original_effect.fixtures, targeted);
    }
    std::erase_if(effects_, [](const EffectInstance& e) { return e.fixtures.empty(); });
    for (auto& ghost : ghosts) {
        if (static_cast<int>(effects_.size()) < kFxMaxEffects) effects_.push_back(std::move(ghost));
    }
    rebuild();
    return stomped;
}

bool FxEngine::fading() const noexcept {
    return std::any_of(effects_.begin(), effects_.end(), [](const EffectInstance& e) { return e.fade != 0; });
}

void FxEngine::set_fade_progress(float in, float out) {
    in = std::clamp(in, 0.0f, 1.0f);
    out = std::clamp(out, 0.0f, 1.0f);
    bool removed = false;
    for (auto& e : effects_) {
        if (e.fade > 0) {
            e.weight = in;
            if (in >= 1.0f) e.fade = 0;
        } else if (e.fade < 0) {
            e.weight = 1.0f - out;
        }
    }
    if (out >= 1.0f) removed = std::erase_if(effects_, [](const EffectInstance& e) { return e.fade < 0; }) != 0;
    if (removed) {
        rebuild();
    } else {
        update(0.0f);
    }
}

void FxEngine::finish_fades() {
    if (!fading()) return;
    for (auto& e : effects_) {
        if (e.fade > 0) {
            e.fade = 0;
            e.weight = 1.0f;
        }
    }
    std::erase_if(effects_, [](const EffectInstance& e) { return e.fade < 0; });
    rebuild();
}

void FxEngine::remap_fixture(uint32_t from, uint32_t to) {
    for (auto& e : effects_) {
        for (uint32_t& f : e.fixtures) f = remap_target(f, from, to);
        for (uint32_t& f : e.fade_targets) f = remap_target(f, from, to);
    }
    rebuild();
}

void FxEngine::clear() noexcept {
    effects_.clear();
    outputs_.clear();
    touched_.clear();
}

void FxEngine::rebuild() {
    std::vector<Output> previous = std::move(outputs_); // conserva los valores estáticos ya vistos
    outputs_.clear();
    for (const auto& e : effects_) {
        for (const uint32_t fixture : e.fixtures) {
            if (!lane_live(e, fixture)) continue;
            for (std::size_t c = 0; c < e.component_count; ++c) outputs_.push_back({attribute_key(fixture, e.components[c].attribute), 0.0f});
        }
    }
    std::sort(outputs_.begin(), outputs_.end(), [](const Output& a, const Output& b) { return a.key < b.key; });
    outputs_.erase(std::unique(outputs_.begin(), outputs_.end(), [](const Output& a, const Output& b) { return a.key == b.key; }),
                   outputs_.end());
    for (auto& o : outputs_) {
        const auto it = std::lower_bound(previous.begin(), previous.end(), o.key, [](const Output& p, uint64_t v) { return p.key < v; });
        if (it != previous.end() && it->key == o.key) o.base = it->base;
    }
    touched_.assign((static_cast<std::size_t>(kMaxFixtureId) + 64) / 64, 0);
    for (const auto& o : outputs_) {
        const uint32_t id = target_fixture(key_fixture(o.key));
        touched_[id / 64] |= uint64_t{1} << (id % 64);
    }
    update(0.0f); // valores válidos desde el primer cuadro
}

bool FxEngine::lane_live(const EffectInstance& e, uint32_t fixture) noexcept {
    return e.fade >= 0 || e.fade_targets.empty() ||
           std::find(e.fade_targets.begin(), e.fade_targets.end(), fixture) != e.fade_targets.end();
}

void FxEngine::set_owner_speed_link(uint32_t owner, uint8_t link) {
    link = link > kSpeedMasterCount ? uint8_t{0} : link;
    const auto it = std::find_if(owner_links_.begin(), owner_links_.end(), [owner](const auto& p) { return p.first == owner; });
    if (link == 0) {
        if (it != owner_links_.end()) owner_links_.erase(it);
    } else if (it != owner_links_.end()) {
        it->second = link;
    } else {
        owner_links_.emplace_back(owner, link);
    }
}

uint8_t FxEngine::owner_speed_link(uint32_t owner) const noexcept {
    for (const auto& [o, link] : owner_links_) {
        if (o == owner) return link;
    }
    return 0;
}

float FxEngine::effective_bpm(const EffectInstance& effect) const noexcept {
    const uint8_t link = effect.cue_owner != 0 ? owner_speed_link(effect.cue_owner) : uint8_t{0};
    const SpeedMaster& master = speed(link > 0 ? static_cast<std::size_t>(link - 1) : effect.speed_master);
    const float base = (effect.follow_master || link > 0) ? master.bpm() : effect.speed_bpm;
    return std::clamp(base * master.multiplier(), kFxMinBpm * 0.25f, kFxMaxBpm * 4.0f);
}

float fx_directed_position(float cycle, FxDirection direction) noexcept {
    switch (direction) {
    case FxDirection::Normal: return cycle;
    case FxDirection::Reverse: return -cycle;
    case FxDirection::Bounce: {
        const float t = std::fmod(cycle, 2.0f);
        return t > 1.0f ? 2.0f - t : t; // ida y vuelta
    }
    }
    return cycle;
}

float FxEngine::sample(const EffectInstance& e, std::size_t component, std::size_t index) const noexcept {
    const EffectComponent& c = e.components[std::min<std::size_t>(component, kFxMaxComponents - 1)];
    const float phase = fx_fixture_phase(index, e.fixtures.size(), e.phase_delta, e.wings, e.groups) / 360.0f;
    const float x = (fx_directed_position(e.cycle, e.direction) + phase) * c.harmonic + c.phase_offset_deg / 360.0f;
    const float wave = waveform_value(c.wave, x, e.pulse_width);
    return std::clamp(e.center + wave * e.size * c.size_scale * 0.5f, 0.0f, 1.0f);
}

void FxEngine::update(float dt_seconds) noexcept {
    const float dt = std::max(dt_seconds, 0.0f);
    for (auto& o : outputs_) o.acc = o.wsum = 0.0f;
    for (auto& e : effects_) {
        e.cycle = std::fmod(e.cycle + dt * effective_bpm(e) / 60.0f, kCycleWrap);
        // Los aparatos suelen venir ordenados: cada componente avanza por la tabla con su propio cursor (búsqueda binaria
        // solo si el orden se rompe o el salto es largo).
        std::array<std::size_t, kFxMaxComponents> cursor{};
        for (std::size_t k = 0; k < e.fixtures.size(); ++k) {
            if (!lane_live(e, e.fixtures[k])) continue;
            for (std::size_t c = 0; c < e.component_count; ++c) {
                const uint64_t key = attribute_key(e.fixtures[k], e.components[c].attribute);
                std::size_t& pos = cursor[std::min<std::size_t>(c, kFxMaxComponents - 1)];
                if (pos > 0 && pos <= outputs_.size() && outputs_[pos - 1].key >= key) pos = 0; // fuera de orden: reinicia
                for (int step = 0; step < 8 && pos < outputs_.size() && outputs_[pos].key < key; ++step) ++pos;
                if (pos < outputs_.size() && outputs_[pos].key < key) {
                    pos = static_cast<std::size_t>(
                        std::lower_bound(outputs_.begin() + static_cast<std::ptrdiff_t>(pos), outputs_.end(), key,
                                         [](const Output& o, uint64_t v) { return o.key < v; }) -
                        outputs_.begin());
                }
                if (pos >= outputs_.size() || outputs_[pos].key != key) continue;
                Output& o = outputs_[pos];
                o.acc += sample(e, c, k) * e.weight;
                o.wsum += e.weight;
            }
        }
    }
    // Entrante y saliente sobre el mismo atributo se mezclan según sus pesos; el peso total (<= 1) atenúa hacia el valor base.
    for (auto& o : outputs_) {
        if (o.wsum > 0.0f) o.value = o.acc / o.wsum;
        o.weight = std::min(o.wsum, 1.0f);
    }
}

bool FxEngine::modulate(uint32_t fixture, AttributeType attribute, float& value) noexcept {
    if (outputs_.empty()) return false;
    if (const uint32_t id = target_fixture(fixture); id / 64 >= touched_.size() || !(touched_[id / 64] >> (id % 64) & 1)) return false;
    const uint64_t key = attribute_key(fixture, attribute);
    const auto it = std::lower_bound(outputs_.begin(), outputs_.end(), key, [](const Output& o, uint64_t v) { return o.key < v; });
    if (it == outputs_.end() || it->key != key) return false;
    it->base = value;
    value = it->weight >= 1.0f ? it->value : value + (it->value - value) * it->weight;
    return true;
}

const float* FxEngine::output(uint32_t fixture, AttributeType attribute) const noexcept {
    if (outputs_.empty()) return nullptr;
    const uint64_t key = attribute_key(fixture, attribute);
    const auto it = std::lower_bound(outputs_.begin(), outputs_.end(), key, [](const Output& o, uint64_t v) { return o.key < v; });
    return it != outputs_.end() && it->key == key ? &it->value : nullptr;
}

} // namespace cuedmx::core
