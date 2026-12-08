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

#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// Notas de guion / libreto teatral. Se guardan con el show: `ShowSettings::script` (libreto de la obra y notas generales de cabina) y `Cue::prompt_text` (pie de guion del cue: "Entra la actriz -> GO al portazo").
namespace cuedmx::core {

inline constexpr std::size_t kMaxShowNotesLength = 64 * 1024;
inline constexpr std::size_t kMaxPromptTextLength = 2000;

// Recorta al máximo permitido sin cortar un carácter UTF-8 a la mitad.
[[nodiscard]] inline std::string clamp_note(std::string text, std::size_t max_bytes) {
    if (text.size() <= max_bytes) return text;
    std::size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
    text.resize(cut);
    return text;
}

inline constexpr float kMinScriptFontScale = 0.8f;
inline constexpr float kMaxScriptFontScale = 2.0f;
inline constexpr float kScriptFontStep = 0.1f;
inline constexpr std::string_view kLinkedScriptSuffix = ".cuescript.md"; // archivo maestro compartido por la Suite Cue

// Libreto de la obra (Markdown) con las llamadas [cue X] / [dmx: X] / [play: X] / [video: X] / [all: X]; se guarda con el
// show (settings.script). Si `linked_script_path` apunta a un .cuescript.md existente, su contenido manda al cargar el show.
struct ShowScript {
    std::string script_text{};        // contenido completo del libreto
    std::string linked_script_path{}; // archivo externo .cuescript.md enlazado ("" = texto embebido en el show)
    float font_scale = 1.0f;          // zoom de lectura para cabina (A- / A+), 0.8x..2.0x
    bool follow_cue = true;           // auto-scroll y resaltado del cue activo

    bool operator==(const ShowScript&) const = default;
};

[[nodiscard]] inline float clamp_font_scale(float scale) noexcept {
    return scale < kMinScriptFontScale ? kMinScriptFontScale : (scale > kMaxScriptFontScale ? kMaxScriptFontScale : scale);
}

// Lee / escribe el archivo maestro .cuescript.md (texto plano UTF-8). Si falla, `error` explica por qué.
inline bool read_script_file(const std::string& path, std::string& out, std::string* error = nullptr) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error) *error = "no se pudo abrir " + path;
        return false;
    }
    std::ostringstream content;
    content << file.rdbuf();
    out = content.str();
    return true;
}

inline bool write_script_file(const std::string& path, const std::string& text, std::string* error = nullptr) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        if (error) *error = "no se pudo escribir " + path;
        return false;
    }
    file << text;
    file.flush();
    if (!file) {
        if (error) *error = "error de escritura en " + path;
        return false;
    }
    return true;
}

// Departamento al que pertenece una llamada del libreto.
enum class NoteMarker : uint8_t {
    Text,  // texto literal
    Cue,   // [cue X]   iluminación CueDMX
    Dmx,   // [dmx: X] / [luces: X]  iluminación CueDMX
    Play,  // [play: X] / [audio: X] / [sound: X]  audio (CuePlay)
    Video, // [video: X] / [vid: X]  vídeo (CueVideo)
    All,   // [global: X] / [all: X]  llamada global de cabina (simple o compuesta)
};

// Las llamadas de iluminación disparan el cue en CueDMX; audio y vídeo solo se muestran. Una global lo dispara si
// `NoteSegment::target` tiene valor (ver `NoteSegment`).
[[nodiscard]] constexpr bool marker_triggers_lighting(NoteMarker kind) noexcept {
    return kind == NoteMarker::Cue || kind == NoteMarker::Dmx || kind == NoteMarker::All;
}
// Etiqueta visible del badge ("Cue", "DMX", "Play", "Video", "Global").
[[nodiscard]] constexpr const char* marker_label(NoteMarker kind) noexcept {
    switch (kind) {
    case NoteMarker::Cue: return "Cue";
    case NoteMarker::Dmx: return "DMX";
    case NoteMarker::Play: return "Play";
    case NoteMarker::Video: return "Video";
    case NoteMarker::All: return "Global";
    case NoteMarker::Text: break;
    }
    return "";
}

// Parte de una llamada global compuesta: `[global: audio 1.0 luces 2.0]` -> {Play, 1.0}, {Dmx, 2.0}.
struct NoteCall {
    NoteMarker kind = NoteMarker::Text;
    float number = 0.0f;
    std::string id{}; // tal como se escribió

    bool operator==(const NoteCall&) const = default;
};

// Fragmento de una nota: texto literal o llamada.
//  - `cue`: número a mostrar (en las simples, el de la llamada; en una global compuesta, el de iluminación o, si no hay, el primero).
//  - `target`: cue DMX que dispara el clic. Cue/Dmx = su número; Global = la parte de luces, o el número único general
//    (`[global: 5.0 | Apagón]`, `fallback_id`); vacío en audio, vídeo y globales sin iluminación.
//  - `calls`: partes de una global compuesta (vacío en las demás).
struct NoteSegment {
    std::string text; // literal, o la llamada completa tal como se escribió ("[dmx: 12.5]")
    std::optional<float> cue{};
    NoteMarker kind = NoteMarker::Text;
    std::optional<float> target{};
    std::optional<float> fallback_id{}; // número único general de una global ("[global: 5.0 | ...]")
    std::vector<NoteCall> calls{};
    std::string prefix{};      // palabra tal como se escribió, en minúsculas ("luces", "audio"...)
    std::string id{};          // número tal como se escribió ("1.0", "12.5"); en una global, el general o el de luces
    std::string description{}; // nombre de la memoria, sin comillas ni espacios sobrantes ("Ambiente lluvia y viento")
};

namespace detail {

[[nodiscard]] inline std::optional<NoteMarker> note_marker_for(std::string_view word) noexcept {
    if (word == "cue") return NoteMarker::Cue;
    if (word == "luces" || word == "dmx") return NoteMarker::Dmx;
    if (word == "audio" || word == "play" || word == "sound") return NoteMarker::Play;
    if (word == "video" || word == "vid") return NoteMarker::Video;
    if (word == "global" || word == "all") return NoteMarker::All;
    return std::nullopt;
}

// Lee un entero o decimal > 0 en `s[pos...]` (máx. 12 caracteres; "3." no es decimal). Avanza `pos`.
[[nodiscard]] inline bool note_number(std::string_view s, std::size_t& pos, float& out) {
    std::size_t j = pos;
    while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
    if (j == pos) return false;
    if (j + 1 < s.size() && s[j] == '.' && std::isdigit(static_cast<unsigned char>(s[j + 1]))) {
        ++j;
        while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
    }
    if (j - pos > 12) return false;
    try {
        out = std::stof(std::string(s.substr(pos, j - pos)));
    } catch (...) {
        return false;
    }
    if (out <= 0.0f) return false;
    pos = j;
    return true;
}

// Quita espacios y comillas envolventes (rectas o tipográficas) de un texto descriptivo.
[[nodiscard]] inline std::string clean_description(std::string_view d) {
    const auto trim = [&] {
        while (!d.empty() && (d.front() == ' ' || d.front() == '\t')) d.remove_prefix(1);
        while (!d.empty() && (d.back() == ' ' || d.back() == '\t')) d.remove_suffix(1);
    };
    trim();
    for (bool again = true; again;) {
        again = false;
        if (d.size() >= 2 && (d.front() == '"' || d.front() == '\'')) {
            d.remove_prefix(1);
            again = true;
        } else if (d.starts_with("\xE2\x80\x9C") || d.starts_with("\xE2\x80\x9D")) {
            d.remove_prefix(3);
            again = true;
        }
        if (again) {
            trim();
            continue;
        }
        if (!d.empty() && (d.back() == '"' || d.back() == '\'')) d.remove_suffix(1), again = true;
        else if (d.ends_with("\xE2\x80\x9D") || d.ends_with("\xE2\x80\x9C")) d.remove_suffix(3), again = true;
        if (again) trim();
    }
    return std::string(d);
}

// Interpreta el interior de un corchete ("Global: audio 1.0 luces 2.0"). false = no es una llamada válida.
[[nodiscard]] inline bool parse_note_call(std::string_view inner, NoteSegment& seg) {
    std::size_t i = 0;
    const auto skip = [&] { while (i < inner.size() && (inner[i] == ' ' || inner[i] == '\t')) ++i; };
    const auto word = [&] {
        std::string w;
        while (i < inner.size() && std::isalpha(static_cast<unsigned char>(inner[i]))) w.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(inner[i++]))));
        return w;
    };
    skip();
    const std::string head_word = word();
    const auto head = note_marker_for(head_word);
    if (!head) return false;
    seg.prefix = head_word;
    skip();
    if (i < inner.size() && inner[i] == ':') ++i;
    skip();
    seg.kind = *head;
    if (*head != NoteMarker::All) { // simple: un número y, opcionalmente, "| comentario"
        float n = 0.0f;
        const std::size_t id_start = i;
        if (!note_number(inner, i, n)) return false;
        seg.id = std::string(inner.substr(id_start, i - id_start));
        skip();
        if (i < inner.size()) { // descripción: "texto", | texto o texto suelto
            const bool piped = inner[i] == '|';
            if (piped) ++i;
            else if (inner[i] != '"' && inner.compare(i, 3, "\xE2\x80\x9C") != 0) return false;
            seg.description = clean_description(inner.substr(i));
        }
        seg.cue = n;
        if (*head != NoteMarker::Play && *head != NoteMarker::Video) seg.target = n;
        return true;
    }
    // Global: número general y/o pares «departamento número», separados por espacios, comas o ';'; "| texto" cierra.
    while (true) {
        skip();
        while (i < inner.size() && (inner[i] == ',' || inner[i] == ';')) ++i, skip();
        if (i >= inner.size()) break;
        if (inner[i] == '|' || inner[i] == '"' || inner.compare(i, 3, "\xE2\x80\x9C") == 0) {
            seg.description = clean_description(inner.substr(inner[i] == '|' ? i + 1 : i));
            break;
        }
        float n = 0.0f;
        if (std::isdigit(static_cast<unsigned char>(inner[i]))) {
            const std::size_t id_start = i;
            if (!note_number(inner, i, n) || seg.fallback_id) return false;
            seg.fallback_id = n;
            seg.id = std::string(inner.substr(id_start, i - id_start));
            continue;
        }
        const auto kind = note_marker_for(word());
        if (!kind || *kind == NoteMarker::All) return false;
        skip();
        if (i < inner.size() && inner[i] == ':') ++i;
        skip();
        const std::size_t call_start = i;
        if (!note_number(inner, i, n)) return false;
        seg.calls.push_back({*kind, n, std::string(inner.substr(call_start, i - call_start))});
    }
    if (!seg.fallback_id && seg.calls.empty()) return false;
    for (const NoteCall& c : seg.calls) {
        if (c.kind == NoteMarker::Cue || c.kind == NoteMarker::Dmx) {
            seg.target = c.number;
            seg.id = c.id;
            break;
        }
    }
    if (!seg.target) seg.target = seg.fallback_id;
    if (seg.id.empty()) seg.id = seg.calls.empty() ? std::string() : seg.calls.front().id; // sin parte de luces, el número general manda
    seg.cue = seg.target ? seg.target : std::optional<float>(seg.calls.front().number);
    return true;
}

} // namespace detail

// Separa `text` en literales y llamadas, sin distinguir mayúsculas y con dos puntos opcionales.
//   Luces: [luces X] [dmx X] [cue X]    Audio: [audio X] [play X] [sound X]    Vídeo: [video X] [vid X]
//   Global: [global X] [all X] y compuestas [global: audio 1.0 luces 2.0] / [all: play 3 luces 4]; con un número general
//   ([global: 5.0 | Apagón]) ese número dispara la escena DMX. X entero o decimal > 0; "| texto" opcional al final.
// Un corchete que no cumple el formato queda como texto.
[[nodiscard]] inline std::vector<NoteSegment> parse_cue_links(std::string_view text) {
    std::vector<NoteSegment> out;
    std::string literal;
    const auto flush = [&] {
        if (!literal.empty()) out.push_back({std::move(literal), std::nullopt, NoteMarker::Text});
        literal.clear();
    };
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '[') {
            const std::size_t close = text.find(']', i + 1);
            if (close != std::string_view::npos && close - i <= 300) {
                NoteSegment seg;
                if (detail::parse_note_call(text.substr(i + 1, close - i - 1), seg)) {
                    flush();
                    seg.text = std::string(text.substr(i, close + 1 - i));
                    out.push_back(std::move(seg));
                    i = close + 1;
                    continue;
                }
            }
        }
        literal.push_back(text[i++]);
    }
    flush();
    return out;
}

} // namespace cuedmx::core
