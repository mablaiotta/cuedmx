// SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// SPDX-License-Identifier: AGPL-3.0-or-later
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "cuedmx/core/command_parser.hpp"
#include "cuedmx/core/fixture.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/programmer.hpp"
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

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

std::shared_ptr<const FixtureProfile> dimmer_profile() {
    return std::make_shared<const FixtureProfile>(
        FixtureProfile{"Test", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}});
}

std::shared_ptr<const FixtureProfile> head_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "Head", 4,
        {
            {.attribute = AttributeType::Pan, .offset = 0, .resolution = Resolution::Bit16, .default_value = 0.5f,
             .highlight_value = 0.5f},
            {.attribute = AttributeType::Dimmer, .offset = 2},
            {.attribute = AttributeType::Red, .offset = 3, .default_value = 0.0f, .highlight_value = 1.0f},
        }});
}

// ---------------------------------------------------------------- Parser

void test_parser() {
    {
        const auto r = parse_command("Fixture 1");
        CHECK(r.ok);
        CHECK(r.command.kind == Command::Kind::Program);
        CHECK(r.command.selection.size() == 1);
        CHECK(r.command.selection[0].from == 1 && r.command.selection[0].to == 1);
        CHECK(!r.command.value);
    }
    {
        const auto r = parse_command("fixture 1 THRU 10 At Full Please");
        CHECK(r.ok);
        CHECK(r.command.selection.size() == 1);
        CHECK(r.command.selection[0].from == 1 && r.command.selection[0].to == 10);
        CHECK(!r.command.attribute);
        CHECK(r.command.value && near(*r.command.value, 1.0f));
    }
    {
        const auto r = parse_command("Fixture 1 + 3 Thru 5 - 4 at 50");
        CHECK(r.ok);
        CHECK(r.command.selection.size() == 3);
        CHECK(r.command.selection[0].add && r.command.selection[0].from == 1);
        CHECK(r.command.selection[1].add && r.command.selection[1].from == 3 && r.command.selection[1].to == 5);
        CHECK(!r.command.selection[2].add && r.command.selection[2].from == 4);
        CHECK(r.command.value && near(*r.command.value, 0.5f));
    }
    {
        const auto r = parse_command("Fixture 1+2"); // operador sin espacios
        CHECK(r.ok && r.command.selection.size() == 2 && r.command.selection[1].from == 2);
    }
    {
        const auto r = parse_command("Fixture 2 Red At 100 Enter");
        CHECK(r.ok);
        CHECK(r.command.attribute == AttributeType::Red);
        CHECK(r.command.value && near(*r.command.value, 1.0f));
    }
    {
        const auto r = parse_command("pan at 12.5");
        CHECK(r.ok);
        CHECK(r.command.selection.empty());
        CHECK(r.command.attribute == AttributeType::Pan);
        CHECK(r.command.value && near(*r.command.value, 0.125f));
    }
    {
        const auto r = parse_command("At Zero");
        CHECK(r.ok && r.command.value && near(*r.command.value, 0.0f));
    }
    CHECK(parse_command("Clear").command.kind == Command::Kind::Clear);
    {
        const auto r = parse_command("Highlight ON");
        CHECK(r.ok && r.command.kind == Command::Kind::Highlight && r.command.flag);
    }
    {
        const auto r = parse_command("solo off");
        CHECK(r.ok && r.command.kind == Command::Kind::Solo && !r.command.flag);
    }
    {
        const auto r = parse_command("   ");
        CHECK(r.ok && r.command.kind == Command::Kind::Empty);
    }

    // Errores de sintaxis.
    const char* invalid[] = {
        "Fixture",              // falta ID
        "Fixture abc",          // ID no numérico
        "Fixture 1 Thru",       // falta fin de rango
        "Fixture 1 +",          // falta término
        "Fixture 1 At",         // falta valor
        "Fixture 1 At 150",     // fuera de rango
        "Fixture 1 At mucho",   // valor inválido
        "Fixture 1 Banana At 5", // atributo desconocido
        "Fixture 1 Red 50",     // falta At
        "Fixture 1 At 50 60",   // token sobrante
        "Highlight",            // falta On/Off
        "Clear 5",              // argumentos sobrantes
        "Blink",                // comando desconocido
    };
    for (const char* in : invalid) {
        const auto r = parse_command(in);
        if (r.ok) std::fprintf(stderr, "  aceptado indebidamente: '%s'\n", in);
        CHECK(!r.ok && !r.error.empty());
    }
}

// ---------------------------------------------------------------- Programmer

struct Rig {
    PatchManager patch;
    Programmer prog{patch};
    Rig() {
        patch.patch_fixture(1, "D1", dimmer_profile(), 0, 0);
        patch.patch_fixture(2, "D2", dimmer_profile(), 0, 1);
        patch.patch_fixture(3, "D3", dimmer_profile(), 0, 2);
        patch.patch_fixture(101, "H1", head_profile(), 0, 10);
    }
};

void test_selection() {
    Rig rig;
    CHECK(rig.prog.select_range(1, 101) == 4);
    rig.prog.deselect_range(2, 3);
    CHECK(rig.prog.is_selected(1) && !rig.prog.is_selected(2) && rig.prog.is_selected(101));
    CHECK(!rig.prog.select_fixture(50)); // no parcheado
    CHECK(rig.prog.selection().size() == 2);

    // Selección vía comando completo.
    const auto r = parse_command("Fixture 1 Thru 3 - 2 + 101 At 40");
    CHECK(r.ok);
    execute_command(r.command, rig.prog);
    CHECK(rig.prog.selection().size() == 3 && !rig.prog.is_selected(2));
    CHECK(rig.prog.get_value(101, AttributeType::Dimmer) && near(*rig.prog.get_value(101, AttributeType::Dimmer), 0.4f));
    CHECK(!rig.prog.get_value(2, AttributeType::Dimmer));
}

void test_clear_steps() {
    Rig rig;
    rig.patch.get_fixture(3)->set_attribute(AttributeType::Dimmer, 0.7f); // estado "de patch"
    rig.prog.select_fixture(1);
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);

    CHECK(rig.prog.clear() == Programmer::ClearStep::Deselected);
    CHECK(rig.prog.selection().empty() && rig.prog.has_values());

    CHECK(rig.prog.clear() == Programmer::ClearStep::ValuesCleared);
    CHECK(!rig.prog.has_values());
    CHECK(near(rig.patch.get_fixture(3)->get_attribute(AttributeType::Dimmer), 0.7f));

    CHECK(rig.prog.clear() == Programmer::ClearStep::Reset);
    CHECK(near(rig.patch.get_fixture(3)->get_attribute(AttributeType::Dimmer), 0.0f));
}

void test_priority() {
    Rig rig;
    static UniverseBuffer buffer;

    // LTP: el valor tocado sustituye al default (Pan 0.5 -> 0.25).
    rig.prog.select_fixture(101);
    rig.prog.set_attribute_for_selected(AttributeType::Pan, 0.25f);
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 10) == 0x40); // 0.25 * 65535 = 16384 = 0x4000
    CHECK(buffer.get_channel(0, 11) == 0x00);

    // Jerarquía estricta: el Dimmer del programador manda sobre el patch (puede bajarlo).
    rig.patch.get_fixture(1)->set_attribute(AttributeType::Dimmer, 0.8f);
    rig.prog.deselect_all();
    rig.prog.select_fixture(1);
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.2f);
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 0) == 51); // 0.2
    rig.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 0) == 255);

    // Sin valores de programador se renderiza el patch.
    rig.prog.clear_values();
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 0) == 204);
}

void test_highlight_and_solo() {
    Rig rig;
    static UniverseBuffer buffer;
    rig.prog.select_fixture(101);
    rig.prog.set_attribute_for_selected(AttributeType::Red, 0.1f);
    rig.prog.set_highlight(true);
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 12) == 255); // Dimmer highlight
    CHECK(buffer.get_channel(0, 13) == 255); // Red highlight
    CHECK(buffer.get_channel(0, 0) == 0);    // no seleccionado: sin cambios
    CHECK(near(*rig.prog.get_value(101, AttributeType::Red), 0.1f)); // valor grabable intacto
    CHECK(!rig.prog.get_value(101, AttributeType::Dimmer));

    rig.prog.set_highlight(false);
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 12) == 0);
    CHECK(buffer.get_channel(0, 13) == 26); // 0.1

    // Solo: intensidad de los no seleccionados a 0.
    rig.patch.get_fixture(1)->set_attribute(AttributeType::Dimmer, 1.0f);
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 0) == 255);
    rig.prog.set_solo(true);
    rig.prog.apply(buffer);
    CHECK(buffer.get_channel(0, 0) == 0);
    CHECK(buffer.get_channel(0, 13) == 26);
}

// Foco: blanco pleno por encima del Grand Master, sin tocar el programador; al quitarlo vuelve lo previo.
void test_focus() {
    Rig rig;
    static UniverseBuffer buffer;
    rig.prog.select_fixture(101);
    rig.prog.set_attribute_for_selected(AttributeType::Red, 0.1f);
    rig.prog.set_focus(101, true);
    rig.prog.set_focus(101, true); // idempotente
    CHECK(rig.prog.focused(101) && !rig.prog.focused(1));
    rig.prog.apply(buffer, nullptr, 0.0f); // Grand Master a 0 (o Blackout)
    CHECK(buffer.get_channel(0, 12) == 255); // Dimmer
    CHECK(buffer.get_channel(0, 13) == 255); // Red (blanco en RGB)
    CHECK(buffer.get_channel(0, 10) == 0x80); // Pan sin cambios
    CHECK(buffer.get_channel(0, 0) == 0);     // otro fixture
    CHECK(near(*rig.prog.get_value(101, AttributeType::Red), 0.1f));
    CHECK(!rig.prog.get_value(101, AttributeType::Dimmer));

    rig.prog.set_focus(101, false);
    rig.prog.apply(buffer);
    CHECK(!rig.prog.focused(101));
    CHECK(buffer.get_channel(0, 12) == 0);
    CHECK(buffer.get_channel(0, 13) == 26);
}

// Pan/Tilt + Fine en canales de 8 bits separados y canal Dummy de relleno.
void test_fine_and_dummy() {
    PatchManager patch;
    const auto profile = std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "Spot 8+8", 6,
        {
            {.attribute = AttributeType::Pan, .offset = 0, .default_value = 0.5f},
            {.attribute = AttributeType::PanFine, .offset = 1},
            {.attribute = AttributeType::Dimmer, .offset = 2},
            {.attribute = AttributeType::Dummy, .offset = 3, .default_value = 0.2f, .highlight_value = 1.0f},
            {.attribute = AttributeType::Tilt, .offset = 4},
            {.attribute = AttributeType::TiltFine, .offset = 5},
        }});
    CHECK(patch.patch_fixture(1, "Spot", profile, 0, 0));
    Programmer prog(patch);
    UniverseBuffer buffer;

    // Por defecto: Pan 0.5 -> 0x7FFF repartido en Coarse/Fine; Dummy con su valor fijo (0.2 -> 51).
    prog.apply(buffer);
    CHECK(buffer.get_channel(0, 0) == 0x80 && buffer.get_channel(0, 1) == 0x00);
    CHECK(buffer.get_channel(0, 3) == 51);

    CHECK(prog.select_fixture(1));
    CHECK(prog.set_attribute_for_selected(AttributeType::Pan, 0.25f) == 1);
    CHECK(prog.set_attribute(1, AttributeType::Tilt, 1.0f));
    // Los atributos derivados y el Dummy no se programan directamente.
    CHECK(!prog.set_attribute(1, AttributeType::PanFine, 1.0f));
    CHECK(!prog.set_attribute(1, AttributeType::Dummy, 1.0f));
    CHECK(prog.set_attribute_for_selected(AttributeType::Dummy, 1.0f) == 0);
    prog.apply(buffer);
    const uint16_t pan = to_dmx16(0.25f);
    CHECK(buffer.get_channel(0, 0) == (pan >> 8) && buffer.get_channel(0, 1) == (pan & 0xFF));
    CHECK(buffer.get_channel(0, 4) == 0xFF && buffer.get_channel(0, 5) == 0xFF);

    // Ni Highlight, ni Foco, ni el Grand Master, ni la reproducción alteran el Dummy.
    prog.set_highlight(true);
    prog.set_focus(1, true);
    AttributeState playback{{attribute_key(1, AttributeType::Dummy), 0.9f}};
    prog.apply(buffer, &playback, 0.0f);
    CHECK(buffer.get_channel(0, 3) == 51);
    prog.set_focus(1, false);
    prog.set_highlight(false);

    // Clear (3 pasos): el Dummy sigue en su valor por defecto.
    prog.clear();
    prog.clear();
    prog.clear();
    prog.apply(buffer);
    CHECK(buffer.get_channel(0, 3) == 51);
    CHECK(attribute_group(AttributeType::PrismRotation) == AttributeFamily::Beam);
    CHECK(attribute_group(AttributeType::Gobo2Rotation) == AttributeFamily::Gobo);
    CHECK(attribute_group(AttributeType::Dummy) == AttributeFamily::Control);
    CHECK(attribute_from_name("gobo_rot") == AttributeType::GoboRotation);
    CHECK(attribute_from_name("dummy") == AttributeType::Dummy);
    CHECK(attribute_name(AttributeType::PanFine) == "pan_fine");
}

// Mezcla plana de los ejecutores: semántica de ciclos, compactación y equivalencia de apply() con el mapa clásico.
void test_attribute_mix() {
    AttributeMix mix;
    CHECK(mix.find(7) == nullptr && mix.empty());
    mix.begin_frame();
    mix.put(attribute_key(1, AttributeType::Dimmer), 0.5f);
    bool fresh = false;
    float& dimmer = mix.slot(attribute_key(1, AttributeType::Dimmer), 0.9f, fresh);
    CHECK(!fresh && dimmer == 0.5f && mix.size() == 1);
    const uint64_t rev = mix.revision();
    mix.begin_frame(); // las entradas del ciclo anterior dejan de verse
    CHECK(mix.revision() != rev && mix.find(attribute_key(1, AttributeType::Dimmer)) == nullptr && mix.size() == 0);
    float& again = mix.slot(attribute_key(1, AttributeType::Dimmer), 0.9f, fresh);
    CHECK(fresh && again == 0.9f);

    // Muchas claves nuevas entre ciclos: se compacta y no se pierde ni se inventa ninguna.
    for (int frame = 0; frame < 40; ++frame) {
        mix.begin_frame();
        for (uint32_t id = 1; id <= 300; ++id) mix.put(attribute_key(static_cast<uint32_t>(frame) * 1000 + id, AttributeType::Red), static_cast<float>(id));
        CHECK(mix.size() == 300);
        CHECK(mix.find(attribute_key(static_cast<uint32_t>(frame) * 1000 + 300, AttributeType::Red)) != nullptr);
        if (frame > 0) CHECK(mix.find(attribute_key(static_cast<uint32_t>(frame - 1) * 1000 + 1, AttributeType::Red)) == nullptr);
    }

    // apply(mix) == apply(mapa), también con la caché de playback ya llenada y tras cambiar el patch.
    PatchManager patch;
    Programmer prog(patch);
    UniverseBuffer by_map, by_mix;
    CHECK(patch.patch_fixture(1, "A", dimmer_profile(), 0, 0));
    AttributeState map{{attribute_key(1, AttributeType::Dimmer), 0.4f}};
    AttributeMix flat;
    flat.begin_frame();
    flat.put(attribute_key(1, AttributeType::Dimmer), 0.4f);
    prog.apply(by_map, &map);
    prog.apply(by_mix, flat);
    prog.apply(by_mix, flat); // segunda vez: lee de la caché
    CHECK(by_map.get_channel(0, 0) == by_mix.get_channel(0, 0) && by_mix.get_channel(0, 0) == to_dmx8(0.4f));
    const uint64_t patch_rev = patch.revision();
    CHECK(patch.patch_fixture(2, "B", dimmer_profile(), 0, 1));
    CHECK(patch.revision() != patch_rev);
    flat.begin_frame();
    flat.put(attribute_key(2, AttributeType::Dimmer), 1.0f);
    prog.apply(by_mix, flat);
    CHECK(by_mix.get_channel(0, 0) == 0 && by_mix.get_channel(0, 1) == 255);
}

void test_clear_all_stops_effects() {
    PatchManager patch;
    Programmer prog(patch);
    patch.patch_fixture(1, "A", dimmer_profile(), 0, 0);
    patch.patch_fixture(2, "B", dimmer_profile(), 0, 1);
    prog.select_range(1, 2);
    prog.set_attribute_for_selected(AttributeType::Dimmer, 0.8f);
    CHECK(prog.apply_fx_preset_to_selected(FxPreset::DimmerWave) == 2);
    CHECK(!prog.fx().effects().empty() && prog.has_values());
    prog.set_highlight(true);
    prog.clear_all();
    CHECK(prog.fx().effects().empty());
    CHECK(!prog.has_values() && prog.selection().empty() && !prog.highlight());
}

} // namespace

int main() {
    test_clear_all_stops_effects();
    test_parser();
    test_selection();
    test_clear_steps();
    test_priority();
    test_highlight_and_solo();
    test_focus();
    test_fine_and_dummy();
    test_attribute_mix();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_programmer: OK");
    return EXIT_SUCCESS;
}
