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


#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/io/midi_input.hpp"
#include "cuedmx/io/midi_mapping.hpp"

using namespace cuedmx;
using namespace cuedmx::io;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

// Consola mínima: un dimmer y dos cues en la cuelist principal.
struct Rig {
    core::PatchManager patch;
    core::Programmer prog{patch};
    core::PresetManager presets;
    core::Cuelist cuelist;
    core::PlaybackEngine playback{cuelist, presets, patch, prog};
    core::ExecutorPool pool{cuelist, playback, presets, patch, prog};

    Rig() {
        patch.patch_fixture(1, "Dimmer", std::make_shared<const core::FixtureProfile>(core::FixtureProfile{
                                  "Generic", "Dimmer", 1, {{.attribute = core::AttributeType::Dimmer, .offset = 0}}}), 0, 0);
        prog.select_fixture(1);
        prog.set_attribute_for_selected(core::AttributeType::Dimmer, 0.5f);
        cuelist.record_cue(1.0f, prog, 0.0f, 0.0f, 0.0f, false);
        prog.set_attribute_for_selected(core::AttributeType::Dimmer, 1.0f);
        cuelist.record_cue(2.0f, prog, 0.0f, 0.0f, 0.0f, false);
    }
};

MidiMessage cc(uint8_t channel, uint8_t number, uint16_t value) { return {MidiType::ControlChange, channel, number, value}; }
MidiMessage note_on(uint8_t channel, uint8_t number) { return {MidiType::NoteOn, channel, number, 100}; }
MidiMessage note_off(uint8_t channel, uint8_t number) { return {MidiType::NoteOff, channel, number, 0}; }

void test_parse_and_queue() {
    MidiMessage m;
    CHECK(parse_midi_message(0x93, 60, 100, m) && m.type == MidiType::NoteOn && m.channel == 4 && m.number == 60 && m.value == 100);
    CHECK(parse_midi_message(0x90, 60, 0, m) && m.type == MidiType::NoteOff); // velocidad 0 = Note Off
    CHECK(parse_midi_message(0x81, 61, 5, m) && m.type == MidiType::NoteOff && m.channel == 2);
    CHECK(parse_midi_message(0xB0, 7, 127, m) && m.type == MidiType::ControlChange && m.number == 7 && near(m.normalized(), 1.0f));
    CHECK(parse_midi_message(0xE5, 0x00, 0x40, m) && m.type == MidiType::PitchBend && m.value == 8192 && m.channel == 6);
    CHECK(parse_midi_message(0xEF, 0x7F, 0x7F, m) && m.value == 16383 && near(m.normalized(), 1.0f));
    CHECK(!parse_midi_message(0xC0, 1, 0, m) && !parse_midi_message(0xF8, 0, 0, m) && !parse_midi_message(0x40, 0, 0, m));

    MidiQueue queue;
    MidiMessage out;
    CHECK(!queue.pop(out));
    for (uint8_t i = 0; i < 5; ++i) CHECK(queue.push(cc(1, i, i)));
    for (uint8_t i = 0; i < 5; ++i) CHECK(queue.pop(out) && out.number == i);
    CHECK(!queue.pop(out));
    std::size_t accepted = 0;
    for (std::size_t i = 0; i < MidiQueue::kCapacity + 10; ++i) accepted += queue.push(cc(1, 0, 0)) ? 1 : 0;
    CHECK(accepted == MidiQueue::kCapacity - 1 && queue.dropped() == 11);

    // Sin hardware: enumerar es seguro y abrir un puerto inexistente falla con mensaje.
    (void)MidiInput::get_input_devices();
    MidiInput input;
    std::string error;
    CHECK(!input.open("no-existe", &error) && !error.empty() && !input.is_open());
}

void test_faders_and_masters() {
    Rig rig;
    MidiMapper map;
    map.set_binding({MidiTarget::GrandMaster, 1, MidiSource::ControlChange, 1, 7});
    map.set_binding({MidiTarget::ExecFader, 3, MidiSource::ControlChange, 0, 20}); // cualquier canal
    map.set_binding({MidiTarget::ExecFader, 4, MidiSource::PitchBend, 2, 0});

    CHECK(map.dispatch(cc(1, 7, 64), rig.pool) && near(rig.pool.grand_master(), 64.0f / 127.0f));
    CHECK(map.dispatch(cc(1, 7, 127), rig.pool) && near(rig.pool.grand_master(), 1.0f));
    CHECK(map.dispatch(cc(1, 7, 0), rig.pool) && near(rig.pool.grand_master(), 0.0f));
    CHECK(!map.dispatch(cc(2, 7, 127), rig.pool) && near(rig.pool.grand_master(), 0.0f)); // otro canal
    CHECK(map.dispatch(cc(9, 20, 127), rig.pool) && near(rig.pool.level(3), 1.0f));
    CHECK(map.dispatch(cc(5, 20, 0), rig.pool) && near(rig.pool.level(3), 0.0f));
    CHECK(map.dispatch({MidiType::PitchBend, 2, 0, 16383}, rig.pool) && near(rig.pool.level(4), 1.0f));
    CHECK(map.dispatch({MidiType::PitchBend, 2, 0, 0}, rig.pool) && near(rig.pool.level(4), 0.0f));
    CHECK(!map.dispatch(note_on(1, 7), rig.pool)); // una nota no mueve un fader
    CHECK(map.message_count() == 9 && map.last_message() && map.last_message()->type == MidiType::NoteOn);
}

void test_buttons() {
    Rig rig;
    MidiMapper map;
    map.set_binding({MidiTarget::Blackout, 1, MidiSource::Note, 1, 36});
    map.set_binding({MidiTarget::ExecFlash, 2, MidiSource::Note, 1, 40});
    map.set_binding({MidiTarget::CueGo, 1, MidiSource::Note, 1, 50});
    map.set_binding({MidiTarget::CuePause, 1, MidiSource::Note, 1, 51});
    map.set_binding({MidiTarget::CueBack, 1, MidiSource::Note, 1, 52});
    map.set_binding({MidiTarget::ExecGo, 5, MidiSource::ControlChange, 1, 60});

    // Blackout: Note On alterna; Note Off no cambia nada.
    CHECK(!rig.pool.blackout());
    CHECK(map.dispatch(note_on(1, 36), rig.pool) && rig.pool.blackout());
    CHECK(!map.dispatch(note_off(1, 36), rig.pool) && rig.pool.blackout());
    CHECK(map.dispatch(note_on(1, 36), rig.pool) && !rig.pool.blackout());

    // Flash: mientras la nota está pulsada.
    CHECK(map.dispatch(note_on(1, 40), rig.pool) && rig.pool.flash(2));
    CHECK(map.dispatch(note_off(1, 40), rig.pool) && !rig.pool.flash(2));

    // Cuelist principal: Go, Go, Back, Pausa.
    CHECK(map.dispatch(note_on(1, 50), rig.pool) && near(rig.playback.current_cue().value_or(-1), 1.0f));
    CHECK(map.dispatch(note_on(1, 50), rig.pool) && near(rig.playback.current_cue().value_or(-1), 2.0f));
    CHECK(map.dispatch(note_on(1, 52), rig.pool) && near(rig.playback.current_cue().value_or(-1), 1.0f));
    CHECK(rig.playback.state() == core::TransportState::Playing);
    CHECK(map.dispatch(note_on(1, 51), rig.pool)); // Pausa: el binding actúa (el cue 1 ya terminó su fade)
    CHECK(!map.dispatch(note_off(1, 50), rig.pool)); // soltar Go no hace nada

    // Un CC como botón actúa solo en el flanco de subida.
    CHECK(map.dispatch(cc(1, 60, 127), rig.pool));
    CHECK(!map.dispatch(cc(1, 60, 127), rig.pool)); // sigue pulsado: sin flanco
    CHECK(!map.dispatch(cc(1, 60, 0), rig.pool));   // soltar: sin acción
    CHECK(map.dispatch(cc(1, 60, 100), rig.pool));  // nuevo flanco de subida
}

void test_learn() {
    Rig rig;
    MidiMapper map;
    const uint64_t rev0 = map.revision();

    map.start_learn(MidiTarget::GrandMaster);
    CHECK(map.learning() && map.learning()->target == MidiTarget::GrandMaster);
    CHECK(!map.dispatch(note_on(1, 10), rig.pool)); // una nota no sirve para un fader: sigue esperando
    CHECK(map.learning() && map.bindings().empty());
    CHECK(map.dispatch(cc(3, 14, 90), rig.pool));
    CHECK(!map.learning() && map.bindings().size() == 1 && map.revision() > rev0);
    CHECK(map.bindings()[0].source == MidiSource::ControlChange && map.bindings()[0].channel == 3 && map.bindings()[0].number == 14);
    CHECK(near(rig.pool.grand_master(), 1.0f)); // aprender no mueve el control
    CHECK(map.dispatch(cc(3, 14, 0), rig.pool) && near(rig.pool.grand_master(), 0.0f));

    map.start_learn(MidiTarget::ExecGo, 7);
    CHECK(!map.dispatch(note_off(1, 5), rig.pool));
    CHECK(map.dispatch(note_on(2, 5), rig.pool));
    const auto bindings = map.bindings();
    CHECK(bindings.size() == 2 && bindings[1].target == MidiTarget::ExecGo && bindings[1].exec == 7 &&
          bindings[1].source == MidiSource::Note && bindings[1].channel == 2 && bindings[1].number == 5);

    // Volver a aprender el mismo destino reemplaza la asignación; cancelar no cambia nada.
    map.start_learn(MidiTarget::GrandMaster);
    CHECK(map.dispatch({MidiType::PitchBend, 1, 0, 100}, rig.pool));
    CHECK(map.bindings().size() == 2 && map.bindings()[0].source == MidiSource::PitchBend);
    map.start_learn(MidiTarget::Blackout);
    map.cancel_learn();
    CHECK(!map.learning() && map.bindings().size() == 2);

    map.remove_binding(MidiTarget::ExecGo, 7);
    CHECK(map.bindings().size() == 1);
    map.remove_binding(MidiTarget::GrandMaster, 1);
    CHECK(map.bindings().empty());
}

void test_pending_and_json() {
    Rig rig;
    MidiMapper map;
    map.set_binding({MidiTarget::GrandMaster, 1, MidiSource::ControlChange, 1, 7});
    MidiQueue queue;
    queue.push(cc(1, 7, 127));
    queue.push(cc(1, 7, 0));
    queue.push(cc(1, 7, 127));
    CHECK(map.dispatch_pending(queue, rig.pool) == 3 && near(rig.pool.grand_master(), 1.0f));
    CHECK(map.dispatch_pending(queue, rig.pool) == 0);

    // JSON: ida y vuelta; las entradas inválidas se ignoran.
    const std::vector<MidiBinding> original{
        {MidiTarget::GrandMaster, 1, MidiSource::ControlChange, 1, 7},
        {MidiTarget::ExecFader, 12, MidiSource::PitchBend, 0, 0},
        {MidiTarget::ExecFlash, 3, MidiSource::Note, 16, 127},
        {MidiTarget::CueBack, 1, MidiSource::Note, 2, 3},
    };
    const auto json = midi_bindings_to_json(original);
    std::vector<MidiBinding> loaded;
    CHECK(midi_bindings_from_json(json, loaded) && loaded == original);

    const auto parsed = core::json::parse(
        R"([{"target":"nope","source":"cc","channel":1,"number":1},
            {"target":"exec_go","exec":10000,"source":"note","channel":1,"number":1},
            {"target":"grand_master","source":"note","channel":1,"number":1},
            {"target":"blackout","source":"note","channel":1,"number":200},
            {"target":"blackout","source":"note","channel":1,"number":36}])");
    CHECK(parsed && midi_bindings_from_json(*parsed, loaded) && loaded.size() == 1 && loaded[0].number == 36);
    CHECK(!midi_bindings_from_json(core::json::Value::object(), loaded));
    CHECK(describe_midi_source(original[0]) == "Canal 1 · CC 7" && describe_midi_source({.channel = 0, .number = 5}) == "Cualquier canal · CC 5");
}

} // namespace

// Off de transporte, botón ejecutor completo, páginas (96 ejecutores) y feedback MIDI Out.
void test_off_page_and_feedback() {
    Rig rig;
    MidiMapper map;
    core::Cuelist copy = rig.cuelist;
    rig.pool.assign(40, std::move(copy), "Exec 40", 1.0f);

    // Off del principal (cue_off) y del ejecutor.
    map.set_binding({MidiTarget::CueGo, 1, MidiSource::Note, 1, 10});
    map.set_binding({MidiTarget::CueOff, 1, MidiSource::Note, 1, 11});
    map.dispatch(note_on(1, 10), rig.pool);
    CHECK(rig.pool.running(1));
    map.dispatch(note_on(1, 11), rig.pool);
    CHECK(!rig.pool.running(1));

    // Botón ejecutor completo en modo Go sobre una página: exec 40 = botón físico 8 de la página 5 (8 por página).
    CHECK(midi_target_name(MidiTarget::ExecButton) == "exec_button" && midi_target_from_name("cue_off") == MidiTarget::CueOff);
    CHECK(midi_target_uses_exec(MidiTarget::ExecButton) && midi_target_uses_exec(MidiTarget::ExecOff) && !midi_target_uses_exec(MidiTarget::CueOff));
    rig.pool.set_button_mode(40, core::ButtonMode::Go);
    map.set_binding({MidiTarget::ExecButton, 8, MidiSource::Note, 1, 20});
    map.set_binding({MidiTarget::ExecFader, 8, MidiSource::ControlChange, 1, 8});
    map.set_binding({MidiTarget::ExecOff, 8, MidiSource::Note, 1, 21});
    map.set_exec_offset(32); // página 5 de 8
    CHECK(map.exec_offset() == 32);
    map.dispatch(cc(1, 8, 127), rig.pool);
    CHECK(near(rig.pool.level(40), 1.0f) && near(rig.pool.level(8), 1.0f));
    map.dispatch(cc(1, 8, 64), rig.pool);
    CHECK(near(rig.pool.level(40), 64.0f / 127.0f));
    map.dispatch(note_on(1, 20), rig.pool);
    CHECK(rig.pool.running(40) && !rig.pool.running(8));
    // Fuera de rango (página que excede los 96): se ignora sin romper.
    map.set_exec_offset(95);
    map.dispatch(cc(1, 8, 10), rig.pool);
    map.set_exec_offset(32);

    // Feedback: LEDs (nota) y fader motorizado (CC) reflejan el estado; solo se envían los cambios.
    MidiFeedback fb;
    auto messages = fb.collect(map.bindings(), map.exec_offset(), rig.pool);
    const auto find = [&](const std::vector<MidiMessage>& v, MidiType type, uint8_t number) -> const MidiMessage* {
        for (const auto& m : v) {
            if (m.type == type && m.number == number) return &m;
        }
        return nullptr;
    };
    CHECK(find(messages, MidiType::NoteOn, 20) != nullptr);            // exec 40 corre: LED encendido
    CHECK(find(messages, MidiType::NoteOn, 21) != nullptr); // el LED de Off sigue el estado de marcha del ejecutor 40
    const MidiMessage* fader = find(messages, MidiType::ControlChange, 8);
    CHECK(fader && fader->value == 64 && fader->channel == 1);
    CHECK(fb.collect(map.bindings(), map.exec_offset(), rig.pool).empty()); // sin cambios: nada que enviar

    // Pausa: el LED baja a brillo medio (velocidad 64); detenido, a 0. Ejecutor 41 con un fundido largo.
    core::Cuelist slow;
    slow.record_cue(1.0f, rig.prog, 5.0f, 5.0f, 0.0f, false);
    rig.pool.assign(41, std::move(slow), "Exec 41", 1.0f);
    rig.pool.set_button_mode(41, core::ButtonMode::Go);
    map.set_binding({MidiTarget::ExecButton, 9, MidiSource::Note, 1, 30});
    map.dispatch(note_on(1, 30), rig.pool);
    messages = fb.collect(map.bindings(), map.exec_offset(), rig.pool);
    CHECK(find(messages, MidiType::NoteOn, 30) && find(messages, MidiType::NoteOn, 30)->value == 127);
    CHECK(rig.pool.playback(41)->pause());
    messages = fb.collect(map.bindings(), map.exec_offset(), rig.pool);
    CHECK(find(messages, MidiType::NoteOn, 30) && find(messages, MidiType::NoteOn, 30)->value == 64);
    rig.pool.off(41);
    messages = fb.collect(map.bindings(), map.exec_offset(), rig.pool);
    CHECK(find(messages, MidiType::NoteOff, 30) != nullptr);

    rig.pool.set_level(40, 0.25f);
    rig.pool.off(40);
    messages = fb.collect(map.bindings(), map.exec_offset(), rig.pool);
    CHECK(messages.size() >= 2 && find(messages, MidiType::NoteOff, 20) != nullptr);
    CHECK(find(messages, MidiType::ControlChange, 8) && find(messages, MidiType::ControlChange, 8)->value == 32);

    // Cambio de página: el fader se reposiciona con el nivel del ejecutor de la nueva página (el 8 está a 100 %).
    map.set_exec_offset(0);
    messages = fb.collect(map.bindings(), map.exec_offset(), rig.pool);
    CHECK(find(messages, MidiType::ControlChange, 8) && find(messages, MidiType::ControlChange, 8)->value == 127);
    // Pitch Bend: 14 bits.
    map.set_binding({MidiTarget::GrandMaster, 1, MidiSource::PitchBend, 2, 0});
    rig.pool.set_grand_master(0.5f);
    messages = fb.collect(map.bindings(), map.exec_offset(), rig.pool);
    bool bend = false;
    for (const auto& m : messages) bend = bend || (m.type == MidiType::PitchBend && m.channel == 2 && m.value == 8192);
    CHECK(bend);

    // Salida sin hardware: enumerar es seguro y abrir un puerto inexistente falla con mensaje.
    (void)MidiOutput::get_output_devices();
    MidiOutput out;
    std::string error;
    CHECK(!out.open("no-existe", &error) && !error.empty() && !out.is_open() && !out.send(note_on(1, 1)));
}

int main() {
    test_parse_and_queue();
    test_faders_and_masters();
    test_buttons();
    test_learn();
    test_pending_and_json();
    test_off_page_and_feedback();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_midi_mapping: OK");
    return EXIT_SUCCESS;
}
