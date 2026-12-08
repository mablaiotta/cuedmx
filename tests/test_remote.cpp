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


// CueDMX Remote: estado rápido, modelo estable y operaciones táctiles (sin red: se prueban los generadores JSON del motor).
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/engine.hpp"

using namespace cuedmx;
using core::json::Value;

namespace {

int g_failures = 0;
#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

Value parse_ok(const std::string& text) {
    auto v = core::json::parse(text);
    CHECK(v.has_value());
    return v ? *v : Value{};
}

std::unique_ptr<Engine> make_engine() {
    EngineConfig config;
    config.enable_web = false; // sin sockets: solo los generadores
    return std::make_unique<Engine>(config);
}

Value reply(Engine& e, const std::string& message) { return parse_ok(e.remote_message(message)); }
bool ok_of(const Value& v) { return v.find("ok") && v.find("ok")->as_bool(); }

const Value* find_fixture(const Value& list, int id) {
    for (const Value& f : list.as_array()) {
        if (static_cast<int>(f.find("id")->as_number()) == id) return &f;
    }
    return nullptr;
}

void test_status_and_model_schema() {
    auto e = make_engine();
    const Value st = parse_ok(e->status_json());
    CHECK(st.find("type")->as_string() == "status" && st.find("transport")->as_string() == "Stopped");
    for (const char* key : {"cue", "next", "selection", "dmx", "masters", "ex", "fixtures", "grand_master", "blackout", "highlight", "blind", "exec"}) {
        CHECK(st.find(key) != nullptr);
    }
    CHECK(st.find("fixtures")->as_array().size() == 3 && st.find("masters")->find("bpm")->as_array().size() == 4);
    CHECK(st.find("ex")->as_array().empty()); // ningún ejecutor tiene nada que mostrar en un show nuevo

    const Value model = parse_ok(e->model_json());
    CHECK(model.find("type")->as_string() == "model" && model.find("fixtures")->as_array().size() == 3);
    CHECK(model.find("pages")->as_array().size() == 1 && model.find("pages")->as_array()[0].as_number() == 2);
    CHECK(model.find("layouts")->as_array().size() >= 1 && model.find("cues")->as_array().empty());
    CHECK(model.find("execs")->as_array().size() == 1); // solo «Main»: el resto está en su estado de fábrica
    CHECK(find_fixture(*model.find("fixtures"), 101)->find("name")->as_string() == "Cabezal 1");
}

void test_ops_and_commands() {
    auto e = make_engine();
    CHECK(ok_of(reply(*e, R"({"cmd":"Fixture 2","quiet":true})")));
    CHECK(parse_ok(e->status_json()).find("selection")->as_array().size() == 1);
    CHECK(ok_of(reply(*e, R"({"op":"deselect"})")) && parse_ok(e->status_json()).find("selection")->as_array().empty());

    // Fader: aparece en la lista dispersa de ejecutores; los botones y los faders no se pisan.
    CHECK(ok_of(reply(*e, R"({"op":"fader","exec":5,"v":0.4})")));
    CHECK(ok_of(reply(*e, R"({"op":"fader","exec":105,"v":0.7})")));
    const Value ex = parse_ok(e->status_json());
    CHECK(ex.find("ex")->as_array().size() == 2);
    if (ex.find("ex")->as_array().size() == 2) {
        const auto& list = ex.find("ex")->as_array();
        CHECK(list[0].as_array()[0].as_number() == 5 && std::fabs(list[0].as_array()[1].as_number() - 0.4) < 1e-3);
        CHECK(list[1].as_array()[0].as_number() == 105 && std::fabs(list[1].as_array()[1].as_number() - 0.7) < 1e-3);
    }
    // Ejecutor inexistente (página 2 sin habilitar) y operaciones desconocidas o mal formadas: error legible, nada cambia.
    CHECK(!ok_of(reply(*e, R"({"op":"fader","exec":1005,"v":0.5})")));
    CHECK(!ok_of(reply(*e, R"({"op":"explotar"})")) && !ok_of(reply(*e, "{no es json")) && !ok_of(reply(*e, R"({"foo":1})")));
    CHECK(!ok_of(reply(*e, R"({"cmd":"Esto no existe"})")));
    CHECK(!ok_of(reply(*e, R"({"cmd":"Save Show ../fuera"})"))); // el remoto no admite rutas

    // Velocidad: el BPM se acota a 20..240.
    CHECK(ok_of(reply(*e, R"({"op":"bpm","n":1,"v":150})")) && ok_of(reply(*e, R"({"op":"bpm","n":3,"v":999})")));
    const auto bpm = parse_ok(e->status_json()).find("masters")->find("bpm")->as_array();
    CHECK(bpm[0].as_number() == 120 && bpm[1].as_number() == 150 && bpm[3].as_number() == 240);
    CHECK(ok_of(reply(*e, R"({"op":"tap","n":0})")));

    // Blackout y Grand Master por la línea de comandos.
    CHECK(ok_of(reply(*e, R"({"cmd":"Blackout On","quiet":true})")) && parse_ok(e->status_json()).find("blackout")->as_bool());
    CHECK(ok_of(reply(*e, R"({"cmd":"GrandMaster At 40"})")) && std::fabs(parse_ok(e->status_json()).find("grand_master")->as_number() - 0.4) < 1e-3);

    // All Stop: detiene ejecutores y efectos sin tocar el programador.
    CHECK(ok_of(reply(*e, R"({"cmd":"Fixture 1 At 50"})")) && ok_of(reply(*e, R"({"cmd":"Record Cue 1"})")) && ok_of(reply(*e, R"({"cmd":"Go"})")));
    CHECK(parse_ok(e->status_json()).find("transport")->as_string() == "Playing");
    CHECK(ok_of(reply(*e, R"({"op":"allstop"})")) && parse_ok(e->status_json()).find("transport")->as_string() == "Stopped");
}

void test_pages_blocks_and_cues() {
    auto e = make_engine();
    CHECK(!ok_of(reply(*e, R"({"cmd":"Go Exec 2.5"})")) && !ok_of(reply(*e, R"({"cmd":"Flash Exec 301"})"))); // página y bloque aún no existen
    e->with_state([](Engine::State& s) { CHECK(s.executors.add_page() && s.executors.add_button_block(1)); });
    const Value model = parse_ok(e->model_json());
    const auto& pages = model.find("pages")->as_array();
    CHECK(pages.size() == 2 && pages[0].as_number() == 3 && pages[1].as_number() == 2);
    // Un cue grabado en un ejecutor de otra página aparece en el modelo con su nombre; el fader 5 de la página 1 no cambia.
    CHECK(ok_of(reply(*e, R"({"cmd":"Fixture 1 At 80"})")) && ok_of(reply(*e, R"({"cmd":"Record Exec 2.5"})")) && ok_of(reply(*e, R"({"cmd":"Label Fixture 1 Frente"})")));
    bool found = false;
    const Value after = parse_ok(e->model_json());
    for (const Value& x : after.find("execs")->as_array()) {
        if (x.find("id")->as_number() == 1005) found = x.find("cc")->as_number() == 1 && x.find("name")->as_string() == "Exec 2.5";
        CHECK(x.find("id")->as_number() != 5);
    }
    CHECK(found);
    CHECK(ok_of(reply(*e, R"({"cmd":"Select Exec 2.5"})")));
    const Value selected = parse_ok(e->model_json());
    CHECK(selected.find("exec")->as_number() == 1005 && selected.find("cues")->as_array().size() == 1);
    CHECK(ok_of(reply(*e, R"({"cmd":"Go"})")) && parse_ok(e->status_json()).find("transport")->as_string() == "Playing"); // sigue al ejecutor seleccionado
}

void test_text_escaping_and_show_name() {
    auto e = make_engine();
    e->set_show_name("Función \"Ñandú\"\n\\");
    CHECK(e->rename_fixture(1, "Barra \"A\"\t\\ ñ"));
    const Value model = parse_ok(e->model_json());
    CHECK(model.find("show")->as_string() == "Función \"Ñandú\"\n\\");
    CHECK(find_fixture(*model.find("fixtures"), 1)->find("name")->as_string() == "Barra \"A\"\t\\ ñ");
    CHECK(ok_of(reply(*e, R"({"cmd":"Save Show remoto_test"})")) && e->show_name() == "remoto_test");
    std::remove("shows/remoto_test.candileja.json");
}

void test_cells_and_color() {
    auto e = make_engine();
    core::FixtureProfile bar{"Generic", "Barra 4 celdas", 13, {{.attribute = core::AttributeType::Dimmer, .offset = 0}}};
    const core::ChannelDefinition cell[] = {{.attribute = core::AttributeType::Red, .offset = 0}, {.attribute = core::AttributeType::Green, .offset = 1},
                                            {.attribute = core::AttributeType::Blue, .offset = 2}};
    core::add_cells(bar, cell, 4, 1);
    bool patched = false;
    e->with_state([&](Engine::State& s) { patched = s.patch.patch_fixture(50, "Barra", std::make_shared<const core::FixtureProfile>(bar), 0, 100); });
    CHECK(patched);
    CHECK(ok_of(reply(*e, R"({"cmd":"Fixture 50.2","quiet":true})")) && ok_of(reply(*e, R"({"cmd":"Color #ff0000"})")));
    const Value model = parse_ok(e->model_json());
    CHECK(static_cast<int>(find_fixture(*model.find("fixtures"), 50)->find("cells")->as_number()) == 4);
    const Value st = parse_ok(e->status_json());
    const Value* f = find_fixture(*st.find("fixtures"), 50);
    CHECK(f && f->find("cells") && f->find("cells")->as_array().size() == 4);
    // La selección de una celda viaja como destino de 32 bits (instancia en los 12 bits altos).
    const auto& sel = st.find("selection")->as_array();
    CHECK(sel.size() == 1 && static_cast<uint32_t>(sel[0].as_number()) == core::target_id(50, 2));
}

void test_large_patch_is_bounded() {
    auto e = make_engine();
    constexpr int kFixtures = 3000;
    e->with_state([&](Engine::State& s) {
        const auto profile = std::make_shared<const core::FixtureProfile>(
            core::FixtureProfile{"Generic", "Dimmer", 1, {{.attribute = core::AttributeType::Dimmer, .offset = 0}}});
        for (int i = 0; i < kFixtures; ++i) {
            s.patch.patch_fixture(1000 + static_cast<uint32_t>(i), "Foco " + std::to_string(i), profile, static_cast<uint16_t>(i / 512), static_cast<uint16_t>(i % 512));
        }
    });
    const auto t0 = std::chrono::steady_clock::now();
    const std::string status = e->status_json(), model = e->model_json();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    CHECK(parse_ok(status).find("fixtures")->as_array().size() == 2048 && parse_ok(model).find("fixtures")->as_array().size() == 2048); // tope del Remote
    CHECK(ms < 250.0);
    std::printf("  remoto: %d aparatos -> estado %zu B + modelo %zu B en %.2f ms\n", kFixtures, status.size(), model.size(), ms);
}

} // namespace

int main() {
    test_status_and_model_schema();
    test_ops_and_commands();
    test_pages_blocks_and_cues();
    test_text_escaping_and_show_name();
    test_cells_and_color();
    test_large_patch_is_bounded();
    if (g_failures == 0) std::puts("test_remote: OK");
    return g_failures == 0 ? 0 : 1;
}
