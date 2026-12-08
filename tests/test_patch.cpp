// SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// SPDX-License-Identifier: AGPL-3.0-or-later
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <tuple>
#include <memory>

#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/undo.hpp"
#include "cuedmx/core/universe_buffer.hpp"
#include "cuedmx/engine.hpp"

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

std::shared_ptr<const FixtureProfile> profile_8ch() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "8ch", 8,
        {
            {.attribute = AttributeType::Pan, .offset = 0, .resolution = Resolution::Bit16},
            {.attribute = AttributeType::Tilt, .offset = 2, .resolution = Resolution::Bit16},
            {.attribute = AttributeType::Dimmer, .offset = 4},
        }});
}

void test_collisions() {
    PatchManager patch;
    const auto p = profile_8ch();

    CHECK(patch.patch_fixture(1, "A", p, 0, 0));          // 0..7
    CHECK(!patch.patch_fixture(1, "dup", p, 1, 0));       // ID duplicado
    CHECK(!patch.patch_fixture(2, "B", p, 0, 7));         // solapa en canal 7
    CHECK(!patch.patch_fixture(2, "B", p, 0, 4));         // solapa parcial
    CHECK(patch.patch_fixture(2, "B", p, 0, 8));          // contiguo: OK
    CHECK(patch.patch_fixture(3, "C", p, 1, 0));          // otro universo: OK
    CHECK(patch.patch_fixture(4, "D", p, 0, 504));        // 504..511: justo cabe
    CHECK(!patch.patch_fixture(5, "E", p, 0, 505));       // excede 512
    CHECK(!patch.patch_fixture(5, "E", p, 256, 0));       // universo inválido
    CHECK(!patch.patch_fixture(5, "E", nullptr, 0, 100)); // sin perfil

    CHECK(patch.unpatch_fixture(2));
    CHECK(!patch.unpatch_fixture(2));
    CHECK(patch.get_fixture(2) == nullptr);
    CHECK(patch.patch_fixture(5, "E", p, 0, 8)); // canales liberados reutilizables
    CHECK(patch.fixtures().size() == 4);

    // Re-direccionado: valida colisiones ignorando los propios canales.
    // Estado: A 0..7, E 8..15, D 504..511 (universo 0) y C 0..7 (universo 1).
    CHECK(!patch.move_fixture(1, 0, 4));          // pisaría E (8..11)
    CHECK(patch.move_fixture(5, 0, 12));          // solapa consigo mismo: OK -> 12..19
    CHECK(patch.get_fixture(5)->dmx_address == 12);
    CHECK(patch.move_fixture(1, 0, 4));           // ahora 4..11 está libre
    CHECK(!patch.patch_fixture(9, "X", p, 0, 0));       // 0..7 solaparía A (4..11)
    CHECK(!patch.move_fixture(3, 0, 505));        // fuera del universo
    CHECK(!patch.move_fixture(3, 256, 0));        // universo inválido
    CHECK(!patch.move_fixture(77, 0, 100));       // inexistente
    CHECK(patch.move_fixture(3, 0, 100));         // cambio de universo
    CHECK(patch.get_fixture(3)->universe == 0);
    CHECK(patch.patch_fixture(10, "Y", p, 1, 0)); // el hueco del universo 1 queda libre
}

void test_16bit_split() {
    PatchManager patch;
    static UniverseBuffer buffer;
    CHECK(patch.patch_fixture(101, "Head", profile_8ch(), 3, 100));
    auto* f = patch.get_fixture(101);
    CHECK(f != nullptr);
    if (!f) return;

    f->set_attribute(AttributeType::Pan, 1.0f);
    f->set_attribute(AttributeType::Tilt, 0.5f); // lround(0.5 * 65535) = 32768 = 0x8000
    f->set_attribute(AttributeType::Dimmer, 2.0f); // saturado a 1.0
    patch.render_all(buffer);
    CHECK(buffer.get_channel(3, 100) == 0xFF);
    CHECK(buffer.get_channel(3, 101) == 0xFF);
    CHECK(buffer.get_channel(3, 102) == 0x80);
    CHECK(buffer.get_channel(3, 103) == 0x00);
    CHECK(buffer.get_channel(3, 104) == 0xFF);

    const float v = 0x1234 / 65535.0f;
    f->set_attribute(AttributeType::Pan, v);
    patch.render_all(buffer);
    CHECK(buffer.get_channel(3, 100) == 0x12); // Coarse (MSB primero)
    CHECK(buffer.get_channel(3, 101) == 0x34); // Fine

    patch.clear_all(buffer);
    for (uint16_t ch = 100; ch < 108; ++ch) CHECK(buffer.get_channel(3, ch) == 0);
}

void test_custom_fine_offset() {
    PatchManager patch;
    static UniverseBuffer buffer;
    // Distribución Pan, Tilt, PanFine, TiltFine.
    const auto p = std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "split", 4,
        {
            {.attribute = AttributeType::Pan, .offset = 0, .resolution = Resolution::Bit16, .fine_offset = 2},
            {.attribute = AttributeType::Tilt, .offset = 1, .resolution = Resolution::Bit16, .fine_offset = 3},
        }});
    CHECK(patch.patch_fixture(1, "X", p, 0, 0));
    patch.get_fixture(1)->set_attribute(AttributeType::Pan, 0xABCD / 65535.0f);
    patch.render_all(buffer);
    CHECK(buffer.get_channel(0, 0) == 0xAB);
    CHECK(buffer.get_channel(0, 2) == 0xCD);
}

// Patch en vivo a través del Engine: los canales que el fixture deja libres vuelven a 0.
void test_engine_live_patch() {
    cuedmx::EngineConfig config;
    config.enable_web = false;
    auto engine = std::make_unique<cuedmx::Engine>(config); // demo: Dimmer@1, RGBW@2..5, Cabezal@11..18
    const auto& buf = engine->buffer();
    engine->with_state([](cuedmx::Engine::State& s) {
        s.patch.get_fixture(1)->set_attribute(AttributeType::Dimmer, 1.0f);
        s.patch.get_fixture(2)->set_attribute(AttributeType::Red, 1.0f);
        s.patch.get_fixture(101)->set_attribute(AttributeType::Dimmer, 1.0f);
        s.programmer.select_fixture(1);
    });
    engine->with_state([&](cuedmx::Engine::State& s) { s.patch.render_all(const_cast<UniverseBuffer&>(buf)); });
    CHECK(buf.get_channel(0, 0) == 255 && buf.get_channel(0, 1) == 255 && buf.get_channel(0, 14) == 255);

    CHECK(engine->unpatch_fixture(1));
    CHECK(!engine->unpatch_fixture(1));
    CHECK(buf.get_channel(0, 0) == 0);
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return !s.programmer.is_selected(1); }));

    // Mover el RGBW (2..5 en base 1) 2 slots: el slot que deja libre (1) se pone a 0.
    CHECK(engine->move_fixture(2, 0, 3));
    CHECK(buf.get_channel(0, 1) == 0 && buf.get_channel(0, 2) == 0);
    CHECK(!engine->move_fixture(2, 0, 8)); // 8..11 colisiona con el cabezal (10..17)
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return s.patch.get_fixture(2)->dmx_address; }) == 3);
    // El cabezal cambia de universo: todos sus slots antiguos a 0.
    CHECK(engine->move_fixture(101, 1, 0));
    CHECK(buf.get_channel(0, 14) == 0);

    // Renombrado: se recortan espacios y no se admite vacío.
    CHECK(engine->rename_fixture(2, "  PAR 1 "));
    CHECK(!engine->rename_fixture(2, "   "));
    CHECK(!engine->rename_fixture(999, "X"));
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return s.patch.get_fixture(2)->name; }) == "PAR 1");

    // Grabación rápida (modo Simple): siguiente cue o con nombre/fade, en el principal o en otro ejecutor; Oops.
    CHECK(!engine->quick_record(1).ok); // programador vacío
    engine->with_state([](cuedmx::Engine::State& s) { s.programmer.set_attribute(2, AttributeType::Red, 0.7f); }); // el 1 ya no está parcheado
    CHECK(engine->next_cue_number(1) == 1.0f);
    CHECK(engine->quick_record(1).ok);
    CHECK(engine->quick_record(1, std::nullopt, "Escena 2", 3.0f).ok);
    CHECK(engine->quick_record(5).ok);
    const auto [cues, name, fade, exec5] = engine->with_state([](cuedmx::Engine::State& s) {
        const auto& c = s.cuelist.cues();
        return std::make_tuple(c.size(), c.back().name, c.back().fade_in, s.executors.cuelist(5)->cues().size());
    });
    CHECK(cues == 2 && name == "Escena 2" && fade == 3.0f && exec5 == 1);
    CHECK(engine->next_cue_number(1) == 3.0f);
    CHECK(engine->execute("Oops").text.find("Exec 5") != std::string::npos);
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return s.executors.cuelist(5)->cues().empty(); }));
    CHECK(engine->execute("Oops").ok);
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return s.cuelist.cues().size(); }) == 1);
    // Record Exec por consola también se deshace sobre su ejecutor.
    CHECK(engine->execute("Record Exec 7").ok);
    CHECK(engine->execute("Oops").text.find("Record Exec 7") != std::string::npos);
}

// Fixture Swap: perfil nuevo en el mismo ID, validando huella y conservando atributos comunes.
void test_profile_swap() {
    PatchManager patch;
    const auto p8 = profile_8ch();
    const auto p4 = std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "4ch", 4,
        {
            {.attribute = AttributeType::Dimmer, .offset = 0},
            {.attribute = AttributeType::Red, .offset = 1},
            {.attribute = AttributeType::Green, .offset = 2},
            {.attribute = AttributeType::Blue, .offset = 3},
        }});
    CHECK(patch.patch_fixture(1, "A", p4, 0, 0));  // 0..3
    CHECK(patch.patch_fixture(2, "B", p4, 0, 10)); // 10..13
    patch.get_fixture(1)->set_attribute(AttributeType::Dimmer, 0.6f);
    patch.get_fixture(1)->layout_color = 0x112233FF;

    CHECK(!patch.repatch_fixture(1, p8, 0, 4));   // 4..11 pisaría B
    CHECK(!patch.repatch_fixture(1, p8, 0, 505)); // fuera del universo
    CHECK(!patch.repatch_fixture(1, nullptr, 0, 0));
    CHECK(patch.get_fixture(1)->profile == p4);   // un fallo no toca nada
    CHECK(!patch.patch_fixture(9, "X", p4, 0, 0)); // sus canales siguen ocupados

    CHECK(patch.repatch_fixture(1, p8, 0, 0)); // 0..7: solapa consigo mismo
    const Fixture* f = patch.get_fixture(1);
    CHECK(f && f->profile == p8 && f->name == "A" && f->layout_color == 0x112233FF);
    CHECK(f && f->values().size() == p8->channels.size());
    CHECK(f && f->get_attribute(AttributeType::Dimmer) == 0.6f);
    CHECK(!patch.patch_fixture(9, "X", p4, 0, 4)); // 4..7 ahora ocupado
    CHECK(patch.repatch_fixture(1, p4, 0, 0));     // vuelta a 4 canales: 4..7 queda libre
    CHECK(patch.patch_fixture(9, "X", p4, 0, 4));

    // Oops tras un Clear con swap intermedio: se restaura por atributo, no por índice de canal.
    // p4r: mismos 4 canales que p4 pero en otro orden (por índice, Dimmer caería en Blue).
    const auto p4r = std::make_shared<const FixtureProfile>(FixtureProfile{
        "Test", "4ch-rev", 4,
        {
            {.attribute = AttributeType::Blue, .offset = 0},
            {.attribute = AttributeType::Green, .offset = 1},
            {.attribute = AttributeType::Red, .offset = 2},
            {.attribute = AttributeType::Dimmer, .offset = 3},
        }});
    Programmer prog(patch);
    Cuelist cuelist;
    PresetManager presets;
    UndoStack undo;
    patch.get_fixture(1)->set_attribute(AttributeType::Dimmer, 0.6f);
    patch.get_fixture(1)->set_attribute(AttributeType::Blue, 0.0f);
    undo.checkpoint("Clear", kUndoPatchValues, prog, cuelist, presets, patch, std::chrono::milliseconds(0));
    patch.reset_all();
    CHECK(patch.repatch_fixture(1, p4r, 0, 0));
    CHECK(undo.undo(prog, presets, patch).has_value());
    f = patch.get_fixture(1);
    CHECK(f && f->get_attribute(AttributeType::Dimmer) == 0.6f && f->get_attribute(AttributeType::Blue) == 0.0f);
}

// El nombre sugerido al parchear sale del modelo, nunca del fabricante.
void test_default_fixture_name() {
    FixtureProfile p{"Acme", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}};
    CHECK(default_fixture_name(p) == "Dimmer");
    p.model = "  Par LED \t";
    CHECK(default_fixture_name(p) == "Par LED");
    p.model.clear();
    CHECK(default_fixture_name(p) == "Fixture"); // sin modelo: nunca "Acme"
    p.model = "   ";
    CHECK(default_fixture_name(p) == "Fixture");
}

} // namespace

void test_renumber_fixture() {
    cuedmx::EngineConfig config;
    config.enable_web = false;
    auto engine = std::make_unique<cuedmx::Engine>(config); // demo: IDs 1, 2, 101
    std::string error;
    // Valida: inexistente, 0, ID en uso.
    CHECK(!engine->renumber_fixture(999, 500, &error) && !error.empty());
    CHECK(!engine->renumber_fixture(2, 0, &error) && !error.empty());
    CHECK(!engine->renumber_fixture(2, 1, &error) && error.find("uso") != std::string::npos);
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return s.patch.get_fixture(2) && s.patch.get_fixture(1); }));

    // Estado que referencia al fixture 101: cue, preset, programador y planta.
    engine->with_state([](cuedmx::Engine::State& s) {
        s.programmer.select_fixture(101);
        s.programmer.set_attribute_for_selected(AttributeType::Dimmer, 0.6f);
        s.programmer.set_attribute_for_selected(AttributeType::Pan, 0.25f);
        s.cuelist.record_cue(50, s.programmer, 0, 0, 0, false);
        s.presets.store_or_update(s.programmer.to_preset(77, "P"));
        s.settings.layouts.front().positions[101] = {0.2f, 0.3f};
    });
    const auto before = engine->with_state([](cuedmx::Engine::State& s) {
        const auto* f = s.patch.get_fixture(101);
        return std::make_tuple(f->universe, f->dmx_address, f->profile->footprint, f->name);
    });
    CHECK(engine->renumber_fixture(101, 900, &error));
    engine->with_state([&](cuedmx::Engine::State& s) {
        CHECK(!s.patch.get_fixture(101) && s.patch.get_fixture(900));
        const auto* f = s.patch.get_fixture(900);
        CHECK(std::make_tuple(f->universe, f->dmx_address, f->profile->footprint, f->name) == before);
        CHECK(std::is_sorted(s.patch.fixtures().begin(), s.patch.fixtures().end(), [](const auto& a, const auto& b) { return a.id < b.id; }));
        const auto* cue = s.cuelist.find(50);
        CHECK(cue && cue->values.contains(900) && !cue->values.contains(101));
        CHECK(cue->values.at(900).contains(AttributeType::Pan));
        CHECK(s.presets.get(77) && s.presets.get(77)->value(900, AttributeType::Dimmer).has_value() &&
              !s.presets.get(77)->value(101, AttributeType::Dimmer).has_value());
        CHECK(s.programmer.is_selected(900) && !s.programmer.is_selected(101));
        CHECK(s.programmer.get_value(900, AttributeType::Dimmer).has_value() && !s.programmer.get_value(101, AttributeType::Dimmer).has_value());
        const auto& pos = s.settings.layouts.front().positions;
        CHECK(pos.contains(900) && !pos.contains(101));
    });
    // Mismo ID: sin cambios; el nuevo ID ya no admite un duplicado.
    CHECK(engine->renumber_fixture(900, 900));
    CHECK(!engine->renumber_fixture(1, 900, &error));
}

int main() {
    test_default_fixture_name();
    test_profile_swap();
    test_collisions();
    test_engine_live_patch();
    test_16bit_split();
    test_custom_fine_offset();
    test_renumber_fixture();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_patch: OK");
    return EXIT_SUCCESS;
}
