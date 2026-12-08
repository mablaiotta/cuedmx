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
#include <memory>
#include <string>
#include <vector>

#include "cuedmx/core/command_parser.hpp"
#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/core/layout_view.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/sub_fixture.hpp"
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

// Barra LED de 12 píxeles RGBW: Master (Dimmer + Shutter) y 12 celdas de 4 canales contiguas desde el canal 3.
std::shared_ptr<const FixtureProfile> bar_profile(int cells = 12) {
    FixtureProfile p{"Test", "Barra LED", 2, {{.attribute = AttributeType::Dimmer, .offset = 0}, {.attribute = AttributeType::Shutter, .offset = 1}}};
    const std::array<ChannelDefinition, 4> cell{{{.attribute = AttributeType::Red, .offset = 0},
                                                 {.attribute = AttributeType::Green, .offset = 1},
                                                 {.attribute = AttributeType::Blue, .offset = 2},
                                                 {.attribute = AttributeType::White, .offset = 3}}};
    add_cells(p, cell, cells, 2);
    return std::make_shared<const FixtureProfile>(std::move(p));
}

// Master Dimmer + 4 celdas con Dimmer y RGB propios.
std::shared_ptr<const FixtureProfile> dimmer_cells_profile(bool master_dimmer) {
    FixtureProfile p{"Test", "Celdas con dimmer", 0, {}};
    if (master_dimmer) p.channels.push_back({.attribute = AttributeType::Dimmer, .offset = 0});
    p.footprint = master_dimmer ? 1 : 0;
    const std::array<ChannelDefinition, 4> cell{{{.attribute = AttributeType::Dimmer, .offset = 0},
                                                 {.attribute = AttributeType::Red, .offset = 1},
                                                 {.attribute = AttributeType::Green, .offset = 2},
                                                 {.attribute = AttributeType::Blue, .offset = 3}}};
    add_cells(p, cell, 4, master_dimmer ? 1 : 0);
    return std::make_shared<const FixtureProfile>(std::move(p));
}

uint32_t cell(uint32_t fixture, uint32_t k) { return target_id(fixture, k); }

void test_ids() {
    const SubFixtureId a{1, 0}, b{1, 3}, c{2, 0};
    CHECK(a == SubFixtureId({1, 0}) && !(a == b));
    CHECK(a < b && b < c && !(c < b) && !(a < a));
    CHECK(to_target(a) == 1u && to_target(b) == (1u | (3u << kInstanceShift)));
    CHECK(from_target(to_target(b)) == b && target_fixture(to_target(b)) == 1u && target_instance(to_target(b)) == 3u);
    CHECK(target_fixture(cell(1048575, 4095)) == 1048575u && target_instance(cell(1048575, 4095)) == 4095u);

    CHECK(format_sub_fixture(a) == "1" && format_sub_fixture(b) == "1.3" && format_sub_fixture({12, 0}) == "12");
    CHECK(parse_sub_fixture("7") == SubFixtureId({7, 0}) && parse_sub_fixture("7.0") == SubFixtureId({7, 0}));
    CHECK(parse_sub_fixture("7.main") == SubFixtureId({7, 0}) && parse_sub_fixture("7.MAIN") == SubFixtureId({7, 0}) &&
          parse_sub_fixture("7.Main") == SubFixtureId({7, 0}));
    CHECK(parse_sub_fixture("12.34") == SubFixtureId({12, 34}) && parse_sub_fixture("1.4095") == SubFixtureId({1, 4095}));
    for (const char* bad : {"", ".", "1.", ".1", "a", "1.a", "1.4096", "-1", "1.-2", "1..2", "1.2.3", "2000000", "1.mainx"}) {
        CHECK(!parse_sub_fixture(bad).has_value());
    }
}

void test_profile_and_patch() {
    const auto profile = bar_profile();
    CHECK(profile->instance_count() == 12 && profile->footprint == 2 + 12 * 4 && profile->channels.size() == 2 + 48);
    CHECK(validate_profile(*profile).empty());
    // Celdas contiguas: la celda k ocupa 2 + (k-1)*4 .. +3, sin huecos ni solapes.
    for (const auto& ch : profile->channels) {
        if (ch.instance == 0) continue;
        const auto base = 2 + (ch.instance - 1) * 4;
        CHECK(ch.offset >= base && ch.offset < base + 4);
    }
    const auto red3 = std::find_if(profile->channels.begin(), profile->channels.end(),
                                   [](const ChannelDefinition& c) { return c.instance == 3 && c.attribute == AttributeType::Red; });
    CHECK(red3 != profile->channels.end() && red3->offset == 2 + 2 * 4);

    // Celdas con stride mayor que su ancho y canal de 16 bits.
    FixtureProfile wide{"Test", "Ancha", 0, {}};
    const std::array<ChannelDefinition, 2> tpl{{{.attribute = AttributeType::Dimmer, .offset = 0, .resolution = Resolution::Bit16, .fine_offset = 1},
                                                {.attribute = AttributeType::Red, .offset = 2}}};
    add_cells(wide, tpl, 3, 1, 5);
    CHECK(wide.instance_count() == 3 && wide.footprint == 1 + 2 * 5 + 3 && validate_profile(wide).empty());
    CHECK(wide.channels[2].instance == 2 && wide.channels[2].offset == 6 && wide.channels[2].fine_offset == 7);

    // Cabecera y celdas solapadas se detectan.
    FixtureProfile bad = *profile;
    bad.channels[0].offset = 5; // el Dimmer del Master cae sobre la celda 1
    CHECK(!validate_profile(bad).empty());
    bad = *profile;
    bad.channels.back().instance = 5000;
    CHECK(!validate_profile(bad).empty());

    // Parcheo contiguo y colisiones.
    PatchManager patch;
    CHECK(patch.patch_fixture(1, "Barra", profile, 0, 9));
    CHECK(!patch.patch_fixture(2, "Barra 2", profile, 0, 58)); // 9..58 ocupa el canal 59
    CHECK(patch.patch_fixture(2, "Barra 2", profile, 0, 59));
    CHECK(!patch.patch_fixture(kMaxFixtureId + 1, "Id enorme", profile, 1, 0)); // los bits altos son la instancia
    CHECK(patch.patch_fixture(kMaxFixtureId, "Id máximo", profile, 1, 0));
    // Destinos.
    CHECK(patch.get_fixture(cell(1, 5)) == patch.get_fixture(1));
    CHECK(patch.has_target(1) && patch.has_target(cell(1, 12)) && !patch.has_target(cell(1, 13)) && !patch.has_target(cell(9, 1)));
    CHECK(patch.get_fixture(cell(kMaxFixtureId, 3)) == patch.get_fixture(kMaxFixtureId));

    // DMX: valores por celda salen en sus canales.
    UniverseBuffer buffer;
    Fixture f(1, "Barra", profile, 0, 9);
    f.set_attribute(AttributeType::Red, 3, 1.0f);
    f.set_attribute(AttributeType::White, 12, 0.5f);
    f.set_attribute(AttributeType::Dimmer, 0, 1.0f);
    f.render(buffer);
    CHECK(buffer.get_channel(0, 9) == 255);                       // Master Dimmer
    CHECK(buffer.get_channel(0, 9 + 2 + 2 * 4 + 0) == 255);       // celda 3, rojo
    CHECK(buffer.get_channel(0, 9 + 2 + 2 * 4 + 1) == 0);         // celda 3, verde
    CHECK(buffer.get_channel(0, 9 + 2 + 11 * 4 + 3) == 128);      // celda 12, blanco
    CHECK(f.has_attribute(AttributeType::Red, 3) && !f.has_attribute(AttributeType::Red, 0) && near(f.get_attribute(AttributeType::Red, 3), 1.0f));
    CHECK(f.has_attribute(AttributeType::Red) && !f.has_attribute(AttributeType::Red, 13));
}

std::size_t count_cells(const Programmer& prog) {
    return static_cast<std::size_t>(std::count_if(prog.selection().begin(), prog.selection().end(), [](uint32_t t) { return target_instance(t) != 0; }));
}

void test_selection_and_cli() {
    PatchManager patch;
    patch.patch_fixture(1, "Barra", bar_profile(), 0, 0);
    patch.patch_fixture(2, "Barra 2", bar_profile(), 0, 60);
    patch.patch_fixture(3, "Par", std::make_shared<const FixtureProfile>(FixtureProfile{"T", "Par", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}}), 0, 200);
    Programmer prog(patch);
    CommandContext ctx{prog};
    ctx.patch = &patch;
    const auto run = [&](const char* line) {
        const auto parsed = parse_command(line);
        CHECK(parsed.ok);
        return parsed.ok ? execute_command(parsed.command, ctx) : parsed.error;
    };

    // FIXTURE 1: aparato entero (Master + 12 celdas), el Master primero.
    CHECK(run("FIXTURE 1 PLEASE").starts_with("Selección: 1 fixture(s), 12 celda(s)"));
    CHECK(prog.selection().size() == 13 && prog.selection()[0] == 1u && prog.selection()[1] == cell(1, 1) && prog.selection()[12] == cell(1, 12));
    CHECK(prog.is_fixture_selected(1) && prog.is_selected(1) && prog.is_selected(cell(1, 7)));

    // FIXTURE 1.1: una celda.
    CHECK(run("FIXTURE 1.1 PLEASE").starts_with("Selección: 1 fixture(s), 1 celda(s)"));
    CHECK(prog.selection().size() == 1 && prog.selection()[0] == cell(1, 1) && !prog.is_selected(1) && prog.is_fixture_selected(1));

    // FIXTURE 1.1 THRU 1.6 y variantes.
    run("FIXTURE 1.1 THRU 1.6 PLEASE");
    CHECK(prog.selection().size() == 6 && count_cells(prog) == 6 && prog.selection().front() == cell(1, 1) && prog.selection().back() == cell(1, 6));
    run("FIXTURE 1.1 THRU 1.4");
    CHECK(prog.selection().size() == 4);
    run("fixture 1.5 thru 1.2"); // extremos invertidos
    CHECK(prog.selection().size() == 4 && prog.is_selected(cell(1, 2)) && prog.is_selected(cell(1, 5)));

    // Master solo: 1.0 y 1.MAIN.
    run("FIXTURE 1.0 PLEASE");
    CHECK(prog.selection().size() == 1 && prog.selection()[0] == 1u);
    run("FIXTURE 1.MAIN PLEASE");
    CHECK(prog.selection().size() == 1 && prog.selection()[0] == 1u && count_cells(prog) == 0);
    run("fixture 1.main + 1.3");
    CHECK(prog.selection().size() == 2 && prog.is_selected(1) && prog.is_selected(cell(1, 3)));

    // Sumas y restas con aparatos enteros y celdas.
    run("fixture 1 - 1.3");
    CHECK(prog.selection().size() == 12 && !prog.is_selected(cell(1, 3)) && prog.is_selected(cell(1, 4)));
    run("fixture 1.1 + 3");
    CHECK(prog.selection().size() == 2 && prog.is_selected(cell(1, 1)) && prog.is_selected(3));
    run("fixture 1 thru 3");
    CHECK(prog.selection().size() == 13 + 13 + 1);
    run("fixture 1 thru 3 - 2");
    CHECK(prog.selection().size() == 13 + 1 && !prog.is_fixture_selected(2));

    // Aparatos simples: exactamente como antes.
    run("fixture 3");
    CHECK(prog.selection().size() == 1 && prog.selection()[0] == 3u);

    // Errores de sintaxis.
    for (const char* bad : {"fixture 1.1 thru 2.3", "fixture 1.1 thru 5", "fixture 1 thru 2.3", "fixture 1. at 50", "fixture a.1", "fixture 1.x"}) {
        CHECK(!parse_command(bad).ok);
    }
    // Una celda que no existe no selecciona nada.
    run("fixture 1.99");
    CHECK(prog.selection().empty());
    run("fixture 1.13");
    CHECK(prog.selection().empty());

    // Valores a sub-instancias.
    run("fixture 1.1 thru 1.3 red at 100");
    CHECK(near(prog.get_value(cell(1, 1), AttributeType::Red).value_or(-1), 1.0f) && near(prog.get_value(cell(1, 3), AttributeType::Red).value_or(-1), 1.0f));
    CHECK(!prog.get_value(cell(1, 4), AttributeType::Red) && !prog.get_value(1, AttributeType::Red)); // el Master no tiene rojo
    run("fixture 1.0 at 50");
    CHECK(near(prog.get_value(1, AttributeType::Dimmer).value_or(-1), 0.5f) && !prog.get_value(cell(1, 1), AttributeType::Dimmer));
    run("fixture 2 red at 25"); // aparato entero: solo las 12 celdas tienen rojo
    CHECK(near(prog.get_value(cell(2, 12), AttributeType::Red).value_or(-1), 0.25f) && !prog.get_value(2, AttributeType::Red));
    CHECK(prog.get_value(cell(2, 1), AttributeType::Red) && prog.get_value(cell(2, 7), AttributeType::Red));

    // Full / Out / At sobre la máscara de celdas: las celdas vecinas del mismo aparato no cambian.
    prog.clear_values();
    run("fixture 1.1 thru 1.12 PLEASE");
    CHECK(prog.selection().size() == 12 && prog.selection().back() == cell(1, 12));
    run("1.1 + 1.3 PLEASE");
    CHECK(prog.selection().size() == 2 && prog.is_selected(cell(1, 1)) && prog.is_selected(cell(1, 3)) && !prog.is_selected(cell(1, 2)));
    run("red at full");
    CHECK(near(prog.get_value(cell(1, 1), AttributeType::Red).value_or(-1), 1.0f) && near(prog.get_value(cell(1, 3), AttributeType::Red).value_or(-1), 1.0f));
    CHECK(!prog.get_value(cell(1, 2), AttributeType::Red) && !prog.get_value(cell(1, 4), AttributeType::Red));
    run("fixture 1.3 red at 0");
    CHECK(near(prog.get_value(cell(1, 3), AttributeType::Red).value_or(-1), 0.0f) && near(prog.get_value(cell(1, 1), AttributeType::Red).value_or(-1), 1.0f));
}

float out(UniverseBuffer& b, int channel) { return static_cast<float>(b.get_channel(0, static_cast<uint16_t>(channel))); }

void test_output_masters() {
    // A) Master Dimmer + celdas RGBW: el Grand Master escala el Master; el color de las celdas no se toca.
    {
        PatchManager patch;
        patch.patch_fixture(1, "Barra", bar_profile(), 0, 0);
        Programmer prog(patch);
        UniverseBuffer buffer;
        prog.select_fixture(1);
        prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
        prog.set_attribute_for_selected(AttributeType::Red, 1.0f);
        prog.apply(buffer, nullptr, 1.0f);
        CHECK(out(buffer, 0) == 255 && out(buffer, 2) == 255 && out(buffer, 2 + 4 * 11) == 255);
        prog.apply(buffer, nullptr, 0.5f);
        CHECK(out(buffer, 0) == 128);                                // Master Dimmer escalado
        CHECK(out(buffer, 2) == 255 && out(buffer, 2 + 4 * 5) == 255); // las celdas conservan su color
    }
    // B) Master Dimmer + celdas con Dimmer propio: el Grand Master solo escala el Master (no se multiplica dos veces).
    {
        PatchManager patch;
        patch.patch_fixture(1, "Celdas", dimmer_cells_profile(true), 0, 0);
        Programmer prog(patch);
        UniverseBuffer buffer;
        prog.select_fixture(1);
        prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f); // Master + 4 celdas
        prog.apply(buffer, nullptr, 0.5f);
        CHECK(out(buffer, 0) == 128);
        for (int k = 0; k < 4; ++k) CHECK(out(buffer, 1 + 4 * k) == 255);
    }
    // C) Sin Master Dimmer: el Grand Master escala los dimmers de las celdas.
    {
        PatchManager patch;
        patch.patch_fixture(1, "Celdas", dimmer_cells_profile(false), 0, 0);
        Programmer prog(patch);
        UniverseBuffer buffer;
        prog.select_fixture(1);
        prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
        prog.apply(buffer, nullptr, 0.5f);
        for (int k = 0; k < 4; ++k) CHECK(out(buffer, 4 * k) == 128);
    }
    // D) Highlight de una sola celda: abre su canal y el Master, y deja las otras celdas como estaban.
    {
        PatchManager patch;
        patch.patch_fixture(1, "Barra", bar_profile(), 0, 0);
        Programmer prog(patch);
        UniverseBuffer buffer;
        prog.select_target(cell(1, 2));
        prog.set_highlight(true);
        prog.apply(buffer, nullptr, 1.0f);
        CHECK(out(buffer, 0) == 255);                              // Master Dimmer abierto
        CHECK(out(buffer, 2 + 4 * 1) == 255 && out(buffer, 2 + 4 * 1 + 3) == 255); // celda 2 en Highlight
        CHECK(out(buffer, 2) == 0 && out(buffer, 2 + 4 * 2) == 0);                  // celdas 1 y 3 intactas
    }
    // E) Solo: un aparato con una celda seleccionada no se apaga.
    {
        PatchManager patch;
        patch.patch_fixture(1, "Dimmer celdas", dimmer_cells_profile(true), 0, 0);
        patch.patch_fixture(2, "Otro", dimmer_cells_profile(true), 0, 20);
        Programmer prog(patch);
        UniverseBuffer buffer;
        prog.select_fixture(1);
        prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
        prog.select_fixture(2);
        prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
        prog.deselect_all();
        prog.select_target(cell(1, 3));
        prog.set_solo(true);
        prog.apply(buffer, nullptr, 1.0f);
        CHECK(out(buffer, 0) == 255 && out(buffer, 20) == 0 && out(buffer, 21) == 0);
    }
}

void test_playback_and_showfile() {
    PatchManager patch;
    patch.patch_fixture(1, "Barra", bar_profile(), 0, 0);
    Programmer prog(patch);
    PresetManager presets;
    Cuelist main_list;
    PlaybackEngine playback(main_list, presets, patch, prog);
    ExecutorPool pool(main_list, playback, presets, patch, prog);
    UniverseBuffer buffer;

    prog.select_target(cell(1, 2));
    prog.set_attribute_for_selected(AttributeType::Red, 1.0f);
    prog.select_target(1);
    prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    CHECK(main_list.record_cue(1.0f, prog, 0.0f, 0.0f, 0.0f, false) != nullptr);
    const Cue* cue = main_list.find(1.0f);
    CHECK(cue && cue->values.contains(cell(1, 2)) && cue->values.at(cell(1, 2)).contains(AttributeType::Red) && cue->values.contains(1));
    prog.clear_values();
    prog.deselect_all();

    CHECK(pool.go(1));
    pool.update(0.1f, buffer);
    CHECK(out(buffer, 0) == 255);            // Master Dimmer del cue
    CHECK(out(buffer, 2 + 4 * 1) == 255);    // rojo de la celda 2
    CHECK(out(buffer, 2) == 0 && out(buffer, 2 + 4 * 2) == 0); // el resto de celdas, apagadas

    // El show conserva el perfil multizona, los destinos de los cues y vuelve a reproducirse igual.
    ShowSettings settings;
    ShowExtras extras;
    extras.executors = &pool;
    extras.settings = &settings;
    const auto json = serialize_show(patch, presets, main_list, extras);
    PatchManager patch2;
    Programmer prog2(patch2);
    PresetManager presets2;
    Cuelist list2;
    PlaybackEngine playback2(list2, presets2, patch2, prog2);
    ExecutorPool pool2(list2, playback2, presets2, patch2, prog2);
    ShowSettings settings2;
    ShowExtras extras2;
    extras2.executors = &pool2;
    extras2.settings = &settings2;
    std::string error;
    CHECK(deserialize_show(json, patch2, presets2, list2, &error, extras2));
    const Fixture* f = patch2.get_fixture(1);
    CHECK(f && f->profile->instance_count() == 12 && f->profile->channels.size() == bar_profile()->channels.size());
    for (std::size_t i = 0; i < f->profile->channels.size(); ++i) {
        CHECK(f->profile->channels[i].instance == bar_profile()->channels[i].instance && f->profile->channels[i].offset == bar_profile()->channels[i].offset);
    }
    const Cue* cue2 = list2.find(1.0f);
    CHECK(cue2 && cue2->values.contains(cell(1, 2)) && near(cue2->values.at(cell(1, 2)).at(AttributeType::Red).raw_value, 1.0f));
    UniverseBuffer buffer2;
    CHECK(pool2.go(1));
    pool2.update(0.1f, buffer2);
    CHECK(out(buffer2, 2 + 4 * 1) == 255 && out(buffer2, 0) == 255);
}

void test_layout_pool() {
    std::vector<LayoutView> pool{make_default_layout()};
    CHECK(pool.size() == 1 && pool[0].id == 1 && pool[0].name == "General" && pool[0].auto_place);
    // Crear: vacío y copia.
    pool[0].positions[1] = {0.2f, 0.3f};
    pool[0].objects.push_back({LayoutObjectKind::Label, "Truss", 0.5f, 0.1f, 0.0f, 0.0f, 0xFFFFFFFFu, 0, {}});
    pool[0].camera_set = true;
    pool[0].zoom = 1.5f;
    const uint32_t empty = add_layout(pool, "Móviles");
    CHECK(empty == 2 && find_layout(pool, 2) && find_layout(pool, 2)->positions.empty() && !find_layout(pool, 2)->auto_place && find_layout(pool, 2)->name == "Móviles");
    const uint32_t copy = add_layout(pool, "", 1);
    CHECK(copy == 3 && find_layout(pool, 3)->name == "General (copia)" && find_layout(pool, 3)->positions.size() == 1 && find_layout(pool, 3)->objects.size() == 1);
    // La copia es independiente.
    find_layout(pool, 3)->positions[1].x = 0.9f;
    CHECK(near(find_layout(pool, 1)->positions[1].x, 0.2f));
    CHECK(add_layout(pool, "", 99) == 0); // origen inexistente
    CHECK(add_layout(pool, "")  == 4 && find_layout(pool, 4)->name == "Layout 4");
    // Renombrar.
    CHECK(rename_layout(pool, 2, "  Píxeles \t") && find_layout(pool, 2)->name == "Píxeles");
    CHECK(!rename_layout(pool, 2, "   ") && !rename_layout(pool, 2, "") && !rename_layout(pool, 77, "X") && find_layout(pool, 2)->name == "Píxeles");
    // Eliminar: nunca el último; los IDs no se reutilizan.
    CHECK(remove_layout(pool, 2) && !find_layout(pool, 2) && pool.size() == 3);
    CHECK(next_layout_id(pool) == 5 && add_layout(pool, "Nuevo") == 5);
    CHECK(!remove_layout(pool, 99));
    while (pool.size() > 1) CHECK(remove_layout(pool, pool.back().id));
    CHECK(!remove_layout(pool, pool[0].id) && pool.size() == 1);
    // Límite del pool.
    while (pool.size() < kMaxLayouts) CHECK(add_layout(pool, "") != 0);
    CHECK(add_layout(pool, "uno más") == 0 && pool.size() == kMaxLayouts);

    // normalize_layouts: vacío -> uno por defecto; IDs repetidos o nulos -> libres; nombres vacíos -> "Layout N".
    std::vector<LayoutView> messy;
    normalize_layouts(messy);
    CHECK(messy.size() == 1 && messy[0].id == 1);
    const auto make = [](uint32_t id, const char* name) {
        LayoutView v;
        v.id = id;
        v.name = name;
        return v;
    };
    messy = {make(3, "A"), make(3, ""), make(0, "C")};
    normalize_layouts(messy);
    CHECK(messy[0].id == 3 && messy[1].id == 4 && messy[2].id == 5 && messy[1].name == "Layout 4");
}

void test_layout_persistence() {
    PatchManager patch;
    patch.patch_fixture(1, "Barra", bar_profile(), 0, 0);
    patch.patch_fixture(2, "Barra 2", bar_profile(), 0, 60);
    PresetManager presets;
    Cuelist cuelist;
    ShowSettings settings;
    settings.layouts.clear();
    settings.layouts = {make_default_layout()};
    settings.layouts[0].positions = {{1, {0.25f, 0.75f}}, {2, {-0.5f, 1.8f}}};
    add_layout(settings.layouts, "Móviles");
    add_layout(settings.layouts, "Píxeles", 1);
    LayoutView& pixels = settings.layouts[2];
    pixels.camera_set = true;
    pixels.pan_x = -0.25f;
    pixels.pan_y = 0.125f;
    pixels.zoom = 2.5f;
    pixels.positions.erase(2);
    pixels.objects = {{LayoutObjectKind::Rect, "Barra frontal", 0.5f, 0.5f, 0.6f, 0.1f, 0x336699C8u, 0, {}},
                      {LayoutObjectKind::GroupButton, "Mitad", 0.1f, 0.9f, 0.1f, 0.06f, 0x2E7D5BFFu, 0, {1, cell(1, 1), cell(1, 2)}},
                      {LayoutObjectKind::PresetButton, "Cálido", 0.3f, 0.9f, 0.1f, 0.06f, 0xC9822BFFu, 3, {}}};
    settings.layouts[1].objects = {{LayoutObjectKind::Label, "Vara 1", 0.5f, 0.1f, 0.0f, 0.0f, 0xE6E6EBFFu, 0, {}}};

    ShowExtras extras;
    extras.settings = &settings;
    const auto json = serialize_show(patch, presets, cuelist, extras);
    const auto* saved = json.find("settings");
    CHECK(saved && saved->find("layouts") && saved->find("layouts")->as_array().size() == 3);
    CHECK(saved->find("layout_objects") == nullptr); // formato nuevo: nada del esquema anterior

    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    ShowSettings loaded;
    ShowExtras extras2;
    extras2.settings = &loaded;
    std::string error;
    CHECK(deserialize_show(json, patch2, presets2, cuelist2, &error, extras2));
    CHECK(loaded.layouts == settings.layouts); // posiciones (incluso fuera de 0..1), cámara, objetos y banderas
    CHECK(loaded.layouts[2].camera_set && near(loaded.layouts[2].zoom, 2.5f) && !loaded.layouts[0].camera_set);
    CHECK(loaded.layouts[2].objects[1].fixtures == std::vector<uint32_t>({1, cell(1, 1), cell(1, 2)})); // grupos con celdas
    CHECK(loaded.layouts[0].auto_place && !loaded.layouts[1].auto_place);

    // Migración: un show de un solo layout (posiciones en cada fixture + settings.layout_objects).
    ShowSettings plain;
    ShowExtras plain_extras;
    plain_extras.settings = &plain;
    std::string text = serialize_show(patch, presets, cuelist, plain_extras).dump();
    const auto replace_first = [&](const std::string& from, const std::string& to) {
        const auto pos = text.find(from);
        CHECK(pos != std::string::npos);
        if (pos != std::string::npos) text.replace(pos, from.size(), to);
    };
    replace_first("\"layouts\":", "\"layouts_ignorado\":");
    replace_first("\"dmx_address\":0", "\"dmx_address\":0,\"layout\":[0.25,0.75]");
    replace_first("\"pro_pin\":\"1234\"", "\"pro_pin\":\"1234\",\"layout_objects\":[{\"kind\":\"label\",\"text\":\"Foro\",\"x\":0.5,\"y\":0.05,\"w\":0,\"h\":0,\"color\":\"#E6E6EBFF\"}]");
    const auto legacy = json::parse(text);
    CHECK(legacy.has_value());
    PatchManager patch3;
    PresetManager presets3;
    Cuelist cuelist3;
    ShowSettings migrated;
    ShowExtras extras3;
    extras3.settings = &migrated;
    CHECK(legacy && deserialize_show(*legacy, patch3, presets3, cuelist3, &error, extras3));
    CHECK(migrated.layouts.size() == 1 && migrated.layouts[0].auto_place && migrated.layouts[0].name == "General");
    CHECK(migrated.layouts[0].positions.size() == 1 && migrated.layouts[0].positions.contains(1) && near(migrated.layouts[0].positions.at(1).x, 0.25f) &&
          near(migrated.layouts[0].positions.at(1).y, 0.75f));
    CHECK(migrated.layouts[0].objects.size() == 1 && migrated.layouts[0].objects[0].text == "Foro");

    // Show sin sección "settings" (muy antiguo): igualmente un layout general con las posiciones de los fixtures.
    std::string no_settings = serialize_show(patch, presets, cuelist, plain_extras).dump();
    CHECK(deserialize_show(*json::parse(no_settings), patch3, presets3, cuelist3, &error, extras3) && migrated.layouts.size() == 1);

    // Layouts corruptos: se rechaza el show sin tocar el estado.
    for (const char* bad : {R"([{"id":1,"name":"A","camera":{"pan_x":0,"pan_y":0,"zoom":0}}])", R"([{"id":1,"name":"A","positions":"x"}])",
                            R"([{"id":1,"name":"A","positions":[{"fixture":1,"x":1e9,"y":0}]}])", R"([{"id":0,"name":"A"}])", R"({"id":1})",
                            R"([{"id":1,"name":"A","objects":[{"kind":"nope"}]}])"}) {
        auto corrupt = serialize_show(patch, presets, cuelist, extras);
        json::Value s = *corrupt.find("settings");
        s.set("layouts", *json::parse(bad));
        corrupt.set("settings", std::move(s));
        ShowSettings untouched;
        untouched.layouts[0].name = "Intacto";
        ShowExtras extras_bad;
        extras_bad.settings = &untouched;
        CHECK(!deserialize_show(corrupt, patch3, presets3, cuelist3, &error, extras_bad) && untouched.layouts[0].name == "Intacto");
    }
    // IDs repetidos en el archivo: se reparan al cargar.
    {
        auto dup = serialize_show(patch, presets, cuelist, extras);
        json::Value s = *dup.find("settings");
        s.set("layouts", *json::parse(R"([{"id":2,"name":"A"},{"id":2,"name":"B"}])"));
        dup.set("settings", std::move(s));
        ShowSettings fixed;
        ShowExtras extras_fixed;
        extras_fixed.settings = &fixed;
        CHECK(deserialize_show(dup, patch3, presets3, cuelist3, &error, extras_fixed) && fixed.layouts.size() == 2 && fixed.layouts[0].id != fixed.layouts[1].id);
    }
}

} // namespace

int main() {
    test_ids();
    test_profile_and_patch();
    test_selection_and_cli();
    test_output_masters();
    test_playback_and_showfile();
    test_layout_pool();
    test_layout_persistence();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_sub_fixtures: OK");
    return EXIT_SUCCESS;
}
