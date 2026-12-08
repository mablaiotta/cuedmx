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
#include <filesystem>
#include <fstream>
#include <sstream>

#include "cuedmx/core/command_parser.hpp"
#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/universe_buffer.hpp"
#include "cuedmx/io/midi_mapping.hpp"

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

struct Rig {
    PatchManager patch;
    Programmer prog{patch};
    PresetManager presets;
    Cuelist cuelist;
    PlaybackEngine playback{cuelist, presets, patch, prog};
    ExecutorPool pool{cuelist, playback, presets, patch, prog};
    UniverseBuffer buffer;
    Rig() {
        patch.patch_fixture(1, "Dimmer", std::make_shared<const FixtureProfile>(FixtureProfile{
                                  "Generic", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}}), 0, 0);
        prog.select_fixture(1);
        prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
        cuelist.record_cue(1.0f, prog, 0.0f, 0.0f, 0.0f, false);
    }
};

void test_mappings() {
    CHECK(near(speed_bpm_from_fader(0.0f), kSpeedMasterMinBpm) && near(speed_bpm_from_fader(1.0f), kSpeedMasterMaxBpm));
    CHECK(near(rate_from_fader(0.0f), 0.25f) && near(rate_from_fader(0.5f), 1.0f) && near(rate_from_fader(1.0f), 4.0f));
    CHECK(near(exec_time_from_fader(0.0f), 0.0f) && near(exec_time_from_fader(0.5f), 5.0f) && near(exec_time_from_fader(2.0f), 10.0f));
    CHECK(near(speed_bpm_from_fader(NAN), kSpeedMasterMinBpm) && near(exec_time_from_fader(NAN), 0.0f));
    for (const auto m : {ExecutorMode::Playback, ExecutorMode::Velocidad1, ExecutorMode::Velocidad2, ExecutorMode::Velocidad3,
                          ExecutorMode::Velocidad4, ExecutorMode::RateMaster, ExecutorMode::ExecTime, ExecutorMode::ProgTime}) {
        CHECK(executor_mode_from_name(executor_mode_name(m)) == m);
    }
    CHECK(!executor_mode_from_name("Nada"));
    CHECK(executor_mode_from_name("SpeedMaster") == ExecutorMode::Velocidad1); // nombre antiguo
    CHECK(speed_master_index(ExecutorMode::Velocidad3) == 2 && speed_master_index(ExecutorMode::RateMaster) == -1);
    CHECK(near(prog_time_from_fader(0.5f), 5.0f));
}

void test_modes() {
    Rig r;
    CHECK(r.pool.get_mode(7) == ExecutorMode::Playback);
    r.pool.set_mode(7, ExecutorMode::Velocidad1);
    r.pool.set_level(7, 0.5f);
    CHECK(near(r.prog.fx().speed().bpm(), speed_bpm_from_fader(0.5f)) && near(r.pool.mode_value(7), 130.0f));
    CHECK(!r.pool.go(7)); // un master no dispara cuelist

    r.pool.set_mode(8, ExecutorMode::RateMaster);
    r.pool.set_level(8, 1.0f);
    CHECK(near(r.pool.rate_master(), 4.0f));
    r.pool.press_button(8, true); // "1.0x"
    CHECK(near(r.pool.rate_master(), 1.0f) && near(r.pool.level(8), 0.5f));

    r.pool.set_mode(6, ExecutorMode::ExecTime);
    r.pool.set_level(6, 0.3f);
    CHECK(r.pool.exec_time_enabled() && near(r.pool.exec_time(), 3.0f));
    r.pool.press_button(6, true); // "OFF"
    CHECK(near(r.pool.exec_time(), 0.0f));
    r.pool.set_mode(6, ExecutorMode::Playback);
    CHECK(!r.pool.exec_time_enabled());

    // Cuatro masters de velocidad independientes; un efecto sigue el que elige.
    Rig sp;
    sp.pool.set_mode(1, ExecutorMode::Velocidad2);
    sp.pool.set_level(1, 1.0f);
    sp.pool.set_mode(2, ExecutorMode::Velocidad4);
    sp.pool.set_level(2, 0.0f);
    CHECK(near(sp.prog.fx().speed(1).bpm(), kSpeedMasterMaxBpm) && near(sp.prog.fx().speed(3).bpm(), kSpeedMasterMinBpm));
    CHECK(near(sp.prog.fx().speed(0).bpm(), 120.0f) && near(sp.prog.fx().speed(2).bpm(), 120.0f)); // sin ejecutor: intactos
    sp.pool.press_button(1, true); // TAP no rompe el mapeo
    CHECK(sp.pool.get_mode(1) == ExecutorMode::Velocidad2);

    // Un efecto avanza con el master que elige: Velocidad 2 a 240 BPM vs Velocidad 1 a 120 BPM.
    CHECK(sp.prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 1);
    const uint32_t fx_id = sp.prog.fx().effects()[0].id;
    sp.prog.fx().find(fx_id)->speed_master = 1;
    sp.prog.fx().find(fx_id)->follow_master = true;
    sp.prog.fx().update(0.1f);
    const float fast = sp.prog.fx().find(fx_id)->cycle;
    sp.prog.fx().find(fx_id)->speed_master = 0;
    sp.prog.fx().find(fx_id)->cycle = 0.0f;
    sp.prog.fx().update(0.1f);
    CHECK(fast > sp.prog.fx().find(fx_id)->cycle * 1.5f);

    // Vínculo por ejecutor: los efectos de sus cues corren al BPM de la Velocidad elegida (aunque no la "sigan").
    {
        Rig lk;
        lk.prog.fx().add_preset(FxPreset::DimmerWave, std::vector<uint32_t>{1});
        EffectInstance* ef = lk.prog.fx().find(lk.prog.fx().effects().front().id);
        ef->cue_owner = lk.pool.playback(2)->fx_owner(); // como si lo hubiera lanzado un cue del ejecutor 2
        ef->follow_master = false;
        ef->speed_bpm = 30.0f;
        lk.prog.fx().speed(0).set_bpm(60.0f);
        lk.prog.fx().speed(0).set_multiplier(1.0f);
        const uint32_t id = ef->id;
        const auto run = [&] { lk.prog.fx().find(id)->cycle = 0.0f; lk.prog.fx().update(0.5f); return lk.prog.fx().find(id)->cycle; };
        const float own = run(); // 30 BPM propios
        lk.pool.set_speed_master_link(2, 1);
        CHECK(lk.pool.get_speed_master_link(2) == 1 && lk.pool.get_speed_master_link(3) == 0);
        const float linked = run(); // 60 BPM de Velocidad 1
        CHECK(near(linked, own * 2.0f));
        lk.prog.fx().speed(0).set_bpm(120.0f); // al cambiar el master, el efecto cambia de velocidad
        CHECK(near(run(), own * 4.0f));
        lk.pool.set_speed_master_link(2, 9); // fuera de rango = sin vínculo
        CHECK(lk.pool.get_speed_master_link(2) == 0 && near(run(), own));

        // Persistencia del vínculo
        lk.pool.set_speed_master_link(5, 3);
        const auto path = (std::filesystem::temp_directory_path() / "cuedmx_exec_link.candileja.json").string();
        std::string error;
        FxEngine fx_saved;
        CHECK(save_to_file(path, lk.patch, lk.presets, lk.cuelist, &error, {&lk.pool, nullptr, &fx_saved}));
        Rig back;
        back.pool.set_speed_master_link(7, 2);
        CHECK(load_from_file(path, back.patch, back.presets, back.cuelist, &error, {&back.pool, nullptr, &back.prog.fx()}));
        CHECK(back.pool.get_speed_master_link(5) == 3 && back.pool.get_speed_master_link(7) == 0);
        CHECK(back.prog.fx().owner_speed_link(back.pool.playback(5)->fx_owner()) == 3); // reaplicado tras sustituir el FxEngine
        std::filesystem::remove(path);
    }

    // Program Time: el fader fija el tiempo del programador; al liberar el ejecutor se desactiva.
    sp.pool.set_mode(3, ExecutorMode::ProgTime);
    sp.pool.set_level(3, 0.2f);
    CHECK(sp.prog.program_time_enabled() && near(sp.prog.program_time(), 2.0f));
    sp.pool.set_mode(3, ExecutorMode::Playback);
    CHECK(!sp.prog.program_time_enabled());

    // Rate Master escala el avance de los cues: a 4x un fade de 2 s termina en 0,5 s.
    Rig fade;
    fade.cuelist.record_cue(2.0f, fade.prog, 2.0f, 2.0f, 0.0f, false);
    fade.pool.set_mode(8, ExecutorMode::RateMaster);
    fade.pool.set_level(8, 1.0f);
    CHECK(fade.pool.go(1));
    fade.pool.update(0.04f, fade.buffer);
    CHECK(fade.pool.go(1) && fade.pool.playback(1)->fading());
    for (int i = 0; i < 14; ++i) fade.pool.update(0.04f, fade.buffer); // 0,56 s reales
    CHECK(!fade.pool.playback(1)->fading());

    // Volver a Playback restablece el rate; reset() limpia todo.
    fade.pool.set_mode(8, ExecutorMode::Playback);
    CHECK(near(fade.pool.rate_master(), 1.0f));
    r.pool.reset();
    CHECK(r.pool.get_mode(7) == ExecutorMode::Playback && near(r.pool.rate_master(), 1.0f));
}

void test_persistence() {
    Rig a;
    a.pool.set_mode(7, ExecutorMode::Velocidad1);
    a.pool.set_level(7, 0.25f);
    a.pool.set_mode(8, ExecutorMode::ExecTime);
    a.pool.set_level(8, 0.4f);
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_exec_modes.candileja.json").string();
    std::string error;
    CHECK(save_to_file(path, a.patch, a.presets, a.cuelist, &error, {&a.pool, nullptr}));
    Rig b;
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&b.pool, nullptr}));
    CHECK(b.pool.get_mode(7) == ExecutorMode::Velocidad1 && b.pool.get_mode(8) == ExecutorMode::ExecTime && b.pool.get_mode(1) == ExecutorMode::Playback);
    CHECK(near(b.pool.level(7), 0.25f) && near(b.pool.exec_time(), 4.0f) && near(b.prog.fx().speed().bpm(), speed_bpm_from_fader(0.25f)));
    std::filesystem::remove(path);
}

void test_button_ids() {
    // Número interno = (página-1)*1000 + etiqueta: la página 1 conserva su número visible.
    CHECK(kFadersPerPage == 99 && kButtonsPerBlock == 99 && kDefaultButtonBlocks == 2 && kMaxButtonBlocks == 9 && kPageStride == 1000);
    CHECK(executor_id(1, 5) == 5 && executor_id(1, 101) == 101 && executor_id(2, 5) == 1005 && executor_id(2, 101) == 1101);
    CHECK(executor_page(1005) == 2 && executor_label(1005) == 5 && executor_page(299) == 1 && executor_label(299) == 299);
    CHECK(executor_is_button(101) && executor_is_button(1299) && !executor_is_button(99) && !executor_is_button(1001) && executor_block(299) == 2 &&
          executor_block(5) == 0);
    // Etiquetas válidas: 1..99 y h01..h99 (h = 1..9); 100, 200, 0 y 1000 no existen.
    CHECK(executor_label_valid(1) && executor_label_valid(99) && executor_label_valid(101) && executor_label_valid(199) &&
          executor_label_valid(901) && executor_label_valid(999));
    CHECK(!executor_label_valid(0) && !executor_label_valid(100) && !executor_label_valid(200) && !executor_label_valid(1000));
    CHECK(ExecutorPool::valid_id(99) && ExecutorPool::valid_id(299) && ExecutorPool::valid_id(9999) && !ExecutorPool::valid_id(100) &&
          !ExecutorPool::valid_id(0) && !ExecutorPool::valid_id(10000) && !ExecutorPool::valid_id(2000));
    CHECK(ExecutorPool::is_button_slot(101) && !ExecutorPool::is_button_slot(99) && !ExecutorPool::is_button_slot(100));

    // Texto de consola: sin prefijo en la página 1; "P.n" en las demás.
    CHECK(format_executor_id(5) == "5" && format_executor_id(101) == "101" && format_executor_id(1005) == "2.5" && format_executor_id(2101) == "3.101");
    CHECK(parse_executor_ref("5") == 5 && parse_executor_ref("101") == 101 && parse_executor_ref("299") == 299 && parse_executor_ref("1.5") == 5);
    CHECK(parse_executor_ref("2.5") == 1005 && parse_executor_ref("2.101") == 1101 && parse_executor_ref("10.99") == 9099 && parse_executor_ref("3.201") == 2201);
    CHECK(!parse_executor_ref("100") && !parse_executor_ref("0") && !parse_executor_ref("1000") && !parse_executor_ref("11.5") && !parse_executor_ref("0.5") &&
          !parse_executor_ref("2.") && !parse_executor_ref(".5") && !parse_executor_ref("2.100") && !parse_executor_ref("x") && !parse_executor_ref(""));

    // Shows y MIDI anteriores: faders 1..96 iguales; botones 97..192 -> 101..132, 201..232, 301..332.
    CHECK(legacy_executor_to_id(1) == 1 && legacy_executor_to_id(96) == 96 && legacy_executor_to_id(97) == 101 && legacy_executor_to_id(128) == 132 &&
          legacy_executor_to_id(129) == 201 && legacy_executor_to_id(160) == 232 && legacy_executor_to_id(161) == 301 && legacy_executor_to_id(192) == 332);
    CHECK(legacy_executor_to_id(0) == 0 && legacy_executor_to_id(193) == 0);
}

void test_pages_and_blocks() {
    Rig r;
    // Base: página 1 con 99 faders y los bloques 101..199 y 201..299; nada más.
    CHECK(r.pool.page_count() == 1 && r.pool.button_blocks(1) == 2 && r.pool.button_blocks(2) == 0);
    CHECK(r.pool.valid(1) && r.pool.valid(99) && r.pool.valid(101) && r.pool.valid(199) && r.pool.valid(201) && r.pool.valid(299));
    CHECK(!r.pool.valid(100) && !r.pool.valid(301) && !r.pool.valid(1005) && !r.pool.valid(1101) && !r.pool.valid(0));
    CHECK(r.pool.ids().size() == 99 + 2 * 99 && r.pool.ids().front() == 1 && r.pool.ids().back() == 299);
    CHECK(r.pool.name(5) == "Exec 5" && r.pool.name(101) == "Sin asignar" && r.pool.name(1) == "Main");

    // Memorias separadas: tocar un fader no toca el botón que tiene el mismo número de orden.
    r.pool.set_name(5, "Fader 5");
    r.pool.set_name(101, "Botón 101");
    r.pool.set_level(5, 0.3f);
    CHECK(r.pool.name(5) == "Fader 5" && r.pool.name(101) == "Botón 101" && r.pool.level(101) == 1.0f && r.pool.cuelist(5) != r.pool.cuelist(101));

    // Bloque extra en la misma página: 301..399; no borra ni pisa lo anterior.
    CHECK(r.pool.add_button_block(1) && r.pool.button_blocks(1) == 3 && r.pool.valid(301) && r.pool.valid(399) && !r.pool.valid(401));
    CHECK(r.pool.name(5) == "Fader 5" && r.pool.name(101) == "Botón 101" && r.pool.page_count() == 1);
    CHECK(r.pool.name(301) == "Sin asignar" && r.pool.cuelist(301) != nullptr);
    for (int i = 4; i <= kMaxButtonBlocks; ++i) CHECK(r.pool.add_button_block(1));
    CHECK(r.pool.button_blocks(1) == kMaxButtonBlocks && r.pool.valid(999) && !r.pool.add_button_block(1) && !r.pool.add_button_block(2));

    // Página nueva: faders 2.1..2.99 y botones 2.101..2.299, sin tocar la página 1.
    CHECK(r.pool.add_page() && r.pool.page_count() == 2 && r.pool.button_blocks(2) == kDefaultButtonBlocks);
    const int f21 = executor_id(2, 1), f299 = executor_id(2, 99), b2101 = executor_id(2, 101), b2299 = executor_id(2, 299);
    CHECK(r.pool.valid(f21) && r.pool.valid(f299) && r.pool.valid(b2101) && r.pool.valid(b2299) && !r.pool.valid(executor_id(2, 301)));
    CHECK(r.pool.name(f21) == "Exec 2.1" && r.pool.name(b2101) == "Sin asignar");
    CHECK(r.pool.name(5) == "Fader 5" && r.pool.name(101) == "Botón 101"); // la página 1 sigue intacta
    r.pool.set_name(f21, "Acto 2");
    CHECK(r.pool.name(1) == "Main" && r.pool.name(f21) == "Acto 2" && r.pool.cuelist(f21) != r.pool.cuelist(1));
    CHECK(r.pool.add_button_block(2) && r.pool.valid(executor_id(2, 301)) && r.pool.name(f21) == "Acto 2");
    while (r.pool.add_page()) {}
    CHECK(r.pool.page_count() == kMaxPages && !r.pool.add_page());

    // Un ejecutor de otra página funciona como cualquiera: GO, nivel y la salida.
    r.pool.cuelist(f21)->replace_all(Cuelist{*r.pool.cuelist(1)});
    CHECK(r.pool.go(f21) && r.pool.running(f21) && !r.pool.running(1) && !r.pool.running(executor_id(1, 21)));
    r.pool.off(f21);

    // reset() vuelve a la página base con sus dos bloques.
    r.pool.reset();
    CHECK(r.pool.page_count() == 1 && r.pool.button_blocks(1) == 2 && !r.pool.valid(f21) && !r.pool.valid(301) && r.pool.selected() == 1);
    CHECK(r.pool.name(5) == "Exec 5" && r.pool.name(101) == "Sin asignar");

    // set_layout valida el esquema.
    CHECK(!r.pool.set_layout({}) && !r.pool.set_layout({0}) && !r.pool.set_layout({10}) && r.pool.page_count() == 1);
    CHECK(r.pool.set_layout({3, 2}) && r.pool.page_count() == 2 && r.pool.valid(301) && r.pool.valid(executor_id(2, 201)) && !r.pool.valid(executor_id(2, 301)));
    CHECK((r.pool.layout() == std::vector<uint8_t>{3, 2}));
}

void test_pages_cli() {
    Rig r;
    ShowSettings settings;
    CommandContext ctx{r.prog, &r.patch, &r.presets, &r.cuelist, &r.playback, &r.pool, &settings};
    const auto run = [&](const char* line) {
        const auto parsed = parse_command(line);
        CHECK(parsed.ok);
        return parsed.ok ? execute_command(parsed.command, ctx) : parsed.error;
    };
    // Página 1 sin prefijo; el prefijo 1. es opcional.
    CHECK(parse_command("Go Exec 99").ok && parse_command("Go Exec 1.99").ok && parse_command("Go Exec 299").ok && parse_command("Go Exec 999").ok);
    CHECK(parse_command("Select Exec 2.5").command.exec == 1005 && parse_command("Go Exec 2.101").command.exec == 1101 && parse_command("Flash Exec 3.205").command.exec == 2205);
    CHECK(!parse_command("Go Exec 100").ok && !parse_command("Go Exec 200").ok && !parse_command("Go Exec 1000").ok && !parse_command("Go Exec 11.1").ok &&
          !parse_command("Go Exec 2.100").ok && !parse_command("Go Exec 2.").ok && !parse_command("Go Exec").ok);
    // Una página o un bloque que no existe se rechaza con un mensaje claro, sin tocar nada.
    CHECK(run("Go Exec 2.5").find("no existe") != std::string::npos);
    CHECK(run("Go Exec 301").find("no existe") != std::string::npos && run("Select Exec 2.101").find("no existe") != std::string::npos);
    CHECK(run("Flash Exec 301").find("no existe") != std::string::npos && run("Off Exec 2.1").find("no existe") != std::string::npos);
    CHECK(run("Delete Exec 2.1").find("no existe") != std::string::npos && run("Record Exec 301").find("no existe") != std::string::npos);
    CHECK(r.pool.selected() == 1);
    // Con la página y el bloque creados, los mismos comandos funcionan.
    CHECK(r.pool.add_page() && r.pool.add_button_block(1));
    CHECK(run("Select Exec 2.5").find("Exec 2.5") == 0 && r.pool.selected() == 1005);
    CHECK(run("Record Exec 2.5").find("Cue 1 grabado") != std::string::npos && r.pool.cuelist(1005)->cues().size() == 1);
    CHECK(r.pool.cuelist(5)->cues().empty()); // el fader 5 de la página 1 no se tocó
    CHECK(run("Go Exec 2.5").rfind("Go Exec 2.5", 0) == 0 && r.pool.running(1005) && !r.pool.running(5));
    CHECK(run("Off Exec 2.5") == "Off Exec 2.5" && !r.pool.running(1005));
    CHECK(run("Record Exec 301").find("Cue 1 grabado") != std::string::npos && r.pool.cuelist(301)->cues().size() == 1);
    CHECK(run("Flash Exec 2.101").rfind("Flash Exec 2.101 On", 0) == 0 && r.pool.flash(1101) && !r.pool.flash(101));
}

void test_pages_persistence() {
    // Esquema y contenido de páginas / bloques extra viajan en el showfile.
    Rig a;
    CHECK(a.pool.add_button_block(1) && a.pool.add_page() && a.pool.add_button_block(2) && a.pool.add_button_block(2));
    a.pool.set_name(1005, "Acto 2 Fader 5");
    a.pool.set_name(301, "Humo");
    a.pool.set_name(executor_id(2, 301), "Tormenta");
    a.pool.set_button_mode(1101, ButtonMode::Flash);
    a.pool.set_level(1005, 0.4f);
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_pages.candileja.json").string();
    std::string error;
    CHECK(save_to_file(path, a.patch, a.presets, a.cuelist, &error, {&a.pool, nullptr}));
    Rig b;
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&b.pool, nullptr}));
    CHECK((b.pool.layout() == std::vector<uint8_t>{3, 4}) && b.pool.valid(399) && b.pool.valid(executor_id(2, 401)) && !b.pool.valid(executor_id(2, 501)));
    CHECK(b.pool.name(1005) == "Acto 2 Fader 5" && b.pool.name(301) == "Humo" && b.pool.name(executor_id(2, 301)) == "Tormenta");
    CHECK(b.pool.button_mode(1101) == ButtonMode::Flash && near(b.pool.level(1005), 0.4f) && b.pool.name(5) == "Exec 5");
    // Cargar un show con menos páginas sobre un pool grande libera lo que sobra.
    Rig base;
    std::filesystem::remove(path);
    CHECK(save_to_file(path, base.patch, base.presets, base.cuelist, &error, {&base.pool, nullptr}));
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&b.pool, nullptr}));
    CHECK(b.pool.page_count() == 1 && b.pool.button_blocks(1) == 2 && !b.pool.valid(301) && !b.pool.valid(1005) && b.pool.name(301) != "Humo");
    std::filesystem::remove(path);
}

void test_pages_legacy_show() {
    // Show anterior a las páginas: sin "executor_layout", faders 1..96 y botones 97..192 (101..132, 201..232, 301..332).
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_legacy_exec.candileja.json").string();
    Rig a;
    CHECK(a.pool.add_button_block(1));
    a.pool.set_name(5, "Fader viejo");
    a.pool.set_name(101, "Humo");
    a.pool.set_name(232, "Strobo");
    a.pool.set_name(301, "Tormenta");
    a.pool.set_name(332, "Ultimo");
    std::string error;
    CHECK(save_to_file(path, a.patch, a.presets, a.cuelist, &error, {&a.pool, nullptr}));
    // Reescribe el archivo como lo habría guardado la versión anterior: ids antiguos y sin esquema.
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    in.close();
    auto parsed = json::parse(text.str());
    CHECK(parsed.has_value());
    if (!parsed) return;
    json::Value root = *parsed;
    json::Value legacy = json::Value::object();
    for (const auto& [key, value] : root.as_object()) {
        if (key == "executor_layout") continue;
        if (key != "executors") {
            legacy.set(key, value);
            continue;
        }
        json::Value list = json::Value::array();
        for (json::Value entry : value.as_array()) {
            const int id = static_cast<int>(entry.find("executor")->as_number());
            int old = id;
            if (id >= 101) { // inversa de legacy_executor_to_id para el entorno de prueba
                const int block = id / 100, n = id % 100;
                old = 96 + (block - 1) * 32 + n;
            }
            entry.set("executor", old);
            list.push_back(std::move(entry));
        }
        legacy.set("executors", std::move(list));
    }
    std::ofstream out(path, std::ios::trunc);
    out << legacy.dump();
    out.close();

    Rig b;
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&b.pool, nullptr}));
    CHECK(b.pool.name(5) == "Fader viejo" && b.pool.name(101) == "Humo" && b.pool.name(232) == "Strobo");
    CHECK(b.pool.name(301) == "Tormenta" && b.pool.name(332) == "Ultimo" && b.pool.button_blocks(1) == 3 && b.pool.page_count() == 1);
    std::filesystem::remove(path);
}

void test_pages_midi() {
    // El desplazamiento de página de la superficie no cruza de faders a botones ni de página.
    CHECK(cuedmx::io::midi_shifted_exec(3, 0) == 3 && cuedmx::io::midi_shifted_exec(3, 8) == 11);
    CHECK(cuedmx::io::midi_shifted_exec(95, 8) == 0 && cuedmx::io::midi_shifted_exec(99, 1) == 0);
    CHECK(cuedmx::io::midi_shifted_exec(101, 8) == 109 && cuedmx::io::midi_shifted_exec(199, 1) == 0 && cuedmx::io::midi_shifted_exec(1101, 8) == 1109);
    // Asignaciones guardadas con la numeración anterior (botones 97..192) se migran con legacy_executor_to_id.
    CHECK(legacy_executor_to_id(100) == 104 && legacy_executor_to_id(97 + 32) == 201);
}

void test_button_cli() {
    Rig r;
    ShowSettings settings;
    CommandContext ctx{r.prog, &r.patch, &r.presets, &r.cuelist, &r.playback, &r.pool, &settings};
    const auto run = [&](const char* line) {
        const auto parsed = parse_command(line);
        CHECK(parsed.ok);
        return parsed.ok ? execute_command(parsed.command, ctx) : parsed.error;
    };
    // Los botones arrancan vacíos, sin heredar nada del fader 1.
    CHECK(r.pool.name(101) == "Sin asignar" && r.pool.cuelist(101)->cues().empty() && r.pool.cuelist(101) != r.pool.cuelist(1));
    CHECK(r.pool.name(1) == "Main" && r.pool.cuelist(1)->cues().size() == 1);

    // Go Exec 1 opera sobre el fader; Go Exec 101 sobre el botón y no activa el fader 1.
    CHECK(run("Go Exec 1").rfind("Go Exec 1", 0) == 0);
    CHECK(r.pool.running(1) && !r.pool.running(101));
    run("Off Exec 1");
    CHECK(!r.pool.running(1));
    run("Record Exec 101"); // graba el programador en el botón: no toca el fader 1
    CHECK(r.pool.cuelist(101)->cues().size() == 1 && r.pool.cuelist(1)->cues().size() == 1);
    CHECK(r.pool.name(1) == "Main");
    r.pool.cuelist(1)->set_cue_name(1.0f, "Fader");
    CHECK(run("Go Exec 101").rfind("Go Exec 101", 0) == 0);
    CHECK(r.pool.running(101) && !r.pool.running(1));
    CHECK(run("Off Exec 101") == "Off Exec 101" && !r.pool.running(101));

    // Botón 205 = segundo bloque base de la página 1.
    const int slot = 205;
    CHECK(run("Select Exec 205").find("Exec 205") == 0 && r.pool.selected() == slot);
    CHECK(run("Record Exec 205").find("Cue 1 grabado") != std::string::npos);
    CHECK(r.pool.cuelist(slot)->cues().size() == 1);
    // Flash.
    CHECK(run("Flash Exec 102").rfind("Flash Exec 102 On", 0) == 0 && r.pool.flash(102) && !r.pool.flash(2));
    CHECK(run("Flash Exec 102 Off") == "Flash Exec 102 Off" && !r.pool.flash(102));
    // Faders 1..99 de la página 1 (1.3 = fader 3); 100, 200 y los números fuera de esquema no existen.
    CHECK(run("Select Exec 1.3").find("Exec 3") == 0 && r.pool.selected() == 3);
    CHECK(run("Select Exec 8").find("Exec 8") == 0 && r.pool.selected() == 8);
    CHECK(parse_command("Go Exec 97").ok && parse_command("Go Exec 99").ok && parse_command("Go Exec 133").ok);
    CHECK(!parse_command("Go Exec 100").ok && !parse_command("Go Exec 200").ok && !parse_command("Flash Exec 1000").ok && !parse_command("Flash Exec").ok);
    // Delete Exec 101 vacía el botón y restaura el nombre de fábrica.
    r.pool.set_name(101, "Humo");
    run("Delete Exec 101");
    CHECK(r.pool.name(101) == "Sin asignar" && r.pool.cuelist(101)->cues().empty());
}

void test_script_notes() {
    Rig r;
    CHECK(r.cuelist.set_cue_prompt(1.0f, "Entra la actriz -> GO al portazo"));
    CHECK(!r.cuelist.set_cue_prompt(9.0f, "x"));
    ShowSettings settings;
    settings.script.script_text = "# Cabina\n- Tel. regidor";
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_notes.candileja.json").string();
    std::string error;
    CHECK(save_to_file(path, r.patch, r.presets, r.cuelist, &error, {&r.pool, &settings}));
    Rig b;
    ShowSettings loaded;
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&b.pool, &loaded}));
    CHECK(b.cuelist.find(1.0f)->prompt_text == "Entra la actriz -> GO al portazo" && loaded.script == settings.script);
    {
        const auto seg = parse_cue_links("Entra ella [cue 12] y luego [Cue 12.5]; no [cue x] ni [cue 3.] ni [cue 0]");
        std::vector<float> cues;
        std::string rebuilt;
        for (const auto& g : seg) {
            rebuilt += g.text;
            if (g.cue) cues.push_back(*g.cue);
        }
        CHECK(cues.size() == 2 && near(cues[0], 12.0f) && near(cues[1], 12.5f));
        CHECK(rebuilt == "Entra ella [cue 12] y luego [Cue 12.5]; no [cue x] ni [cue 3.] ni [cue 0]"); // sin pérdida de texto
        CHECK(parse_cue_links("sin enlaces").size() == 1 && !parse_cue_links("sin enlaces")[0].cue);
        CHECK(parse_cue_links("").empty());
    }
    CHECK(clamp_note(std::string(5000, 'a'), kMaxPromptTextLength).size() == kMaxPromptTextLength);
    std::filesystem::remove(path);
}

} // namespace

void test_simple_ergonomics() {
    // Goto con tiempo explícito: 0 = corte; sin tiempo respeta el del cue.
    Rig g;
    g.prog.deselect_all();
    g.prog.clear_values();
    g.prog.select_fixture(1);
    g.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.0f);
    g.cuelist.record_cue(2.0f, g.prog, 4.0f, 4.0f, 0.0f, false);
    CHECK(g.playback.goto_cue(1.0f, 0.0f));
    g.playback.tick(0.0f);
    CHECK(near(*g.playback.output_value(1, AttributeType::Dimmer), 1.0f));
    CHECK(g.playback.goto_cue(2.0f, 0.0f));
    CHECK(near(*g.playback.output_value(1, AttributeType::Dimmer), 0.0f)); // corte inmediato
    CHECK(g.playback.goto_cue(1.0f, 0.0f));
    CHECK(g.playback.goto_cue(2.0f));
    g.playback.tick(2.0f);
    CHECK(near(*g.playback.output_value(1, AttributeType::Dimmer), 0.5f)); // tiempo propio (4 s)
    CHECK(g.playback.goto_cue(1.0f, 0.0f) && g.playback.goto_cue(2.0f, 2.0f));
    g.playback.tick(1.0f);
    CHECK(near(*g.playback.output_value(1, AttributeType::Dimmer), 0.5f)); // Time explícito (2 s)

    const auto parsed = parse_command("Goto Cue 2 Time 1.5");
    CHECK(parsed.ok && parsed.command.kind == Command::Kind::GotoCue && parsed.command.fade && near(*parsed.command.fade, 1.5f));
    CHECK(parse_command("Goto 3").ok && !parse_command("Goto 3").command.fade);
    CHECK(!parse_command("Goto Cue 2 Time").ok && !parse_command("Goto Cue 2 Time -1").ok);

    // Exec Time individual: solo los ejecutores marcados siguen el tiempo maestro.
    Rig o;
    o.prog.deselect_all();
    o.prog.clear_values();
    o.prog.select_fixture(1);
    o.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.0f);
    o.cuelist.record_cue(2.0f, o.prog, 4.0f, 4.0f, 0.0f, false);
    o.pool.set_exec_time(true, 0.0f);
    CHECK(o.playback.goto_cue(1.0f, 0.0f));
    CHECK(o.pool.go(1)); // sin marcar: respeta 4 s
    o.playback.tick(1.0f);
    CHECK(*o.playback.output_value(1, AttributeType::Dimmer) > 0.5f);
    o.pool.set_uses_exec_time(1, true);
    CHECK(o.playback.goto_cue(1.0f, 0.0f));
    CHECK(o.pool.go(1)); // marcado: corte por Exec Time 0
    CHECK(near(*o.playback.output_value(1, AttributeType::Dimmer), 0.0f));

    // Preview: estado acumulado de cualquier cue sin tocar la salida.
    const auto before = *o.playback.output_value(1, AttributeType::Dimmer);
    const auto ghost = o.playback.preview_cue(1.0f);
    CHECK(ghost && near(ghost->at(attribute_key(1, AttributeType::Dimmer)), 1.0f));
    CHECK(near(*o.playback.output_value(1, AttributeType::Dimmer), before) && !o.playback.preview_cue(9.0f));
    CHECK(parse_command("Preview Cue 2").ok && parse_command("Preview Cue 2").command.flag);
    CHECK(parse_command("Preview Off").ok && !parse_command("Preview Off").command.flag && !parse_command("Preview Cue x").ok);

    // Blind: al salir, Prog Time funde desde el escenario; con 0 corta.
    Rig b;
    b.prog.deselect_all();
    b.prog.clear_values();
    b.pool.reset();
    b.playback.stop();
    b.prog.select_fixture(1);
    b.prog.set_blind(true);
    b.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 0); // a ciegas no sale
    b.prog.set_program_time(true, 2.0f);
    b.prog.set_blind(false);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 0); // t = 0 del fundido
    b.prog.advance(1.0f);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) > 100 && b.buffer.get_channel(0, 0) < 150);
    b.prog.advance(1.5f);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 255);
    b.prog.set_program_time(false, 0.0f);
    b.prog.set_blind(true);
    b.prog.set_blind(false);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 255); // Prog Time 0: corte

    // Clear con Prog Time: el programador se libera con crossfade; Clear Now / Prog Time 0 cortan en seco.
    b.prog.set_program_time(false, 0.0f);
    b.prog.select_fixture(1);
    b.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 255);
    b.prog.set_program_time(true, 2.0f);
    b.prog.clear_all();
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 255); // arranca el fundido
    b.prog.advance(1.0f);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) > 100 && b.buffer.get_channel(0, 0) < 150);
    b.prog.advance(1.5f);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 0 && !b.prog.has_values());
    b.prog.select_fixture(1);
    b.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    b.prog.clear_all(true);
    b.prog.apply(b.buffer);
    CHECK(b.buffer.get_channel(0, 0) == 0 && !b.prog.has_values());
    CHECK(parse_command("Clear Now").ok && parse_command("Clear Now").command.flag);
    CHECK(parse_command("Clear All Now").ok && parse_command("Clear All Now").command.flag && !parse_command("Clear All").command.flag);

    // Reset: ningún nombre residual, ni en el ejecutor 1.
    Rig n;
    n.pool.set_name(1, "Mi obra");
    n.pool.set_name(5, "Luces sala");
    n.pool.set_name(101, "Telón");
    n.pool.reset();
    CHECK(n.pool.name(1) == "Main" && n.pool.name(5) == ExecutorPool::default_name(5));
    CHECK(n.pool.name(101) == "Sin asignar");
}

int main() {
    test_button_ids();
    test_button_cli();
    test_pages_and_blocks();
    test_pages_cli();
    test_pages_persistence();
    test_pages_legacy_show();
    test_pages_midi();
    test_script_notes();
    test_mappings();
    test_modes();
    test_persistence();
    test_simple_ergonomics();
    if (g_failures == 0) std::puts("test_executors: OK");
    return g_failures == 0 ? 0 : 1;
}
