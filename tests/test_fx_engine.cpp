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
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <vector>

#include "cuedmx/core/command_parser.hpp"
#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/fx_engine.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/universe_buffer.hpp"

using namespace cuedmx::core;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) < eps; }

// Un fixture que sigue su propio BPM (60 BPM = 1 ciclo por segundo).
EffectInstance& own_speed(FxEngine& fx, uint32_t id, float bpm = 60.0f) {
    EffectInstance* e = fx.find(id);
    e->follow_master = false;
    e->speed_bpm = bpm;
    return *e;
}

void test_waveforms_and_phase() {
    CHECK(near(waveform_value(Waveform::Sine, 0.0f), 0.0f) && near(waveform_value(Waveform::Sine, 0.25f), 1.0f) &&
          near(waveform_value(Waveform::Sine, 0.75f), -1.0f));
    CHECK(near(waveform_value(Waveform::Cosine, 0.0f), 1.0f) && near(waveform_value(Waveform::Cosine, 0.5f), -1.0f));
    CHECK(near(waveform_value(Waveform::Saw, 0.0f), -1.0f) && near(waveform_value(Waveform::Saw, 0.5f), 0.0f) &&
          near(waveform_value(Waveform::Saw, 1.25f), -0.5f));
    CHECK(near(waveform_value(Waveform::Ramp, 0.0f), 1.0f) && near(waveform_value(Waveform::Ramp, 0.5f), 0.0f));
    CHECK(waveform_value(Waveform::Pwm, 0.1f, 0.25f) == 1.0f && waveform_value(Waveform::Pwm, 0.3f, 0.25f) == -1.0f);
    CHECK(waveform_value(Waveform::Pwm, -0.9f, 0.25f) == 1.0f); // x negativo: periódica
    for (float x = -3.0f; x < 3.0f; x += 0.137f) {
        for (const auto w : {Waveform::Sine, Waveform::Cosine, Waveform::Saw, Waveform::Ramp, Waveform::Pwm}) {
            const float v = waveform_value(w, x);
            CHECK(v >= -1.0f && v <= 1.0f);
        }
    }

    // Abanico 0 Thru 360 entre 4 fixtures.
    for (std::size_t i = 0; i < 4; ++i) CHECK(near(fx_fixture_phase(i, 4, 360.0f, 1), 90.0f * static_cast<float>(i)));
    CHECK(near(fx_fixture_phase(0, 1, 360.0f, 1), 0.0f)); // un solo fixture: sin desfase
    CHECK(fx_fixture_phase(0, 0, 360.0f, 1) == 0.0f);
    for (std::size_t i = 0; i < 4; ++i) CHECK(fx_fixture_phase(i, 4, 0.0f, 1) == 0.0f); // sin desfase: todos iguales
}

void test_wings() {
    // 2 alas: simétrico respecto al centro.
    std::array<float, 6> p{};
    for (std::size_t i = 0; i < p.size(); ++i) p[i] = fx_fixture_phase(i, 6, 360.0f, 2);
    CHECK(near(p[0], p[5]) && near(p[1], p[4]) && near(p[2], p[3]));
    CHECK(!near(p[0], p[1]) && !near(p[1], p[2]));
    CHECK(near(p[0], 0.0f) && near(p[1], 120.0f) && near(p[2], 240.0f));
    // 4 alas con 8 fixtures: parejas en espejo dentro de cada ala.
    std::array<float, 8> q{};
    for (std::size_t i = 0; i < q.size(); ++i) q[i] = fx_fixture_phase(i, 8, 360.0f, 4);
    CHECK(near(q[0], 0.0f) && near(q[1], 180.0f) && near(q[2], 180.0f) && near(q[3], 0.0f) && near(q[4], 0.0f) && near(q[5], 180.0f));
    // Alas fuera de rango se acotan; 1 ala = lineal.
    CHECK(near(fx_fixture_phase(2, 4, 360.0f, 0), 180.0f) && near(fx_fixture_phase(1, 8, 360.0f, 99), fx_fixture_phase(1, 8, 360.0f, 4)));
}

void test_tap_tempo() {
    SpeedMaster sm;
    CHECK(sm.tap_tempo(10.0) == 0.0f); // primer golpe: sin intervalo
    CHECK(near(sm.tap_tempo(10.5), 120.0f, 0.01f));
    CHECK(near(sm.tap_tempo(11.0), 120.0f, 0.01f));
    CHECK(near(sm.tap_tempo(11.5), 120.0f, 0.01f) && near(sm.bpm(), 120.0f, 0.01f));
    // Promedio de intervalos irregulares: 0,5 s y 0,6 s -> 0,55 s -> 109,09 BPM.
    sm.reset_taps();
    sm.tap_tempo(0.0);
    sm.tap_tempo(0.5);
    CHECK(near(sm.tap_tempo(1.1), 60.0f / 0.55f, 0.05f));
    // Pausa larga (> 2 s): nueva secuencia; rebote (< 0,1 s): ignorado.
    CHECK(sm.tap_tempo(10.0) == 0.0f);
    CHECK(sm.tap_tempo(10.05) == 0.0f);
    CHECK(near(sm.tap_tempo(10.75), 80.0f, 0.01f));
    // Límites y multiplicadores.
    sm.set_bpm(5000.0f);
    CHECK(sm.bpm() == kFxMaxBpm);
    sm.set_bpm(0.0f);
    CHECK(sm.bpm() == kFxMinBpm);
    sm.set_bpm(100.0f);
    sm.set_multiplier(0.5f);
    CHECK(near(sm.effective_bpm(), 50.0f));
    sm.set_multiplier(2.0f);
    CHECK(near(sm.effective_bpm(), 200.0f));
    sm.set_bpm(std::numeric_limits<float>::quiet_NaN());
    CHECK(sm.bpm() == 100.0f);
}

void test_circle_quadrature() {
    FxEngine fx;
    const std::array<uint32_t, 1> ids{1};
    const uint32_t id = fx.add_preset(FxPreset::PanTiltCircle, ids);
    CHECK(id != 0);
    EffectInstance& e = own_speed(fx, id);
    e.size = 0.4f;
    e.center = 0.5f;
    fx.update(0.0f);
    const float radius = e.size * 0.5f; // amplitud de Tilt; Pan recorre la mitad (compensación 540° / 270°)
    CHECK(near(*fx.output(1, AttributeType::Pan), 0.5f + radius * kFxPanTiltAspect) && near(*fx.output(1, AttributeType::Tilt), 0.5f)); // ciclo 0
    fx.update(0.25f); // cuarto de vuelta a 60 BPM
    CHECK(near(*fx.output(1, AttributeType::Pan), 0.5f) && near(*fx.output(1, AttributeType::Tilt), 0.5f + radius));
    // En grados reales (Pan 540°, Tilt 270°) el radio es constante a lo largo de toda la órbita: un círculo, no una elipse.
    for (int i = 0; i < 160; ++i) {
        fx.update(0.025f);
        const float dx = (*fx.output(1, AttributeType::Pan) - 0.5f) * 540.0f, dy = (*fx.output(1, AttributeType::Tilt) - 0.5f) * 270.0f;
        CHECK(near(std::sqrt(dx * dx + dy * dy), radius * 270.0f, 0.5f));
    }
    // Círculo: Pan = cos y Tilt = sin, ambos a la frecuencia fundamental (1x) y sin desfase propio.
    const EffectInstance& circle = *fx.find(id);
    CHECK(circle.component_count == 2 && circle.components[0].attribute == AttributeType::Pan && circle.components[0].wave == Waveform::Cosine &&
          circle.components[1].attribute == AttributeType::Tilt && circle.components[1].wave == Waveform::Sine);
    CHECK(circle.components[0].harmonic == 1.0f && circle.components[1].harmonic == 1.0f);
    // Proporción de amplitudes 1:2 entre Pan y Tilt; los demás presets no la aplican.
    CHECK(near(circle.components[0].size_scale, 0.5f) && near(circle.components[1].size_scale, 1.0f));
    CHECK(near(circle.components[0].size_scale / circle.components[1].size_scale, kFxPanTiltAspect));
    for (int p = 0; p < static_cast<int>(FxPreset::Custom); ++p) {
        if (static_cast<FxPreset>(p) == FxPreset::PanTiltCircle) continue;
        FxEngine other;
        const uint32_t oid = other.add_preset(static_cast<FxPreset>(p), ids);
        for (std::size_t c = 0; c < other.find(oid)->component_count; ++c) CHECK(other.find(oid)->components[c].size_scale == 1.0f);
    }
    CHECK(circle.components[0].phase_offset_deg == 0.0f && circle.components[1].phase_offset_deg == 0.0f);
    // El armónico 2x es exclusivo de la figura en 8 (Ballyhoo): ningún otro preset lo usa.
    for (int p = 0; p < static_cast<int>(FxPreset::Custom); ++p) {
        FxEngine probe;
        const uint32_t pid = probe.add_preset(static_cast<FxPreset>(p), ids);
        for (std::size_t c = 0; c < probe.find(pid)->component_count; ++c) {
            const float harmonic = probe.find(pid)->components[c].harmonic;
            const bool is_eight_tilt = static_cast<FxPreset>(p) == FxPreset::PanTiltBallyhoo && probe.find(pid)->components[c].attribute == AttributeType::Tilt;
            CHECK(harmonic == (is_eight_tilt ? 2.0f : 1.0f));
        }
    }
    // Ajuste independiente: con Size Pan y Size Tilt libres, cada eje usa su propia amplitud.
    {
        FxEngine free_axes;
        const uint32_t fid = free_axes.add_preset(FxPreset::PanTiltCircle, ids);
        EffectInstance* fe = free_axes.find(fid);
        fe->follow_master = false;
        fe->speed_bpm = 60.0f;
        fe->size = 0.8f;
        fe->components[0].size_scale = 0.25f;
        fe->components[1].size_scale = 0.75f;
        free_axes.update(0.0f);
        CHECK(near(*free_axes.output(1, AttributeType::Pan), 0.5f + 0.8f * 0.25f * 0.5f));
        free_axes.update(0.25f);
        CHECK(near(*free_axes.output(1, AttributeType::Tilt), 0.5f + 0.8f * 0.75f * 0.5f));
        // Escala fuera de rango o no finita: se acota al crear.
        EffectInstance wild = *fe;
        wild.components[0].size_scale = 9.0f;
        wild.components[1].size_scale = std::numeric_limits<float>::quiet_NaN();
        FxEngine clamped;
        const uint32_t cid = clamped.add_effect(wild);
        CHECK(clamped.find(cid)->components[0].size_scale == kFxMaxSizeScale && clamped.find(cid)->components[1].size_scale == 1.0f);
    }
    // Figura en 8: Tilt a doble frecuencia.
    FxEngine eight;
    const uint32_t id8 = eight.add_preset(FxPreset::PanTiltBallyhoo, ids);
    own_speed(eight, id8);
    eight.update(0.125f); // 1/8 de ciclo: Pan sin(45°), Tilt sin(90°) = máximo
    CHECK(near(*eight.output(1, AttributeType::Tilt), 0.5f + 0.2f) && near(*eight.output(1, AttributeType::Pan), 0.5f + 0.2f * std::sin(0.7853982f)));
}

void test_component_amplitudes() {
    const std::array<uint32_t, 1> ids{1};
    FxEngine fx;
    const uint32_t id = fx.add_preset(FxPreset::PanTiltCircle, ids);
    EffectInstance& e = *fx.find(id);
    e.size = 0.8f; // Pan 0,4 · Tilt 0,8
    const auto pan = [&] { return e.size * e.components[0].size_scale; };
    const auto tilt = [&] { return e.size * e.components[1].size_scale; };
    CHECK(near(pan(), 0.4f) && near(tilt(), 0.8f));

    // Enlazado: mover Size Pan arrastra a Tilt con la misma proporción 1:2.
    fx_set_component_amplitude(e, 0, 0.2f, true);
    CHECK(near(pan(), 0.2f) && near(tilt(), 0.4f) && near(pan() / tilt(), 0.5f));
    // Enlazado: mover Size Tilt también conserva la proporción; al tope de 100 % el otro eje se ajusta, no se deforma.
    fx_set_component_amplitude(e, 1, 1.0f, true);
    CHECK(near(tilt(), 1.0f) && near(pan(), 0.5f) && e.size <= 1.0f);
    fx_set_component_amplitude(e, 0, 0.9f, true); // Pan 0,9 pediría Tilt 1,8: se acota con la proporción
    CHECK(near(tilt(), 1.0f) && near(pan(), 0.5f));

    // Desacoplado: cada eje es libre.
    fx_set_component_amplitude(e, 0, 0.9f, false);
    CHECK(near(pan(), 0.9f) && near(tilt(), 1.0f));
    fx_set_component_amplitude(e, 1, 0.3f, false);
    CHECK(near(pan(), 0.9f) && near(tilt(), 0.3f));
    CHECK(near(e.size, 0.9f) && near(e.components[0].size_scale, 1.0f) && near(e.components[1].size_scale, 1.0f / 3.0f)); // size = mayor amplitud
    for (std::size_t c = 0; c < e.component_count; ++c) CHECK(e.components[c].size_scale >= 0.0f && e.components[c].size_scale <= 1.0f);

    // Salida real con amplitudes distintas.
    e.follow_master = false;
    e.speed_bpm = 60.0f;
    fx.update(0.0f);
    CHECK(near(*fx.output(1, AttributeType::Pan), 0.5f + pan() * 0.5f));
    fx.update(0.25f);
    CHECK(near(*fx.output(1, AttributeType::Tilt), 0.5f + tilt() * 0.5f));

    // Casos límite: índice inválido o valor no finito no cambian nada; amplitud 0 en enlazado no deshace la proporción.
    const EffectInstance before = e;
    fx_set_component_amplitude(e, 5, 0.5f, true);
    fx_set_component_amplitude(e, 0, std::numeric_limits<float>::quiet_NaN(), false);
    CHECK(e.size == before.size && e.components[0].size_scale == before.components[0].size_scale);
    fx_set_component_amplitude(e, 0, 0.0f, true);
    CHECK(near(e.size, 0.0f) && near(e.components[1].size_scale, 1.0f / 3.0f));
    fx_set_component_amplitude(e, 0, 0.4f, true); // con Pan a 0 no hay proporción que conservar: se fija solo ese eje
    CHECK(near(e.size, 0.4f) && near(e.components[0].size_scale, 1.0f));
}

void test_directions_and_speed() {
    const std::array<uint32_t, 1> ids{1};
    FxEngine normal, reverse, bounce;
    for (auto* fx : {&normal, &reverse, &bounce}) {
        const uint32_t id = fx->add_preset(FxPreset::PanWave, ids);
        EffectInstance& e = own_speed(*fx, id);
        e.size = 1.0f;
    }
    reverse.find(reverse.effects()[0].id)->direction = FxDirection::Reverse;
    bounce.find(bounce.effects()[0].id)->direction = FxDirection::Bounce;
    for (auto* fx : {&normal, &reverse, &bounce}) fx->update(0.25f);
    CHECK(near(*normal.output(1, AttributeType::Pan), 1.0f) && near(*reverse.output(1, AttributeType::Pan), 0.0f));
    // Rebote: pasado el ciclo 1 la posición retrocede (1.25 -> 0.75 = seno 1... -> -1 en 0.75).
    for (auto* fx : {&bounce}) fx->update(1.0f);
    CHECK(near(*bounce.output(1, AttributeType::Pan), 0.0f)); // posición 0.75 -> sin = -1 -> 0

    // Speed Master: sigue el BPM global y su multiplicador.
    FxEngine fx;
    const uint32_t id = fx.add_preset(FxPreset::PanWave, ids);
    fx.find(id)->size = 1.0f;
    fx.speed().set_bpm(60.0f);
    fx.update(0.25f);
    CHECK(near(*fx.output(1, AttributeType::Pan), 1.0f));
    fx.speed().set_multiplier(2.0f);
    fx.update(0.125f); // a 2x, 0,125 s son 1/4 de ciclo más: posición 0.5 -> seno 0 -> 0.5
    CHECK(near(*fx.output(1, AttributeType::Pan), 0.5f, 5e-3f));
}

void test_modulation_range() {
    CHECK(fx_to_dmx(0.0f) == 0 && fx_to_dmx(1.0f) == 255 && fx_to_dmx(0.5f) == 128);
    CHECK(fx_to_dmx(-3.0f) == 0 && fx_to_dmx(7.0f) == 255 && fx_to_dmx(std::numeric_limits<float>::quiet_NaN()) == 0);
    CHECK(fx_to_dmx(std::numeric_limits<float>::infinity()) == 255);

    // Con amplitud y centro extremos, las salidas siguen en [0, 1] y el DMX en [0, 255].
    FxEngine fx;
    const std::array<uint32_t, 2> ids{1, 2};
    const uint32_t id = fx.add_preset(FxPreset::DimmerWave, ids);
    EffectInstance* e = fx.find(id);
    e->size = 5.0f; // fuera de rango: se acota al crear... y se fuerza aquí
    e->center = 0.9f;
    for (int i = 0; i < 200; ++i) {
        fx.update(0.025f);
        for (const uint32_t f : ids) {
            const float v = *fx.output(f, AttributeType::Dimmer);
            CHECK(v >= 0.0f && v <= 1.0f);
            CHECK(fx_to_dmx(v) <= 255);
        }
    }
}

void test_chase_and_rainbow() {
    FxEngine chase;
    const std::array<uint32_t, 4> ids{1, 2, 3, 4};
    const uint32_t id = chase.add_preset(FxPreset::DimmerChase, ids);
    own_speed(chase, id, 60.0f);
    for (int step = 0; step < 80; ++step) {
        chase.update(0.0125f); // 1 s en total: el pulso recorre los 4 fixtures
        int lit = 0;
        for (const uint32_t f : ids) lit += *chase.output(f, AttributeType::Dimmer) > 0.5f ? 1 : 0;
        CHECK(lit == 1); // exactamente uno encendido
    }

    // Arcoíris: R, G y B desfasados 120° suman una constante.
    FxEngine rainbow;
    const std::array<uint32_t, 1> one{1};
    const uint32_t rid = rainbow.add_preset(FxPreset::RgbRainbow, one);
    own_speed(rainbow, rid, 30.0f);
    for (int i = 0; i < 100; ++i) {
        rainbow.update(0.033f);
        const float sum = *rainbow.output(1, AttributeType::Red) + *rainbow.output(1, AttributeType::Green) + *rainbow.output(1, AttributeType::Blue);
        CHECK(near(sum, 1.5f, 5e-3f));
    }
    CHECK(rainbow.effects()[0].component_count == 3 && rainbow.effects()[0].components[1].phase_offset_deg == 120.0f);
}

void test_replace_and_clear() {
    FxEngine fx;
    const std::array<uint32_t, 2> both{1, 2};
    const std::array<uint32_t, 1> first{1};
    CHECK(fx.add_preset(FxPreset::PanWave, both) != 0);
    CHECK(fx.add_preset(FxPreset::DimmerWave, both) != 0); // otro atributo: conviven
    CHECK(fx.effects().size() == 2);
    CHECK(fx.add_preset(FxPreset::PanTiltCircle, first) != 0); // Pan del fixture 1: reemplaza a PanWave solo ahí
    CHECK(fx.effects().size() == 3 && fx.effects()[0].fixtures.size() == 1 && fx.effects()[0].fixtures[0] == 2);
    CHECK(fx.add_preset(FxPreset::PanWave, std::span<const uint32_t>{}) == 0);
    fx.clear();
    CHECK(!fx.active() && fx.output(1, AttributeType::Pan) == nullptr);
    for (int i = 0; i < kFxMaxEffects + 4; ++i) {
        // Atributos distintos por efecto no existen en la fábrica: solo caben los que no se pisan.
        (void)fx.add_preset(i % 2 ? FxPreset::DimmerWave : FxPreset::PanWave, std::array<uint32_t, 1>{static_cast<uint32_t>(i + 10)});
    }
    CHECK(static_cast<int>(fx.effects().size()) <= kFxMaxEffects);
}

std::shared_ptr<const FixtureProfile> dimmer_profile() {
    return std::make_shared<const FixtureProfile>(
        FixtureProfile{"Generic", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}});
}

void test_programmer_and_showfile() {
    PatchManager patch;
    patch.patch_fixture(1, "Dimmer 1", dimmer_profile(), 0, 0);
    patch.patch_fixture(2, "Dimmer 2", dimmer_profile(), 0, 1);
    Programmer prog(patch);
    UniverseBuffer buffer;

    prog.select_fixture(1);
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::PanWave) == 0); // sin Pan: nadie lo recibe
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::DimmerPulse) == 1);
    prog.fx().find(prog.fx().effects()[0].id)->follow_master = false;
    prog.fx().find(prog.fx().effects()[0].id)->speed_bpm = 120.0f; // 2 ciclos por segundo
    prog.fx().update(0.0f);
    prog.apply(buffer);
    std::array<uint8_t, kChannelsPerUniverse> frame{};
    buffer.copy_universe(0, frame);
    CHECK(frame[0] == 255 && frame[1] == 0);
    prog.advance(0.25f); // medio ciclo: pulso apagado
    prog.apply(buffer);
    buffer.copy_universe(0, frame);
    CHECK(frame[0] == 0);
    prog.clear_effects();
    CHECK(!prog.fx().active());

    // Ida y vuelta por el showfile.
    prog.deselect_all();
    prog.select_fixture(1);
    prog.select_fixture(2);
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::DimmerChase) == 2);
    EffectInstance* e = prog.fx().find(prog.fx().effects()[0].id);
    e->wings = 2;
    e->phase_delta = 270.0f;
    e->direction = FxDirection::Bounce;
    e->size = 0.8f;
    e->speed_bpm = 90.0f;
    e->follow_master = false;
    prog.fx().speed().set_bpm(140.0f);
    prog.fx().speed().set_multiplier(0.5f);

    PresetManager presets;
    Cuelist cuelist;
    ShowExtras extras;
    extras.fx = &prog.fx();
    const auto json = serialize_show(patch, presets, cuelist, extras);
    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    FxEngine loaded;
    ShowExtras extras2;
    extras2.fx = &loaded;
    std::string error;
    CHECK(deserialize_show(json, patch2, presets2, cuelist2, &error, extras2));
    CHECK(loaded.effects().size() == 1 && loaded.speed().bpm() == 140.0f && loaded.speed().multiplier() == 0.5f);
    const EffectInstance& l = loaded.effects()[0];
    CHECK(l.preset == FxPreset::DimmerChase && l.fixtures == std::vector<uint32_t>({1, 2}) && l.component_count == 1 &&
          l.components[0].wave == Waveform::Pwm && l.components[0].attribute == AttributeType::Dimmer);
    CHECK(l.wings == 2 && near(l.phase_delta, 270.0f) && l.direction == FxDirection::Bounce && near(l.size, 0.8f) &&
          near(l.speed_bpm, 90.0f) && !l.follow_master && near(l.pulse_width, 0.5f));
    CHECK(loaded.output(1, AttributeType::Dimmer) != nullptr);

    // La proporción de amplitudes del Círculo se guarda; un show anterior sin "size_scale" carga con 1.0.
    {
        PatchManager ppatch;
        ppatch.patch_fixture(1, "H", dimmer_profile(), 0, 0);
        Programmer pprog(ppatch);
        FxEngine circle_fx;
        circle_fx.add_preset(FxPreset::PanTiltCircle, std::array<uint32_t, 1>{1});
        circle_fx.find(circle_fx.effects()[0].id)->components[1].size_scale = 0.8f;
        ShowExtras ce;
        ce.fx = &circle_fx;
        auto cjson = serialize_show(ppatch, presets, cuelist, ce);
        FxEngine circle_loaded;
        ShowExtras ce2;
        ce2.fx = &circle_loaded;
        PatchManager p3;
        PresetManager pr3;
        Cuelist cl3;
        CHECK(deserialize_show(cjson, p3, pr3, cl3, &error, ce2));
        CHECK(near(circle_loaded.effects()[0].components[0].size_scale, 0.5f) && near(circle_loaded.effects()[0].components[1].size_scale, 0.8f));
        const std::string dumped = cjson.dump();
        CHECK(dumped.find("size_scale") != std::string::npos);
        std::string legacy = dumped;
        for (std::size_t pos; (pos = legacy.find("\"size_scale\"")) != std::string::npos;) legacy.replace(pos, 12, "\"x_unused\"");
        const auto legacy_json = json::parse(legacy);
        FxEngine legacy_loaded;
        ShowExtras ce3;
        ce3.fx = &legacy_loaded;
        CHECK(legacy_json && deserialize_show(*legacy_json, p3, pr3, cl3, &error, ce3));
        CHECK(near(legacy_loaded.effects()[0].components[0].size_scale, 1.0f));
    }

    // Un show sin sección "fx" detiene los efectos; uno con efectos corruptos se rechaza sin tocar nada.
    FxEngine keep;
    keep.add_preset(FxPreset::DimmerWave, std::array<uint32_t, 1>{1});
    ShowExtras extras3;
    extras3.fx = &keep;
    PatchManager patch3;
    PresetManager presets3;
    Cuelist cuelist3;
    const auto bare = serialize_show(patch, presets, cuelist, ShowExtras{});
    CHECK(deserialize_show(bare, patch3, presets3, cuelist3, &error, extras3) && !keep.active());

    // Efectos corruptos: el show se rechaza y el estado anterior queda intacto.
    keep.add_preset(FxPreset::DimmerWave, std::array<uint32_t, 1>{1});
    auto corrupt = serialize_show(patch, presets, cuelist, extras);
    cuedmx::core::json::Value bad = cuedmx::core::json::Value::object();
    bad.set("effects", cuedmx::core::json::parse(R"([{"preset":"no_existe","fixtures":[1],"components":[]}])").value());
    corrupt.set("fx", std::move(bad));
    CHECK(!deserialize_show(corrupt, patch3, presets3, cuelist3, &error, extras3) && !error.empty() && keep.active());
}


std::shared_ptr<const FixtureProfile> head_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Generic", "Head", 3,
        {{.attribute = AttributeType::Dimmer, .offset = 0},
         {.attribute = AttributeType::Pan, .offset = 1, .default_value = 0.5f},
         {.attribute = AttributeType::Tilt, .offset = 2, .default_value = 0.5f}}});
}

void test_stomp_engine() {
    FxEngine fx;
    const std::array<uint32_t, 2> ids{1, 2};
    fx.add_preset(FxPreset::DimmerWave, ids);
    fx.add_preset(FxPreset::PanTiltCircle, ids);
    fx.update(0.1f);
    CHECK(fx.output(1, AttributeType::Dimmer) && fx.output(1, AttributeType::Pan) && fx.output(1, AttributeType::Tilt));

    // STOMP Dimmer en el fixture 1: solo cesa ese atributo en ese fixture.
    const std::array<uint32_t, 1> first{1};
    const auto stomped = fx.stomp(first, FxStompScope::Dimmer);
    CHECK(stomped.size() == 1 && stomped[0].key == attribute_key(1, AttributeType::Dimmer));
    CHECK(fx.output(1, AttributeType::Dimmer) == nullptr);
    CHECK(fx.output(2, AttributeType::Dimmer) != nullptr && fx.output(1, AttributeType::Pan) != nullptr && fx.output(1, AttributeType::Tilt) != nullptr);
    fx.update(0.1f);
    CHECK(fx.output(1, AttributeType::Dimmer) == nullptr); // sigue sin modular tras seguir avanzando
    CHECK(fx.stomp(first, FxStompScope::Dimmer).empty());   // nada más que frenar

    // Posición: frena Pan y Tilt a la vez; el color no existe aquí.
    CHECK(fx.stomp(first, FxStompScope::Color).empty());
    CHECK(fx.stomp(first, FxStompScope::Position).size() == 2);
    CHECK(fx.output(1, AttributeType::Pan) == nullptr && fx.output(1, AttributeType::Tilt) == nullptr && fx.output(2, AttributeType::Pan) != nullptr);

    // ALL limpia el resto, y los efectos vacíos desaparecen.
    CHECK(fx.stomp(ids, FxStompScope::All).size() == 3); // fixture 2: Dimmer, Pan y Tilt
    CHECK(!fx.active() && fx.effects().empty());

    // Efecto mixto (Dimmer + Pan): al frenar el Dimmer del fixture 1, conserva su Pan en una copia.
    EffectInstance mixed;
    mixed.preset = FxPreset::Custom;
    mixed.components[0] = {AttributeType::Dimmer, Waveform::Sine, 1.0f, 0.0f};
    mixed.components[1] = {AttributeType::Pan, Waveform::Sine, 1.0f, 0.0f};
    mixed.component_count = 2;
    mixed.fixtures = {1, 2};
    FxEngine mx;
    CHECK(mx.add_effect(mixed) != 0);
    CHECK(mx.stomp(first, FxStompScope::Dimmer).size() == 1);
    CHECK(mx.output(1, AttributeType::Dimmer) == nullptr && mx.output(1, AttributeType::Pan) != nullptr);
    CHECK(mx.output(2, AttributeType::Dimmer) != nullptr && mx.output(2, AttributeType::Pan) != nullptr);
    CHECK(mx.effects().size() == 2);

    CHECK(fx_scope_contains(FxStompScope::Position, AttributeType::Tilt) && !fx_scope_contains(FxStompScope::Position, AttributeType::Red) &&
          fx_scope_contains(FxStompScope::Color, AttributeType::Blue) && fx_scope_contains(FxStompScope::All, AttributeType::Gobo));
    FxStompScope scope{};
    CHECK(fx_stomp_scope_from_name("color", scope) && scope == FxStompScope::Color && !fx_stomp_scope_from_name("gobo", scope));
}

void test_stomp_programmer_output() {
    PatchManager patch;
    patch.patch_fixture(1, "Head 1", head_profile(), 0, 0);
    patch.patch_fixture(2, "Head 2", head_profile(), 0, 3);
    Programmer prog(patch);
    UniverseBuffer buffer;
    std::array<uint8_t, kChannelsPerUniverse> frame{};
    const auto render = [&] {
        prog.apply(buffer);
        buffer.copy_universe(0, frame);
    };

    // Valor estático del fixture 1: Dimmer al 30 %. El fixture 2 no tiene valor (queda en su default 0).
    prog.select_fixture(1);
    prog.set_attribute_for_selected(AttributeType::Dimmer, 0.3f);
    prog.deselect_all();
    prog.select_fixture(2);
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::DimmerPulse) == 1); // el fixture 2 sin valor estático
    prog.select_fixture(1);
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::DimmerPulse) == 2);
    for (auto& e : std::vector<EffectInstance>(prog.fx().effects().begin(), prog.fx().effects().end())) {
        prog.fx().find(e.id)->follow_master = false;
        prog.fx().find(e.id)->speed_bpm = 120.0f;
    }
    prog.fx().update(0.0f);
    render();
    CHECK(frame[0] == 255 && frame[3] == 255); // pulso encendido: manda el efecto sobre el 30 %
    prog.advance(0.25f);                       // medio ciclo: apagado
    render();
    CHECK(frame[0] == 0 && frame[3] == 0);

    // STOMP Dimmer solo en el fixture 1: vuelve a su valor estático (30 % = 77) y el 2 sigue modulando.
    prog.deselect_all();
    prog.select_fixture(1);
    CHECK(prog.stomp_selected(FxStompScope::Dimmer) == 1);
    render();
    CHECK(frame[0] == 77);
    prog.advance(0.25f);
    render();
    CHECK(frame[0] == 77 && frame[3] == 255); // el estático no se mueve; el 2 sigue modulando (ciclo 1,25: encendido)
    CHECK(frame[1] == 128 && frame[2] == 128); // Pan y Tilt estáticos intactos

    // El cue grabado después fija explícitamente el valor estático del atributo frenado.
    prog.deselect_all();
    prog.select_fixture(2);
    CHECK(prog.stomp_selected(FxStompScope::All) == 1);
    CHECK(prog.stomped().size() == 2 && prog.stomped().contains(attribute_key(2, AttributeType::Dimmer)));
    render();
    CHECK(frame[3] == 0 && !prog.fx().active());
    Cuelist cuelist;
    const Cue* cue = cuelist.record_cue(1.0f, prog, 0.0f, 0.0f, 0.0f, false);
    CHECK(cue != nullptr);
    CHECK(cue->values.contains(2) && cue->values.at(2).contains(AttributeType::Dimmer) &&
          near(cue->values.at(2).at(AttributeType::Dimmer).raw_value, 0.0f)); // pin explícito sin valor del programador
    CHECK(prog.has_values() && cue->values.contains(1) && near(cue->values.at(1).at(AttributeType::Dimmer).raw_value, 0.3f));
    prog.clear_values();
    CHECK(prog.stomped().empty());
}

void test_stomp_command_line() {
    PatchManager patch;
    for (uint32_t id = 1; id <= 8; ++id) patch.patch_fixture(id, "Head", head_profile(), 0, static_cast<uint16_t>((id - 1) * 3));
    Programmer prog(patch);
    CommandContext ctx{prog};
    ctx.patch = &patch;

    auto bare = parse_command("stomp please");
    CHECK(bare.ok && bare.command.kind == Command::Kind::Stomp && bare.command.selection.empty() && bare.command.stomp_scope == FxStompScope::All);
    auto scoped = parse_command("Stomp Dimmer");
    CHECK(scoped.ok && scoped.command.stomp_scope == FxStompScope::Dimmer);
    CHECK(parse_command("stomp position").command.stomp_scope == FxStompScope::Position && parse_command("stomp color please").command.stomp_scope == FxStompScope::Color);
    auto with_selection = parse_command("FIXTURE 1 THRU 8 STOMP PLEASE");
    CHECK(with_selection.ok && with_selection.command.kind == Command::Kind::Stomp && with_selection.command.selection.size() == 1 &&
          with_selection.command.selection[0].from == 1 && with_selection.command.selection[0].to == 8);
    CHECK(parse_command("fixture 2 stomp dimmer").command.kind == Command::Kind::Stomp);
    CHECK(!parse_command("stomp gobo").ok && !parse_command("stomp dimmer color").ok);
    CHECK(parse_command("fixture 1 at 50").command.kind == Command::Kind::Program); // sin regresiones

    // Ejecución: sin selección es un error; con selección frena solo lo indicado.
    CHECK(execute_command(bare.command, ctx).starts_with("Error"));
    prog.select_range(1, 8);
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 8);
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::PanTiltCircle) == 8);
    CHECK(execute_command(parse_command("fixture 1 thru 4 stomp dimmer please").command, ctx).find("4 atributo") != std::string::npos);
    CHECK(prog.fx().output(1, AttributeType::Dimmer) == nullptr && prog.fx().output(5, AttributeType::Dimmer) != nullptr &&
          prog.fx().output(1, AttributeType::Pan) != nullptr);
    CHECK(prog.selection().size() == 4); // la selección del comando queda activa
    CHECK(execute_command(parse_command("stomp please").command, ctx).find("8 atributo") != std::string::npos); // 4 fixtures x Pan/Tilt
    CHECK(prog.fx().output(1, AttributeType::Pan) == nullptr && prog.fx().output(5, AttributeType::Pan) != nullptr);
    CHECK(execute_command(parse_command("stomp please").command, ctx).starts_with("STOMP: no hay efectos"));
}

void test_executor_fx_buttons() {
    PatchManager patch;
    patch.patch_fixture(1, "Head 1", head_profile(), 0, 0);
    patch.patch_fixture(2, "Head 2", head_profile(), 0, 3);
    Programmer prog(patch);
    PresetManager presets;
    Cuelist main_list;
    PlaybackEngine playback(main_list, presets, patch, prog);
    ExecutorPool pool(main_list, playback, presets, patch, prog);

    CHECK(!pool.assign_fx(3, FxPreset::DimmerWave, {}) && !pool.assign_fx(999, FxPreset::DimmerWave, {1}) && !pool.assign_fx(3, FxPreset::Custom, {1}));
    CHECK(pool.assign_fx(3, FxPreset::DimmerWave, {1, 2}) && pool.fx(3) && pool.fx(3)->fixtures.size() == 2 && pool.fx(4) == nullptr);

    // Alternar: una pulsación arranca, la siguiente frena; soltar no hace nada.
    CHECK(!pool.fx_running(3));
    pool.press_button(3, true);
    CHECK(pool.fx_running(3) && prog.fx().output(2, AttributeType::Dimmer) != nullptr);
    pool.press_button(3, false);
    CHECK(pool.fx_running(3));
    pool.press_button(3, true);
    CHECK(!pool.fx_running(3) && !prog.fx().active() && prog.stomped().empty()); // el botón no marca el programador

    // Flash: activo solo mientras se pulsa.
    pool.set_button_mode(3, ButtonMode::Flash);
    pool.press_button(3, true);
    CHECK(pool.fx_running(3));
    pool.press_button(3, false);
    CHECK(!pool.fx_running(3));

    pool.assign_fx(4, FxPreset::PanTiltCircle, {1});
    pool.press_button(4, true);
    CHECK(pool.fx_running(4) && prog.fx().output(1, AttributeType::Pan) != nullptr);
    pool.clear_fx(4);
    CHECK(pool.fx(4) == nullptr && !prog.fx().active());

    // Se guarda con el show y se restaura.
    pool.assign_fx(5, FxPreset::DimmerChase, {2, 1});
    Cuelist cuelist;
    ShowExtras extras;
    extras.executors = &pool;
    const auto json = serialize_show(patch, presets, cuelist, extras);
    PatchManager patch2;
    Programmer prog2(patch2);
    PresetManager presets2;
    Cuelist main2, cuelist2;
    PlaybackEngine playback2(main2, presets2, patch2, prog2);
    ExecutorPool pool2(main2, playback2, presets2, patch2, prog2);
    ShowExtras extras2;
    extras2.executors = &pool2;
    std::string error;
    CHECK(deserialize_show(json, patch2, presets2, cuelist2, &error, extras2));
    CHECK(pool2.fx(5) && pool2.fx(5)->preset == FxPreset::DimmerChase && pool2.fx(5)->fixtures == std::vector<uint32_t>({2, 1}) && pool2.fx(3) != nullptr);
    pool2.reset();
    CHECK(pool2.fx(5) == nullptr);
}

} // namespace

void test_custom_effects() {
    PatchManager patch;
    patch.patch_fixture(1, "RGB 1", dimmer_profile(), 0, 0);
    patch.patch_fixture(2, "RGB 2", dimmer_profile(), 0, 3);
    Programmer prog(patch);
    FxEngine& fx = prog.fx();

    CustomEffectDef def{.name = "Respira", .target = FxTarget::ColorRgb, .waveform = Waveform::Cosine, .speed_bpm = 90.0f,
                        .size = 0.6f, .center = 0.4f, .phase_spread = 180.0f};
    const uint32_t id = fx.add_custom_def(def);
    CHECK(id != 0 && fx.custom_defs().size() == 1);
    CHECK(fx.add_custom_def(def) == 0);                      // nombre repetido
    CHECK(fx.add_custom_def(CustomEffectDef{}) == 0);        // sin nombre
    const uint32_t other = fx.add_custom_def(CustomEffectDef{.name = "Barrido", .target = FxTarget::Pan});
    CHECK(other != 0 && !fx.rename_custom_def(other, "Respira") && fx.rename_custom_def(other, "Barrido 2"));

    // Aplicación sobre la selección: tres componentes RGB con los parámetros base.
    const std::array<uint32_t, 2> targets{1, 2};
    const uint32_t eid = fx.apply_custom(id, targets);
    CHECK(eid != 0 && fx.effects().size() == 1);
    const EffectInstance& e = fx.effects()[0];
    CHECK(e.preset == FxPreset::Custom && e.component_count == 3 && e.components[0].attribute == AttributeType::Red &&
          e.components[2].attribute == AttributeType::Blue && e.components[0].wave == Waveform::Cosine);
    CHECK(e.fixtures == std::vector<uint32_t>({1, 2}) && near(e.speed_bpm, 90.0f) && near(e.size, 0.6f) &&
          near(e.center, 0.4f) && near(e.phase_delta, 180.0f));
    CHECK(fx.output(1, AttributeType::Green) != nullptr);
    CHECK(fx.apply_custom(9999, targets) == 0);
    fx.clear(); // detener efectos no vacía el pool
    CHECK(fx.custom_defs().size() == 2);

    // Ida y vuelta por el showfile (clave "custom_effects").
    PresetManager presets;
    Cuelist cuelist;
    ShowExtras extras;
    extras.fx = &fx;
    const auto json = serialize_show(patch, presets, cuelist, extras);
    CHECK(json.find("custom_effects") != nullptr);
    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    FxEngine loaded;
    ShowExtras extras2;
    extras2.fx = &loaded;
    std::string error;
    CHECK(deserialize_show(json, patch2, presets2, cuelist2, &error, extras2));
    CHECK(loaded.custom_defs().size() == 2);
    const CustomEffectDef& l = loaded.custom_defs()[0];
    CHECK(l.name == "Respira" && l.target == FxTarget::ColorRgb && l.waveform == Waveform::Cosine && near(l.speed_bpm, 90.0f) &&
          near(l.size, 0.6f) && near(l.center, 0.4f) && near(l.phase_spread, 180.0f));
    CHECK(loaded.custom_defs()[1].name == "Barrido 2" && loaded.custom_defs()[1].target == FxTarget::Pan);

    CHECK(fx.remove_custom_def(id) && !fx.remove_custom_def(id) && fx.custom_defs().size() == 1);
}

void test_cue_owned_effects() {
    FxEngine fx;
    const std::vector<uint32_t> ids{1, 2};
    EffectInstance mine = [&] { FxEngine tmp; tmp.add_preset(FxPreset::DimmerWave, ids); return tmp.effects()[0]; }();
    mine.cue_owner = 7;
    CHECK(fx.add_effect(mine) != 0);
    const std::vector<uint32_t> pan{3};
    CHECK(fx.add_preset(FxPreset::PanWave, pan) != 0); // del programador (owner 0)

    // STOMP de un reproductor ajeno no toca el efecto; el propio sí.
    fx.stomp(ids, FxStompScope::Dimmer, 8);
    CHECK(fx.effects().size() == 2);
    CHECK(fx.stomp(ids, FxStompScope::Dimmer, 7).size() == 2);
    CHECK(fx.effects().size() == 1 && fx.effects()[0].cue_owner == 0);

    CHECK(fx.add_effect(mine) != 0);
    fx.remove_cue_effects(7);
    CHECK(fx.effects().size() == 1 && fx.effects()[0].cue_owner == 0);
}

void test_groups_siren() {
    // 10 luminarias en grupos de 5 con 180°: 0..4 a 0° y 5..9 a 180° (sirena).
    for (std::size_t i = 0; i < 10; ++i) {
        CHECK(near(fx_fixture_phase(i, 10, 180.0f, 1, 5), i < 5 ? 0.0f : 180.0f));
    }
    CHECK(near(fx_fixture_phase(7, 10, 180.0f, 1, 0), 126.0f)); // sin grupos: foco a foco
    CHECK(near(fx_fixture_phase(0, 10, 180.0f, 1, 10), 0.0f)); // un solo bloque
    // 4 bloques de 2 con 2 alas: bloques 0,1 -> 0°,120°; el segundo tramo en espejo -> 120°,0°.
    CHECK(near(fx_fixture_phase(0, 8, 120.0f, 2, 2), 0.0f) && near(fx_fixture_phase(2, 8, 120.0f, 2, 2), 120.0f));
    CHECK(near(fx_fixture_phase(4, 8, 120.0f, 2, 2), 120.0f) && near(fx_fixture_phase(7, 8, 120.0f, 2, 2), 0.0f));

    // En el motor: los valores muestreados reflejan el desfase de cada bloque.
    FxEngine fx;
    std::vector<uint32_t> ids{1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    EffectInstance e;
    e.components[0] = {AttributeType::Dimmer, Waveform::Sine, 1.0f, 0.0f, 1.0f};
    e.component_count = 1;
    e.fixtures = ids;
    e.phase_delta = 180.0f;
    e.groups = 5;
    e.size = 1.0f;
    CHECK(fx.add_effect(e) != 0);
    fx.update(0.1f);
    const EffectInstance& in = fx.effects()[0];
    for (std::size_t i = 1; i < 5; ++i) CHECK(near(fx.sample(in, 0, i), fx.sample(in, 0, 0)));
    for (std::size_t i = 6; i < 10; ++i) CHECK(near(fx.sample(in, 0, i), fx.sample(in, 0, 5)));
    CHECK(!near(fx.sample(in, 0, 0), fx.sample(in, 0, 5)));
    EffectInstance big = e;
    big.groups = 99;
    FxEngine fx2;
    fx2.add_effect(big);
    CHECK(fx2.effects()[0].groups == kFxMaxGroups);
}

void test_circle_trajectory() {
    // Círculo: Pan = cos, Tilt = sin, ambos a 1x; Pan:Tilt = 0.5:1.0 en valor normalizado.
    FxEngine fx;
    const std::vector<uint32_t> ids{1};
    fx.add_preset(FxPreset::PanTiltCircle, ids);
    EffectInstance& c = *fx.find(fx.effects()[0].id);
    CHECK(c.component_count == 2);
    CHECK(c.components[0].attribute == AttributeType::Pan && c.components[0].wave == Waveform::Cosine && near(c.components[0].harmonic, 1.0f));
    CHECK(c.components[1].attribute == AttributeType::Tilt && c.components[1].wave == Waveform::Sine && near(c.components[1].harmonic, 1.0f));
    CHECK(near(c.components[0].size_scale, 0.5f) && near(c.components[1].size_scale, 1.0f));
    c.follow_master = false;
    c.speed_bpm = 60.0f; // 1 ciclo por segundo
    c.size = 1.0f;
    fx.rebuild();
    // Radio angular constante (Pan en unidades de Tilt: ×0.5 de rango) y una sola vuelta: ángulo monótono, sin cruces.
    float previous_angle = 0.0f, travelled = 0.0f;
    for (int i = 0; i <= 40; ++i) {
        const float dy = fx.sample(c, 1, 0) - c.center;
        // Con size 1: Pan recorre ±0.25 y Tilt ±0.5 (aspecto 1:2); normalizando cada eje por su semi-amplitud queda el círculo unidad.
        const float px = (fx.sample(c, 0, 0) - c.center) / 0.25f, py = dy / 0.5f;
        CHECK(near(std::hypot(px, py), 1.0f, 2e-3f));
        const float angle = std::atan2(py, px);
        if (i > 0) {
            float d = angle - previous_angle;
            if (d > 3.14159265f) d -= 6.2831853f;
            if (d < -3.14159265f) d += 6.2831853f;
            CHECK(d > 0.0f); // siempre en el mismo sentido: no hay figura en 8
            travelled += d;
        }
        previous_angle = angle;
        fx.update(1.0f / 40.0f);
    }
    CHECK(near(travelled, 6.2831853f, 0.02f)); // exactamente una vuelta por periodo
    // Ballyhoo conserva su 2x en Tilt.
    FxEngine b;
    b.add_preset(FxPreset::PanTiltBallyhoo, ids);
    CHECK(near(b.effects()[0].components[1].harmonic, 2.0f));
}

void test_random_and_pulse_width() {
    float lo = 1.0f, hi = -1.0f;
    for (int i = 0; i < 400; ++i) {
        const float x = static_cast<float>(i) * 0.037f;
        const float v = waveform_value(Waveform::Random, x);
        CHECK(v >= -1.0f && v <= 1.0f);
        CHECK(near(v, waveform_value(Waveform::Random, x))); // determinista
        CHECK(near(waveform_value(Waveform::Random, x), waveform_value(Waveform::Random, x + 4.0f), 1e-3f)); // periódico
        CHECK(std::fabs(waveform_value(Waveform::Random, x + 0.01f) - v) < 0.2f); // suave
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    CHECK(hi - lo > 0.8f);
    Waveform w{};
    CHECK(waveform_from_name("random", w) && w == Waveform::Random && waveform_name(w) == "random");
    // Pulse width.
    CHECK(waveform_value(Waveform::Pwm, 0.2f, 0.25f) > 0.0f && waveform_value(Waveform::Pwm, 0.3f, 0.25f) < 0.0f);
    CHECK(waveform_value(Waveform::Pwm, 0.8f, 0.95f) > 0.0f && waveform_value(Waveform::Pwm, 0.97f, 0.95f) < 0.0f);
    // Bounce: triangular, continua en el extremo.
    CHECK(near(fx_directed_position(0.5f, FxDirection::Bounce), 0.5f) && near(fx_directed_position(1.5f, FxDirection::Bounce), 0.5f));
    CHECK(near(fx_directed_position(1.0f, FxDirection::Bounce), 1.0f) && near(fx_directed_position(1.01f, FxDirection::Bounce), 0.99f));
}

void test_groups_pulse_width_showfile() {
    PatchManager patch;
    PresetManager presets;
    Cuelist cuelist;
    FxEngine fx;
    EffectInstance e;
    e.components[0] = {AttributeType::Dimmer, Waveform::Pwm, 1.0f, 0.0f, 1.0f};
    e.component_count = 1;
    e.fixtures = {1, 2, 3, 4};
    e.groups = 2;
    e.pulse_width = 0.25f;
    e.direction = FxDirection::Bounce;
    CHECK(fx.add_effect(e) != 0);
    CHECK(fx.add_custom_def({.name = "Flicker", .target = FxTarget::Dimmer, .waveform = Waveform::Random, .groups = 3,
                             .pulse_width = 0.7f, .direction = FxDirection::Reverse}) != 0);
    Cue cue;
    cue.number = 1;
    cue.effects.push_back(e);
    cue.effects[0].groups = 4;
    CHECK(cuelist.insert_cue(cue));

    const auto root = serialize_show(patch, presets, cuelist, ShowExtras{nullptr, nullptr, &fx});
    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    FxEngine fx2;
    std::string error;
    CHECK(deserialize_show(root, patch2, presets2, cuelist2, &error, ShowExtras{nullptr, nullptr, &fx2}));
    CHECK(fx2.effects().size() == 1);
    if (fx2.effects().size() == 1) {
        CHECK(fx2.effects()[0].groups == 2 && near(fx2.effects()[0].pulse_width, 0.25f) && fx2.effects()[0].direction == FxDirection::Bounce);
    }
    CHECK(fx2.custom_defs().size() == 1);
    if (fx2.custom_defs().size() == 1) {
        const auto& d = fx2.custom_defs()[0];
        CHECK(d.waveform == Waveform::Random && d.groups == 3 && near(d.pulse_width, 0.7f) && d.direction == FxDirection::Reverse);
    }
    const Cue* c = cuelist2.find(1);
    CHECK(c && c->effects.size() == 1);
    if (c && c->effects.size() == 1) CHECK(c->effects[0].groups == 4 && near(c->effects[0].pulse_width, 0.25f) && c->effects[0].direction == FxDirection::Bounce);
}

int main() {
    test_custom_effects();
    test_cue_owned_effects();
    test_groups_siren();
    test_circle_trajectory();
    test_random_and_pulse_width();
    test_groups_pulse_width_showfile();
    test_waveforms_and_phase();
    test_wings();
    test_tap_tempo();
    test_circle_quadrature();
    test_component_amplitudes();
    test_directions_and_speed();
    test_modulation_range();
    test_chase_and_rainbow();
    test_replace_and_clear();
    test_programmer_and_showfile();
    test_stomp_engine();
    test_stomp_programmer_output();
    test_stomp_command_line();
    test_executor_fx_buttons();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_fx_engine: OK");
    return EXIT_SUCCESS;
}
