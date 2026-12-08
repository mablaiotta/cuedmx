// SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// SPDX-License-Identifier: AGPL-3.0-or-later
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "cuedmx/core/command_parser.hpp"
#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/time_format.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/pool_page.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/undo.hpp"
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

float state_value(const AttributeState& s, uint32_t id, AttributeType type) {
    const auto it = s.find(attribute_key(id, type));
    return it == s.end() ? -1.0f : it->second;
}

bool has_value(const AttributeState& s, uint32_t id, AttributeType type) {
    return s.contains(attribute_key(id, type));
}

std::shared_ptr<const FixtureProfile> dimmer_profile() {
    return std::make_shared<const FixtureProfile>(
        FixtureProfile{"Test", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}});
}

std::shared_ptr<const FixtureProfile> head_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "Head", 5,
        {
            {.attribute = AttributeType::Pan, .offset = 0, .resolution = Resolution::Bit16, .default_value = 0.5f},
            {.attribute = AttributeType::Dimmer, .offset = 2},
            {.attribute = AttributeType::Red, .offset = 3},
            {.attribute = AttributeType::Green, .offset = 4},
        }});
}

struct Rig {
    PatchManager patch;
    Programmer prog{patch};
    PresetManager presets;
    Cuelist cuelist;
    PlaybackEngine playback{cuelist, presets, patch, prog};

    Rig() {
        patch.patch_fixture(1, "D1", dimmer_profile(), 0, 0);
        patch.patch_fixture(101, "H1", head_profile(), 0, 10);
    }

    // Selecciona, fija un valor y deja el programador listo para grabar.
    void set(uint32_t id, AttributeType type, float value) {
        prog.deselect_all();
        prog.select_fixture(id);
        prog.set_attribute_for_selected(type, value);
    }

    void record(float number, float fade_in = 0.0f, float fade_out = 0.0f, float delay = 0.0f, bool cue_only = false) {
        cuelist.record_cue(number, prog, fade_in, fade_out, delay, cue_only);
        prog.deselect_all();
        prog.clear_values();
    }
};

// ---------------------------------------------------------------- Tracking

void test_tracking() {
    Rig rig;
    rig.set(1, AttributeType::Dimmer, 0.5f);
    rig.set(101, AttributeType::Red, 1.0f);
    rig.record(1);
    rig.set(101, AttributeType::Dimmer, 1.0f);
    rig.record(2);
    rig.set(1, AttributeType::Dimmer, 0.2f);
    rig.record(3);

    const auto s1 = rig.cuelist.get_tracked_state(1, rig.presets);
    CHECK(near(state_value(s1, 1, AttributeType::Dimmer), 0.5f));
    CHECK(!has_value(s1, 101, AttributeType::Dimmer));

    const auto s2 = rig.cuelist.get_tracked_state(2, rig.presets);
    CHECK(near(state_value(s2, 1, AttributeType::Dimmer), 0.5f)); // trackeado desde Cue 1
    CHECK(near(state_value(s2, 101, AttributeType::Red), 1.0f));   // trackeado desde Cue 1
    CHECK(near(state_value(s2, 101, AttributeType::Dimmer), 1.0f));

    const auto s3 = rig.cuelist.get_tracked_state(3, rig.presets);
    CHECK(near(state_value(s3, 1, AttributeType::Dimmer), 0.2f)); // sobreescrito
    CHECK(near(state_value(s3, 101, AttributeType::Dimmer), 1.0f));

    // Número intermedio: estado del último cue <= objetivo.
    const auto s25 = rig.cuelist.get_tracked_state(2.5f, rig.presets);
    CHECK(near(state_value(s25, 1, AttributeType::Dimmer), 0.5f));

    // Cues ordenados aunque se graben fuera de orden.
    rig.set(101, AttributeType::Green, 1.0f);
    rig.record(1.5f);
    CHECK(rig.cuelist.cues().size() == 4);
    CHECK(near(rig.cuelist.cues()[1].number, 1.5f));
    CHECK(near(state_value(rig.cuelist.get_tracked_state(3, rig.presets), 101, AttributeType::Green), 1.0f));
}

void test_cue_only() {
    Rig rig;
    rig.set(1, AttributeType::Dimmer, 0.5f);
    rig.record(1);
    rig.set(101, AttributeType::Dimmer, 1.0f);
    rig.record(3);

    // Cue 2 cue-only sube el dimmer 1, pero Cue 3 debe volver al 0.5 trackeado.
    rig.set(1, AttributeType::Dimmer, 1.0f);
    rig.record(2, 0, 0, 0, true);
    CHECK(near(state_value(rig.cuelist.get_tracked_state(2, rig.presets), 1, AttributeType::Dimmer), 1.0f));
    CHECK(near(state_value(rig.cuelist.get_tracked_state(3, rig.presets), 1, AttributeType::Dimmer), 0.5f));

    // Sin cue-only el cambio se propaga.
    rig.set(1, AttributeType::Dimmer, 0.8f);
    rig.record(2.5f);
    CHECK(near(state_value(rig.cuelist.get_tracked_state(2.5f, rig.presets), 1, AttributeType::Dimmer), 0.8f));
}

// ---------------------------------------------------------------- Tracking ON / Cue Only en la reproducción

// Cue 1: Fixture 1 al 100 %; Cue 2: Fixture 101 al 100 % (con fades de 1 s).
void record_two_fixture_cues(Rig& rig) {
    rig.set(1, AttributeType::Dimmer, 1.0f);
    rig.record(1, 1.0f, 1.0f);
    rig.set(101, AttributeType::Dimmer, 1.0f);
    rig.record(2, 1.0f, 1.0f);
}

void test_playback_tracking_on() {
    Rig rig;
    static UniverseBuffer buffer;
    CHECK(rig.cuelist.tracking());
    record_two_fixture_cues(rig);
    CHECK(rig.playback.go());
    rig.playback.update(1.0f, buffer);
    CHECK(rig.playback.go());
    rig.playback.update(1.0f, buffer);
    CHECK(!rig.playback.fading());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f)); // heredado de Cue 1
    CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 1.0f));
    CHECK(buffer.get_channel(0, 0) == 255 && buffer.get_channel(0, 12) == 255);
}

void test_playback_cue_only() {
    Rig rig;
    static UniverseBuffer buffer;
    rig.cuelist.set_tracking(false);
    record_two_fixture_cues(rig);
    // Grabar en una lista Cue Only no toca los cues siguientes.
    CHECK(rig.cuelist.find(2)->values.size() == 1 && rig.cuelist.find(2)->values.contains(101));

    CHECK(rig.playback.go());
    rig.playback.update(1.0f, buffer);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f));
    CHECK(rig.playback.go());
    // Crossfade suave hacia cero con el fade del cue entrante (fade_out 1 s).
    rig.playback.update(0.5f, buffer);
    CHECK(rig.playback.fading());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.5f));
    CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 0.5f));
    rig.playback.update(0.5f, buffer);
    CHECK(!rig.playback.fading());
    CHECK(!rig.playback.output_value(1, AttributeType::Dimmer)); // liberado: vuelve al valor por defecto
    CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 1.0f));
    rig.playback.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 0 && buffer.get_channel(0, 12) == 255);

    // Preview / Blind: misma regla.
    const auto pv = rig.playback.preview_cue(2);
    CHECK(pv && !has_value(*pv, 1, AttributeType::Dimmer) && near(state_value(*pv, 101, AttributeType::Dimmer), 1.0f));
    CHECK(rig.cuelist.playback_look(2).size() == 1);

    // Back y Goto: solo lo del cue de destino.
    CHECK(rig.playback.back());
    rig.playback.update(1.0f, buffer);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f));
    CHECK(!rig.playback.output_value(101, AttributeType::Dimmer));
    CHECK(rig.playback.goto_cue(2, 0.0f));
    CHECK(!rig.playback.output_value(1, AttributeType::Dimmer));
    CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 1.0f));

    // Un atributo LTP no grabado vuelve a su valor por defecto (Pan home 0.5).
    rig.set(101, AttributeType::Pan, 1.0f);
    rig.record(3);
    rig.set(1, AttributeType::Dimmer, 0.4f);
    rig.record(4);
    CHECK(rig.playback.goto_cue(3, 0.0f));
    CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 1.0f));
    CHECK(rig.playback.go());
    rig.playback.update(0.025f, buffer);
    CHECK(!rig.playback.output_value(101, AttributeType::Pan));
    CHECK(std::abs(buffer.get_channel(0, 10) - 128) <= 1);
}

void test_playback_tracking_toggle_live() {
    Rig rig;
    static UniverseBuffer buffer;
    record_two_fixture_cues(rig);
    rig.set(1, AttributeType::Dimmer, 0.3f);
    rig.record(3);

    CHECK(rig.playback.goto_cue(1, 0.0f));
    CHECK(rig.playback.go());
    rig.playback.update(1.0f, buffer);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f)); // Tracking

    // Cue Only en caliente: rige desde la siguiente transición.
    rig.cuelist.set_tracking(false);
    rig.playback.update(0.1f, buffer);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f));
    CHECK(rig.playback.back());
    rig.playback.update(1.0f, buffer);
    CHECK(rig.playback.go());
    rig.playback.update(1.0f, buffer);
    CHECK(!rig.playback.output_value(1, AttributeType::Dimmer));
    CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 1.0f));
    CHECK(rig.playback.go());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.3f));
    CHECK(!rig.playback.output_value(101, AttributeType::Dimmer));

    // De vuelta a Tracking: Cue 3 hereda el Fixture 101 de Cue 2.
    rig.cuelist.set_tracking(true);
    CHECK(rig.playback.goto_cue(3, 0.0f));
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.3f));
    CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 1.0f));

    // A través del ExecutorPool (lo que conmuta la GUI).
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    pool.set_tracking(1, false);
    CHECK(!pool.tracking(1) && !rig.cuelist.tracking());
    CHECK(rig.playback.goto_cue(2, 0.0f));
    CHECK(!rig.playback.output_value(1, AttributeType::Dimmer));
    pool.reset();
    CHECK(pool.tracking(1) && rig.cuelist.tracking());
}

void test_tracking_flag_showfile_roundtrip() {
    Rig rig;
    record_two_fixture_cues(rig);
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    pool.set_tracking(1, false);
    Cuelist other;
    rig.set(1, AttributeType::Dimmer, 0.5f);
    other.record_cue(1, rig.prog, 0.0f, 0.0f, 0.0f, false);
    CHECK(pool.assign(5, std::move(other), "Otro", 1.0f));
    const auto root = serialize_show(rig.patch, rig.presets, rig.cuelist, {&pool});

    PatchManager patch2;
    Programmer prog2{patch2};
    PresetManager presets2;
    Cuelist list2;
    PlaybackEngine playback2{list2, presets2, patch2, prog2};
    ExecutorPool pool2(list2, playback2, presets2, patch2, prog2);
    std::string error;
    CHECK(deserialize_show(root, patch2, presets2, list2, &error, {&pool2}));
    if (!error.empty()) std::fprintf(stderr, "%s\n", error.c_str());
    CHECK(!pool2.tracking(1) && !list2.tracking());
    CHECK(pool2.tracking(5));
    // La carga reproduce en Cue Only.
    CHECK(playback2.goto_cue(2, 0.0f));
    CHECK(!playback2.output_value(1, AttributeType::Dimmer));
    CHECK(near(*playback2.output_value(101, AttributeType::Dimmer), 1.0f));
}

// ---------------------------------------------------------------- Presets

void test_referenced_presets() {
    Rig rig;
    // Preset 1 "Rojo": Red 100% en el cabezal.
    rig.set(101, AttributeType::Red, 1.0f);
    const Preset captured = rig.prog.to_preset(1, "Rojo");
    CHECK(captured.type == PresetType::Color);
    CHECK(rig.presets.store(captured));
    CHECK(!rig.presets.store(captured)); // ID duplicado
    rig.prog.clear_values();

    // Cue 1 referencia el preset.
    rig.prog.deselect_all();
    rig.prog.select_fixture(101);
    CHECK(rig.prog.apply_preset_to_selected(*rig.presets.get(1)) == 1);
    rig.record(1);
    const auto& stored = rig.cuelist.cues()[0].values.at(101).at(AttributeType::Red);
    CHECK(stored.is_referenced && stored.preset_id == 1);
    CHECK(near(state_value(rig.cuelist.get_tracked_state(1, rig.presets), 101, AttributeType::Red), 1.0f));

    // Modificar el preset cambia el valor trackeado sin regrabar el cue.
    Preset edited = *rig.presets.get(1);
    edited.values[101][AttributeType::Red] = 0.25f;
    CHECK(rig.presets.update(edited));
    CHECK(near(state_value(rig.cuelist.get_tracked_state(1, rig.presets), 101, AttributeType::Red), 0.25f));

    // El motor re-evalúa al detectar la nueva revisión de presets.
    CHECK(rig.playback.go());
    CHECK(near(*rig.playback.output_value(101, AttributeType::Red), 0.25f));
    edited.values[101][AttributeType::Red] = 0.75f;
    rig.presets.update(edited);
    rig.playback.tick(0.025f);
    CHECK(near(*rig.playback.output_value(101, AttributeType::Red), 0.75f));

    // Preset eliminado: se usa el valor plano capturado al grabar.
    CHECK(rig.presets.remove(1));
    CHECK(near(state_value(rig.cuelist.get_tracked_state(1, rig.presets), 101, AttributeType::Red), 1.0f));
}

// ---------------------------------------------------------------- Crossfade

void test_crossfade() {
    Rig rig;
    static UniverseBuffer buffer;

    rig.set(1, AttributeType::Dimmer, 1.0f);
    rig.set(101, AttributeType::Pan, 1.0f);
    rig.record(1, 2.0f, 2.0f);
    rig.set(1, AttributeType::Dimmer, 0.0f);
    rig.record(2, 1.0f, 4.0f); // bajada de Dimmer con fade_out 4 s
    rig.set(1, AttributeType::Dimmer, 1.0f);
    rig.record(3, 1.0f, 1.0f, 1.0f); // delay 1 s

    CHECK(rig.playback.state() == TransportState::Stopped);
    CHECK(rig.playback.go());
    CHECK(rig.playback.state() == TransportState::Playing && rig.playback.fading());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.0f));

    // 40 ticks de 25 ms = 1 s: mitad del fade_in de 2 s.
    for (int i = 0; i < 20; ++i) rig.playback.update(0.025f, buffer);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.25f));
    CHECK(std::abs(buffer.get_channel(0, 0) - 64) <= 1);
    for (int i = 0; i < 20; ++i) rig.playback.update(0.025f, buffer);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.5f));
    CHECK(std::abs(buffer.get_channel(0, 0) - 128) <= 1);
    // LTP con curva suave: Pan 0.5 -> 1.0, p = smoothstep(0.5) = 0.5.
    CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 0.75f));
    rig.playback.update(0.5f, buffer);
    // smoothstep(0.75) = 0.84375 -> 0.5 + 0.5 * 0.84375
    CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 0.921875f));
    rig.playback.update(0.5f, buffer);
    CHECK(!rig.playback.fading());
    CHECK(buffer.get_channel(0, 0) == 255);
    CHECK(buffer.get_channel(0, 10) == 255 && buffer.get_channel(0, 11) == 255);

    // Cue 2: Dimmer baja con fade_out (4 s), no con fade_in (1 s).
    CHECK(rig.playback.go());
    rig.playback.tick(1.0f);
    CHECK(rig.playback.fading());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.75f));

    // Pause congela; Go reanuda.
    CHECK(rig.playback.pause());
    rig.playback.tick(1.0f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.75f));
    CHECK(rig.playback.go());
    CHECK(rig.playback.current_cue() && near(*rig.playback.current_cue(), 2.0f));
    rig.playback.tick(1.0f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.5f));
    rig.playback.tick(2.0f);
    CHECK(!rig.playback.fading());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.0f));
    CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 1.0f)); // trackeado

    // Cue 3: delay 1 s + fade_in 1 s.
    CHECK(rig.playback.go());
    rig.playback.tick(0.5f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.0f));
    rig.playback.tick(1.0f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.5f));
    rig.playback.tick(0.5f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f));
    // GO en el último cue: primero fin de lista, el segundo vuelve al primero (ensayo cíclico).
    CHECK(rig.playback.go() && rig.playback.awaiting_restart());
    CHECK(near(*rig.playback.current_cue(), 3.0f));
    CHECK(rig.playback.go() && !rig.playback.awaiting_restart());
    CHECK(near(*rig.playback.current_cue(), 1.0f) && near(*rig.playback.previous_cue(), 3.0f));
    rig.playback.tick(10.0f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f));
    CHECK(rig.playback.goto_cue(3));
    rig.playback.tick(10.0f);

    // Back -> Cue 2 (con sus tiempos), Goto Cue 1.
    CHECK(rig.playback.back());
    CHECK(near(*rig.playback.current_cue(), 2.0f) && near(*rig.playback.previous_cue(), 3.0f));
    rig.playback.tick(10.0f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.0f));
    CHECK(rig.playback.goto_cue(1));
    CHECK(!rig.playback.goto_cue(9));

    // Stop libera la salida: el render vuelve al patch.
    rig.playback.stop();
    rig.playback.update(0.025f, buffer);
    CHECK(rig.playback.output().empty());
    CHECK(buffer.get_channel(0, 0) == 0);
    CHECK(buffer.get_channel(0, 10) == 0x80); // Pan default 0.5
}

// Move In Black: con el cue terminado, el cabezal apagado que se enciende en el siguiente se reposiciona a oscuras.
void test_move_in_black() {
    const auto build = [](Rig& rig, float head_level_cue1) {
        rig.set(1, AttributeType::Dimmer, 1.0f);
        rig.set(101, AttributeType::Dimmer, head_level_cue1);
        rig.record(1);
        rig.set(101, AttributeType::Dimmer, 1.0f);
        rig.set(101, AttributeType::Pan, 1.0f);
        rig.set(101, AttributeType::Red, 1.0f);
        rig.record(2, 4.0f, 4.0f);
    };
    {
        Rig rig;
        build(rig, 0.0f);
        CHECK(!rig.cuelist.mib_enabled() && near(rig.cuelist.mib_time(), kDefaultMibTime));
        rig.cuelist.set_mib(true, 2.0f);
        CHECK(rig.playback.go());
        CHECK(!rig.playback.fading() && rig.playback.mib_active());
        CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 0.5f));
        rig.playback.tick(1.0f); // smoothstep(0.5) = 0.5
        CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 0.75f));
        CHECK(near(*rig.playback.output_value(101, AttributeType::Red), 0.5f));
        CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 0.0f)); // sigue a oscuras
        rig.playback.tick(1.0f);
        CHECK(!rig.playback.mib_active());
        CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 1.0f));
        // El cue 2 solo sube la intensidad: Pan ya está en su sitio.
        CHECK(rig.playback.go());
        rig.playback.tick(1.0f);
        CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 1.0f));
        CHECK(near(*rig.playback.output_value(101, AttributeType::Dimmer), 0.25f));
        CHECK(!rig.playback.mib_active()); // último cue: nada que anticipar
    }
    {
        Rig rig; // encendido en el cue 1: no se mueve antes de tiempo
        build(rig, 0.5f);
        rig.cuelist.set_mib(true, 2.0f);
        CHECK(rig.playback.go());
        rig.playback.tick(3.0f);
        CHECK(!rig.playback.mib_active() && !rig.playback.output_value(101, AttributeType::Pan));
    }
    {
        Rig rig; // MIB desactivado
        build(rig, 0.0f);
        CHECK(rig.playback.go());
        rig.playback.tick(3.0f);
        CHECK(!rig.playback.mib_active() && !rig.playback.output_value(101, AttributeType::Pan));
    }
    {
        Rig rig; // Stop cancela el reposicionamiento
        build(rig, 0.0f);
        rig.cuelist.set_mib(true, 2.0f);
        CHECK(rig.playback.go());
        rig.playback.stop();
        CHECK(!rig.playback.mib_active() && rig.playback.output().empty());
    }
}

// Go cíclico en dos pasos: en el último cue, el primer Go entra en fin de lista sin tocar la salida y el segundo
// reinicia en el primero; Back/Pause cancelan la espera. Los triggers automáticos no dan la vuelta.
void test_go_loop() {
    {
        Rig rig;
        rig.set(1, AttributeType::Dimmer, 1.0f);
        rig.record(1);
        CHECK(rig.playback.go());
        CHECK(!rig.playback.go() && !rig.playback.awaiting_restart()); // un solo cue: no hay a dónde avanzar
        CHECK(near(*rig.playback.current_cue(), 1.0f));
    }
    Rig rig;
    rig.set(1, AttributeType::Dimmer, 0.3f);
    rig.record(1);
    rig.set(1, AttributeType::Dimmer, 0.6f);
    rig.record(2);
    rig.set(1, AttributeType::Dimmer, 0.9f);
    rig.record(3, 2.0f, 2.0f);
    CHECK(rig.cuelist.set_cue_trigger(1, TriggerType::Follow)); // Follow en el cue 1: no se dispara al terminar el 3
    CHECK(rig.cuelist.next_cyclic(3.0f) && near(rig.cuelist.next_cyclic(3.0f)->number, 1.0f));
    CHECK(!rig.cuelist.next_after(3.0f));
    CHECK(rig.playback.goto_cue(3));
    rig.playback.tick(5.0f);
    CHECK(near(*rig.playback.current_cue(), 3.0f) && !rig.playback.fading() && !rig.playback.awaiting_restart());

    // Primer Go: fin de lista, sin mover canales.
    const AttributeState before = rig.playback.output();
    CHECK(rig.playback.go() && rig.playback.awaiting_restart());
    rig.playback.tick(1.0f);
    CHECK(near(*rig.playback.current_cue(), 3.0f) && !rig.playback.fading());
    CHECK(rig.playback.output() == before);
    // Segundo Go: ejecuta el Cue 1.
    CHECK(rig.playback.go() && !rig.playback.awaiting_restart());
    CHECK(near(*rig.playback.current_cue(), 1.0f));
    rig.playback.tick(1.0f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.3f));

    // Back cancela la espera y se queda en el último cue; el Go siguiente vuelve a pedir confirmación.
    CHECK(rig.playback.goto_cue(3));
    rig.playback.tick(5.0f);
    CHECK(rig.playback.go() && rig.playback.awaiting_restart());
    CHECK(rig.playback.back() && !rig.playback.awaiting_restart());
    CHECK(near(*rig.playback.current_cue(), 3.0f) && !rig.playback.fading());
    CHECK(rig.playback.go() && rig.playback.awaiting_restart() && near(*rig.playback.current_cue(), 3.0f));
    // Pause también cancela; después, Back opera normal (Cue 2).
    CHECK(rig.playback.pause() && !rig.playback.awaiting_restart());
    CHECK(rig.playback.state() == TransportState::Playing);
    CHECK(rig.playback.back() && near(*rig.playback.current_cue(), 2.0f));

    // Go a mitad del fade del último cue: también pide confirmación y el fade sigue.
    CHECK(rig.playback.goto_cue(3));
    rig.playback.tick(1.0f);
    CHECK(rig.playback.go() && rig.playback.awaiting_restart() && rig.playback.fading());
    rig.playback.tick(1.0f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.9f));
    CHECK(rig.playback.go() && near(*rig.playback.current_cue(), 1.0f));

    // Stop desarma; un cue nuevo al final hace que Go avance a él.
    CHECK(rig.playback.goto_cue(3));
    CHECK(rig.playback.go() && rig.playback.awaiting_restart());
    rig.set(1, AttributeType::Dimmer, 0.1f);
    rig.record(4);
    CHECK(!rig.playback.awaiting_restart());
    CHECK(rig.playback.go() && near(*rig.playback.current_cue(), 4.0f));
    rig.playback.stop();
    CHECK(!rig.playback.awaiting_restart());
}

// MIB por cue: el modo del cue entrante prevalece sobre el de la cuelist y su tiempo sobre el de la lista.
void test_mib_per_cue() {
    const auto build = [](Rig& rig) {
        rig.set(1, AttributeType::Dimmer, 1.0f);
        rig.set(101, AttributeType::Dimmer, 0.0f);
        rig.record(1);
        rig.set(101, AttributeType::Dimmer, 1.0f);
        rig.set(101, AttributeType::Pan, 1.0f);
        rig.record(2, 4.0f, 4.0f);
    };
    CHECK(mib_mode_from_name("on") == MibMode::Enabled && mib_mode_from_name("OFF") == MibMode::Disabled);
    CHECK(mib_mode_from_name("Auto") == MibMode::Auto && !mib_mode_from_name("x"));
    {
        Rig rig; // Auto hereda: cuelist sin MIB -> nada
        build(rig);
        CHECK(rig.cuelist.find(2)->mib_mode == MibMode::Auto && !rig.cuelist.find(2)->mib_fade_time);
        CHECK(rig.playback.go());
        rig.playback.tick(1.0f);
        CHECK(!rig.playback.mib_active() && !rig.playback.output_value(101, AttributeType::Pan));
    }
    {
        Rig rig; // Enabled fuerza el MIB aunque la cuelist lo tenga apagado, con su propio tiempo
        build(rig);
        CHECK(rig.cuelist.set_cue_mib(2, MibMode::Enabled, 1.0f));
        CHECK(rig.playback.go() && rig.playback.mib_active());
        rig.playback.tick(0.5f); // smoothstep(0.5) = 0.5 con 1 s
        CHECK(near(*rig.playback.output_value(101, AttributeType::Pan), 0.75f));
        rig.playback.tick(0.5f);
        CHECK(!rig.playback.mib_active() && near(*rig.playback.output_value(101, AttributeType::Pan), 1.0f));
    }
    {
        Rig rig; // Auto con la cuelist activa: tiempo de la lista
        build(rig);
        rig.cuelist.set_mib(true, 2.0f);
        CHECK(rig.playback.go());
        rig.playback.tick(1.0f);
        CHECK(rig.playback.mib_active() && near(*rig.playback.output_value(101, AttributeType::Pan), 0.75f));
    }
    {
        Rig rig; // Disabled anula el MIB de la cuelist
        build(rig);
        rig.cuelist.set_mib(true, 2.0f);
        CHECK(rig.cuelist.set_cue_mib(2, MibMode::Disabled));
        CHECK(rig.playback.go());
        rig.playback.tick(3.0f);
        CHECK(!rig.playback.mib_active() && !rig.playback.output_value(101, AttributeType::Pan));
    }
    {
        Rig rig;
        build(rig);
        CHECK(!rig.cuelist.set_cue_mib(9, MibMode::Enabled));
        CHECK(!rig.cuelist.set_cue_mib(2, MibMode::Enabled, -1.0f));
        CHECK(rig.cuelist.mib_time_for(*rig.cuelist.find(2)) == kDefaultMibTime);
    }
}

// Cruza manual: cada recorrido del fader (0 -> 1, 1 -> 0) lleva al cue siguiente al ritmo de la mano.
void test_manual_crossfade() {
    Rig rig;
    static UniverseBuffer buffer;
    rig.set(1, AttributeType::Dimmer, 1.0f);
    rig.record(1, 2.0f, 2.0f);
    rig.set(1, AttributeType::Dimmer, 0.2f);
    rig.record(2, 4.0f, 4.0f);
    rig.set(1, AttributeType::Dimmer, 0.6f);
    rig.record(3); // tiempo 0: cruce lineal bajo la mano
    CHECK(rig.cuelist.set_cue_trigger(3, TriggerType::Follow));

    CHECK(!rig.playback.set_manual_position(0.5f)); // sin activar
    rig.playback.set_manual_crossfade(true, 0.0f);
    CHECK(rig.playback.manual_crossfade());
    CHECK(rig.playback.set_manual_position(0.5f)); // arranca Cue 1
    CHECK(rig.playback.current_cue() && near(*rig.playback.current_cue(), 1.0f) && rig.playback.fading());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.5f));
    rig.playback.tick(10.0f); // el tiempo no avanza el fade
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.5f));
    CHECK(rig.playback.set_manual_position(0.25f)); // la mano vuelve atrás
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.25f));
    CHECK(rig.playback.set_manual_position(1.0f));
    CHECK(!rig.playback.fading());
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f));

    // Siguiente recorrido en sentido inverso: Cue 2 (1.0 -> 0.2).
    CHECK(rig.playback.set_manual_position(0.5f));
    CHECK(near(*rig.playback.current_cue(), 2.0f));
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.6f));
    CHECK(rig.playback.set_manual_position(0.0f));
    CHECK(!rig.playback.fading());
    rig.playback.tick(1.0f); // el Follow del Cue 3 no se dispara solo
    CHECK(near(*rig.playback.current_cue(), 2.0f));

    // Cue 3 sin tiempo: lineal 0.2 -> 0.6.
    CHECK(rig.playback.set_manual_position(0.5f));
    CHECK(near(*rig.playback.current_cue(), 3.0f));
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.4f));
    // Desactivar a mitad: el fade sigue por tiempo (1 s lineal) desde donde quedó.
    rig.playback.set_manual_crossfade(false);
    rig.playback.tick(0.25f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.5f));
    rig.playback.tick(1.0f);
    CHECK(!rig.playback.fading());

    // Último cue: el fader se mueve en vacío.
    rig.playback.set_manual_crossfade(true, 0.0f);
    CHECK(!rig.playback.set_manual_position(1.0f));
    CHECK(near(*rig.playback.current_cue(), 3.0f));
}

void test_programmer_over_playback() {
    Rig rig;
    static UniverseBuffer buffer;
    rig.set(1, AttributeType::Dimmer, 0.5f);
    rig.set(101, AttributeType::Red, 1.0f);
    rig.record(1);
    rig.playback.go();

    rig.set(1, AttributeType::Dimmer, 0.2f); // el programador (0.2) manda sobre el playback (0.5)
    rig.prog.select_fixture(101);
    rig.prog.deselect_all();
    rig.prog.select_fixture(101);
    rig.prog.set_attribute_for_selected(AttributeType::Red, 0.0f); // LTP: gana el programador
    rig.playback.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 51);
    CHECK(buffer.get_channel(0, 13) == 0);
}

// ---------------------------------------------------------------- Parser + ejecución

void test_cli() {
    Rig rig;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        if (!r.ok) std::fprintf(stderr, "  '%s': %s\n", line, r.error.c_str());
        return execute_command(r.command, ctx);
    };

    {
        const auto r = parse_command("Record Cue 2.5 Fade 3 Delay 1 CueOnly");
        CHECK(r.ok && r.command.kind == Command::Kind::RecordCue);
        CHECK(near(r.command.number, 2.5f) && r.command.fade && near(*r.command.fade, 3.0f));
        CHECK(r.command.delay && near(*r.command.delay, 1.0f) && r.command.cue_only);
    }
    {
        const auto r = parse_command("record preset 4 Azul Profundo");
        CHECK(r.ok && r.command.kind == Command::Kind::RecordPreset && r.command.id == 4);
        CHECK(r.command.name == "Azul Profundo");
    }
    CHECK(parse_command("Goto Cue 3").command.kind == Command::Kind::GotoCue);
    CHECK(parse_command("goto 3").ok);
    CHECK(parse_command("List Cues").command.kind == Command::Kind::ListCues);
    CHECK(parse_command("Fixture 101 At Preset 2").command.preset == 2u);
    CHECK(!parse_command("Record Cue 0").ok);
    CHECK(!parse_command("Record Cue 1 Fade").ok);
    CHECK(!parse_command("Record Cue 1 Fade -2").ok);
    CHECK(!parse_command("Record Banana 1").ok);
    CHECK(!parse_command("Go 2").ok);
    CHECK(!parse_command("Goto Cue").ok);

    run("Fixture 101 Red At 100");
    run("Record Preset 1 Rojo");
    run("Clear");
    run("Clear");
    run("Fixture 101 Preset 1");
    run("Fixture 1 At 50");
    run("Record Cue 1 Fade 2");
    CHECK(rig.cuelist.cues().size() == 1 && near(rig.cuelist.cues()[0].fade_in, 2.0f));
    CHECK(rig.cuelist.cues()[0].values.at(101).at(AttributeType::Red).is_referenced);
    run("Go");
    CHECK(rig.playback.current_cue() && near(*rig.playback.current_cue(), 1.0f));
    CHECK(run("List Cues").find("> 1") != std::string::npos);
    CHECK(run("Record Cue 1").find("fusionado") != std::string::npos);
    CHECK(near(rig.cuelist.cues()[0].fade_in, 2.0f)); // tiempos conservados
}

void test_triggers() {
    Rig rig;
    rig.set(1, AttributeType::Dimmer, 0.2f);
    rig.record(1, 1.0f, 1.0f);
    rig.set(1, AttributeType::Dimmer, 0.4f);
    rig.record(2, 2.0f, 2.0f);
    rig.set(1, AttributeType::Dimmer, 0.6f);
    rig.record(3, 0.0f, 0.0f);
    rig.set(1, AttributeType::Dimmer, 0.8f);
    rig.record(4, 0.0f, 0.0f);

    // Edición en vivo.
    CHECK(rig.cuelist.set_cue_name(2, "Solo guitarra") && rig.cuelist.find(2)->name == "Solo guitarra");
    CHECK(rig.cuelist.set_cue_times(2, 2.0f, 3.0f, 0.5f) && near(rig.cuelist.find(2)->delay, 0.5f));
    CHECK(!rig.cuelist.set_cue_times(2, -1.0f, 0.0f, 0.0f));
    CHECK(!rig.cuelist.set_cue_name(9, "x"));
    CHECK(rig.cuelist.set_cue_trigger(2, TriggerType::Follow));
    CHECK(rig.cuelist.set_cue_trigger(3, TriggerType::Time, 1.0f));
    CHECK(trigger_type_from_name("follow") == TriggerType::Follow && !trigger_type_from_name("x"));

    // Go -> Cue 1 (fade 1 s). Cue 2 (Follow, delay 0.5 s) arranca 0.5 s después de terminar ese fade.
    CHECK(rig.playback.go());
    rig.playback.tick(0.5f);
    CHECK(near(*rig.playback.current_cue(), 1.0f));
    rig.playback.tick(0.5f);
    CHECK(near(*rig.playback.current_cue(), 1.0f) && !rig.playback.fading()); // esperando el follow delay
    rig.playback.tick(0.5f);
    CHECK(near(*rig.playback.current_cue(), 2.0f) && rig.playback.fading());
    // El delay ya se esperó: el fade de Cue 2 (0.2 -> 0.4 en 2 s) empieza sin retardo.
    rig.playback.tick(0.5f);
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.25f));
    CHECK(near(*rig.playback.current_cue(), 2.0f));
    // Cue 3 (Time 1 s) arranca 1 s después de que arrancó Cue 2, aunque su fade siga en curso.
    rig.playback.tick(0.5f);
    CHECK(near(*rig.playback.current_cue(), 3.0f));
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 0.6f)); // fade 0: inmediato
    // Cue 4 es Go manual: no avanza solo.
    rig.playback.tick(5.0f);
    CHECK(near(*rig.playback.current_cue(), 3.0f));

    // Back desarma: volver al Cue 2 no relanza el Time del Cue 3.
    CHECK(rig.playback.back());
    rig.playback.tick(10.0f);
    CHECK(near(*rig.playback.current_cue(), 2.0f));
    // Pausa: el tiempo del cue no corre.
    CHECK(rig.playback.goto_cue(2));
    rig.playback.tick(0.25f);
    CHECK(rig.playback.pause());
    rig.playback.tick(5.0f);
    CHECK(near(*rig.playback.current_cue(), 2.0f));
    CHECK(rig.playback.go()); // reanuda
    rig.playback.tick(0.75f);
    CHECK(near(*rig.playback.current_cue(), 3.0f));

    // Follow encadenados con tiempo 0: un salto por tick, sin recursión.
    CHECK(rig.cuelist.set_cue_trigger(4, TriggerType::Follow));
    CHECK(rig.cuelist.set_cue_trigger(3, TriggerType::Follow));
    rig.playback.stop();
    CHECK(rig.playback.goto_cue(2));
    for (int i = 0; i < 400 && *rig.playback.current_cue() < 4.0f; ++i) rig.playback.tick(0.025f);
    CHECK(near(*rig.playback.current_cue(), 4.0f));
}

void test_update_command() {
    Rig rig;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    CHECK(parse_command("Update").command.kind == Command::Kind::Update);
    CHECK(near(parse_command("update cue 2.5").command.number, 2.5f));
    CHECK(!parse_command("Update Fixture 1").ok);

    run("Fixture 1 At 50");
    run("Record Cue 1 Fade 4");
    run("Clear");
    run("Clear");
    CHECK(run("Update").find("Error") == 0); // programador vacío
    run("Fixture 101 Red At 100");
    CHECK(run("Update").find("Error") == 0); // sin cue activo
    run("Go");
    CHECK(run("Update").find("actualizado") != std::string::npos);
    const Cue* cue = rig.cuelist.find(1);
    CHECK(cue && cue->value_count() == 2 && near(cue->fade_in, 4.0f)); // fusionado, tiempos intactos
    CHECK(run("Update Cue 7").find("Error") == 0);
    CHECK(run("List Cues").find("Go") != std::string::npos);

    // Label: renombra fixtures y cues conservando mayúsculas.
    CHECK(run("Label Fixture 101 PAR 6").find("PAR 6") != std::string::npos);
    CHECK(rig.patch.get_fixture(101)->name == "PAR 6");
    CHECK(run("Label Cue 1 Intro Acto I").find("Intro Acto I") != std::string::npos);
    CHECK(rig.cuelist.find(1)->name == "Intro Acto I");
    CHECK(run("Label Fixture 999 X").find("Error") == 0);
    CHECK(!parse_command("Label Fixture 1").ok);
    CHECK(!parse_command("Label Foo 1 X").ok);
}

// Presets (renombrar, color, edición) y pool de grupos: comandos y persistencia en el show.
void test_preset_meta_and_groups() {
    Rig rig;
    ShowSettings settings;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, nullptr, &settings};
    const auto run = [&](const char* line) {
        const auto r = parse_command(line);
        if (!r.ok) std::fprintf(stderr, "  '%s': %s\n", line, r.error.c_str());
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };

    run("Fixture 1 At 40");
    run("Record Preset 5 Frente");
    run("Label Preset 5 Frente cálido");
    run("Color Preset 5 #FF8800");
    CHECK(rig.presets.get(5)->name == "Frente cálido" && rig.presets.get(5)->color == 0xFF8800FFu);
    CHECK(run("Color Preset 5 nope").find("Error") == 0 && run("Color Preset 9 #FF0000").find("Error") == 0);

    // Edit Preset vuelca al programador; Update Preset sobrescribe el valor y conserva nombre y color.
    run("Clear");
    run("Clear");
    CHECK(!rig.prog.has_values());
    CHECK(run("Edit Preset 5").find("1 valor") != std::string::npos);
    CHECK(rig.prog.is_selected(1) && near(*rig.prog.get_value(1, AttributeType::Dimmer), 0.4f));
    run("Fixture 1 At 90");
    run("Update Preset 5");
    CHECK(near(*rig.presets.get(5)->value(1, AttributeType::Dimmer), 0.9f));
    CHECK(rig.presets.get(5)->name == "Frente cálido" && rig.presets.get(5)->color == 0xFF8800FFu);
    CHECK(run("Edit Preset 99").find("Error") == 0);

    // Grupos: Store con la selección, seleccionar, renombrar, colorear, actualizar y borrar.
    run("Clear");
    run("Clear");
    CHECK(run("Store Group 1 Frente").find("Error") == 0); // sin selección
    run("Fixture 1 + 101");
    CHECK(run("Store Group 1 Frente").find("grabado") != std::string::npos);
    CHECK((settings.groups.size() == 1 && settings.groups[0].fixtures == std::vector<uint32_t>{1, 101}));
    run("Clear");
    run("Clear");
    CHECK(run("Group 1").find("2 luminaria") != std::string::npos && rig.prog.is_selected(101));
    run("Label Group 1 Escenario");
    run("Color Group 1 #00FF00");
    CHECK(settings.groups[0].name == "Escenario" && settings.groups[0].color == 0x00FF00FFu);
    run("Fixture 1");
    CHECK(run("Update Group 1").find("actualizado") != std::string::npos);
    CHECK((settings.groups[0].fixtures == std::vector<uint32_t>{1} && settings.groups[0].name == "Escenario"));
    CHECK(run("Update Group 7").find("Error") == 0 && run("Group 7").find("Error") == 0);
    run("Store Group 3");
    CHECK(settings.groups.size() == 2 && settings.groups[1].id == 3 && settings.groups[1].name == "Grupo 3");

    // Persistencia.
    rig.presets.update(*rig.presets.get(5));
    const auto root = serialize_show(rig.patch, rig.presets, rig.cuelist, ShowExtras{nullptr, &settings, nullptr});
    PatchManager patch2;
    PresetManager presets2;
    Cuelist list2;
    ShowSettings settings2;
    std::string error;
    CHECK(deserialize_show(root, patch2, presets2, list2, &error, ShowExtras{nullptr, &settings2, nullptr}));
    CHECK(settings2.groups == settings.groups);
    CHECK(presets2.get(5) && presets2.get(5)->color == 0xFF8800FFu && presets2.get(5)->name == "Frente cálido");

    CHECK(run("Delete Group 1").find("eliminado") != std::string::npos && settings.groups.size() == 1);
    CHECK(run("Delete Group 1").find("Error") == 0);
    CHECK(!parse_command("Store Group 0").ok && !parse_command("Color Group 1").ok);
}

void test_store_edit_delete_blind() {
    Rig rig;
    static UniverseBuffer buffer;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        if (!r.ok) std::fprintf(stderr, "  '%s': %s\n", line, r.error.c_str());
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    auto dimmer_at = [&](float cue, uint32_t id) {
        const auto s = rig.cuelist.get_tracked_state(cue, rig.presets);
        const auto it = s.find(attribute_key(id, AttributeType::Dimmer));
        return it == s.end() ? -1.0f : it->second;
    };
    CHECK(parse_command("Record Cue 2 Overwrite CueOnly").command.store_mode == StoreMode::Overwrite);
    CHECK(parse_command("Record Cue 2 Merge").command.store_mode == StoreMode::Merge);
    CHECK(parse_command("Record Cue 2").command.store_mode == StoreMode::Ask);
    CHECK(parse_command("Update CueOnly").command.cue_only && parse_command("Update Cue 2 CueOnly").ok);
    CHECK(!parse_command("Edit 2").ok && !parse_command("Delete Fixture 1").ok && !parse_command("Blind maybe").ok);

    // Cue 1: dimmer 1 al 20 %; Cue 2: cabezal al 100 %; Cue 3: cabezal Red.
    run("Fixture 1 At 20");
    run("Record Cue 1");
    run("Clear");
    run("Clear");
    run("Fixture 101 At Full");
    run("Record Cue 2");
    run("Clear");
    run("Clear");
    run("Fixture 101 Red At 100");
    run("Record Cue 3");
    run("Clear");
    run("Clear");

    // Merge (CLI por defecto) conserva lo que había; Overwrite lo reemplaza.
    run("Fixture 1 At 60");
    CHECK(run("Record Cue 2").find("fusionado") != std::string::npos);
    CHECK(rig.cuelist.find(2)->value_count() == 2);
    CHECK(run("Record Cue 2 Overwrite").find("sobrescrito") != std::string::npos);
    CHECK(rig.cuelist.find(2)->value_count() == 1);
    CHECK(near(dimmer_at(3, 101), -1.0f)); // el cabezal ya no trackea desde el Cue 2

    // Cue Only sobre un cue existente: el Cue 3 conserva lo que heredaba (dimmer 1 = 60 %).
    run("Fixture 1 At 90");
    run("Record Cue 2 CueOnly");
    CHECK(near(dimmer_at(2, 1), 0.9f));
    CHECK(near(dimmer_at(3, 1), 0.6f));
    run("Clear");
    run("Clear");

    // Edit carga los valores grabados (y selecciona) y Update los devuelve a ese cue.
    CHECK(run("Edit Cue 3").find("Editando Cue 3") != std::string::npos);
    CHECK(rig.prog.is_selected(101) && rig.prog.is_selected(1));
    CHECK(rig.prog.get_value(101, AttributeType::Red) && near(*rig.prog.get_value(101, AttributeType::Red), 1.0f));
    rig.prog.set_attribute(101, AttributeType::Red, 0.3f);
    CHECK(run("Update").find("Cue 3 actualizado") != std::string::npos);
    CHECK(near(rig.cuelist.find(3)->values.at(101).at(AttributeType::Red).raw_value, 0.3f));
    run("Clear");
    run("Clear");
    CHECK(!rig.prog.editing_cue());

    // Delete Cue / Preset.
    run("Fixture 101 Red At 50");
    run("Record Preset 7 Medio");
    CHECK(run("Delete Preset 7").find("eliminado") != std::string::npos);
    CHECK(rig.presets.get(7) == nullptr);
    CHECK(run("Delete Preset 7").find("Error") == 0);
    CHECK(run("Delete Cue 2").find("eliminado") != std::string::npos);
    CHECK(rig.cuelist.find(2) == nullptr && rig.cuelist.cues().size() == 2);
    run("Clear");
    run("Clear");

    // Blind: el programador no llega al buffer; al salir de Blind sí.
    run("Goto Cue 1");
    rig.playback.tick(10.0f);
    run("Blind On");
    run("Fixture 1 At Full");
    rig.playback.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 51); // 20 % del Cue 1, no el 100 % del programador
    CHECK(run("Blind").find("Blind Off") == 0); // alternar
    rig.playback.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 255);
}

void test_align() {
    PatchManager patch;
    Programmer prog(patch);
    for (uint32_t id = 1; id <= 5; ++id) patch.patch_fixture(id, "D", head_profile(), 0, static_cast<uint16_t>(id * 10));
    auto values = [&](AttributeType t) {
        std::vector<float> v;
        for (uint32_t id = 1; id <= 5; ++id) v.push_back(*prog.get_value(id, t));
        return v;
    };
    auto near_all = [](const std::vector<float>& a, std::initializer_list<float> b) {
        std::size_t i = 0;
        for (const float x : b) {
            if (!near(a[i++], x)) return false;
        }
        return true;
    };
    prog.select_range(1, 5);
    CHECK(prog.cycle_align() == AlignMode::Left);
    prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    CHECK(near_all(values(AttributeType::Dimmer), {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}));
    prog.set_align(AlignMode::Right);
    prog.set_attribute_for_selected(AttributeType::Dimmer, 0.8f);
    CHECK(near_all(values(AttributeType::Dimmer), {0.8f, 0.6f, 0.4f, 0.2f, 0.0f}));
    prog.set_align(AlignMode::Out);
    prog.set_attribute_for_selected(AttributeType::Red, 1.0f);
    CHECK(near_all(values(AttributeType::Red), {1.0f, 0.5f, 0.0f, 0.5f, 1.0f}));
    prog.set_align(AlignMode::In);
    prog.set_attribute_for_selected(AttributeType::Red, 1.0f);
    CHECK(near_all(values(AttributeType::Red), {0.0f, 0.5f, 1.0f, 0.5f, 0.0f}));
    // Pan: abanico simétrico alrededor del centro.
    prog.set_align(AlignMode::Left);
    prog.set_attribute_for_selected(AttributeType::Pan, 1.0f);
    CHECK(near_all(values(AttributeType::Pan), {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}));
    prog.set_align(AlignMode::Off);
    prog.set_attribute_for_selected(AttributeType::Pan, 0.3f);
    CHECK(near_all(values(AttributeType::Pan), {0.3f, 0.3f, 0.3f, 0.3f, 0.3f}));
    CHECK(align_mode_from_name("><") == AlignMode::Out && !align_mode_from_name("<<"));
    CHECK(parse_command("Align <>").ok && parse_command("Align").ok && !parse_command("Align x").ok);
}

void test_oops() {
    Rig rig;
    UndoStack undo;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, nullptr, nullptr, &undo};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    CHECK(run("Oops").find("nada que deshacer") != std::string::npos);
    run("Fixture 1 At 50");
    run("Fixture 101 At 70");
    CHECK(rig.prog.is_selected(101) && rig.prog.get_value(101, AttributeType::Dimmer));
    run("Oops"); // vuelve a la selección del fixture 1 sin el valor del 101
    CHECK(rig.prog.is_selected(1) && !rig.prog.is_selected(101) && !rig.prog.get_value(101, AttributeType::Dimmer));
    CHECK(near(*rig.prog.get_value(1, AttributeType::Dimmer), 0.5f));

    // Borrados de cue y preset.
    run("Record Cue 1");
    run("Record Preset 3 Medio");
    run("Delete Cue 1");
    run("Delete Preset 3");
    CHECK(rig.cuelist.cues().empty() && !rig.presets.get(3));
    run("Oops");
    CHECK(rig.presets.get(3) != nullptr);
    CHECK(run("Oops").find("Delete Cue 1") != std::string::npos);
    CHECK(rig.cuelist.find(1) != nullptr);

    // Clear paso 3 (patch a defaults) también se deshace.
    rig.patch.get_fixture(101)->set_attribute(AttributeType::Pan, 0.9f);
    run("Clear");
    run("Clear");
    run("Clear");
    CHECK(near(rig.patch.get_fixture(101)->get_attribute(AttributeType::Pan), 0.5f));
    run("Oops");
    CHECK(near(rig.patch.get_fixture(101)->get_attribute(AttributeType::Pan), 0.9f));

    // Puntos de la GUI con agrupación (arrastre de fader = un solo paso).
    const auto before = undo.size();
    for (int i = 0; i < 5; ++i) {
        undo.checkpoint("Fader", kUndoProgrammer, rig.prog, rig.cuelist, rig.presets, rig.patch, std::chrono::milliseconds(800));
    }
    CHECK(undo.size() == before + 1);
}

void test_delete_exec() {
    Rig rig;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, &pool};
    const auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    CHECK(!parse_command("Delete Exec 0").ok && !parse_command("Delete Exec").ok);
    run("Fixture 1 At 40");
    run("Record Cue 1");
    CHECK(run("Record Exec 2").find("Cue 1 grabado") != std::string::npos);
    pool.set_name(2, "Humo");
    CHECK(run("Delete Exec 2").find("vaciado") != std::string::npos);
    CHECK(pool.cuelist(2)->cues().empty() && pool.name(2) == "Exec 2" && rig.cuelist.cues().size() == 1);
    CHECK(run("Delete Exec 1").find("vaciado") != std::string::npos && rig.cuelist.cues().empty());
}

// Paginación de pools: páginas contiguas sin tope fijo de slots.
void test_pool_pager() {
    PoolPager pager;
    CHECK(pager.page == 1 && pager.first_slot() == 1 && pager.last_slot() == 32);
    constexpr uint32_t kMax = kMaxGroupId;
    CHECK(pager.page_count(kMax) == 313 && pager.visible(kMax) == 32);
    for (int i = 0; i < 9; ++i) CHECK(pager.next(kMax));
    CHECK(pager.page == 10 && pager.first_slot() == 289 && pager.last_slot() == 320); // hasta 320 slots (pág. 10) y más
    CHECK(pager.prev() && pager.page == 9);
    pager.page = 1;
    CHECK(!pager.prev());
    pager.go_to_slot(100, kMax);
    CHECK(pager.page == 4 && pager.first_slot() == 97);
    pager.page_size = 16;
    pager.go_to_slot(100, kMax);
    CHECK(pager.page == 7 && pager.first_slot() == 97 && pager.last_slot() == 112);
    pager.page_size = 1000; // fuera de rango: se acota
    pager.page = 99999;
    pager.clamp(kMax);
    CHECK(pager.page_size == kPoolMaxPageSize && pager.page == pager.page_count(kMax));
    CHECK(pager.visible(kMax) == kMax - pager.first_slot() + 1); // última página parcial
    PoolPager small{1, 32};
    CHECK(!small.next(10) && small.visible(10) == 10 && small.page_count(0) == 1);
    PoolPager exec{3, 32};
    CHECK(exec.page_count(96u) == 3 && exec.visible(96u) == 32);
}

// Ejecutores de botón: modo Go, destino Cue / Macro y persistencia.
void test_button_executors() {
    static UniverseBuffer buffer;
    Rig rig;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, &pool};
    const auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    run("Fixture 1 At 30");
    run("Record Exec 2");
    run("Fixture 1 At 60");
    run("Record Exec 2");
    run("Fixture 1 At 90");
    run("Record Exec 2");
    CHECK(pool.cuelist(2)->cues().size() == 3);
    CHECK(button_mode_from_name("Go") == ButtonMode::Go && std::string(button_mode_name(ButtonMode::Go)) == "Go");

    // Go: cada pulsación avanza un cue, soltar no hace nada.
    pool.set_button_mode(2, ButtonMode::Go);
    pool.press_button(2, true);
    pool.press_button(2, false);
    CHECK(pool.playback(2)->current_cue() == 1.0f && pool.running(2));
    pool.press_button(2, true);
    CHECK(pool.playback(2)->current_cue() == 2.0f && pool.running(2));
    pool.press_button(2, false);
    CHECK(pool.running(2));

    // Destino Cue + Toggle: salta a ese cue y, si ya está en él, apaga.
    CHECK(!pool.set_button_target(2, ButtonTarget::Cue, 0.0f));
    CHECK(pool.set_button_target(2, ButtonTarget::Cue, 3.0f));
    pool.set_button_mode(2, ButtonMode::Toggle);
    pool.press_button(2, true);
    CHECK(pool.playback(2)->current_cue() == 3.0f);
    pool.press_button(2, true);
    CHECK(!pool.running(2));
    // Destino Cue + Flash: arranca en ese cue mientras se mantiene.
    pool.set_button_mode(2, ButtonMode::Flash);
    pool.press_button(2, true);
    CHECK(pool.running(2) && pool.playback(2)->current_cue() == 3.0f);
    pool.press_button(2, false);
    CHECK(!pool.running(2));
    CHECK(pool.button_target(2) == ButtonTarget::Cue && pool.button_cue(2) == 3.0f);

    // Macro: se encola al pulsar (una vez por pulsación) y no mueve la cuelist.
    CHECK(!pool.set_button_target(5, ButtonTarget::Macro, 0.0f, ""));
    CHECK(pool.set_button_target(5, ButtonTarget::Macro, 0.0f, "Fixture 1 At 50"));
    pool.press_button(5, true);
    pool.press_button(5, false);
    const auto macros = pool.take_macros();
    CHECK(macros.size() == 1 && macros[0] == "Fixture 1 At 50" && pool.take_macros().empty() && !pool.running(5));

    // Persistencia (destino y vistas) y el último ejecutor (96).
    CHECK(kFadersPerPage == 99 && kMaxExecId == 9999);
    CHECK(pool.set_button_target(96, ButtonTarget::Macro, 0.0f, "Group 2"));
    ShowSettings settings;
    settings.views.push_back(SavedView{"En vivo", "[Window][Grupos]\nPos=1,2\nSize=30,20\n", {"Grupos"}, 0xFF8800FFu});
    settings.views.push_back(SavedView{"Cues", "[Window][Presets]\nPos=10,20\nSize=300,200\n", {"Presets", "Grupos"}, 0u});
    for (int i = 0; i < 12; ++i) settings.views.push_back(SavedView{"V" + std::to_string(i + 3), "[Window][X]\n", {}, 0x112233FFu}); // más de 6/16: sin tope de 5
    const auto root = serialize_show(rig.patch, rig.presets, rig.cuelist, ShowExtras{&pool, &settings, nullptr});
    PatchManager patch2;
    PresetManager presets2;
    Cuelist list2;
    Programmer prog2(patch2);
    PlaybackEngine playback2(list2, presets2, patch2, prog2);
    ExecutorPool pool2(list2, playback2, presets2, patch2, prog2);
    ShowSettings settings2;
    std::string error;
    CHECK(deserialize_show(root, patch2, presets2, list2, &error, ShowExtras{&pool2, &settings2, nullptr}));
    CHECK(pool2.button_target(2) == ButtonTarget::Cue && pool2.button_cue(2) == 3.0f && pool2.button_mode(2) == ButtonMode::Flash);
    CHECK(pool2.button_target(5) == ButtonTarget::Macro && pool2.button_macro(5) == "Fixture 1 At 50");
    CHECK(pool2.button_target(96) == ButtonTarget::Macro && pool2.button_macro(96) == "Group 2");
    CHECK(pool2.button_target(3) == ButtonTarget::Cuelist);
    CHECK(settings2.views.size() == 14 && settings2.views == settings.views);
    CHECK(settings2.views[0].color == 0xFF8800FFu && settings2.views[0].name == "En vivo" && settings2.views[1].open_panels.size() == 2);
    // Borrar el ejecutor limpia el destino.
    CHECK(pool.clear(2) && pool.button_target(2) == ButtonTarget::Cuelist);
}

void test_executors() {
    Rig rig;
    static UniverseBuffer buffer;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, &pool};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        if (!r.ok) std::fprintf(stderr, "  '%s': %s\n", line, r.error.c_str());
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    CHECK(!parse_command("Record Exec 100").ok && parse_command("Record Exec 96").ok && parse_command("Record Exec 99").ok && !parse_command("Go Exec").ok);

    // Exec 1 (principal): dimmer 1 al 40 % y cabezal rojo. Exec 2: dimmer 1 al 80 % y cabezal verde.
    run("Fixture 1 At 40");
    run("Fixture 101 Red At 100");
    run("Record Cue 1");
    run("Clear");
    run("Clear");
    run("Fixture 1 At 80");
    run("Fixture 101 Green At 100");
    CHECK(run("Record Exec 2").find("Cue 1 grabado") != std::string::npos);
    CHECK(run("Record Exec 2").find("Cue 2 grabado") != std::string::npos);
    run("Clear");
    run("Clear");
    CHECK(pool.cuelist(2)->cues().size() == 2 && rig.cuelist.cues().size() == 1);

    run("Go");
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 102); // 40 %
    CHECK(run("Go Exec 2").find("Cue 1") != std::string::npos);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 204);  // HTP: 80 % gana
    CHECK(buffer.get_channel(0, 14) == 255); // LTP: Exec 2 (más reciente) pone verde
    CHECK(buffer.get_channel(0, 13) == 255); // el rojo del principal sigue: LTP es por atributo

    // Fader del Exec 2 al 25 %: su dimmer pasa a 20 % y gana el 40 % del principal.
    pool.set_level(2, 0.25f);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 102);
    // Fader a 0: deja de aportar LTP y vuelve el rojo del principal.
    pool.set_level(2, 0.0f);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 13) == 255 && buffer.get_channel(0, 14) == 0);
    // FLASH: 100 % mientras se mantiene.
    pool.set_flash(2, true);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 204);
    pool.set_flash(2, false);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 102);

    // FLASH sobre un ejecutor parado: lo arranca y lo apaga al soltar.
    pool.off(2);
    pool.set_level(2, 1.0f);
    pool.set_flash(2, true);
    CHECK(pool.playback(2)->state() == TransportState::Playing);
    pool.set_flash(2, false);
    CHECK(pool.playback(2)->state() == TransportState::Stopped);
}

void test_decimal_and_renumber() {
    Rig rig;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    UndoStack undo;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, &pool, nullptr, &undo};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        if (!r.ok) std::fprintf(stderr, "  '%s': %s\n", line, r.error.c_str());
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    for (const char* n : {"1", "2", "3", "4", "3.1", "3.2"}) {
        run("Fixture 1 At 50");
        run((std::string("Record Cue ") + n).c_str());
        run((std::string("Label Cue ") + n + " C" + n).c_str());
    }
    const auto cues = rig.cuelist.cues();
    CHECK(cues.size() == 6 && near(cues[3].number, 3.1f) && near(cues[4].number, 3.2f) && near(cues[5].number, 4.0f));
    CHECK(run("Go Cue 3.1").find("Cue 3.1") != std::string::npos);
    CHECK(run("Delete Cue 3.2").find("eliminado") != std::string::npos);
    CHECK(rig.cuelist.set_cue_trigger(3.1f, TriggerType::Time, 2.0f));

    // Renumber 10, 20, ...: conserva nombres y triggers, y el cue activo (3.1) pasa a ser el 40.
    CHECK(run("Renumber Start 10 Step 10").find("5 cue(s)") != std::string::npos);
    const auto renumbered = rig.cuelist.cues();
    CHECK(near(renumbered[3].number, 40.0f) && renumbered[3].name == "C3.1" && renumbered[3].trigger_type == TriggerType::Time);
    CHECK(near(renumbered[4].number, 50.0f) && renumbered[4].name == "C4");
    CHECK(rig.playback.current_cue() && near(*rig.playback.current_cue(), 40.0f));
    CHECK(rig.cuelist.renumber(1, 0.1f).back().second == 1.4f); // decimales sin error acumulado
    CHECK(!parse_command("Renumber Step 0").ok && !parse_command("Renumber Start x").ok);
    run("Oops"); // deshace "Renumber Start 10": vuelve la numeración original con decimales
    CHECK(near(rig.cuelist.cues()[0].number, 1.0f) && near(rig.cuelist.cues()[3].number, 3.1f));
}

void test_update_preset_references() {
    Rig rig;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    run("Fixture 101 Red At 100");
    run("Record Preset 1 Rojo");
    run("Clear");
    run("Clear");
    run("Fixture 101 Preset 1");
    run("Record Cue 1");
    run("Clear");
    run("Clear");
    CHECK(rig.cuelist.find(1)->values.at(101).at(AttributeType::Red).is_referenced);
    // Update Preset fusiona el programador; el cue lo resuelve en vivo.
    run("Fixture 101 Red At 40");
    run("Fixture 101 Green At 20");
    CHECK(run("Update Preset 1").find("actualizado") != std::string::npos);
    CHECK(near(*rig.presets.get(1)->value(101, AttributeType::Red), 0.4f) && rig.presets.get(1)->value(101, AttributeType::Green));
    const auto state = rig.cuelist.get_tracked_state(1, rig.presets);
    CHECK(near(state.at(attribute_key(101, AttributeType::Red)), 0.4f));
    CHECK(run("Update Preset 9").find("Error") == 0);
}

void test_select_exec_and_masters() {
    Rig rig;
    static UniverseBuffer buffer;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, &pool};
    auto run = [&](const char* line) {
        const auto r = parse_command(line);
        if (!r.ok) std::fprintf(stderr, "  '%s': %s\n", line, r.error.c_str());
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    // Select Exec 5: Record Cue y Go actúan sobre el ejecutor 5, no sobre el principal.
    CHECK(run("Select Exec 5").find("seleccionado") != std::string::npos);
    run("Fixture 1 At 100");
    run("Record Cue 1 Fade 2");
    run("Clear");
    run("Clear");
    CHECK(rig.cuelist.cues().empty() && pool.cuelist(5)->cues().size() == 1);
    run("Go");
    CHECK(pool.running(5) && !pool.running(1));
    pool.update(10.0f, buffer);
    CHECK(buffer.get_channel(0, 0) == 255);
    // Record Exec directo con número de cue.
    run("Fixture 1 At 30");
    CHECK(run("Record Exec 6 Cue 2.5").find("Cue 2.5") != std::string::npos);
    run("Clear");
    run("Clear");

    // Grand Master y Blackout escalan la intensidad final (también el RGB de aparatos sin dimmer).
    run("GrandMaster At 50");
    const auto rgb = std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "RGB", 3,
        {{.attribute = AttributeType::Red, .offset = 0}, {.attribute = AttributeType::Green, .offset = 1},
         {.attribute = AttributeType::Blue, .offset = 2}}});
    CHECK(rig.patch.patch_fixture(2, "RGB", rgb, 0, 1)); // sin dimmer: el GM escala su color
    rig.patch.get_fixture(2)->set_attribute(AttributeType::Red, 1.0f);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 128 && buffer.get_channel(0, 1) == 128);
    CHECK(run("Blackout").find("On") != std::string::npos);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, 0) == 0 && buffer.get_channel(0, 1) == 0);
    run("Blackout Off");
    run("GrandMaster At Full");

    // Exec Time: el ejecutor 5 sigue el tiempo maestro (1 s) en lugar de su fade de 2 s.
    pool.off(5);
    pool.update(0.025f, buffer);
    pool.set_uses_exec_time(5, true);
    run("ExecTime 1");
    run("Go");
    pool.update(0.5f, buffer);
    CHECK(near(*pool.playback(5)->output_value(1, AttributeType::Dimmer), 0.5f));
    run("ExecTime Off");

    // Program Time: el valor del programador hace crossfade en 2 s desde la salida actual.
    pool.off(5);
    pool.update(0.025f, buffer);
    run("ProgramTime 2");
    run("Fixture 1 At 100");
    pool.update(0.0f, buffer);
    CHECK(buffer.get_channel(0, 0) == 0);
    pool.update(1.0f, buffer);
    CHECK(std::abs(buffer.get_channel(0, 0) - 128) <= 1);
    pool.update(1.0f, buffer);
    CHECK(buffer.get_channel(0, 0) == 255);
    CHECK(!parse_command("ProgramTime -1").ok && parse_command("ExecTime Off").ok);

    // Botones: Toggle / Flash / Temp.
    run("Clear");
    run("Clear");
    pool.set_button_mode(6, ButtonMode::Toggle);
    pool.press_button(6, true);
    pool.press_button(6, false);
    CHECK(pool.running(6));
    pool.press_button(6, true);
    CHECK(!pool.running(6));
    pool.set_button_mode(6, ButtonMode::Temp);
    pool.set_level(6, 0.5f);
    pool.press_button(6, true);
    CHECK(pool.running(6) && !pool.flash(6));
    pool.press_button(6, false);
    CHECK(!pool.running(6));
    pool.set_button_mode(6, ButtonMode::Flash);
    pool.press_button(6, true);
    CHECK(pool.running(6) && pool.flash(6));
    pool.press_button(6, false);
    CHECK(!pool.running(6));
    CHECK(button_mode_from_name("Temp") == ButtonMode::Temp);
}

} // namespace

void test_renumber_range() {
    Rig rig;
    for (const float n : {1.0f, 2.0f, 3.0f, 4.0f, 10.0f}) {
        rig.set(1, AttributeType::Dimmer, n / 20.0f);
        const Cue* c = rig.cuelist.record_cue(n, rig.prog, 1.0f + n, 2.0f, 0.5f, false);
        CHECK(c != nullptr);
    }
    CHECK(rig.cuelist.set_cue_name(3.0f, "Tres") && rig.cuelist.set_cue_trigger(3.0f, TriggerType::Follow));
    const auto before = rig.cuelist.cues()[2]; // Cue 3

    // Paso entero: 2..3 -> 20, 30 (sin chocar con 1, 4 y 10) y reordena tras el 10.
    std::vector<std::pair<float, float>> mapping;
    CHECK(rig.cuelist.renumber_cues(2.0f, 3.0f, 20.0f, 10.0f, &mapping));
    CHECK(mapping.size() == 2 && near(mapping[1].first, 3.0f) && near(mapping[1].second, 30.0f));
    auto cues = rig.cuelist.cues();
    CHECK(cues.size() == 5 && near(cues[0].number, 1.0f) && near(cues[1].number, 4.0f) && near(cues[2].number, 10.0f) &&
          near(cues[3].number, 20.0f) && near(cues[4].number, 30.0f));
    const Cue& moved = cues[4];
    CHECK(moved.name == "Tres" && moved.trigger_type == TriggerType::Follow && near(moved.fade_in, before.fade_in) &&
          near(moved.fade_out, before.fade_out) && near(moved.delay, before.delay) &&
          moved.value_count() == before.value_count() && near(moved.values.at(1).at(AttributeType::Dimmer).raw_value, 0.15f));

    // Paso decimal sin error acumulado: 20..30 -> 5.1, 5.2.
    CHECK(rig.cuelist.renumber_cues(20.0f, 30.0f, 5.1f, 0.1f));
    cues = rig.cuelist.cues();
    CHECK(near(cues[2].number, 5.1f) && near(cues[3].number, 5.2f) && near(cues[4].number, 10.0f));

    // Colisión con un cue fuera del rango, rango vacío y parámetros inválidos: nada cambia.
    const uint64_t revision = rig.cuelist.revision();
    CHECK(!rig.cuelist.renumber_cues(1.0f, 1.0f, 4.0f, 1.0f));
    CHECK(!rig.cuelist.renumber_cues(5.1f, 5.2f, 10.0f, 1.0f));
    CHECK(!rig.cuelist.renumber_cues(50.0f, 60.0f, 1.0f, 1.0f));
    CHECK(!rig.cuelist.renumber_cues(1.0f, 4.0f, 1.0f, 0.0f) && !rig.cuelist.renumber_cues(4.0f, 1.0f, 1.0f, 1.0f));
    CHECK(rig.cuelist.revision() == revision && rig.cuelist.cues().size() == 5);

    // Desplazar el rango sobre sí mismo es válido (1..4 -> 2, 3, ...): sin colisión entre los movidos.
    CHECK(rig.cuelist.renumber_cues(1.0f, 4.0f, 2.0f, 1.0f));
    CHECK(near(rig.cuelist.cues()[0].number, 2.0f) && near(rig.cuelist.cues()[1].number, 3.0f));

    // CLI.
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    UndoStack undo;
    CommandContext ctx{rig.prog, &rig.patch, &rig.presets, &rig.cuelist, &rig.playback, &pool, nullptr, &undo};
    const auto run = [&](const char* line) {
        const auto r = parse_command(line);
        return r.ok ? execute_command(r.command, ctx) : "ERR " + r.error;
    };
    CHECK(run("Renumber Cue 2 Thru 3 At 100 Step 5 Please").find("2 cue(s)") != std::string::npos);
    CHECK(rig.cuelist.find(100.0f) && rig.cuelist.find(105.0f));
    CHECK(run("Renumber Cue 100 Thru 105 Step 1").find("2 cue(s)") != std::string::npos); // sin At: empieza en <desde>
    CHECK(rig.cuelist.find(100.0f) && rig.cuelist.find(101.0f));
    CHECK(run("Renumber Cue 100 Thru 101 At 10 Step 1").find("CLI Error: Renumber collision with existing Cue 10") != std::string::npos);
    CHECK(run("Renumber Cue 7 Thru 8 Step 1").find("Error") != std::string::npos);
    CHECK(run("Renumber Cue 5 Thru 1 Step 1").find("ERR") == 0);
    CHECK(run("Renumber Cue 1 Thru 2").find("ERR") != 0); // Step omitido = 1
    CHECK(run("Renumber Cue 1 Thru x Step 1").find("ERR") == 0);
    CHECK(run("Renumber Cue 1 Thru 5 Bogus").find("ERR") == 0);
}

// ---------------------------------------------------------------- Efectos en cues (tracking + STOMP)

// Cue 1 lanza un DimmerWave en el fixture 1, Cue 2 no dice nada (sigue corriendo), Cue 3 lo frena con STOMP.
void build_fx_cues(Rig& rig, UniverseBuffer& buffer) {
    rig.prog.select_fixture(1);
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    CHECK(rig.prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 1);
    const Cue* c1 = rig.cuelist.record_cue(1, rig.prog, 0, 0, 0, false);
    CHECK(c1 && c1->effects.size() == 1 && c1->effects[0].fixtures == std::vector<uint32_t>{1});
    CHECK(c1->stomps.empty());
    rig.prog.clear_effects();
    rig.prog.deselect_all();
    rig.prog.clear_values();

    rig.set(101, AttributeType::Dimmer, 0.3f);
    const Cue* c2 = rig.cuelist.record_cue(2, rig.prog, 0, 0, 0, false);
    CHECK(c2 && c2->effects.empty() && c2->stomps.empty());
    rig.prog.deselect_all();
    rig.prog.clear_values();

    // Para grabar el STOMP hay que tener el efecto en marcha: se reproduce hasta el Cue 2 y se frena en vivo.
    CHECK(rig.playback.goto_cue(2));
    for (int i = 0; i < 10; ++i) rig.playback.update(0.025f, buffer);
    rig.prog.select_fixture(1);
    CHECK(rig.prog.stomp_selected(FxStompScope::Dimmer) == 1);
    const Cue* c3 = rig.cuelist.record_cue(3, rig.prog, 0, 0, 0, false);
    CHECK(c3 && c3->effects.empty() && c3->stomps.size() == 1);
    CHECK((c3->stomps[0] == StompCommand{1, FxStompScope::Dimmer}));
    rig.prog.deselect_all();
    rig.prog.clear_values();
    rig.playback.stop();
    CHECK(!rig.prog.fx().active());
}

void test_cue_fx_tracking_and_stomp() {
    static UniverseBuffer buffer;
    Rig rig;
    build_fx_cues(rig, buffer);

    // Cue 1: el efecto arranca y modula el Dimmer.
    CHECK(rig.playback.goto_cue(1));
    for (int i = 0; i < 10; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
    CHECK(rig.prog.fx().effects().size() == 1);
    const uint32_t id = rig.prog.fx().effects()[0].id;
    CHECK(rig.prog.fx().effects()[0].cue_owner != 0);
    CHECK(rig.prog.fx().output(1, AttributeType::Dimmer) != nullptr);

    // Cue 2 (sin efectos): sigue el mismo efecto, sin reiniciarlo.
    CHECK(rig.playback.go());
    for (int i = 0; i < 10; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
    CHECK(rig.prog.fx().effects().size() == 1 && rig.prog.fx().effects()[0].id == id);
    CHECK(rig.prog.fx().effects()[0].cycle > 0.0f);

    // Cue 3 (STOMP): se detiene y el Dimmer queda en el valor estático del cue.
    CHECK(rig.playback.go());
    for (int i = 0; i < 10; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
    CHECK(!rig.prog.fx().active());
    CHECK(rig.prog.fx().output(1, AttributeType::Dimmer) == nullptr);
    CHECK(near(state_value(rig.cuelist.get_tracked_state(3, rig.presets), 1, AttributeType::Dimmer), 1.0f));
    CHECK(near(*rig.playback.output_value(1, AttributeType::Dimmer), 1.0f));

    // Salto directo al Cue 2 reconstruye el efecto acumulado; volver al Cue 3 lo frena otra vez.
    CHECK(rig.playback.goto_cue(2));
    CHECK(rig.prog.fx().effects().size() == 1);
    CHECK(rig.playback.goto_cue(3));
    CHECK(!rig.prog.fx().active());

    // Un efecto del programador sobrevive a la parada; el de la cuelist, no.
    CHECK(rig.playback.goto_cue(1));
    rig.prog.select_fixture(101);
    CHECK(rig.prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 1);
    CHECK(rig.prog.fx().effects().size() == 2);
    rig.playback.stop();
    CHECK(rig.prog.fx().effects().size() == 1 && rig.prog.fx().effects()[0].cue_owner == 0);
}

// Regresión: un programador con solo un efecto (sin valores) debe poder grabarse y reproducirse desde el cue.
void test_record_effect_only_cue() {
    static UniverseBuffer buffer;
    Rig rig;
    CommandContext ctx{rig.prog};
    ctx.patch = &rig.patch;
    ctx.cuelist = &rig.cuelist;
    ctx.presets = &rig.presets;
    ctx.playback = &rig.playback;
    const auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };

    rig.prog.select_fixture(1);
    CHECK(!rig.prog.has_recordable());
    CHECK(rig.prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 1);
    CHECK(!rig.prog.has_values() && rig.prog.has_recordable());
    CHECK(run("Record Cue 1").find("Error") == std::string::npos);
    const Cue* cue = rig.cuelist.find(1);
    CHECK(cue && cue->effects.size() == 1 && cue->effects[0].fixtures == std::vector<uint32_t>{1});

    // Sobrevive al guardado del show.
    const auto root = serialize_show(rig.patch, rig.presets, rig.cuelist);
    PatchManager patch2;
    PresetManager presets2;
    Cuelist list2;
    std::string error;
    CHECK(deserialize_show(root, patch2, presets2, list2, &error));
    CHECK(list2.find(1) && list2.find(1)->effects.size() == 1);

    // Limpiar el programador y disparar el cue: el efecto corre y modula el Dimmer.
    rig.prog.clear_effects();
    rig.prog.deselect_all();
    rig.prog.clear_values();
    CHECK(!rig.prog.fx().active() && !rig.prog.has_recordable());
    CHECK(rig.playback.go());
    for (int i = 0; i < 10; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
    CHECK(rig.prog.fx().effects().size() == 1 && rig.prog.fx().effects()[0].cue_owner != 0);
    CHECK(rig.prog.fx().output(1, AttributeType::Dimmer) != nullptr);
}

// Los efectos de un cue entran y salen según el progreso del fade (sin corte a cuchilla).
void test_cue_fx_fade_weights() {
    static UniverseBuffer buffer;
    Rig rig;
    rig.set(1, AttributeType::Dimmer, 0.5f);
    rig.record(1);
    rig.prog.select_fixture(1);
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.5f);
    CHECK(rig.prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 1);
    rig.cuelist.record_cue(2, rig.prog, 2.0f, 2.0f, 0, false);
    rig.prog.clear_effects();
    rig.prog.deselect_all();
    rig.prog.clear_values();

    const auto run = [&](int steps) {
        for (int i = 0; i < steps; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
    };
    CHECK(rig.playback.goto_cue(1));
    run(4);
    CHECK(!rig.prog.fx().active());

    // Cue 2 (fade 2 s): el efecto entra desde peso 0 y llega a 1.
    CHECK(rig.playback.go());
    CHECK(rig.prog.fx().effects().size() == 1 && near(rig.prog.fx().effects()[0].weight, 0.0f));
    run(40);
    const float mid = rig.prog.fx().effects()[0].weight;
    CHECK(mid > 0.3f && mid < 0.7f);
    run(45);
    CHECK(near(rig.prog.fx().effects()[0].weight, 1.0f) && rig.prog.fx().effects()[0].fade == 0);

    // Cue 3 con STOMP y fade 2 s: el efecto sigue modulando mientras se apaga.
    rig.prog.select_fixture(1);
    CHECK(rig.prog.stomp_selected(FxStompScope::Dimmer) == 1);
    CHECK(rig.prog.has_recordable());
    const Cue* c3 = rig.cuelist.record_cue(3, rig.prog, 2.0f, 2.0f, 0, false);
    CHECK(c3 && c3->stomps.size() == 1);
    rig.prog.deselect_all();
    rig.prog.clear_values();
    CHECK(rig.playback.goto_cue(2));
    run(4);
    CHECK(rig.prog.fx().active());
    CHECK(rig.playback.go());
    run(40);
    CHECK(rig.prog.fx().effects().size() == 1 && rig.prog.fx().effects()[0].fade < 0);
    const float leaving = rig.prog.fx().effects()[0].weight;
    CHECK(leaving > 0.3f && leaving < 0.7f);
    run(45);
    CHECK(!rig.prog.fx().active());
}

// Cue 1 corre un FX; quitarlo en el programador (Parar FX / Quitar) y grabar el Cue 2 debe frenarlo al avanzar.
void test_cue_fx_removed_in_programmer_stops_on_go() {
    static UniverseBuffer buffer;
    for (const bool by_id : {false, true}) {
        Rig rig;
        rig.prog.select_fixture(1);
        rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
        CHECK(rig.prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 1);
        rig.cuelist.record_cue(1, rig.prog, 0, 0, 0, false);
        rig.prog.clear_effects();
        rig.prog.deselect_all();
        rig.prog.clear_values();

        CHECK(rig.playback.goto_cue(1));
        for (int i = 0; i < 10; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
        CHECK(rig.prog.fx().effects().size() == 1 && rig.prog.fx().effects()[0].cue_owner != 0);

        if (by_id) {
            CHECK(rig.prog.remove_effect(rig.prog.fx().effects()[0].id));
        } else {
            rig.prog.clear_effects();
        }
        CHECK(!rig.prog.fx().active() && rig.prog.has_recordable());
        rig.prog.select_fixture(1);
        const Cue* c2 = rig.cuelist.record_cue(2, rig.prog, 0, 0, 0, false);
        CHECK(c2 && c2->effects.empty() && c2->stomps.size() == 1);
        rig.prog.deselect_all();
        rig.prog.clear_values();

        CHECK(rig.playback.goto_cue(1));
        CHECK(rig.prog.fx().active());
        CHECK(rig.playback.go());
        for (int i = 0; i < 10; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
        CHECK(!rig.prog.fx().active());
        CHECK(rig.prog.fx().output(1, AttributeType::Dimmer) == nullptr);
    }
}

// STOMP + valor explícito sobre el mismo atributo: el cue guarda el valor y también la orden de frenar.
void test_stomp_with_explicit_value() {
    static UniverseBuffer buffer;
    Rig rig;
    build_fx_cues(rig, buffer);
    CHECK(rig.playback.goto_cue(1));
    for (int i = 0; i < 10; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
    rig.prog.select_fixture(1);
    CHECK(rig.prog.stomp_selected(FxStompScope::Dimmer) == 1);
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.5f);
    const Cue* cue = rig.cuelist.record_cue(7, rig.prog, 0, 0, 0, false);
    CHECK(cue && cue->stomps.size() == 1 && near(cue->values.at(1).at(AttributeType::Dimmer).raw_value, 0.5f));
    rig.prog.deselect_all();
    rig.prog.clear_values();
    CHECK(rig.playback.goto_cue(1));
    CHECK(rig.prog.fx().active());
    CHECK(rig.playback.goto_cue(7));
    for (int i = 0; i < 5; ++i) { rig.prog.advance(0.025f); rig.playback.update(0.025f, buffer); }
    CHECK(!rig.prog.fx().active());
}

void test_cue_fx_replace_and_record_skips_playback() {
    static UniverseBuffer buffer;
    Rig rig;
    build_fx_cues(rig, buffer);

    // Cue 2.5 con un efecto nuevo sobre el mismo atributo: reemplaza al que venía por tracking.
    rig.prog.select_fixture(1);
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.8f);
    CHECK(rig.prog.apply_fx_preset_to_selected(FxPreset::DimmerPulse) == 1);
    rig.cuelist.record_cue(2.5f, rig.prog, 0, 0, 0, false);
    rig.prog.clear_effects();
    rig.prog.deselect_all();
    rig.prog.clear_values();

    CHECK(rig.playback.goto_cue(2));
    CHECK(rig.prog.fx().effects().size() == 1 && rig.prog.fx().effects()[0].preset == FxPreset::DimmerWave);
    CHECK(rig.playback.go());
    CHECK(rig.prog.fx().effects().size() == 1 && rig.prog.fx().effects()[0].preset == FxPreset::DimmerPulse);

    // Grabar con un efecto de cue corriendo no lo copia al cue nuevo.
    rig.prog.select_fixture(1);
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.5f);
    const Cue* c = rig.cuelist.record_cue(4, rig.prog, 0, 0, 0, false);
    CHECK(c && c->effects.empty() && c->stomps.empty());
}

void test_cue_fx_showfile_roundtrip() {
    static UniverseBuffer buffer;
    Rig rig;
    build_fx_cues(rig, buffer);

    const cuedmx::core::json::Value root = serialize_show(rig.patch, rig.presets, rig.cuelist);
    PatchManager patch2;
    PresetManager presets2;
    Cuelist list2;
    std::string error;
    CHECK(deserialize_show(root, patch2, presets2, list2, &error));
    if (!error.empty()) std::fprintf(stderr, "%s\n", error.c_str());
    const Cue* c1 = list2.find(1);
    const Cue* c2 = list2.find(2);
    const Cue* c3 = list2.find(3);
    CHECK(c1 && c2 && c3);
    if (!c1 || !c2 || !c3) return;
    CHECK(c1->effects.size() == 1 && c1->effects[0].preset == FxPreset::DimmerWave);
    CHECK(c1->effects[0].fixtures == std::vector<uint32_t>{1});
    CHECK(c1->effects[0].component_count == 1 && c1->effects[0].components[0].attribute == AttributeType::Dimmer);
    CHECK(c2->effects.empty() && c2->stomps.empty());
    CHECK(c3->effects.empty() && c3->stomps.size() == 1);
    CHECK((c3->stomps[0] == StompCommand{1, FxStompScope::Dimmer}));
    // Re-serializar da el mismo documento.
    CHECK(serialize_show(patch2, presets2, list2).dump() == root.dump());
}

// ---------------------------------------------------------------- Mezcla de Dimmer entre ejecutores

Cue dimmer_cue(std::initializer_list<std::pair<uint32_t, float>> levels) {
    Cue cue;
    cue.number = 1;
    for (const auto& [fixture, level] : levels) cue.values[fixture][AttributeType::Dimmer] = CueChannelValue{level, false, 0};
    return cue;
}

constexpr int kDimmer1 = 0, kDimmer101 = 12; // canales del Dimmer de los fixtures 1 y 101 en el Rig

void test_executor_htp_blend() {
    static UniverseBuffer buffer;
    Rig rig;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CHECK(rig.cuelist.insert_cue(dimmer_cue({{1, 0.8f}})));
    CHECK(pool.cuelist(2)->insert_cue(dimmer_cue({{1, 0.4f}, {101, 1.0f}})));
    CHECK(pool.dimmer_mix_mode(2) == DimmerMixMode::HTP && !pool.auto_off_on_overwritten(2));
    CHECK(pool.go(1) && pool.go(2));
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, kDimmer1) == 204);   // 80 % del Exec 1: el 40 % del Exec 2 no lo apaga
    CHECK(buffer.get_channel(0, kDimmer101) == 255); // la otra luz sube con el Exec 2
}

void test_executor_ltp_override() {
    static UniverseBuffer buffer;
    Rig rig;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CHECK(rig.cuelist.insert_cue(dimmer_cue({{1, 0.8f}})));
    CHECK(pool.cuelist(2)->insert_cue(dimmer_cue({{1, 0.3f}})));
    pool.set_dimmer_mix_mode(2, DimmerMixMode::LTP_Override);
    CHECK(pool.go(1));
    pool.update(0.025f, buffer);
    CHECK(pool.go(2));
    pool.update(0.025f, buffer);
    CHECK(std::abs(static_cast<int>(buffer.get_channel(0, kDimmer1)) - 77) <= 1); // 30 %: pisa al 80 %
    // El Exec 1 no se detuvo (sin auto-off): al apagar el Exec 2 vuelve el 80 %.
    pool.off(2);
    pool.update(0.025f, buffer);
    CHECK(buffer.get_channel(0, kDimmer1) == 204);
}

void test_executor_auto_off() {
    static UniverseBuffer buffer;
    Rig rig;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CHECK(rig.cuelist.insert_cue(dimmer_cue({{1, 0.8f}})));
    CHECK(pool.cuelist(2)->insert_cue(dimmer_cue({{1, 0.3f}, {101, 0.5f}})));
    CHECK(pool.cuelist(3)->insert_cue(dimmer_cue({{101, 0.5f}})));
    pool.set_auto_off_on_overwritten(1, true);
    pool.set_dimmer_mix_mode(2, DimmerMixMode::LTP_Override);
    CHECK(pool.go(1));
    pool.update(0.025f, buffer);
    CHECK(pool.go(2));
    pool.update(0.025f, buffer);
    CHECK(pool.running(1)); // el fade de apagado está en curso
    pool.update(0.6f, buffer);
    CHECK(pool.running(1));
    pool.update(0.6f, buffer);
    CHECK(!pool.running(1) && pool.running(2)); // pisado por completo: liberado
    // Un ejecutor en HTP, o que no cubre todas las luminarias, no dispara el auto-off.
    pool.set_auto_off_on_overwritten(3, true);
    pool.set_dimmer_mix_mode(2, DimmerMixMode::LTP_Override);
    CHECK(pool.go(3));
    pool.update(0.025f, buffer);
    CHECK(pool.go(1));
    pool.update(0.025f, buffer); // Exec 1 (HTP) no pisa
    pool.update(2.0f, buffer);
    CHECK(pool.running(3) && pool.running(1));
}

void test_executor_mix_options_json() {
    Rig rig;
    ExecutorPool pool(rig.cuelist, rig.playback, rig.presets, rig.patch, rig.prog);
    CHECK(pool.cuelist(2)->insert_cue(dimmer_cue({{1, 0.3f}})));
    pool.set_dimmer_mix_mode(2, DimmerMixMode::LTP_Override);
    pool.set_auto_off_on_overwritten(2, true);
    const cuedmx::core::json::Value root = serialize_show(rig.patch, rig.presets, rig.cuelist, ShowExtras{&pool});
    const std::string text = root.dump();
    CHECK(text.find("\"dimmer_mix_mode\":\"LTP_Override\"") != std::string::npos);
    CHECK(text.find("\"auto_off_on_overwritten\":true") != std::string::npos);

    Rig rig2;
    ExecutorPool pool2(rig2.cuelist, rig2.playback, rig2.presets, rig2.patch, rig2.prog);
    std::string error;
    CHECK(deserialize_show(root, rig2.patch, rig2.presets, rig2.cuelist, &error, ShowExtras{&pool2}));
    CHECK(pool2.dimmer_mix_mode(2) == DimmerMixMode::LTP_Override && pool2.auto_off_on_overwritten(2));
    CHECK(pool2.dimmer_mix_mode(3) == DimmerMixMode::HTP && !pool2.auto_off_on_overwritten(3));
    CHECK(dimmer_mix_mode_from_name("HTP") == DimmerMixMode::HTP && !dimmer_mix_mode_from_name("x"));
    pool2.reset();
    CHECK(pool2.dimmer_mix_mode(2) == DimmerMixMode::HTP && !pool2.auto_off_on_overwritten(2));
}

void test_format_duration() {
    using cuedmx::core::format_duration;
    CHECK(format_duration(0) == "00:00" && format_duration(300) == "05:00" && format_duration(59.9) == "00:59");
    CHECK(format_duration(3599) == "59:59" && format_duration(3600) == "01:00:00" && format_duration(5025) == "01:23:45");
    CHECK(format_duration(86399) == "23:59:59" && format_duration(86400) == "1d 00:00:00" && format_duration(93330) == "1d 01:55:30");
    CHECK(format_duration(-4) == "00:00" && format_duration(std::nan("")) == "00:00");
}

int main() {
    test_format_duration();
    test_renumber_range();
    test_tracking();
    test_cue_only();
    test_playback_tracking_on();
    test_playback_cue_only();
    test_playback_tracking_toggle_live();
    test_tracking_flag_showfile_roundtrip();
    test_referenced_presets();
    test_crossfade();
    test_manual_crossfade();
    test_move_in_black();
    test_go_loop();
    test_mib_per_cue();
    test_programmer_over_playback();
    test_cli();
    test_triggers();
    test_update_command();
    test_store_edit_delete_blind();
    test_align();
    test_oops();
    test_executors();
    test_pool_pager();
    test_button_executors();
    test_preset_meta_and_groups();
    test_delete_exec();
    test_decimal_and_renumber();
    test_update_preset_references();
    test_select_exec_and_masters();
    test_executor_htp_blend();
    test_executor_ltp_override();
    test_executor_auto_off();
    test_executor_mix_options_json();
    test_cue_fx_tracking_and_stomp();
    test_record_effect_only_cue();
    test_cue_fx_fade_weights();
    test_stomp_with_explicit_value();
    test_cue_fx_removed_in_programmer_stops_on_go();
    test_cue_fx_replace_and_record_skips_playback();
    test_cue_fx_showfile_roundtrip();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_cuelist: OK");
    return EXIT_SUCCESS;
}
