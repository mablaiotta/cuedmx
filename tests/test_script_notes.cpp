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
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/notes.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/gui/script_exporter.hpp"
#include "cuedmx/net/osc_sender.hpp"

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace cuedmx;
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

// Borrado sin excepciones (en Windows el SO puede retener el archivo un instante).
void remove_quietly(const std::filesystem::path& p) {
    std::error_code ec;
    std::filesystem::remove(p, ec);
}

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

std::vector<float> cues_of(std::string_view text) {
    std::vector<float> out;
    for (const auto& g : parse_cue_links(text)) {
        if (g.cue) out.push_back(*g.cue);
    }
    return out;
}

void test_markers() {
    CHECK(cues_of("[cue 1]") == std::vector<float>{1.0f});
    const auto two = cues_of("Entra [cue 2.5] ahora");
    CHECK(two.size() == 1 && near(two[0], 2.5f));
    CHECK(cues_of("[CUE 10]") == std::vector<float>{10.0f});
    CHECK(cues_of("[Cue 3] y [cue 4]").size() == 2);
    CHECK(cues_of("[cue]").empty() && cues_of("[cue x]").empty() && cues_of("[cue 3.]").empty() && cues_of("[cue 0]").empty());
    CHECK(cues_of("cue 2").empty() && cues_of("[cuenta 2]").empty() && cues_of("").empty());
    // Los literales se conservan íntegros: concatenar los fragmentos reconstruye el texto original.
    const std::string src = "A [cue 1] B [CUE 2.5] C [x] D";
    std::string rebuilt;
    for (const auto& g : parse_cue_links(src)) rebuilt += g.text;
    CHECK(rebuilt == src);
}

void test_multidepartment_markers() {
    const auto segs = parse_cue_links("[cue 1] [dmx: 2.5] [play: 3.0] [video: 1.0] [all: 4.0] [DMX 7] [Play:8]");
    std::vector<NoteSegment> marks;
    for (const auto& g : segs) {
        if (g.cue) marks.push_back(g);
    }
    CHECK(marks.size() == 7);
    CHECK(marks[0].kind == NoteMarker::Cue && near(*marks[0].cue, 1.0f));
    CHECK(marks[1].kind == NoteMarker::Dmx && near(*marks[1].cue, 2.5f) && marks[1].text == "[dmx: 2.5]");
    CHECK(marks[2].kind == NoteMarker::Play && near(*marks[2].cue, 3.0f));
    CHECK(marks[3].kind == NoteMarker::Video && near(*marks[3].cue, 1.0f));
    CHECK(marks[4].kind == NoteMarker::All && near(*marks[4].cue, 4.0f));
    CHECK(marks[5].kind == NoteMarker::Dmx && near(*marks[5].cue, 7.0f)); // sin dos puntos, sin distinguir mayúsculas
    CHECK(marks[6].kind == NoteMarker::Play && near(*marks[6].cue, 8.0f));
    // Solo iluminación y llamadas globales disparan el cue en CueDMX.
    CHECK(marker_triggers_lighting(NoteMarker::Cue) && marker_triggers_lighting(NoteMarker::Dmx) && marker_triggers_lighting(NoteMarker::All));
    CHECK(!marker_triggers_lighting(NoteMarker::Play) && !marker_triggers_lighting(NoteMarker::Video) && !marker_triggers_lighting(NoteMarker::Text));
    CHECK(std::string(marker_label(NoteMarker::Dmx)) == "DMX" && std::string(marker_label(NoteMarker::Video)) == "Video");
    // Formatos inválidos: quedan como texto.
    CHECK(parse_cue_links("[play:]").size() == 1 && !parse_cue_links("[play:]")[0].cue);
    CHECK(!parse_cue_links("[video: x]")[0].cue && !parse_cue_links("[all: 0]")[0].cue);
    CHECK(!parse_cue_links("[dmx: 3.]")[0].cue && !parse_cue_links("[lux 3]")[0].cue && !parse_cue_links("[cuenta 2]")[0].cue);
    std::string rebuilt;
    for (const auto& g : segs) rebuilt += g.text;
    CHECK(rebuilt == "[cue 1] [dmx: 2.5] [play: 3.0] [video: 1.0] [all: 4.0] [DMX 7] [Play:8]");
    CHECK(near(clamp_font_scale(0.1f), 0.8f) && near(clamp_font_scale(5.0f), 2.0f) && near(clamp_font_scale(1.2f), 1.2f));
}

struct Rig {
    PatchManager patch;
    Programmer prog{patch};
    PresetManager presets;
    Cuelist cuelist;
};

void test_unified_prefixes() {
    const auto one = [](std::string_view t) { return parse_cue_links(t).front(); };
    // Español e inglés, mayúsculas indistintas, con o sin dos puntos.
    for (const char* t : {"[luces 2]", "[LUCES: 2]", "[Dmx 2]", "[dmx:2]", "[cue 2]", "[CUE: 2]"}) {
        const auto g = one(t);
        CHECK(g.cue && near(*g.cue, 2.0f) && g.target && near(*g.target, 2.0f) && marker_triggers_lighting(g.kind));
    }
    CHECK(one("[luces 2]").kind == NoteMarker::Dmx && one("[cue 2]").kind == NoteMarker::Cue);
    for (const char* t : {"[audio 3]", "[Audio: 3]", "[play 3]", "[SOUND: 3]", "[sound 3]"}) {
        const auto g = one(t);
        CHECK(g.kind == NoteMarker::Play && g.cue && near(*g.cue, 3.0f) && !g.target);
    }
    for (const char* t : {"[video 4.5]", "[VID: 4.5]", "[vid 4.5]"}) {
        const auto g = one(t);
        CHECK(g.kind == NoteMarker::Video && g.cue && near(*g.cue, 4.5f) && !g.target);
    }
    for (const char* t : {"[global 5]", "[ALL: 5]", "[all 5]"}) {
        const auto g = one(t);
        CHECK(g.kind == NoteMarker::All && g.target && near(*g.target, 5.0f) && g.calls.empty());
    }
    CHECK(parse_cue_links("[cue2]").front().cue.has_value()); // sin espacio
    CHECK(!one("[luz 2]").cue && !one("[allegro 2]").cue && !one("[global]").cue && !one("[audio: x]").cue);

    // Global compuesta: la parte de luces es el target; el resto, informativo.
    auto g = one("[global: audio 1.0 luces 2.0]");
    CHECK(g.kind == NoteMarker::All && g.target && near(*g.target, 2.0f) && g.calls.size() == 2);
    CHECK(g.calls[0].kind == NoteMarker::Play && near(g.calls[0].number, 1.0f));
    CHECK(g.calls[1].kind == NoteMarker::Dmx && near(g.calls[1].number, 2.0f) && !g.fallback_id);
    g = one("[all: play 3 luces 4]");
    CHECK(g.target && near(*g.target, 4.0f) && g.calls.size() == 2 && g.text == "[all: play 3 luces 4]");
    g = one("[GLOBAL: Video 7, DMX: 8 | Final]");
    CHECK(g.target && near(*g.target, 8.0f) && g.calls[0].kind == NoteMarker::Video);
    g = one("[global: audio 1 video 2]"); // sin iluminación: nada que disparar
    CHECK(!g.target && g.cue && near(*g.cue, 1.0f) && g.calls.size() == 2);
    // Número general (fallback_id) dispara la escena DMX.
    g = one("[global: 5.0 | Apagón General]");
    CHECK(g.target && near(*g.target, 5.0f) && g.fallback_id && near(*g.fallback_id, 5.0f) && g.calls.empty());
    g = one("[global: 5.0 audio 1]");
    CHECK(g.target && near(*g.target, 5.0f) && g.calls.size() == 1);
    g = one("[global: 5.0 luces 6]"); // luces explícito gana al general
    CHECK(g.target && near(*g.target, 6.0f) && g.fallback_id && near(*g.fallback_id, 5.0f));
    CHECK(!one("[global: audio]").cue && !one("[global: luces 0]").cue && !one("[global: foo 1]").cue && !one("[global: global 1]").cue);
    CHECK(!one("[global: 5 6]").cue);
    // Texto entre llamadas y reconstrucción íntegra.
    const std::string src = "A [Luces 1] B [all: audio 2 luces 3] C [vid 4] [x]";
    std::string rebuilt;
    std::size_t calls = 0;
    for (const auto& seg : parse_cue_links(src)) rebuilt += seg.text, calls += seg.cue.has_value();
    CHECK(rebuilt == src && calls == 3);
    CHECK(gui::note_badge_label(one("[global: audio 1.0 luces 2.0]")) == "Global Audio 1 \xC2\xB7 Luces 2");
    CHECK(gui::note_badge_label(one("[luces 2.5]")) == "DMX 2.5" && gui::note_badge_label(one("[global: 5]")) == "Global 5");
}

void test_quoted_descriptions() {
    const auto one = [](std::string_view t) { return parse_cue_links(t); };
    auto v = one("[audio: 1.0 \"Ambiente lluvia y viento\"]");
    CHECK(v.size() == 1 && v[0].kind == NoteMarker::Play && v[0].cue && near(*v[0].cue, 1.0f) && !v[0].target);
    CHECK(v[0].id == "1.0" && v[0].prefix == "audio" && v[0].description == "Ambiente lluvia y viento");
    v = one("[luces: 1.0 \"General penumbra azul\"]");
    CHECK(v.size() == 1 && v[0].kind == NoteMarker::Dmx && v[0].target && near(*v[0].target, 1.0f));
    CHECK(v[0].id == "1.0" && v[0].prefix == "luces" && v[0].description == "General penumbra azul");
    v = one("[play: 2.0 \"Efecto puerta rechinando\"]");
    CHECK(v.size() == 1 && v[0].kind == NoteMarker::Play && near(*v[0].cue, 2.0f) && v[0].description == "Efecto puerta rechinando");
    v = one("[audio: 1.0 | Ambiente lluvia y viento]");
    CHECK(v.size() == 1 && v[0].description == "Ambiente lluvia y viento" && v[0].id == "1.0");
    v = one("[Luces 2.0 |  \"Con ambos\" ]");
    CHECK(v.size() == 1 && v[0].description == "Con ambos");
    v = one("[LUCES: 2.0]");
    CHECK(v.size() == 1 && v[0].description.empty() && v[0].id == "2.0");
    v = one("[video 3 \xE2\x80\x9CSecuencia\xE2\x80\x9D]");
    CHECK(v.size() == 1 && v[0].kind == NoteMarker::Video && v[0].description == "Secuencia");
    v = one("[global: audio 1.0 luces 2.0 \"Apag\xC3\xB3n\"]");
    CHECK(v.size() == 1 && v[0].target && near(*v[0].target, 2.0f) && v[0].description == "Apag\xC3\xB3n" && v[0].id == "2.0");
    v = one("[sound: 4 \"Trueno\"] y [all: 5 | Final]");
    CHECK(v.size() == 3 && v[0].kind == NoteMarker::Play && v[2].kind == NoteMarker::All && v[2].description == "Final");
    // Una línea completa del libreto: ninguna llamada queda como texto crudo.
    for (const auto& g : one("[audio: 1.0 \"Ambiente lluvia y viento\"]")) CHECK(g.kind != NoteMarker::Text);
    CHECK(!one("[audio: 1.0 sin comillas]")[0].cue);
}

void test_showfile_roundtrip_unified() {
    Rig a;
    PlaybackEngine playback{a.cuelist, a.presets, a.patch, a.prog};
    ExecutorPool pool{a.cuelist, playback, a.presets, a.patch, a.prog};
    ShowSettings settings;
    settings.script.script_text = "# Acto\n[global: audio 1.0 luces 2.0] y [Luces 3]\n[global: 5.0 | Apagón General]";
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_script_unified.candileja.json").string();
    std::string error;
    CHECK(save_to_file(path, a.patch, a.presets, a.cuelist, &error, {&pool, &settings}));
    Rig b;
    PlaybackEngine playback_b{b.cuelist, b.presets, b.patch, b.prog};
    ExecutorPool pool_b{b.cuelist, playback_b, b.presets, b.patch, b.prog};
    ShowSettings loaded;
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&pool_b, &loaded}));
    CHECK(loaded.script.script_text == settings.script.script_text);
    std::size_t targets = 0;
    for (const auto& seg : parse_cue_links(loaded.script.script_text)) targets += seg.target.has_value();
    CHECK(targets == 3);
    remove_quietly(path);
}

void test_osc() {
    CHECK(net::format_osc_cue(2.0f) == "2.0" && net::format_osc_cue(12.5f) == "12.5" && net::format_osc_cue(3.25f) == "3.25");
    const auto pkt = net::encode_osc_string_message(net::kOscActiveAddress, "2.0");
    const std::string expect("/cuedmx/active\0\0,s\0\0" "2.0\0", 14 + 2 + 4 + 4);
    CHECK(pkt.size() == expect.size() && pkt.size() % 4 == 0 && std::equal(pkt.begin(), pkt.end(), expect.begin()));
#ifndef _WIN32
    // Entrega real por UDP en bucle local.
    const int rx = ::socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(rx >= 0 && ::bind(rx, reinterpret_cast<sockaddr*>(&addr), sizeof addr) == 0);
    socklen_t len = sizeof addr;
    ::getsockname(rx, reinterpret_cast<sockaddr*>(&addr), &len);
    timeval tv{1, 0};
    ::setsockopt(rx, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    net::OscSender sender;
    CHECK(sender.is_open() && sender.set_target("127.0.0.1", ntohs(addr.sin_port)) && !sender.set_target("x", 1));
    CHECK(sender.send_active_cue(2.0f));
    char buf[128]{};
    const ssize_t n = ::recv(rx, buf, sizeof buf, 0);
    CHECK(n == static_cast<ssize_t>(expect.size()) && std::string(buf, static_cast<std::size_t>(n > 0 ? n : 0)) == expect);
    ::close(rx);
#endif
}

void test_linked_script_file() {
    const auto dir = std::filesystem::temp_directory_path();
    const std::string linked = (dir / "cuedmx_test.cuescript.md").string();
    std::string error;
    CHECK(write_script_file(linked, "# Maestro\nEntra [dmx: 2.5] y suena [play: 3]", &error));
    std::string read;
    CHECK(read_script_file(linked, read, &error) && read == "# Maestro\nEntra [dmx: 2.5] y suena [play: 3]");
    CHECK(!read_script_file((dir / "no_existe_cuedmx.cuescript.md").string(), read, &error) && !error.empty());
    CHECK(!write_script_file("/nonexistent_dir_cuedmx/x.cuescript.md", "x", &error));

    Rig a;
    PlaybackEngine playback{a.cuelist, a.presets, a.patch, a.prog};
    ExecutorPool pool{a.cuelist, playback, a.presets, a.patch, a.prog};
    ShowSettings settings;
    settings.script.script_text = "texto embebido antiguo";
    settings.script.linked_script_path = linked;
    settings.script.font_scale = 1.4f;
    const auto show = (dir / "cuedmx_linked_show.candileja.json").string();
    CHECK(save_to_file(show, a.patch, a.presets, a.cuelist, &error, {&pool, &settings}));

    Rig b;
    PlaybackEngine playback_b{b.cuelist, b.presets, b.patch, b.prog};
    ExecutorPool pool_b{b.cuelist, playback_b, b.presets, b.patch, b.prog};
    ShowSettings loaded;
    CHECK(load_from_file(show, b.patch, b.presets, b.cuelist, &error, {&pool_b, &loaded}));
    CHECK(loaded.script.linked_script_path == linked && near(loaded.script.font_scale, 1.4f));
    CHECK(loaded.script.script_text == "# Maestro\nEntra [dmx: 2.5] y suena [play: 3]"); // el archivo en disco manda

    // Otro programa de la Suite edita el maestro: el siguiente show cargado lo recoge.
    CHECK(write_script_file(linked, "# Editado por CuePlay\n[play: 9]", &error));
    CHECK(load_from_file(show, b.patch, b.presets, b.cuelist, &error, {&pool_b, &loaded}));
    CHECK(loaded.script.script_text == "# Editado por CuePlay\n[play: 9]");

    // Archivo desaparecido: se conserva el texto embebido del show.
    remove_quietly(linked);
    ShowSettings fallback;
    CHECK(load_from_file(show, b.patch, b.presets, b.cuelist, &error, {&pool_b, &fallback}));
    CHECK(fallback.script.script_text == "texto embebido antiguo" && fallback.script.linked_script_path == linked);

    // Desvinculado: nada que recargar.
    settings.script.linked_script_path.clear();
    CHECK(save_to_file(show, a.patch, a.presets, a.cuelist, &error, {&pool, &settings}));
    ShowSettings unlinked;
    CHECK(load_from_file(show, b.patch, b.presets, b.cuelist, &error, {&pool_b, &unlinked}));
    CHECK(unlinked.script.linked_script_path.empty() && unlinked.script.script_text == "texto embebido antiguo");
    remove_quietly(show);
}

void test_persistence() {
    Rig a;
    PlaybackEngine playback{a.cuelist, a.presets, a.patch, a.prog};
    ExecutorPool pool{a.cuelist, playback, a.presets, a.patch, a.prog};
    a.cuelist.record_cue(1.0f, a.prog, 0.0f, 0.0f, 0.0f, false);
    CHECK(a.cuelist.set_cue_prompt(1.0f, "Entra la actriz -> GO al portazo"));
    ShowSettings settings;
    settings.script.script_text = "# Acto I\nEntra Ana [cue 1]\n- luz de calle [cue 2.5]";
    settings.script.font_scale = 1.6f;
    settings.script.follow_cue = false;
    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_script_test.candileja.json").string();
    std::string error;
    CHECK(save_to_file(path, a.patch, a.presets, a.cuelist, &error, {&pool, &settings}));

    Rig b;
    PlaybackEngine playback_b{b.cuelist, b.presets, b.patch, b.prog};
    ExecutorPool pool_b{b.cuelist, playback_b, b.presets, b.patch, b.prog};
    ShowSettings loaded;
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&pool_b, &loaded}));
    CHECK(loaded.script == settings.script);
    CHECK(near(loaded.script.font_scale, 1.6f) && !loaded.script.follow_cue);
    CHECK(b.cuelist.find(1.0f) && b.cuelist.find(1.0f)->prompt_text == "Entra la actriz -> GO al portazo");

    // Valores de fábrica: no hace falta sección y se recuperan los por defecto.
    ShowSettings plain;
    CHECK(save_to_file(path, a.patch, a.presets, a.cuelist, &error, {&pool, &plain}));
    ShowSettings defaults;
    defaults.script.font_scale = 2.0f;
    CHECK(load_from_file(path, b.patch, b.presets, b.cuelist, &error, {&pool_b, &defaults}));
    CHECK(defaults.script == ShowScript{});
    remove_quietly(path);

    CHECK(near(clamp_font_scale(0.1f), kMinScriptFontScale) && near(clamp_font_scale(9.0f), kMaxScriptFontScale));
}

void test_export() {
    ShowScript script;
    script.script_text = "# Acto I\nEntra Ana [cue 1] *despacio*\n- Sube la luz [CUE 2.5] & humo <fuerte>\nTexto **negrita** [play: 3.0] [dmx: 4]";
    const std::vector<gui::ExportCue> cues = {{2.5f, "Atardecer", "GO al <portazo>"}, {1.0f, "Inicio", ""}};

    const std::string md = gui::script_to_markdown(script, cues, "Mi Obra");
    CHECK(md.rfind("# Mi Obra\n", 0) == 0);
    CHECK(md.find("Entra Ana [cue 1] *despacio*") != std::string::npos); // marcadores intactos
    CHECK(md.find("[CUE 2.5]") != std::string::npos);
    CHECK(md.find("## Notas técnicas por cue") != std::string::npos && md.find("- [cue 2.5] Atardecer: GO al <portazo>") != std::string::npos);
    CHECK(md.find("[cue 1] Inicio") == std::string::npos); // sin pie técnico no entra en el resumen

    const std::string html = gui::script_to_html(script, cues, "Mi <Obra>");
    CHECK(html.rfind("<!DOCTYPE html>", 0) == 0 && html.find("</html>") != std::string::npos);
    CHECK(html.find("@media print") != std::string::npos && html.find("background:#fff") != std::string::npos);
    CHECK(html.find("<title>Mi &lt;Obra&gt; - Libreto</title>") != std::string::npos);
    CHECK(html.find("<h1>Acto I</h1>") != std::string::npos);
    CHECK(html.find("<span class=\"cue\">Cue 1</span>") != std::string::npos && html.find("<span class=\"cue\">Cue 2.5</span>") != std::string::npos);
    CHECK(html.find("<span class=\"aux\">Play 3</span>") != std::string::npos && html.find("<span class=\"cue\">DMX 4</span>") != std::string::npos);
    CHECK(md.find("[play: 3.0]") != std::string::npos && md.find("[dmx: 4]") != std::string::npos);
    CHECK(html.find("<em>despacio</em>") != std::string::npos && html.find("<strong>negrita</strong>") != std::string::npos);
    CHECK(html.find("humo &lt;fuerte&gt;") != std::string::npos && html.find("&amp;") != std::string::npos); // escapado
    CHECK(html.find("<ul>") != std::string::npos && html.find("</ul>") != std::string::npos);
    CHECK(html.find("<div class=\"prompt\">GO al &lt;portazo&gt;</div>") != std::string::npos);
    CHECK(html.find("Resumen de escenas") != std::string::npos);
    CHECK(html.find("Inicio") < html.find("Atardecer")); // escenas ordenadas por número de cue
    CHECK(html.find("<script") == std::string::npos);

    const auto path = (std::filesystem::temp_directory_path() / "cuedmx_script_export.html").string();
    std::string error;
    CHECK(gui::write_text_file(path, html, &error));
    {
        std::ifstream in(path, std::ios::binary); // se cierra al salir del bloque: Windows no borra archivos abiertos
        std::stringstream ss;
        ss << in.rdbuf();
        CHECK(ss.str() == html);
    }
    remove_quietly(path);
    CHECK(!gui::write_text_file("/nonexistent_dir_cuedmx/x.md", md, &error) && !error.empty());
    CHECK(gui::format_cue_number(12.0f) == "12" && gui::format_cue_number(2.5f) == "2.5");
}

void test_pdf() {
    ShowScript script;
    script.script_text = "# Acto I\nEntra Ana (con *prisa*) [luces 1] y [global: audio 2 luces 3]\n\nTexto \xC3\xA1\xC3\xA9 con par\xC3\xA9ntesis ) \\ [video 4] [play 5]";
    const std::vector<gui::ExportCue> cues = {{1.0f, "Inicio", "GO al portazo"}};
    const std::string pdf = gui::script_to_pdf(script, cues, "Mi Obra");
    CHECK(pdf.rfind("%PDF-1.4", 0) == 0 && pdf.find("%%EOF") != std::string::npos);
    CHECK(pdf.find("/MediaBox [0 0 595.00 842.00]") != std::string::npos);
    CHECK(pdf.find("0.898 0.663 0.235 RG") != std::string::npos);  // ámbar
    CHECK(pdf.find("0.063 0.725 0.506 RG") != std::string::npos);  // verde
    CHECK(pdf.find("0.545 0.361 0.965 RG") != std::string::npos);  // violeta
    CHECK(pdf.find("0.024 0.714 0.831 RG") != std::string::npos);  // cian
    CHECK(pdf.find("Notas t\\351cnicas por cue") != std::string::npos);
    CHECK(gui::script_to_pdf(script, cues, "x", gui::PdfPaper::Letter).find("[0 0 612.00 792.00]") != std::string::npos);
    // xref: el offset de cada objeto apunta a "N 0 obj".
    const std::size_t sx = pdf.rfind("startxref\n");
    const std::size_t xref = std::stoul(pdf.substr(sx + 10));
    CHECK(pdf.compare(xref, 4, "xref") == 0);
    const std::size_t first = pdf.find("0000000000 65535 f \n", xref) + 21;
    CHECK(pdf.compare(std::stoul(pdf.substr(first, 10)), 7, "1 0 obj") == 0);
    // Libreto largo: varias páginas.
    ShowScript big;
    for (int i = 0; i < 200; ++i) big.script_text += "L\xC3\xADnea " + std::to_string(i) + " [cue " + std::to_string(i + 1) + "]\n";
    const std::string big_pdf = gui::script_to_pdf(big, {}, "Largo");
    CHECK(big_pdf.find("/Count 1 ") == std::string::npos && big_pdf.find("/Type /Pages /Count") != std::string::npos);
}

} // namespace

// Con 0xc0000409 (abort sin mensaje) el último "-> test_x" impreso delata qué prueba terminó el proceso.
#define TRACE_TEST(fn)                         \
    do {                                       \
        std::fprintf(stderr, "-> " #fn "\n"); \
        std::fflush(stderr);                   \
        fn();                                  \
    } while (0)

int main() try {
    TRACE_TEST(test_pdf);
    TRACE_TEST(test_markers);
    TRACE_TEST(test_multidepartment_markers);
    TRACE_TEST(test_unified_prefixes);
    TRACE_TEST(test_quoted_descriptions);
    TRACE_TEST(test_showfile_roundtrip_unified);
    TRACE_TEST(test_osc);
    TRACE_TEST(test_linked_script_file);
    TRACE_TEST(test_persistence);
    TRACE_TEST(test_export);
    if (g_failures == 0) std::puts("test_script_notes: OK");
    return g_failures == 0 ? 0 : 1;
} catch (const std::exception& e) { // sin esto una excepción acaba en abort() (0xc0000409 en Windows) sin pista del motivo
    std::fprintf(stderr, "excepción no controlada: %s\n", e.what());
    return 1;
}
