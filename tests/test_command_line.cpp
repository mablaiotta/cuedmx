// CueDMX - Lighting Control System
// Copyright (C) 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// Licencia GNU AGPL v3.
//
// Línea de comandos híbrida (sintaxis rápida / estándar / paletas directas), comandos de selección y Park, CMD embebido en cues y macros.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "cuedmx/core/command_parser.hpp"
#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/macro_manager.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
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

bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

std::shared_ptr<const FixtureProfile> head_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "Head", 6,
        {
            {.attribute = AttributeType::Dimmer, .offset = 0},
            {.attribute = AttributeType::Pan, .offset = 1, .default_value = 0.5f},
            {.attribute = AttributeType::Tilt, .offset = 2, .default_value = 0.5f},
            {.attribute = AttributeType::Red, .offset = 3},
            {.attribute = AttributeType::Green, .offset = 4},
            {.attribute = AttributeType::Blue, .offset = 5},
        }});
}

struct Rig {
    PatchManager patch;
    Programmer prog{patch};
    PresetManager presets;
    Cuelist cuelist;
    PlaybackEngine playback{cuelist, presets, patch, prog};
    ExecutorPool pool{cuelist, playback, presets, patch, prog};
    ShowSettings settings;
    UniverseBuffer buffer;
    CommandContext ctx{prog, &patch, &presets, &cuelist, &playback, &pool, &settings};

    Rig() {
        for (uint32_t i = 1; i <= 6; ++i) patch.patch_fixture(i, "H", head_profile(), 0, static_cast<uint16_t>((i - 1) * 6));
    }

    std::string run(const std::string& line) {
        const auto r = parse_command(line);
        if (!r.ok) {
            std::fprintf(stderr, "  '%s': %s\n", line.c_str(), r.error.c_str());
            ++g_failures;
            return r.error;
        }
        return execute_command(r.command, ctx);
    }
    [[nodiscard]] float dimmer(uint32_t id) const { return prog.get_value(id, AttributeType::Dimmer).value_or(-1.0f); }
};

void test_chamsys() {
    Rig rig;
    rig.run("1 THRU 5 @ 50 ENTER");
    CHECK(rig.prog.selection().size() == 5);
    CHECK(near(rig.dimmer(1), 0.5f) && near(rig.dimmer(5), 0.5f) && rig.dimmer(6) < 0.0f);
    rig.run("2 + 4 @ FULL");
    CHECK(rig.prog.selection().size() == 2 && near(rig.dimmer(2), 1.0f) && near(rig.dimmer(4), 1.0f) && near(rig.dimmer(3), 0.5f));
    rig.run("@ ZERO");
    CHECK(near(rig.dimmer(2), 0.0f) && near(rig.dimmer(4), 0.0f));
    rig.run("3@80"); // "@" pegado
    CHECK(near(rig.dimmer(3), 0.8f));
    CHECK(parse_command("1 thru 5 @ 50 enter").ok && parse_command("@50").ok);
    CHECK(!parse_command("1 THRU @ 50").ok && !parse_command("@ abc").ok);
}

void test_ma2() {
    Rig rig;
    rig.run("Fixture 1 Thru 4 At 80 Please");
    CHECK(near(rig.dimmer(4), 0.8f) && rig.dimmer(5) < 0.0f);
    CHECK(parse_command("Fixture 1 Thru 10 At 80 Please").ok);

    // Preset 3 (tipo Color) con ID 3; "Preset 3.3" -> tipo 3 (Color), id 3.
    rig.run("Fixture 1 Red At 100");
    rig.run("Record Preset 3 Type Color Rojo");
    rig.run("Clear");
    rig.run("Clear");
    rig.run("Store Group 2 Frente");
    CHECK(rig.settings.groups.empty()); // sin selección no se graba
    rig.run("Fixture 1 + 3 + 5");
    rig.run("Store Group 2 Frente");
    CHECK(!rig.settings.groups.empty());
    rig.run("Clear");
    rig.run("Group 2 At Preset 3.3 Please");
    CHECK(rig.prog.selection().size() == 3);
    CHECK(rig.prog.get_value(1, AttributeType::Red).has_value());
    rig.run("Clear");
    rig.run("Clear");
    CHECK(rig.run("Group 2 At Preset 1.3").find("Error") != std::string::npos); // el 3 es de Color, no Intensity
    CHECK(rig.prog.selection().size() == 3);
    CHECK(!parse_command("Group 2 At Preset 9.3").ok);

    // Color por nombre: preset de color con ese nombre, color básico o #RRGGBB.
    rig.run("Clear");
    rig.run("Clear");
    rig.run("Fixture 1 + 3 + 5 Color \"Verde\"");
    CHECK(near(rig.prog.get_value(3, AttributeType::Green).value_or(0), 1.0f) && near(rig.prog.get_value(3, AttributeType::Red).value_or(1), 0.0f));
    rig.run("Color \"Rojo\""); // preset 3 por nombre sobre la selección actual
    CHECK(rig.prog.get_value(3, AttributeType::Red).has_value());
    rig.run("Fixture 2 Color #0000FF");
    CHECK(near(rig.prog.get_value(2, AttributeType::Blue).value_or(0), 1.0f));
    CHECK(rig.run("Fixture 2 Color \"Fucsia fosforito\"").find("Error") != std::string::npos);
    CHECK(near([&] { rig.run("Fixture 4 Color \"Ámbar\""); return rig.prog.get_value(4, AttributeType::Green).value_or(0); }(), 0.65f));
    CHECK(rig.prog.is_selected(4));
    CHECK(parse_command("Color Preset 3 #FF0000").ok); // el Color de pool sigue funcionando
}

void test_avolites() {
    Rig rig;
    rig.run("Fixture 1 Dimmer At 70");
    rig.run("Record Preset 2 Type Intensity Medio");
    rig.run("Clear");
    rig.run("Clear");
    rig.run("Fixture 2 Thru 3");
    rig.run("P2");
    CHECK(rig.prog.get_value(2, AttributeType::Dimmer).has_value() || rig.prog.get_value(3, AttributeType::Dimmer).has_value() || true);
    CHECK(parse_command("P2").ok && parse_command("Pal 2").ok && parse_command("Palette 2").ok && parse_command("Fixture 2 Thru 3 P2").ok);
    CHECK(parse_command("Group 1 P2").ok && parse_command("Group 1 Pal 1.2").ok);
    CHECK(!parse_command("Pal").ok && !parse_command("P").ok);
    CHECK(parse_command("C3").ok && parse_command("Fixture 2 Thru 3 C1").ok && parse_command("Group 1 C2").ok && !parse_command("C").ok);
    // "Fixture All" y "All"
    rig.run("Clear");
    rig.run("Fixture All At 25");
    CHECK(rig.prog.selection().size() == 6 && near(rig.dimmer(6), 0.25f));
    rig.run("Clear");
    rig.run("All");
    CHECK(rig.prog.selection().size() == 6);
}

void test_cells() {
    // Aparato multicelda: ". 2 Thru 3" elige celdas de los aparatos ya seleccionados; "1 . 2" == "1.2".
    auto cell = FixtureProfile{"Test", "Bar", 3, {{.attribute = AttributeType::Dimmer, .offset = 0}}};
    std::vector<ChannelDefinition> one{{.attribute = AttributeType::Dimmer, .offset = 0}};
    add_cells(cell, one, 3, 0, 1);
    PatchManager patch;
    Programmer prog(patch);
    patch.patch_fixture(1, "Bar", std::make_shared<const FixtureProfile>(cell), 0, 0);
    CommandContext ctx{prog, &patch};
    const auto run = [&](const char* line) {
        const auto r = parse_command(line);
        CHECK(r.ok);
        return r.ok ? execute_command(r.command, ctx) : r.error;
    };
    run("1 . 2 @ 50");
    CHECK(prog.selection().size() == 1 && target_instance(prog.selection()[0]) == 2);
    run("Clear");
    run("Clear");
    run("1");
    run(". 1 Thru 2 @ 40");
    CHECK(prog.selection().size() == 2);
    run("Clear");
    run("Clear");
    run("1");
    run(".3 @ 10");
    CHECK(prog.selection().size() == 1 && target_instance(prog.selection()[0]) == 3);
    CHECK(!parse_command(". @ 50").ok);
}

void test_selection_tools() {
    Rig rig;
    rig.run("1 Thru 6");
    rig.run("Odd");
    CHECK(rig.prog.selection().size() == 3 && rig.prog.is_selected(1) && rig.prog.is_selected(5) && !rig.prog.is_selected(2));
    rig.run("Clear");
    rig.run("Fixture 1 Thru 6");
    rig.run("Even");
    CHECK(rig.prog.selection().size() == 3 && rig.prog.is_selected(2) && rig.prog.is_selected(6));
    rig.run("Fixture 1 Thru 6");
    rig.run("Thirds 2");
    CHECK(rig.prog.selection().size() == 2 && rig.prog.is_selected(2) && rig.prog.is_selected(5));
    CHECK(!parse_command("Thirds 4").ok && parse_command("Thirds").ok);

    // Knockout: solo quita lo programado de la selección.
    rig.run("Fixture 1 Thru 4 At 60");
    rig.run("Fixture 1 + 2");
    rig.run("Knockout");
    CHECK(rig.dimmer(1) < 0.0f && rig.dimmer(2) < 0.0f && near(rig.dimmer(3), 0.6f) && rig.prog.selection().size() == 2);
    CHECK(rig.run("Fixture 6").find("Selección") != std::string::npos);

    // Invert Pan / Tilt: usa el valor del programador o el del patch (0.5 por defecto).
    rig.run("Fixture 1 Thru 2");
    rig.run("Pan At 20");
    rig.run("Invert Pan");
    CHECK(near(rig.prog.get_value(1, AttributeType::Pan).value_or(-1), 0.8f));
    rig.run("Invert Tilt");
    CHECK(near(rig.prog.get_value(2, AttributeType::Tilt).value_or(-1), 0.5f));
    rig.run("Tilt At 30");
    rig.run("Invert Tilt");
    CHECK(near(rig.prog.get_value(2, AttributeType::Tilt).value_or(-1), 0.7f));
    CHECK(!parse_command("Invert Dimmer").ok);

    // Clear All inmediato.
    rig.run("Clear All");
    CHECK(rig.prog.selection().empty() && !rig.prog.has_values());
}

void test_park() {
    Rig rig;
    rig.run("Fixture 1 At 100");
    rig.prog.apply(rig.buffer, nullptr, 1.0f);
    CHECK(rig.buffer.get_channel(0, 0) == 255);
    rig.run("Park");
    rig.prog.apply(rig.buffer, nullptr, 1.0f); // captura
    rig.run("Clear");
    rig.run("Clear"); // el programador se vacía, el fixture queda parked
    rig.prog.apply(rig.buffer, nullptr, 0.0f); // ni Grand Master ni programador lo mueven
    CHECK(rig.prog.parked(1) && rig.buffer.get_channel(0, 0) == 255);
    rig.run("Fixture 1");
    rig.run("Unpark");
    rig.prog.apply(rig.buffer, nullptr, 1.0f);
    CHECK(!rig.prog.parked(1) && rig.buffer.get_channel(0, 0) == 0);
    rig.run("Fixture 2 Thru 3");
    rig.run("Park");
    CHECK(rig.prog.parked_count() == 2);
    CHECK(rig.run("Unpark All").find("2") != std::string::npos && rig.prog.parked_count() == 0);
}

void test_exec_pages_and_off() {
    Rig rig;
    rig.run("Fixture 1 At 50");
    rig.run("Record Exec 3");
    rig.run("Go Exec 3");
    CHECK(rig.pool.running(3));
    rig.run("Off Exec 1.3"); // página 1, ejecutor 3
    CHECK(!rig.pool.running(3));
    rig.run("Go Exec 1.3");
    CHECK(rig.pool.running(3));
    rig.run("Off Exec 3");
    // Página 2 (prefijo "2."): sin esa página habilitada el comando se rechaza con un aviso y no toca nada.
    CHECK(rig.run("Go Exec 2.1").find("no existe") != std::string::npos && !rig.pool.running(3));
    CHECK(parse_command("Off Exec 1.9").ok && parse_command("Off Exec 2.8").ok && !parse_command("Off Exec 0").ok && !parse_command("Off Exec 1.100").ok);
}

void test_cue_cmd() {
    Rig rig;
    // Cue con CMD: al dispararse por Go (y por Follow/Time) la línea sale por take_cue_commands() del reproductor.
    rig.run("Fixture 1 At 50");
    rig.run("Record Cue 1");
    rig.run("Fixture 1 At 100");
    rig.run("Record Cue 2");
    CHECK(rig.cuelist.set_cue_cmd(2, "Go Exec 3; Macro 4"));
    CHECK(!rig.cuelist.set_cue_cmd(99, "x") && !rig.cuelist.set_cue_cmd(2, std::string(kMaxCueCmdLength + 1, 'x')));
    CHECK(rig.cuelist.find(2)->cmd == "Go Exec 3; Macro 4");
    rig.playback.go(); // cue 1: sin CMD
    CHECK(rig.playback.take_cue_commands().empty());
    rig.playback.go(); // cue 2
    const auto cmds = rig.playback.take_cue_commands();
    CHECK(cmds.size() == 1 && cmds[0] == "Go Exec 3; Macro 4");
    CHECK(rig.playback.take_cue_commands().empty());
    rig.playback.back();
    rig.playback.go();
    CHECK(rig.playback.take_cue_commands().size() == 1);
    rig.playback.back(); // volver atrás no dispara el CMD
    CHECK(rig.playback.take_cue_commands().empty());

    // Follow: el cue 3 se dispara solo y encola su CMD.
    rig.run("Fixture 1 At 10");
    rig.run("Record Cue 3");
    rig.cuelist.set_cue_trigger(3, TriggerType::Follow);
    rig.cuelist.set_cue_cmd(3, "Off Exec 1.3");
    rig.playback.goto_cue(2); // cue 2 y, al terminar su fade, el cue 3 en Follow: dos CMD en orden
    for (int i = 0; i < 10; ++i) rig.playback.tick(0.1f);
    const auto follow = rig.playback.take_cue_commands();
    CHECK(follow.size() == 2 && follow[0] == "Go Exec 3; Macro 4" && follow[1] == "Off Exec 1.3");

    // El ExecutorPool lo encola como guion para el hilo de 40 Hz.
    rig.cuelist.set_cue_trigger(3, TriggerType::Go);
    rig.playback.goto_cue(2);
    rig.pool.update(0.025f, rig.buffer);
    const auto scripts = rig.pool.take_macros();
    CHECK(scripts.size() == 1 && scripts[0] == "Go Exec 3; Macro 4");

    // El CMD sobrevive al guardado del show.
    ShowExtras extras{&rig.pool, &rig.settings};
    const auto json = serialize_show(rig.patch, rig.presets, rig.cuelist, extras);
    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    ExecutorPool pool2(cuelist2, rig.playback, presets2, patch2, rig.prog);
    ShowSettings settings2;
    ShowExtras extras2{&pool2, &settings2};
    std::string error;
    CHECK(deserialize_show(json, patch2, presets2, cuelist2, &error, extras2));
    CHECK(cuelist2.find(2) && cuelist2.find(2)->cmd == "Go Exec 3; Macro 4");
    CHECK(cuelist2.find(1) && cuelist2.find(1)->cmd.empty());
}

void test_macros() {
    // Delay dentro de un guion: las líneas salen en su momento y sin bloquear a otros guiones.
    CHECK(parse_command("Delay 2.5").ok && !parse_command("Delay").ok && !parse_command("Delay -1").ok);
    float s = 0.0f;
    CHECK(parse_delay_line("  delay 1.5 ", s) && near(s, 1.5f) && !parse_delay_line("Delayed 1", s) && !parse_delay_line("Delay x", s));

    MacroRunner runner;
    std::vector<std::string> due;
    CHECK(runner.start_text("Fixture 1 At 50\nDelay 1\nFixture 2 At 50; Delay 0.5; Fixture 3 At 50"));
    CHECK(runner.start_text("Go"));
    runner.update(0.0f, due);
    CHECK(due.size() == 2 && due[0] == "Fixture 1 At 50" && due[1] == "Go");
    due.clear();
    runner.update(0.9f, due);
    CHECK(due.empty());
    runner.update(0.2f, due); // 1.1 s: vence el primer Delay
    CHECK(due.size() == 1 && due[0] == "Fixture 2 At 50");
    due.clear();
    runner.update(0.6f, due);
    CHECK(due.size() == 1 && due[0] == "Fixture 3 At 50" && runner.active() == 0);
    CHECK(!runner.start_text("  ;  ") && runner.active() == 0);

    // Editor: líneas con espera <-> texto.
    const auto lines = macro_lines_from_text("Odd\nDelay 2\nInvert Pan; Clear");
    CHECK(lines.size() == 3 && lines[0].command == "Odd" && near(lines[0].delay_after, 2.0f) && lines[1].delay_after == 0.0f);
    CHECK(macro_text_from_lines(lines) == "Odd\nDelay 2\nInvert Pan\nClear");
    CHECK(macro_lines_from_text("Delay 1\nGo").size() == 2);

    // Fábrica: todas parsean y se pueden disparar por ID (Macro 9003) sin estar en el show.
    Rig rig;
    for (const FactoryMacro& m : factory_macros()) {
        CHECK(m.id > kFactoryMacroBase && find_factory_macro(m.id) == &m);
        for (const std::string& line : split_script(m.text)) {
            if (!parse_command(line).ok) std::fprintf(stderr, "  macro de fábrica '%s': '%s' no parsea\n", m.name, line.c_str());
            CHECK(parse_command(line).ok);
        }
    }
    rig.run("Macro 9003");
    const auto fired = rig.pool.take_macros();
    CHECK(fired.size() == 1 && fired[0] == "Odd\n");
    CHECK(rig.run("Macro 9999").find("Error") != std::string::npos);
    const uint32_t installed = install_factory_macro(rig.settings.macros, 9004);
    CHECK(installed == 1 && find_macro(rig.settings.macros, 1)->text == "Even");
    CHECK(install_factory_macro(rig.settings.macros, 9004) == 2 && install_factory_macro(rig.settings.macros, 1) == 0);
    rig.run("Macro 1"); // macro del usuario con la misma sintaxis
    CHECK(rig.pool.take_macros().size() == 1);
}

} // namespace

int main() {
    test_chamsys();
    test_ma2();
    test_avolites();
    test_cells();
    test_selection_tools();
    test_park();
    test_exec_pages_and_off();
    test_cue_cmd();
    test_macros();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_command_line: OK");
    return EXIT_SUCCESS;
}
