// SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// SPDX-License-Identifier: AGPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/demo_show.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/engine.hpp"
#include "cuedmx/net/artnet_sender.hpp"
#include "cuedmx/net/web_server.hpp"

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace cuedmx::core;
using cuedmx::core::json::Value;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

bool near(float a, float b) { return std::fabs(a - b) < 1e-6f; }

std::shared_ptr<const FixtureProfile> head_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{
        "Acme \"Pro\"", "Head\\Spot", 9,
        {
            {.attribute = AttributeType::Pan, .offset = 0, .resolution = Resolution::Bit16, .default_value = 0.5f,
             .highlight_value = 0.5f, .fine_offset = 7},
            {.attribute = AttributeType::Tilt, .offset = 1, .resolution = Resolution::Bit16, .default_value = 0.5f,
             .highlight_value = 0.5f, .fine_offset = 8},
            {.attribute = AttributeType::Dimmer, .offset = 2},
            {.attribute = AttributeType::Red, .offset = 3},
            {.attribute = AttributeType::Green, .offset = 4},
            {.attribute = AttributeType::Blue, .offset = 5},
            {.attribute = AttributeType::Gobo, .offset = 6, .default_value = 0.1f, .highlight_value = 0.0f},
        }});
}

std::shared_ptr<const FixtureProfile> dimmer_profile() {
    return std::make_shared<const FixtureProfile>(
        FixtureProfile{"Generic", "Dimmer", 1, {{.attribute = AttributeType::Dimmer, .offset = 0}}});
}

struct Show {
    PatchManager patch;
    Programmer prog{patch};
    PresetManager presets;
    Cuelist cuelist;

    void set(uint32_t id, AttributeType t, float v) {
        prog.deselect_all();
        prog.select_fixture(id);
        prog.set_attribute_for_selected(t, v);
    }
    void record(float n, float in, float out, float delay, bool cue_only = false) {
        cuelist.record_cue(n, prog, in, out, delay, cue_only);
        prog.deselect_all();
        prog.clear_values();
    }
};

void build(Show& s) {
    const auto head = head_profile();
    const auto dim = dimmer_profile();
    CHECK(s.patch.patch_fixture(1, "Frontal ñ 1", dim, 0, 0));
    CHECK(s.patch.patch_fixture(2, "Frontal 2", dim, 0, 1));
    CHECK(s.patch.patch_fixture(101, "Spot A", head, 1, 100)); // perfil compartido
    CHECK(s.patch.patch_fixture(102, "Spot B", head, 1, 109));

    // Preset 5 "Ámbar" (Color) con 1/3 para comprobar precisión float.
    s.set(101, AttributeType::Red, 1.0f);
    s.prog.select_fixture(102);
    s.prog.set_attribute_for_selected(AttributeType::Red, 1.0f);
    s.prog.set_attribute_for_selected(AttributeType::Green, 1.0f / 3.0f);
    CHECK(s.presets.store(s.prog.to_preset(5, "Ámbar")));
    s.prog.deselect_all();
    s.prog.clear_values();

    // Cue 1: frontales + referencia al preset en los spots.
    s.set(1, AttributeType::Dimmer, 0.3f);
    s.prog.select_fixture(2);
    s.prog.set_attribute_for_selected(AttributeType::Dimmer, 0.3f);
    s.prog.deselect_all();
    s.prog.select_range(101, 102);
    s.prog.apply_preset_to_selected(*s.presets.get(5));
    s.prog.set_attribute_for_selected(AttributeType::Pan, 0.123456f);
    s.record(1, 3.0f, 2.0f, 0.5f);

    // Cue 2 (tracking): solo dimmers de los spots.
    s.set(101, AttributeType::Dimmer, 1.0f);
    s.prog.select_fixture(102);
    s.prog.set_attribute_for_selected(AttributeType::Dimmer, 1.0f);
    s.record(2, 1.5f, 4.0f, 0.0f);

    // Cue 3 y Cue 2.5 cue-only (genera valor de restauración en Cue 3).
    s.set(2, AttributeType::Dimmer, 0.0f);
    s.record(3, 0.0f, 0.0f, 0.0f);
    s.set(1, AttributeType::Dimmer, 1.0f);
    s.record(2.5f, 1.0f, 1.0f, 0.0f, true);
    CHECK(s.cuelist.set_cue_name(2, "Solo guitarra"));
    CHECK(s.cuelist.set_cue_trigger(2, TriggerType::Follow));
    CHECK(s.cuelist.set_cue_trigger(3, TriggerType::Time, 2.5f));
    CHECK(s.patch.rename_fixture(101, "PAR 1"));
}

void test_roundtrip() {
    Show original;
    build(original);
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_test.candileja.json").string();
    std::string error;
    CHECK(save_to_file(path, original.patch, original.presets, original.cuelist, &error));
    CHECK(error.empty());

    // Sistema "reseteado": instancias nuevas con contenido distinto que debe ser sustituido.
    Show loaded;
    CHECK(loaded.patch.patch_fixture(999, "Basura", dimmer_profile(), 0, 0));
    loaded.set(999, AttributeType::Dimmer, 1.0f);
    loaded.record(7, 0, 0, 0);
    const auto rev = loaded.cuelist.revision();
    CHECK(load_from_file(path, loaded.patch, loaded.presets, loaded.cuelist, &error));
    if (!error.empty()) std::fprintf(stderr, "  %s\n", error.c_str());
    CHECK(loaded.cuelist.revision() != rev);

    // Patch.
    CHECK(loaded.patch.fixtures().size() == 4);
    CHECK(loaded.patch.get_fixture(999) == nullptr);
    const Fixture* a = loaded.patch.get_fixture(101);
    const Fixture* b = loaded.patch.get_fixture(102);
    CHECK(a && b);
    if (!a || !b) return;
    CHECK(a->universe == 1 && a->dmx_address == 100 && b->dmx_address == 109);
    CHECK(a->name == "PAR 1" && loaded.patch.get_fixture(1)->name == "Frontal ñ 1");
    CHECK(loaded.cuelist.find(3)->trigger_type == TriggerType::Time && near(loaded.cuelist.find(3)->trigger_time, 2.5f));
    CHECK(a->profile == b->profile); // perfil compartido se reconstruye como una sola instancia
    const auto& p = *a->profile;
    CHECK(p.manufacturer == "Acme \"Pro\"" && p.model == "Head\\Spot" && p.footprint == 9);
    CHECK(p.channels.size() == 7);
    CHECK(p.channels[0].resolution == Resolution::Bit16 && p.channels[0].fine_offset == 7);
    CHECK(p.channels[1].attribute == AttributeType::Tilt && p.channels[1].fine_offset == 8);
    CHECK(p.channels[6].attribute == AttributeType::Gobo && near(p.channels[6].default_value, 0.1f));
    CHECK(near(p.channels[6].highlight_value, 0.0f));
    CHECK(near(a->get_attribute(AttributeType::Pan), 0.5f)); // valores default aplicados
    // El patch cargado sigue validando colisiones.
    CHECK(!loaded.patch.patch_fixture(103, "Choque", dimmer_profile(), 1, 105));

    // Presets.
    const Preset* preset = loaded.presets.get(5);
    CHECK(preset && preset->name == "Ámbar" && preset->type == PresetType::Color);
    if (preset) CHECK(near(*preset->value(102, AttributeType::Green), 1.0f / 3.0f));

    // Cues: números, nombres, tiempos y valores.
    const auto orig = original.cuelist.cues();
    const auto cues = loaded.cuelist.cues();
    CHECK(cues.size() == 4);
    for (std::size_t i = 0; i < cues.size() && i < orig.size(); ++i) {
        CHECK(near(cues[i].number, orig[i].number));
        CHECK(cues[i].name == orig[i].name);
        CHECK(near(cues[i].fade_in, orig[i].fade_in) && near(cues[i].fade_out, orig[i].fade_out));
        CHECK(near(cues[i].delay, orig[i].delay));
        CHECK(cues[i].value_count() == orig[i].value_count());
        CHECK(cues[i].trigger_type == orig[i].trigger_type && near(cues[i].trigger_time, orig[i].trigger_time));
    }
    const auto& red = cues[0].values.at(101).at(AttributeType::Red);
    CHECK(red.is_referenced && red.preset_id == 5 && near(red.raw_value, 1.0f));
    CHECK(!cues[0].values.at(101).at(AttributeType::Pan).is_referenced);
    CHECK(near(cues[0].values.at(101).at(AttributeType::Pan).raw_value, 0.123456f));

    // Tracking idéntico en todos los cues.
    for (const float n : {1.0f, 2.0f, 2.5f, 3.0f}) {
        CHECK(loaded.cuelist.get_tracked_state(n, loaded.presets) ==
              original.cuelist.get_tracked_state(n, original.presets));
    }
    const auto s3 = loaded.cuelist.get_tracked_state(3, loaded.presets);
    CHECK(near(s3.at(attribute_key(1, AttributeType::Dimmer)), 0.3f)); // restaurado por cue-only
    CHECK(near(s3.at(attribute_key(101, AttributeType::Dimmer)), 1.0f)); // trackeado desde Cue 2

    // La referencia sigue viva: editar el preset cambia el estado trackeado.
    Preset edited = *loaded.presets.get(5);
    edited.values[101][AttributeType::Red] = 0.2f;
    loaded.presets.update(edited);
    CHECK(near(loaded.cuelist.get_tracked_state(2, loaded.presets).at(attribute_key(101, AttributeType::Red)), 0.2f));

    // El motor reproduce el show cargado.
    PlaybackEngine playback(loaded.cuelist, loaded.presets, loaded.patch, loaded.prog);
    CHECK(playback.goto_cue(2));
    playback.tick(10.0f);
    CHECK(near(*playback.output_value(102, AttributeType::Dimmer), 1.0f));

    std::filesystem::remove(path);
}

void test_invalid_files() {
    Show s;
    build(s);
    const auto dir = std::filesystem::temp_directory_path();
    const auto path = (dir / "cuedmx_bad.candileja.json").string();
    auto write = [&](const std::string& text) { std::ofstream(path, std::ios::binary) << text; };
    auto fails = [&](const std::string& text) {
        write(text);
        std::string error;
        const bool ok = load_from_file(path, s.patch, s.presets, s.cuelist, &error);
        if (ok) std::fprintf(stderr, "  aceptado indebidamente: %s\n", text.c_str());
        return !ok && !error.empty();
    };

    CHECK(fails("{ no es json"));
    CHECK(fails(R"({"format":"otro","version":1})"));
    CHECK(fails(R"({"format":"candileja-show","version":99,"profiles":[],"fixtures":[],"presets":[],"cuelist":{"cues":[]}})"));
    // Colisión de patch.
    CHECK(fails(R"({"format":"candileja-show","version":1,
        "profiles":[{"model":"D","footprint":2,"channels":[{"attribute":"dimmer","offset":0}]}],
        "fixtures":[{"id":1,"profile":0,"universe":0,"dmx_address":0},{"id":2,"profile":0,"universe":0,"dmx_address":1}],
        "presets":[],"cuelist":{"cues":[]}})"));
    // Atributo desconocido.
    CHECK(fails(R"({"format":"candileja-show","version":1,
        "profiles":[{"model":"D","footprint":1,"channels":[{"attribute":"laser","offset":0}]}],
        "fixtures":[],"presets":[],"cuelist":{"cues":[]}})"));
    // Perfil inexistente.
    CHECK(fails(R"({"format":"candileja-show","version":1,"profiles":[],
        "fixtures":[{"id":1,"profile":0,"universe":0,"dmx_address":0}],"presets":[],"cuelist":{"cues":[]}})"));
    CHECK(!load_from_file((dir / "no_existe.candileja.json").string(), s.patch, s.presets, s.cuelist));

    // Tras los fallos, el estado previo sigue intacto.
    CHECK(s.patch.fixtures().size() == 4);
    CHECK(s.cuelist.cues().size() == 4);
    CHECK(s.presets.get(5) != nullptr);
    std::filesystem::remove(path);
}

void test_json_and_helpers() {
    CHECK(showfile_path("") == "shows/show.candileja.json");
    CHECK(showfile_path("gira") == "shows/gira.candileja.json");
    CHECK(showfile_path("gira.candileja.json") == "shows/gira.candileja.json");
    CHECK(showfile_path("viejo.json") == "shows/viejo.json");
    CHECK(showfile_path("../../etc/gira") == "shows/gira.candileja.json");
    CHECK(showfile_path("C:\\shows\\gira") == "shows/gira.candileja.json");
    CHECK(show_display_name("gira.candileja.json") == "gira");
    CHECK(show_display_name("viejo.json") == "viejo");

    const auto v = json::parse(R"({"a":[1,2.5,-3e2,true,null],"s":"x\"\\\nñ😀"})");
    CHECK(v.has_value());
    if (v) {
        CHECK(v->find("a")->as_array().size() == 5);
        CHECK(v->find("a")->as_array()[2].as_number() == -300.0);
        CHECK(v->find("s")->as_string() == "x\"\\\n\xc3\xb1\xf0\x9f\x98\x80");
        const auto again = json::parse(v->dump());
        CHECK(again && again->dump() == v->dump());
    }
    CHECK(!json::parse("[1,]"));
    CHECK(!json::parse(std::string(200, '['))); // límite de profundidad

    // Vector de ejemplo del RFC 6455.
    CHECK(cuedmx::net::WebServer::websocket_accept_key("dGhlIHNhbXBsZSBub25jZQ==") ==
          "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
}

void test_fixture_profiles() {
    // Validación: perfil correcto con 16 bits en Fine no contiguo.
    FixtureProfile p = *head_profile();
    CHECK(validate_profile(p).empty());
    CHECK(required_footprint(p) == 9);

    FixtureProfile bad = p;
    bad.channels[2].offset = 7; // Dimmer sobre el Fine de Pan
    CHECK(!validate_profile(bad).empty());
    bad = p;
    bad.channels[0].fine_offset = 0; // Fine == Coarse
    CHECK(!validate_profile(bad).empty());
    bad = p;
    bad.footprint = 8; // Fine de Tilt (slot 9) fuera de la huella
    CHECK(!validate_profile(bad).empty());
    bad.channels.clear();
    CHECK(!validate_profile(bad).empty());

    // Auto-asignación: 16 bits ocupan Coarse y Fine contiguos.
    FixtureProfile seq = p;
    auto_assign_offsets(seq);
    CHECK(seq.footprint == 9);
    CHECK(seq.channels[0].offset == 0 && seq.channels[0].fine_offset == 1);
    CHECK(seq.channels[1].offset == 2 && seq.channels[1].fine_offset == 3);
    CHECK(seq.channels[2].offset == 4 && seq.channels[6].offset == 8);
    CHECK(validate_profile(seq).empty());

    // Ida y vuelta en archivo de librería (con tramos con nombre en el último canal).
    p.channels.back().slots = {{"Abierto", 0.0f, 0.1f, 0}, {"Rojo", 0.1f, 0.2f, 0xFF0000FFu}};
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_test.candileja-fixture.json").string();
    std::string error;
    CHECK(save_profile_to_file(path, p, &error));
    FixtureProfile loaded;
    CHECK(load_profile_from_file(path, loaded, &error));
    CHECK(loaded.manufacturer == p.manufacturer && loaded.model == p.model && loaded.footprint == p.footprint);
    CHECK(loaded.channels.size() == p.channels.size());
    for (std::size_t i = 0; i < loaded.channels.size() && i < p.channels.size(); ++i) {
        CHECK(loaded.channels[i].attribute == p.channels[i].attribute);
        CHECK(loaded.channels[i].offset == p.channels[i].offset);
        CHECK(loaded.channels[i].resolution == p.channels[i].resolution);
        if (p.channels[i].resolution == Resolution::Bit16) CHECK(loaded.channels[i].fine_offset == p.channels[i].fine_offset);
        CHECK(near(loaded.channels[i].default_value, p.channels[i].default_value));
        CHECK(near(loaded.channels[i].highlight_value, p.channels[i].highlight_value));
    }
    const auto& slots = loaded.channels.empty() ? p.channels.back().slots : loaded.channels.back().slots;
    CHECK(!loaded.channels.empty() && slots.size() == 2 && slots[0].name == "Abierto" && slots[0].color == 0 &&
          slots[1].name == "Rojo" && near(slots[1].from, 0.1f) && near(slots[1].to, 0.2f) && slots[1].color == 0xFF0000FFu);
    // El perfil de librería es el mismo formato que el del showfile.
    CHECK(profile_to_json(loaded).dump() == profile_to_json(p).dump());

    // Perfiles inválidos: no se guardan ni se cargan, y `out` queda intacto.
    bad = p;
    bad.channels[2].offset = 7;
    CHECK(!save_profile_to_file(path, bad, &error) && !error.empty());
    const auto overlapped = json::parse(R"({"model":"X","footprint":2,"channels":[
        {"attribute":"pan","offset":0,"resolution":16},{"attribute":"dimmer","offset":1}]})");
    FixtureProfile untouched = p;
    CHECK(overlapped && !profile_from_json(*overlapped, untouched, &error));
    CHECK(untouched.model == p.model);
    {
        std::ofstream(path) << R"({"format":"candileja-show","profile":{}})";
    }
    CHECK(!load_profile_from_file(path, loaded, &error));
    std::filesystem::remove(path);
}

void test_artnet_nodes() {
    using cuedmx::net::ArtNetNode;
    using cuedmx::net::ArtNetSender;
    std::vector<uint16_t> u;
    CHECK(cuedmx::net::parse_universe_list("1-2, 5", u) && u == std::vector<uint16_t>({0, 1, 4}));
    CHECK(cuedmx::net::parse_universe_list(" ", u) && u.empty());
    CHECK(cuedmx::net::parse_universe_list("3-1", u) && u == std::vector<uint16_t>({0, 1, 2}));
    CHECK(!cuedmx::net::parse_universe_list("0", u) && u == std::vector<uint16_t>({0, 1, 2}));
    CHECK(!cuedmx::net::parse_universe_list("257", u));
    CHECK(!cuedmx::net::parse_universe_list("1,x", u));
    CHECK(cuedmx::net::format_universe_list({4, 0, 1, 2, 7}) == "1-3, 5, 8");

    ArtNetSender sender;
    std::string error;
    const std::vector<ArtNetNode> bad_ip{ArtNetNode{.name = "Malo", .ip = "300.1.1.1"}};
    const std::vector<ArtNetNode> bad_universe{ArtNetNode{.ip = "10.0.0.1", .universes = {256}}};
    CHECK(!sender.set_nodes(bad_ip, &error) && !error.empty());
    CHECK(!sender.set_nodes(bad_universe, &error));
    CHECK(sender.nodes().empty()); // los errores no aplican cambios

#ifndef _WIN32
    // Dos nodos reales en localhost: A recibe universos 1-2 (0,1), B recibe 3-4 (2,3).
    auto open_receiver = [](uint16_t& port) {
        const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        socklen_t len = sizeof(addr);
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len);
        port = ntohs(addr.sin_port);
        timeval tv{0, 200000};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        return fd;
    };
    // Universos recibidos (Port-Address) hasta que no llegue nada más.
    auto drain = [](int fd) {
        std::vector<int> got;
        unsigned char buf[600];
        while (true) {
            const auto n = ::recv(fd, buf, sizeof(buf), 0);
            if (n < 18) break;
            got.push_back(buf[14] | (buf[15] << 8));
        }
        return got;
    };
    uint16_t port_a = 0, port_b = 0;
    const int a = open_receiver(port_a);
    const int b = open_receiver(port_b);
    const std::vector<ArtNetNode> split{ArtNetNode{.name = "A", .ip = "127.0.0.1", .port = port_a, .universes = {0, 1}},
                                        ArtNetNode{.name = "B", .ip = "127.0.0.1", .port = port_b, .universes = {2, 3}}};
    CHECK(sender.set_nodes(split, &error));
    CHECK(sender.destination_count(0) == 1 && sender.destination_count(2) == 1 && sender.destination_count(5) == 0);
    const std::vector<uint8_t> frame(512, 7);
    for (uint16_t universe = 0; universe < 5; ++universe) CHECK(sender.send_dmx(universe, frame));
    CHECK(drain(a) == std::vector<int>({0, 1}));
    CHECK(drain(b) == std::vector<int>({2, 3}));

    // Cambio en caliente: B pasa a recibir todo; A se desactiva.
    const std::vector<ArtNetNode> moved{ArtNetNode{.ip = "127.0.0.1", .port = port_a, .universes = {0}, .enabled = false},
                                        ArtNetNode{.ip = "127.0.0.1", .port = port_b}};
    CHECK(sender.set_nodes(moved));
    for (uint16_t universe = 0; universe < 3; ++universe) CHECK(sender.send_dmx(universe, frame));
    CHECK(drain(a).empty());
    CHECK(drain(b) == std::vector<int>({0, 1, 2}));

    // Una sola IP con un rango de universos "1-8": recibe los 8 y nada más.
    std::vector<uint16_t> range;
    CHECK(cuedmx::net::parse_universe_list("1-8", range) && range.size() == 8);
    const std::vector<ArtNetNode> single{ArtNetNode{.name = "Nodo 8U", .ip = "127.0.0.1", .port = port_a, .universes = range}};
    CHECK(sender.set_nodes(single));
    for (uint16_t universe = 0; universe < 10; ++universe) CHECK(sender.send_dmx(universe, frame));
    CHECK(drain(a) == std::vector<int>({0, 1, 2, 3, 4, 5, 6, 7}));
    CHECK(drain(b).empty());
    ::close(a);
    ::close(b);
#endif
}

void test_show_extras() {
    Show original;
    build(original);
    PlaybackEngine playback(original.cuelist, original.presets, original.patch, original.prog);
    ExecutorPool pool(original.cuelist, playback, original.presets, original.patch, original.prog);
    ShowSettings settings{.pro_pin = "9876", .show_stage_references = true, .stage_zones = {{"Proscenio", 0.05f, 0.85f, 0.9f, 0.1f, 0x40A0E0B0u}}};
    settings.layouts.front().positions[101] = {0.25f, 0.75f};
    settings.layouts.front().positions[1] = {-0.4f, 1.7f}; // plano libre: fuera de 0..1
    CHECK(original.patch.set_layout_color(101, 0x3C78DCFFu));
    original.set(102, AttributeType::Dimmer, 1.0f);
    Cuelist exec_list;
    exec_list.record_cue(1, original.prog, 2.0f, 2.0f, 0.0f, false);
    CHECK(pool.assign(3, std::move(exec_list), "Efectos", 0.6f));
    pool.set_level(1, 0.9f);
    pool.set_button_mode(3, ButtonMode::Flash);
    pool.set_uses_exec_time(3, true);
    pool.set_tracking(3, false);
    pool.set_name(20, "Humo");
    pool.set_name(1, "Escena 1");
    pool.set_color(3, 0xE0312BFFu);
    pool.set_color(25, 0x2B6FE080u); // solo el color: el ejecutor se guarda igualmente
    CHECK(pool.cuelist(3)->set_cue_notes(1, "Entra cuando el actor se va"));
    CHECK(!pool.cuelist(3)->set_cue_notes(9, "x"));
    CHECK(pool.cuelist(3)->set_cue_mib(1, MibMode::Disabled, 1.5f));
    settings.network_nodes = {{.name = "Escuela", .ip = "2.0.0.15", .universes = {0, 1}},
                              {.name = "Apagado", .ip = "2.255.255.255", .port = 6455, .enabled = false}};

    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_extras.candileja.json").string();
    std::string error;
    CHECK(save_to_file(path, original.patch, original.presets, original.cuelist, &error, {&pool, &settings}));

    Show loaded;
    PlaybackEngine playback2(loaded.cuelist, loaded.presets, loaded.patch, loaded.prog);
    ExecutorPool pool2(loaded.cuelist, playback2, loaded.presets, loaded.patch, loaded.prog);
    ShowSettings settings2;
    CHECK(load_from_file(path, loaded.patch, loaded.presets, loaded.cuelist, &error, {&pool2, &settings2}));
    if (!error.empty()) std::fprintf(stderr, "  %s\n", error.c_str());
    CHECK(settings2.pro_pin == "9876" && settings2.show_stage_references);
    CHECK(settings2.stage_zones.size() == 1 && settings2.stage_zones[0].label == "Proscenio" &&
          near(settings2.stage_zones[0].w, 0.9f) && settings2.stage_zones[0].color == 0x40A0E0B0u);
    CHECK(pool2.button_mode(3) == ButtonMode::Flash && pool2.uses_exec_time(3) && pool2.name(20) == "Humo");
    const auto* f = loaded.patch.get_fixture(101);
    // Posiciones por layout: la de la planta se guarda en el layout, no en el fixture.
    CHECK(settings2.layouts.size() == 1 && settings2.layouts.front().positions.size() == 2);
    const auto& positions2 = settings2.layouts.front().positions;
    CHECK(positions2.contains(101) && near(positions2.at(101).x, 0.25f) && near(positions2.at(101).y, 0.75f));
    CHECK(positions2.contains(1) && near(positions2.at(1).x, -0.4f) && near(positions2.at(1).y, 1.7f)); // incluso fuera de 0..1
    CHECK(!positions2.contains(102)); // sin posición propia
    CHECK(f && f->layout_color == 0x3C78DCFFu && loaded.patch.get_fixture(1)->layout_color == 0);
    CHECK(!pool2.tracking(3) && pool2.tracking(1));
    CHECK(pool2.name(3) == "Efectos" && near(pool2.level(3), 0.6f) && near(pool2.level(1), 0.9f));
    CHECK(pool2.cuelist(3)->cues().size() == 1 && near(pool2.cuelist(3)->cues()[0].fade_in, 2.0f));
    CHECK(pool2.cuelist(2)->cues().empty());
    CHECK(pool2.name(1) == "Escena 1");
    CHECK(pool2.color(3) == 0xE0312BFFu && pool2.color(25) == 0x2B6FE080u && pool2.color(1) == kNoExecutorColor);
    CHECK(pool2.cuelist(3)->cues()[0].notes == "Entra cuando el actor se va");
    CHECK(pool2.cuelist(3)->cues()[0].mib_mode == MibMode::Disabled && pool2.cuelist(3)->cues()[0].mib_fade_time &&
          near(*pool2.cuelist(3)->cues()[0].mib_fade_time, 1.5f));
    CHECK(loaded.cuelist.cues()[0].mib_mode == MibMode::Auto && !loaded.cuelist.cues()[0].mib_fade_time); // por defecto
    CHECK(settings2.network_nodes.size() == 2);
    if (settings2.network_nodes.size() == 2) {
        const auto& a = settings2.network_nodes[0];
        const auto& b = settings2.network_nodes[1];
        CHECK(a.name == "Escuela" && a.ip == "2.0.0.15" && a.port == 6454 && a.universes == std::vector<uint16_t>({0, 1}) && a.enabled);
        CHECK(b.ip == "2.255.255.255" && b.port == 6455 && b.universes.empty() && !b.enabled);
    }

    // Sin extras en el archivo (shows antiguos): se mantienen los valores por defecto.
    Show plain;
    build(plain);
    CHECK(save_to_file(path, plain.patch, plain.presets, plain.cuelist, &error));
    CHECK(load_from_file(path, loaded.patch, loaded.presets, loaded.cuelist, &error, {&pool2, &settings2}));
    CHECK(settings2.pro_pin == "1234" && pool2.cuelist(3)->cues().empty());
    CHECK(!settings2.show_stage_references && settings2.stage_zones.empty() && pool2.button_mode(3) == ButtonMode::Toggle);
    CHECK(pool2.color(3) == kNoExecutorColor && pool2.color(25) == kNoExecutorColor); // shows antiguos: color neutro
    CHECK(settings2.network_nodes.size() == 2); // show sin sección "network": se conserva la red actual
    std::filesystem::remove(path);
}

void test_executor_colors() {
    CHECK(format_color_hex(0xE0312BFFu) == "#E0312BFF");
    CHECK(format_color_hex(kNoExecutorColor) == "#00000000");
    CHECK(parse_color_hex("#e0312bff") == std::optional<uint32_t>(0xE0312BFFu));
    CHECK(parse_color_hex("#E0312B") == std::optional<uint32_t>(0xE0312BFFu)); // sin alfa: opaco
    CHECK(!parse_color_hex("E0312BFF") && !parse_color_hex("#E0312") && !parse_color_hex("#GG312BFF"));

    // Un "color" inválido rechaza la carga sin tocar el estado.
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_color.candileja.json").string();
    std::filesystem::remove(path);
    Show s;
    build(s);
    PlaybackEngine playback(s.cuelist, s.presets, s.patch, s.prog);
    ExecutorPool pool(s.cuelist, playback, s.presets, s.patch, s.prog);
    pool.set_color(2, 0x11223344u);
    auto root = serialize_show(s.patch, s.presets, s.cuelist, {&pool, nullptr});
    std::string text = root.dump();
    const auto at = text.find("#11223344");
    CHECK(at != std::string::npos);
    if (at != std::string::npos) text.replace(at, 9, "rojo");
    const auto bad = json::parse(text);
    std::string error;
    CHECK(bad && !deserialize_show(*bad, s.patch, s.presets, s.cuelist, &error, {&pool, nullptr}));
    CHECK(error.find("color") != std::string::npos);
    CHECK(pool.color(2) == 0x11223344u);
    pool.reset();
    CHECK(pool.color(2) == kNoExecutorColor);
}

// Auto-guardado: copia de respaldo en una subcarpeta nueva sin tocar el dirty flag ni el show en curso.
void test_engine_backup() {
    cuedmx::EngineConfig config;
    config.enable_web = false;
    auto engine = std::make_unique<cuedmx::Engine>(config);
    engine->with_state([](cuedmx::Engine::State& st) { st.executors.set_color(2, 0xF29E1FFFu); });
    engine->mark_dirty();
    const auto dir = std::filesystem::temp_directory_path() / "cuedmx_backup_test" / ".backup";
    std::filesystem::remove_all(dir.parent_path());
    const auto path = (dir / "Sin_Titulo_autosave.cdj.json").string();
    std::string error;
    CHECK(engine->save_backup(path, &error));
    CHECK(engine->dirty());
    Show loaded;
    PlaybackEngine playback(loaded.cuelist, loaded.presets, loaded.patch, loaded.prog);
    ExecutorPool pool(loaded.cuelist, playback, loaded.presets, loaded.patch, loaded.prog);
    CHECK(load_from_file(path, loaded.patch, loaded.presets, loaded.cuelist, &error, {&pool, nullptr}));
    CHECK(loaded.patch.fixtures().size() == 3 && pool.color(2) == 0xF29E1FFFu);
    std::filesystem::remove_all(dir.parent_path());
}

// Show Demo Escolar: patch, planta, cues con MIB y escenas frecuentes; ida y vuelta por el showfile.
void test_demo_show() {
    PatchManager patch;
    PresetManager presets;
    Cuelist cuelist;
    ShowSettings settings{.pro_pin = "5555"};
    build_demo_show(patch, presets, cuelist, settings);
    CHECK(patch.fixtures().size() == 18);
    for (const uint32_t id : {1u, 6u, 11u, 16u, 101u, 106u}) {
        const Fixture* f = patch.get_fixture(id);
        CHECK(f && f->universe == 0 && settings.layouts.front().positions.contains(id) && f->layout_color != 0 && validate_profile(*f->profile).empty());
    }
    CHECK(patch.get_fixture(1)->dmx_address == 0 && patch.get_fixture(6)->dmx_address == 5);
    const Fixture* head = patch.get_fixture(101);
    for (const auto t : {AttributeType::Pan, AttributeType::Tilt, AttributeType::ColorWheel, AttributeType::Gobo, AttributeType::Dimmer}) {
        CHECK(head->has_attribute(t));
    }
    const Fixture* par = patch.get_fixture(11);
    CHECK(par->profile->footprint == 5 && par->has_attribute(AttributeType::White) && par->has_attribute(AttributeType::Dimmer));
    CHECK(cuelist.cues().size() == 3 && cuelist.cues()[0].name == "General Cálido" && cuelist.cues()[1].name == "Frente Solo" &&
          cuelist.cues()[2].name == "Show Luces");
    CHECK(cuelist.mib_enabled());
    CHECK(settings.pro_pin == "5555" && settings.quick_scenes.size() == 3 && settings.stage_zones.size() == 3);

    const Value root = serialize_show(patch, presets, cuelist, {nullptr, &settings});
    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    ShowSettings settings2;
    std::string error;
    CHECK(deserialize_show(root, patch2, presets2, cuelist2, &error, {nullptr, &settings2}));
    CHECK(patch2.fixtures().size() == 18 && patch2.get_fixture(11)->layout_color == 0xF08C28FFu);
    CHECK(cuelist2.mib_enabled() && near(cuelist2.mib_time(), kDefaultMibTime) && cuelist2.cues().size() == 3);
    CHECK(settings2.quick_scenes.size() == 3 && settings2.quick_scenes[1].name == "Noche Azul" &&
          settings2.quick_scenes[1].values.size() == settings.quick_scenes[1].values.size());

    // Motor: escenas frecuentes y Cargar a controles.
    cuedmx::EngineConfig config;
    config.enable_web = false;
    config.network_defaults_file = "cuedmx_no_existe.json";
    auto engine = std::make_unique<cuedmx::Engine>(config);
    engine->load_demo_show();
    CHECK(!engine->dirty());
    CHECK(engine->recall_quick_scene(1).ok);
    CHECK(engine->with_state([](cuedmx::Engine::State& st) {
        return st.programmer.get_value(11, AttributeType::Blue).value_or(0.0f) == 1.0f && st.programmer.is_selected(11);
    }));
    CHECK(!engine->recall_quick_scene(5).ok); // ranura vacía
    CHECK(engine->store_quick_scene(5, "Mía").ok && engine->dirty());
    CHECK(engine->recall_quick_scene(5).ok);
    CHECK(engine->clear_quick_scene(5) && !engine->recall_quick_scene(5).ok);
    CHECK(!engine->store_quick_scene(kQuickSceneCount, "x").ok);
    CHECK(engine->load_cue_to_programmer(1, 3.0f).ok);
    CHECK(engine->with_state([](cuedmx::Engine::State& st) {
        // Look trackeado completo: el color de los Par viene del cue 3 y el frente del 3 (0.3).
        return st.programmer.get_value(101, AttributeType::Gobo).has_value() &&
               std::fabs(st.programmer.get_value(1, AttributeType::Dimmer).value_or(0.0f) - 0.3f) < 1e-4f && st.programmer.selection().size() == 18;
    }));
    CHECK(!engine->load_cue_to_programmer(1, 9.0f).ok);
}

// Escenas frecuentes como presets referenciados: los cues grabados con una escena se actualizan al guardarla encima.
void test_quick_scene_presets() {
    PatchManager patch;
    PresetManager presets;
    Cuelist cuelist;
    ShowSettings settings;
    build_demo_show(patch, presets, cuelist, settings);
    const QuickScene& general = settings.quick_scenes[0];
    const Preset* p1 = presets.get(general.preset_id);
    CHECK(p1 && p1->type == PresetType::All && p1->name == "General" && p1->value_count() == general.values.size());
    CHECK(cuelist.count_cues_referencing(general.preset_id) == 1 && cuelist.count_cues_referencing(999) == 0);

    // Ida y vuelta: el vínculo escena -> preset se conserva.
    ShowSettings settings2;
    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    std::string error;
    CHECK(deserialize_show(serialize_show(patch, presets, cuelist, {nullptr, &settings}), patch2, presets2, cuelist2, &error,
                           {nullptr, &settings2}));
    CHECK(settings2.quick_scenes[2].preset_id == settings.quick_scenes[2].preset_id &&
          cuelist2.count_cues_referencing(settings2.quick_scenes[2].preset_id) == 1);

    cuedmx::EngineConfig config;
    config.enable_web = false;
    config.network_defaults_file = "cuedmx_no_existe.json";
    auto engine = std::make_unique<cuedmx::Engine>(config);
    engine->load_demo_show();
    const auto dimmer = [&](float cue, uint32_t id) {
        return engine->with_state([&](cuedmx::Engine::State& st) {
            const auto s = st.cuelist.get_tracked_state(cue, st.presets);
            const auto it = s.find(attribute_key(id, AttributeType::Dimmer));
            return it != s.end() ? it->second : -1.0f;
        });
    };
    CHECK(engine->quick_scene_cue_links(0) == 1 && near(dimmer(1.0f, 1), 0.8f));

    // Escena "Noche Azul" a los controles y grabada como cue 4: el cue guarda la referencia al preset de la escena.
    CHECK(engine->recall_quick_scene(1).ok);
    CHECK(engine->quick_record(1, 4.0f, "Noche").ok);
    const uint32_t night = engine->with_state([](cuedmx::Engine::State& st) { return st.settings.quick_scenes[1].preset_id; });
    CHECK(engine->with_state([&](cuedmx::Engine::State& st) {
        const Cue* cue = st.cuelist.find(4.0f);
        const CueChannelValue& v = cue->values.at(1).at(AttributeType::Dimmer);
        return v.is_referenced && v.preset_id == night;
    }));
    CHECK(engine->quick_scene_cue_links(1) == 1 && near(dimmer(4.0f, 1), 0.1f));

    // Actualizar la escena propaga a los cues vinculados (1 de la General, 4 de Noche Azul).
    CHECK(engine->with_state([](cuedmx::Engine::State& st) { return st.programmer.set_attribute(1, AttributeType::Dimmer, 0.45f); }));
    const auto stored = engine->store_quick_scene(1, "Noche Azul");
    CHECK(stored.ok && stored.text.find("1 cue(s) vinculado(s)") != std::string::npos);
    CHECK(near(dimmer(4.0f, 1), 0.45f));
    CHECK(engine->with_state([&](cuedmx::Engine::State& st) { return st.settings.quick_scenes[1].preset_id == night; }));
    CHECK(engine->recall_quick_scene(0).ok);
    CHECK(engine->with_state([](cuedmx::Engine::State& st) { return st.programmer.set_attribute(1, AttributeType::Dimmer, 0.25f); }));
    CHECK(engine->store_quick_scene(0, "General").ok && near(dimmer(1.0f, 1), 0.25f));

    // Renombrar alcanza al preset; vaciar conserva el preset si hay cues vinculados y lo borra si no.
    CHECK(engine->rename_quick_scene(1, "Nocturno") &&
          engine->with_state([&](cuedmx::Engine::State& st) { return st.presets.get(night)->name == "Nocturno"; }));
    CHECK(engine->clear_quick_scene(1) && engine->with_state([&](cuedmx::Engine::State& st) { return st.presets.get(night) != nullptr; }));
    CHECK(near(dimmer(4.0f, 1), 0.45f));
    CHECK(engine->store_quick_scene(6, "Libre").ok);
    const uint32_t free_id = engine->with_state([](cuedmx::Engine::State& st) { return st.settings.quick_scenes[6].preset_id; });
    CHECK(free_id != 0 && engine->clear_quick_scene(6) &&
          engine->with_state([&](cuedmx::Engine::State& st) { return st.presets.get(free_id) == nullptr; }));
    CHECK(!engine->rename_quick_scene(6, "x"));
}

void test_network_defaults() {
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_config_red_default.json").string();
    std::string error;
    const std::vector<cuedmx::net::ArtNetNode> nodes = {{.name = "Nodo", .ip = "2.0.0.15", .universes = {0}}};
    CHECK(save_network_defaults(path, nodes, &error));
    std::vector<cuedmx::net::ArtNetNode> loaded;
    CHECK(load_network_defaults(path, loaded, &error));
    CHECK(loaded.size() == 1 && loaded[0].ip == "2.0.0.15" && loaded[0].universes == std::vector<uint16_t>({0}));

    // Universo fuera de rango o formato ajeno: error y `out` intacto.
    auto bad = json::parse(R"([{"ip": "2.0.0.1", "universes": [256]}])");
    CHECK(bad && !nodes_from_json(*bad, loaded, &error) && loaded.size() == 1);
    CHECK(!load_network_defaults("/nonexistent/candileja.json", loaded, &error) && loaded.size() == 1);
    std::filesystem::remove(path);

    // Atributos extendidos con nombre canónico.
    CHECK(attribute_from_name("warmwhite") == AttributeType::WarmWhite && attribute_name(AttributeType::ColdWhite) == "coldwhite");
    CHECK(attribute_from_name("amber") == AttributeType::Amber && attribute_from_name("uv") == AttributeType::UV &&
          attribute_from_name("shutter") == AttributeType::Shutter);
}

void test_pin() {
    ShowSettings s;
    CHECK(s.pro_pin == "1234");
    std::string error;
    CHECK(!change_pro_pin(s, "0000", "5678", "5678", &error) && error.find("actual") != std::string::npos);
    CHECK(!change_pro_pin(s, "1234", "567", "567", &error));          // demasiado corto
    CHECK(!change_pro_pin(s, "1234", "1234567", "1234567", &error));  // más de 6
    CHECK(!change_pro_pin(s, "1234", "12a4", "12a4", &error));        // no numérico
    CHECK(!change_pro_pin(s, "1234", "5678", "5679", &error) && error.find("coinciden") != std::string::npos);
    CHECK(s.pro_pin == "1234");                                       // ningún fallo aplica cambios
    CHECK(change_pro_pin(s, "1234", "135790", "135790", &error) && s.pro_pin == "135790");
    CHECK(is_valid_pin("1234") && !is_valid_pin("") && !is_valid_pin("12345678") && is_valid_pin("12345678", 8));

    // Persistencia y PIN inválido en el archivo -> el de fábrica.
    Show show;
    build(show);
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_pin.candileja.json").string();
    CHECK(save_to_file(path, show.patch, show.presets, show.cuelist, &error, {nullptr, &s}));
    ShowSettings loaded;
    CHECK(load_from_file(path, show.patch, show.presets, show.cuelist, &error, {nullptr, &loaded}) && loaded.pro_pin == "135790");
    auto root = json::parse(serialize_show(show.patch, show.presets, show.cuelist, {nullptr, &s}).dump());
    CHECK(root.has_value());
    if (root) {
        Value settings = Value::object();
        settings.set("pro_pin", "");
        root->set("settings", settings);
        CHECK(deserialize_show(*root, show.patch, show.presets, show.cuelist, &error, {nullptr, &loaded}));
        CHECK(loaded.pro_pin == "1234");
    }
    std::filesystem::remove(path);
}

// Engine: red predeterminada del equipo -> red guardada en el show -> Show nuevo.
void test_engine_network() {
    const auto dir = std::filesystem::temp_directory_path();
    const auto defaults = (dir / "cuedmx_engine_red.json").string();
    std::filesystem::remove(defaults);
    cuedmx::EngineConfig config;
    config.enable_web = false;
    config.network_defaults_file = defaults;
    auto engine = std::make_unique<cuedmx::Engine>(config);
    std::string error;
    CHECK(engine->start(&error));
    // Sin archivo: broadcast 2.255.255.255 al Universo 1.
    auto nodes = engine->artnet_nodes();
    CHECK(nodes.size() == 1 && nodes[0].ip == "2.255.255.255" && nodes[0].universes == std::vector<uint16_t>({0}));

    CHECK(engine->set_artnet_nodes({{.name = "Escuela", .ip = "2.0.0.15", .universes = {0}}}, &error));
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return s.settings.network_nodes.size() == 1 && s.settings.network_nodes[0].ip == "2.0.0.15"; }));
    CHECK(engine->save_network_defaults(&error));

    // El show guarda su red y la aplica al cargarse.
    const auto show = (dir / "cuedmx_engine_net").string();
    CHECK(engine->execute("Save Show " + show).ok);
    CHECK(engine->set_artnet_nodes({{.name = "Otro", .ip = "10.0.0.9"}}, &error));
    CHECK(engine->execute("Load Show " + show).ok);
    nodes = engine->artnet_nodes();
    CHECK(nodes.size() == 1 && nodes[0].ip == "2.0.0.15");

    // Dirty flag: comandos que editan lo activan; Go/List no; Save Show lo limpia.
    CHECK(!engine->dirty());
    CHECK(engine->execute("Fixture 1 At 50").ok);
    CHECK(engine->dirty());
    CHECK(engine->execute("Record Cue 1").ok);
    CHECK(engine->execute("Save Show " + show).ok);
    CHECK(!engine->dirty());
    CHECK(engine->execute("Go").ok);
    CHECK(engine->execute("List Cues").ok);
    CHECK(!engine->dirty());
    engine->checkpoint("GUI");
    CHECK(engine->dirty());
    CHECK(std::filesystem::exists(cuedmx::core::showfile_path(show)));
    const auto shows = cuedmx::core::list_shows();
    CHECK(std::any_of(shows.begin(), shows.end(), [](const auto& s) { return s.name == "cuedmx_engine_net" && s.size > 0; }));

    // Show nuevo conservando el patch: cues y programador vacíos, fixtures y red intactos.
    const auto fixtures = engine->with_state([](cuedmx::Engine::State& s) { return s.patch.fixtures().size(); });
    CHECK(fixtures > 0);
    CHECK(engine->set_artnet_nodes({{.name = "Actual", .ip = "10.0.0.7"}}, &error));
    engine->new_show(true);
    CHECK(!engine->dirty());
    CHECK(engine->with_state([&](cuedmx::Engine::State& s) {
        return s.patch.fixtures().size() == fixtures && s.cuelist.cues().empty() && !s.programmer.has_values();
    }));
    nodes = engine->artnet_nodes();
    CHECK(nodes.size() == 1 && nodes[0].ip == "10.0.0.7");

    // Show nuevo: patch vacío, PIN conservado, red predeterminada del equipo.
    engine->with_state([](cuedmx::Engine::State& s) { s.settings.pro_pin = "4321"; });
    CHECK(engine->set_artnet_nodes({{.name = "Otro", .ip = "10.0.0.9"}}, &error));
    engine->new_show();
    CHECK(engine->with_state([](cuedmx::Engine::State& s) { return s.patch.fixtures().empty() && s.settings.pro_pin == "4321"; }));
    nodes = engine->artnet_nodes();
    CHECK(nodes.size() == 1 && nodes[0].ip == "2.0.0.15");

    // Un segundo arranque del equipo usa la red guardada.
    engine->stop();
    auto engine2 = std::make_unique<cuedmx::Engine>(config);
    CHECK(engine2->start(&error));
    nodes = engine2->artnet_nodes();
    CHECK(nodes.size() == 1 && nodes[0].ip == "2.0.0.15");
    engine2->stop();
    std::filesystem::remove(defaults);
    std::filesystem::remove(cuedmx::core::showfile_path(show));
}

} // namespace

// Librería de fixtures: .cdjf manda sobre el formato anterior con el mismo nombre; el legado y los .json se siguen leyendo.
void test_fixture_library_cdjf() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "cuedmx_lib_cdjf";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto profile = [](const char* model, uint16_t footprint) {
        FixtureProfile p;
        p.manufacturer = "Test";
        p.model = model;
        p.footprint = footprint;
        p.channels = {{.attribute = AttributeType::Dimmer, .offset = 0}};
        return p;
    };
    std::string error;
    CHECK(save_profile_to_file((dir / "par.cdjf").string(), profile("Par nuevo", 1), &error));
    CHECK(save_profile_to_file((dir / "par.candileja-fixture.json").string(), profile("Par viejo", 1), &error)); // mismo nombre base
    CHECK(save_profile_to_file((dir / "barra.candileja-fixture.json").string(), profile("Barra", 1), &error));
    CHECK(save_profile_to_file((dir / "foco.json").string(), profile("Foco", 1), &error));
    {
        std::ofstream(dir / "ajeno.json") << R"({"otra": "cosa"})"; // JSON ajeno: se omite sin avisos
        std::ofstream(dir / "notas.txt") << "x";
    }
    std::vector<std::string> errors;
    const auto library = scan_fixture_library(dir.string(), &errors);
    CHECK(library.size() == 3 && errors.empty());
    bool nuevo = false, viejo = false, barra = false, foco = false;
    for (const auto& e : library) {
        nuevo |= e.profile.model == "Par nuevo" && e.path.ends_with("par.cdjf");
        viejo |= e.profile.model == "Par viejo";
        barra |= e.profile.model == "Barra";
        foco |= e.profile.model == "Foco";
    }
    CHECK(nuevo && !viejo && barra && foco);
    CHECK(is_fixture_profile_name("a.cdjf") && is_fixture_profile_name("a.candileja-fixture.json") && !is_fixture_profile_name("a.json"));
    CHECK(kFixtureProfileExtension == ".cdjf");
    fs::remove_all(dir);
}

int main() {
    test_fixture_library_cdjf();
    test_roundtrip();
    test_invalid_files();
    test_json_and_helpers();
    test_fixture_profiles();
    test_artnet_nodes();
    test_show_extras();
    test_executor_colors();
    test_engine_backup();
    test_pin();
    test_network_defaults();
    test_engine_network();
    test_demo_show();
    test_quick_scene_presets();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_showfile: OK");
    return EXIT_SUCCESS;
}
