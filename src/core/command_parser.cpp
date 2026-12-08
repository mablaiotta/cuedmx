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

#include "cuedmx/core/number_parse.hpp"
#include "cuedmx/core/command_parser.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <utility>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/executor.hpp"
#include "cuedmx/core/macro_manager.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/playback_engine.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/sub_fixture.hpp"
#include "cuedmx/core/programmer.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/undo.hpp"

namespace cuedmx::core {

namespace {

// Mensaje cuando el ejecutor tiene etiqueta válida pero su página o bloque no está habilitado.
std::string exec_missing(int exec) {
    const int page = executor_page(exec);
    return "Error: el ejecutor " + format_executor_id(exec) + " no existe (agrega " +
           (executor_is_button(exec) ? "el bloque " + std::to_string(executor_block(exec) * 100 + 1) + ".." + std::to_string(executor_block(exec) * 100 + 99)
                                     : "la página " + std::to_string(page)) +
           (executor_is_button(exec) && page > 1 ? " de la página " + std::to_string(page) : std::string()) + ")";
}

// Número tal como lo escribe el usuario: "5", "101" (página 1) o "2.5", "2.101" (otras páginas).
std::string exec_label(const Command& command) { return format_executor_id(command.exec); }

struct Tokens {
    std::vector<std::string> lower; // para comparar palabras clave
    std::vector<std::string> raw;   // texto original (nombres)
    std::vector<bool> quoted;       // el token venía entre comillas: es un nombre, nunca una palabra clave
};

bool is_number_token(const std::string& t) noexcept {
    return !t.empty() && std::all_of(t.begin(), t.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

Tokens tokenize(std::string_view input) {
    Tokens t;
    std::string current;
    bool in_quote = false;
    auto push = [&](std::string text, bool quoted) {
        std::string low = text;
        for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        t.lower.push_back(std::move(low));
        t.raw.push_back(std::move(text));
        t.quoted.push_back(quoted);
    };
    auto flush = [&] {
        if (current.empty()) return;
        push(std::move(current), false);
        current.clear();
    };
    for (const char c : input) {
        if (in_quote) {
            if (c == '"') {
                in_quote = false;
                if (!current.empty()) push(std::move(current), true);
                current.clear();
            } else {
                current.push_back(c);
            }
        } else if (c == '"') {
            flush();
            in_quote = true;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            flush();
        } else if (c == '+' || c == '-') {
            flush();
            push(std::string(1, c), false);
        } else if (c == '@') { // Sintaxis numérica rápida: "@" == "At", pegado o no a los números ("@50")
            flush();
            push("at", false);
            t.raw.back() = "@";
        } else {
            current.push_back(c);
        }
    }
    if (in_quote && !current.empty()) push(std::move(current), true); // comilla sin cerrar: se acepta
    flush();
    // "1 . 3" == "1.3" (celda 3 del aparato 1). Un "." inicial, o ".3", queda como marca de celdas.
    Tokens merged;
    for (std::size_t i = 0; i < t.lower.size(); ++i) {
        if (t.lower[i] == "." && !t.quoted[i] && !merged.lower.empty() && i + 1 < t.lower.size() && is_number_token(merged.lower.back()) &&
            (is_number_token(t.lower[i + 1]) || t.lower[i + 1] == "main")) {
            merged.lower.back() += "." + t.lower[i + 1];
            merged.raw.back() += "." + t.raw[i + 1];
            ++i;
            continue;
        }
        merged.lower.push_back(t.lower[i]);
        merged.raw.push_back(t.raw[i]);
        merged.quoted.push_back(t.quoted[i]);
    }
    return merged;
}

bool parse_uint(std::string_view s, uint32_t& out) noexcept {
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && ptr == s.data() + s.size();
}

bool parse_float(std::string_view s, float& out) noexcept {
    return parse_floating(s, out);
}

// "#RRGGBB" (alfa FF), "#RRGGBBAA" u "off" (= 0, sin color).
std::optional<uint32_t> color_from_text(const std::string& text) {
    std::string low;
    for (const char ch : text) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    if (low == "off" || low == "none" || low == "0") return 0u;
    if (const auto c = parse_color_hex(text)) return *c;
    return std::nullopt;
}

ParseResult fail(std::string message) { return {false, std::move(message), {}}; }

std::string format_number(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(v));
    return buf;
}

class Parser {
public:
    explicit Parser(Tokens tokens) : tokens_(std::move(tokens.lower)), raw_(std::move(tokens.raw)), quoted_(std::move(tokens.quoted)) {}

    ParseResult run() {
        if (!tokens_.empty() && (tokens_.back() == "please" || tokens_.back() == "enter")) {
            tokens_.pop_back();
            raw_.pop_back();
            quoted_.pop_back();
        }
        if (tokens_.empty()) return {true, {}, {}};

        const std::string& head = tokens_.front();
        const bool now = head == "clear" && tokens_.size() >= 2 && tokens_.back() == "now"; // corte inmediato
        if (now) { tokens_.pop_back(); raw_.pop_back(); quoted_.pop_back(); }
        if (head == "clear" && tokens_.size() == 2 && tokens_[1] == "all") return ok(Command{.kind = Command::Kind::ClearAll, .flag = now});
        if (head == "clear") {
            auto r = parse_single(Command::Kind::Clear, "Clear");
            if (now && r.ok) r.command.flag = true;
            return r;
        }
        if (head == "odd") return parse_single_kind(Command{.kind = Command::Kind::KeepEvery, .id = 2, .exec = 0}, "Odd");
        if (head == "even") return parse_single_kind(Command{.kind = Command::Kind::KeepEvery, .id = 2, .exec = 1}, "Even");
        if (head == "thirds") return parse_thirds();
        if (head == "knockout") return parse_single_kind(Command{.kind = Command::Kind::Knockout}, "Knockout");
        if (head == "invert") return parse_invert();
        if (head == "park" || head == "unpark") return parse_park(head == "park");
        if (head == "delay") return parse_delay();
        if (head == "off" && tokens_.size() > 1 && (tokens_[1] == "exec" || tokens_[1] == "executor")) return parse_exec(Command::Kind::OffExec, 1);
        if (head == "flash") return parse_exec(Command::Kind::FlashExec, 1);
        if (head == "go" && tokens_.size() > 1 && tokens_[1] == "cue") return parse_goto();
        if (head == "go" && tokens_.size() > 1) return parse_exec(Command::Kind::GoExec, 1);
        if (head == "select") return parse_exec(Command::Kind::SelectExec, 1);
        if (head == "renumber") return parse_renumber();
        if (head == "grandmaster" || head == "gm") return parse_level_command(Command::Kind::GrandMaster, "GrandMaster At <0..100>");
        if (head == "blackout" || head == "bo") return parse_toggle_command(Command::Kind::Blackout, "Blackout [On|Off]");
        if (head == "programtime" || head == "exectime") return parse_time_master(head == "programtime");
        if (head == "go") return parse_single(Command::Kind::Go, "Go");
        if (head == "oops") return parse_single(Command::Kind::Oops, "Oops");
        if (head == "align") return parse_align();
        if (head == "pause") return parse_single(Command::Kind::Pause, "Pause");
        if (head == "back") return parse_single(Command::Kind::Back, "Back");
        if (head == "cuelist") return parse_single(Command::Kind::ListCues, "Cuelist");
        if (head == "update") return parse_update();
        if (head == "stomp") return parse_stomp(Command{.kind = Command::Kind::Stomp}, 0);
        if (head == "label") return parse_label();
        if ((head == "color" || head == "colour") && !(tokens_.size() >= 2 && !quoted_[1] && (tokens_[1] == "preset" || tokens_[1] == "group"))) {
            Command named{.kind = Command::Kind::Program}; // Color "Rojo" sobre la selección actual
            if (tokens_.size() < 2) return fail("Uso: Color \"nombre\" | Color Preset <id> <#RRGGBB|Off> | Color Group <n> <#RRGGBB|Off>");
            if (auto err = parse_assignment(named); !err.empty()) return fail(std::move(err));
            if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
            return ok(std::move(named));
        }
        if (head == "color" || head == "colour") return parse_color();
        if (head == "store") return parse_store(false);
        if (head == "group") return parse_group_select();
        if (head == "macro") return parse_macro();
        if (head == "edit") return parse_edit();
        if (head == "delete") return parse_delete();
        if (head == "blind") return parse_blind();
        if (head == "list") {
            if (tokens_.size() != 2 || tokens_[1] != "cues") return fail("Uso: List Cues");
            return ok(Command{.kind = Command::Kind::ListCues});
        }
        if (head == "highlight" || head == "solo") return parse_toggle(head);
        if (head == "record") return parse_record();
        if (head == "goto") return parse_goto();
        if (head == "preview") return parse_preview();
        if (head == "save" || head == "load") return parse_show(head == "save");

        Command cmd{.kind = Command::Kind::Program};
        if (head == "fixture" || head == "fix" || head == "f") {
            ++pos_;
            if (auto err = parse_selection(cmd); !err.empty()) return fail(std::move(err));
        } else if (std::isdigit(static_cast<unsigned char>(head.front()))) { // Sintaxis numérica rápida: "1 Thru 5 @ 50"
            if (auto err = parse_selection(cmd); !err.empty()) return fail(std::move(err));
        } else if (head == "all") {
            ++pos_;
            cmd.selection.push_back(SelectionOp{.add = true, .all = true});
        } else if (head.front() == '.') { // Sintaxis numérica rápida: ". 2 Thru 4 @ 50": celdas de la selección actual
            if (auto err = parse_cells(cmd); !err.empty()) return fail(std::move(err));
        }
        if (!at_end() && peek() == "stomp" && !cmd.selection.empty()) {
            cmd.kind = Command::Kind::Stomp;
            return parse_stomp(std::move(cmd), pos_);
        }
        if (!at_end()) {
            if (auto err = parse_assignment(cmd); !err.empty()) return fail(std::move(err));
        }
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        if (cmd.selection.empty() && cmd.cell_from < 0 && !cmd.value && !cmd.preset && cmd.color_name.empty()) {
            return fail("Comando desconocido: '" + raw_[0] + "'");
        }
        return ok(std::move(cmd));
    }

private:
    [[nodiscard]] bool at_end() const noexcept { return pos_ >= tokens_.size(); }
    [[nodiscard]] const std::string& peek() const noexcept { return tokens_[pos_]; }

    static ParseResult ok(Command cmd) { return {true, {}, std::move(cmd)}; }

    ParseResult parse_single(Command::Kind kind, const char* label) {
        if (tokens_.size() != 1) return fail(std::string("'") + label + "' no admite argumentos");
        return ok(Command{.kind = kind});
    }

    // STOMP [Dimmer|Position|Color|All]; `stomp_pos` es el índice de la palabra STOMP.
    ParseResult parse_stomp(Command cmd, std::size_t stomp_pos) {
        pos_ = stomp_pos + 1;
        if (!at_end()) {
            if (!fx_stomp_scope_from_name(peek(), cmd.stomp_scope)) {
                return fail("Uso: [Fixture <id> [Thru <id>]] Stomp [Dimmer|Position|Color|All] (atributo desconocido: '" + raw_[pos_] + "')");
            }
            ++pos_;
        }
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    ParseResult parse_single_kind(Command cmd, const char* label) {
        if (tokens_.size() != 1) return fail(std::string("'") + label + "' no admite argumentos");
        return ok(std::move(cmd));
    }

    ParseResult parse_thirds() {
        uint32_t n = 1;
        if (tokens_.size() > 2 || (tokens_.size() == 2 && (!parse_uint(tokens_[1], n) || n < 1 || n > 3))) return fail("Uso: Thirds [1|2|3]");
        return ok(Command{.kind = Command::Kind::KeepEvery, .id = 3, .exec = static_cast<int>(n) - 1});
    }

    ParseResult parse_invert() {
        if (tokens_.size() != 2 || (tokens_[1] != "pan" && tokens_[1] != "tilt")) return fail("Uso: Invert Pan|Tilt");
        return ok(Command{.kind = Command::Kind::Invert, .attribute = tokens_[1] == "pan" ? AttributeType::Pan : AttributeType::Tilt});
    }

    ParseResult parse_park(bool park) {
        const char* usage = park ? "Uso: Park" : "Uso: Unpark [All]";
        if (tokens_.size() == 1) return ok(Command{.kind = Command::Kind::Park, .flag = park});
        if (!park && tokens_.size() == 2 && tokens_[1] == "all") return ok(Command{.kind = Command::Kind::Park, .toggle = true});
        return fail(usage);
    }

    ParseResult parse_delay() {
        float seconds = 0.0f;
        if (tokens_.size() != 2 || !parse_float(tokens_[1], seconds) || seconds < 0.0f) return fail("Uso: Delay <segundos>");
        return ok(Command{.kind = Command::Kind::Delay, .value = seconds});
    }

    // ". 2 [Thru 4]" / ".2": celdas de los aparatos ya seleccionados.
    std::string parse_cells(Command& cmd) {
        std::string first = tokens_[pos_];
        ++pos_;
        if (first == ".") {
            if (at_end() || !is_number_token(peek())) return "Se esperaba el número de celda tras '.'";
            first = peek();
            ++pos_;
        } else {
            first.erase(0, 1);
        }
        uint32_t from = 0, to = 0;
        if (!parse_uint(first, from)) return "Celda inválida: '" + first + "'";
        to = from;
        if (!at_end() && peek() == "thru") {
            ++pos_;
            if (at_end() || !parse_uint(peek(), to)) return "Se esperaba una celda tras 'Thru'";
            ++pos_;
        }
        if (to < from) return "Rango de celdas inválido";
        cmd.cell_from = static_cast<int>(from);
        cmd.cell_to = static_cast<int>(to);
        return {};
    }

    ParseResult parse_toggle(const std::string& head) {
        const auto kind = head == "highlight" ? Command::Kind::Highlight : Command::Kind::Solo;
        const std::string label = head == "highlight" ? "Highlight" : "Solo";
        if (tokens_.size() != 2 || (tokens_[1] != "on" && tokens_[1] != "off")) {
            return fail("Uso: " + label + " On|Off");
        }
        return ok(Command{.kind = kind, .flag = tokens_[1] == "on"});
    }

    std::string parse_cue_number(float& out) {
        if (at_end()) return "Se esperaba un número de cue";
        if (!parse_float(peek(), out) || !(out > 0.0f)) return "Número de cue inválido: '" + raw_[pos_] + "'";
        ++pos_;
        return {};
    }

    std::string parse_seconds(const char* keyword, std::optional<float>& out) {
        ++pos_; // palabra clave
        float v = 0.0f;
        if (at_end()) return std::string("Se esperaba un tiempo tras '") + keyword + "'";
        if (!parse_float(peek(), v) || v < 0.0f) return "Tiempo inválido: '" + raw_[pos_] + "'";
        out = v;
        ++pos_;
        return {};
    }

    ParseResult parse_record() {
        pos_ = 1;
        if (at_end()) return fail("Uso: Record Preset <id> [Nombre] | Record Cue <n> [Fade <s>] [Delay <s>] [CueOnly]");
        if (peek() == "preset") {
            ++pos_;
            Command cmd{.kind = Command::Kind::RecordPreset};
            if (at_end() || !parse_uint(peek(), cmd.id) || cmd.id == 0) {
                return fail("Se esperaba un ID de preset (> 0)");
            }
            ++pos_;
            if (!at_end() && peek() == "type") {
                ++pos_;
                std::optional<PresetType> type;
                if (!at_end()) {
                    for (const auto t : {PresetType::Intensity, PresetType::Position, PresetType::Color, PresetType::Beam, PresetType::All}) {
                        std::string low(preset_type_name(t));
                        std::transform(low.begin(), low.end(), low.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                        if (low == peek()) type = t;
                    }
                }
                if (!type) return fail("Uso: Record Preset <id> Type <Intensity|Position|Color|Beam|All> [Nombre]");
                cmd.preset_type = type;
                ++pos_;
            }
            for (; !at_end(); ++pos_) {
                if (!cmd.name.empty()) cmd.name += ' ';
                cmd.name += raw_[pos_];
            }
            return ok(std::move(cmd));
        }
        if (peek() == "exec" || peek() == "executor") return parse_exec(Command::Kind::RecordExec, 1);
        if (peek() == "cue") {
            ++pos_;
            Command cmd{.kind = Command::Kind::RecordCue};
            if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
            while (!at_end()) {
                std::string err;
                if (peek() == "fade") {
                    err = parse_seconds("Fade", cmd.fade);
                } else if (peek() == "delay") {
                    err = parse_seconds("Delay", cmd.delay);
                } else if (peek() == "cueonly") {
                    cmd.cue_only = true;
                    ++pos_;
                } else if (peek() == "overwrite" || peek() == "merge") {
                    cmd.store_mode = peek() == "overwrite" ? StoreMode::Overwrite : StoreMode::Merge;
                    ++pos_;
                } else {
                    err = "Opción de Record Cue desconocida: '" + raw_[pos_] + "'";
                }
                if (!err.empty()) return fail(std::move(err));
            }
            return ok(std::move(cmd));
        }
        return fail("Se esperaba 'Preset' o 'Cue' tras 'Record'");
    }

    ParseResult parse_show(bool save) {
        if (tokens_.size() < 2 || tokens_[1] != "show") return fail(save ? "Uso: Save Show [nombre]" : "Uso: Load Show [nombre]");
        Command cmd{.kind = save ? Command::Kind::SaveShow : Command::Kind::LoadShow};
        for (pos_ = 2; !at_end(); ++pos_) {
            if (!cmd.name.empty()) cmd.name += ' ';
            cmd.name += raw_[pos_];
        }
        return ok(std::move(cmd));
    }

    ParseResult parse_label() {
        pos_ = 1;
        Command cmd;
        if (!at_end() && (peek() == "fixture" || peek() == "fix" || peek() == "f")) {
            cmd.kind = Command::Kind::LabelFixture;
            ++pos_;
            if (at_end() || !parse_uint(peek(), cmd.id)) return fail("Se esperaba un ID de fixture");
            ++pos_;
        } else if (!at_end() && (peek() == "preset" || peek() == "group")) {
            cmd.kind = peek() == "preset" ? Command::Kind::LabelPreset : Command::Kind::LabelGroup;
            ++pos_;
            if (at_end() || !parse_uint(peek(), cmd.id) || cmd.id == 0) return fail("Se esperaba un ID (> 0)");
            ++pos_;
        } else if (!at_end() && peek() == "cue") {
            cmd.kind = Command::Kind::LabelCue;
            ++pos_;
            if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
        } else {
            return fail("Uso: Label Fixture <id> <nombre> | Label Cue <n> <nombre> | Label Preset <id> <nombre> | Label Group <n> <nombre>");
        }
        for (; !at_end(); ++pos_) {
            if (!cmd.name.empty()) cmd.name += ' ';
            cmd.name += raw_[pos_];
        }
        if (cmd.name.empty()) return fail("Falta el nombre");
        return ok(std::move(cmd));
    }

    ParseResult parse_update() {
        pos_ = 1;
        if (!at_end() && peek() == "group") return parse_store(true);
        if (!at_end() && peek() == "preset") {
            Command cmd{.kind = Command::Kind::UpdatePreset};
            ++pos_;
            if (at_end() || !parse_uint(peek(), cmd.id)) return fail("Uso: Update Preset <id>");
            ++pos_;
            if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
            return ok(std::move(cmd));
        }
        Command cmd{.kind = Command::Kind::Update};
        if (!at_end() && peek() == "cue") {
            ++pos_;
            if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
        }
        if (!at_end() && peek() == "cueonly") {
            cmd.cue_only = true;
            ++pos_;
        }
        if (!at_end()) return fail("Uso: Update [Cue <n>] [CueOnly]");
        return ok(std::move(cmd));
    }

    // "<...> Exec <n> [Fade <s>]" a partir de la posición `start`.
    ParseResult parse_exec(Command::Kind kind, std::size_t start) {
        pos_ = start;
        if (at_end() || (peek() != "exec" && peek() != "executor")) {
            if (kind == Command::Kind::GoExec) return fail("Uso: Go Exec <n> | Go Cue <n>");
            if (kind == Command::Kind::SelectExec) return fail("Uso: Select Exec <n>");
            if (kind == Command::Kind::OffExec) return fail("Uso: Off Exec <n>");
            if (kind == Command::Kind::FlashExec) return fail("Uso: Flash Exec <n> [On|Off]");
            return fail("Uso: Record Exec <n> [Cue <m>] [Fade <s>]");
        }
        ++pos_;
        Command cmd{.kind = kind};
        // Página 1 sin prefijo (faders 1..99, botones 101..999); otras páginas con prefijo: 2.5, 2.101...
        const std::optional<int> id = at_end() ? std::nullopt : parse_executor_ref(peek());
        if (!id) {
            return fail("Ejecutor inválido (fader 1..99, botón 101..999; en otras páginas <página>.<n>, p. ej. 2.5 o 2.101)");
        }
        cmd.exec = *id;
        ++pos_;
        if (kind == Command::Kind::FlashExec) {
            cmd.flag = true; // Flash Exec <n> [On|Off]: Off suelta el flash
            if (!at_end() && (peek() == "on" || peek() == "off")) cmd.flag = tokens_[pos_++] == "on";
        }
        if (kind == Command::Kind::RecordExec && !at_end() && peek() == "cue") {
            ++pos_;
            if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
        }
        if (kind == Command::Kind::RecordExec && !at_end() && peek() == "fade") {
            if (auto err = parse_seconds("Fade", cmd.fade); !err.empty()) return fail(std::move(err));
        }
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    ParseResult parse_renumber() {
        pos_ = 1;
        Command cmd{.kind = Command::Kind::Renumber, .number = 1.0f};
        if (!at_end() && peek() == "cue") {
            static constexpr const char* kUsage = "Uso: Renumber Cue <desde> Thru <hasta> [At <inicio>] [Step <paso>]";
            ++pos_;
            cmd.renumber_range = true;
            if (auto err = parse_cue_number(cmd.range_from); !err.empty()) return fail(std::move(err));
            if (at_end() || peek() != "thru") return fail(kUsage);
            ++pos_;
            if (auto err = parse_cue_number(cmd.range_to); !err.empty()) return fail(std::move(err));
            cmd.number = cmd.range_from; // sin At: empieza en <desde>
            if (!at_end() && peek() == "at") {
                ++pos_;
                if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
            }
            if (!at_end()) { // Step opcional (por omisión 1)
                if (peek() != "step") return fail(kUsage);
                ++pos_;
                float v = 0.0f;
                if (at_end() || !parse_float(peek(), v) || !(v > 0.0f)) return fail("Se esperaba un paso > 0");
                cmd.step = v;
                ++pos_;
            }
            if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
            if (cmd.range_from > cmd.range_to) return fail("Rango inválido: <desde> debe ser <= <hasta>");
            return ok(std::move(cmd));
        }
        while (!at_end()) {
            const bool start = peek() == "start";
            if (!start && peek() != "step") return fail("Uso: Renumber [Start <s>] [Step <t>]");
            ++pos_;
            float v = 0.0f;
            if (at_end() || !parse_float(peek(), v) || !(v > 0.0f)) return fail("Se esperaba un número > 0");
            (start ? cmd.number : cmd.step) = v;
            ++pos_;
        }
        return ok(std::move(cmd));
    }

    ParseResult parse_level_command(Command::Kind kind, const char* usage) {
        float percent = 0.0f;
        if (tokens_.size() != 3 || tokens_[1] != "at") return fail(std::string("Uso: ") + usage);
        if (tokens_[2] == "full") {
            percent = 100.0f;
        } else if (tokens_[2] == "zero") {
            percent = 0.0f;
        } else if (!parse_float(tokens_[2], percent) || percent < 0.0f || percent > 100.0f) {
            return fail("Valor fuera de rango (0..100)");
        }
        return ok(Command{.kind = kind, .value = percent / 100.0f});
    }

    ParseResult parse_toggle_command(Command::Kind kind, const char* usage) {
        if (tokens_.size() == 1) return ok(Command{.kind = kind, .toggle = true});
        if (tokens_.size() != 2 || (tokens_[1] != "on" && tokens_[1] != "off")) return fail(std::string("Uso: ") + usage);
        return ok(Command{.kind = kind, .flag = tokens_[1] == "on"});
    }

    // ProgramTime <s> | ProgramTime Off (idem ExecTime).
    ParseResult parse_time_master(bool program) {
        const auto kind = program ? Command::Kind::ProgramTime : Command::Kind::ExecTime;
        if (tokens_.size() != 2) return fail(program ? "Uso: ProgramTime <s>|Off" : "Uso: ExecTime <s>|Off");
        if (tokens_[1] == "off") return ok(Command{.kind = kind, .flag = false});
        float seconds = 0.0f;
        if (!parse_float(tokens_[1], seconds) || seconds < 0.0f) return fail("Tiempo inválido: '" + raw_[1] + "'");
        return ok(Command{.kind = kind, .value = seconds, .flag = true});
    }

    ParseResult parse_align() {
        if (tokens_.size() == 1) return ok(Command{.kind = Command::Kind::Align});
        if (tokens_.size() != 2 || !align_mode_from_name(tokens_[1])) return fail("Uso: Align [< | > | >< | <> | Off]");
        return ok(Command{.kind = Command::Kind::Align, .align = tokens_[1]});
    }

    ParseResult parse_color() {
        pos_ = 1;
        Command cmd;
        if (!at_end() && (peek() == "preset" || peek() == "group")) {
            cmd.kind = peek() == "preset" ? Command::Kind::ColorPreset : Command::Kind::ColorGroup;
            ++pos_;
        } else {
            return fail("Uso: Color Preset <id> <#RRGGBB|Off> | Color Group <n> <#RRGGBB|Off>");
        }
        if (at_end() || !parse_uint(peek(), cmd.id) || cmd.id == 0) return fail("Se esperaba un ID (> 0)");
        ++pos_;
        if (at_end()) return fail("Falta el color (#RRGGBB o Off)");
        cmd.name = raw_[pos_++];
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    // "Store Group <n> [nombre...]" (o "Update Group <n>" con update = true, desde la posición 1).
    ParseResult parse_store(bool update) {
        pos_ = 1;
        if (at_end() || peek() != "group") return fail("Uso: Store Group <n> [nombre...]");
        ++pos_;
        Command cmd{.kind = Command::Kind::StoreGroup, .flag = update};
        if (at_end() || !parse_uint(peek(), cmd.id) || cmd.id == 0) return fail("Se esperaba un ID de grupo (> 0)");
        ++pos_;
        for (; !at_end(); ++pos_) {
            if (!cmd.name.empty()) cmd.name += ' ';
            cmd.name += raw_[pos_];
        }
        return ok(std::move(cmd));
    }

    ParseResult parse_macro() {
        pos_ = 1;
        Command cmd{.kind = Command::Kind::FireMacro};
        if (at_end() || !parse_uint(peek(), cmd.id) || cmd.id == 0) return fail("Uso: Macro <n>");
        ++pos_;
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    ParseResult parse_group_select() {
        pos_ = 1;
        Command cmd{.kind = Command::Kind::SelectGroup};
        if (at_end() || !parse_uint(peek(), cmd.id) || cmd.id == 0) return fail("Uso: Group <n> [At <valor> | At Preset <id> | P<id>]");
        ++pos_;
        if (at_end()) return ok(std::move(cmd));
        // "Group 2 At Preset 1.3": selecciona el grupo y asigna sobre él.
        Command program{.kind = Command::Kind::Program, .group = cmd.id};
        if (auto err = parse_assignment(program); !err.empty()) return fail(std::move(err));
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(program));
    }

    ParseResult parse_edit() {
        pos_ = 1;
        if (!at_end() && peek() == "preset") {
            Command preset{.kind = Command::Kind::EditPreset};
            ++pos_;
            if (at_end() || !parse_uint(peek(), preset.id) || preset.id == 0) return fail("Uso: Edit Preset <id>");
            ++pos_;
            if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
            return ok(std::move(preset));
        }
        Command cmd{.kind = Command::Kind::EditCue};
        if (at_end() || peek() != "cue") return fail("Uso: Edit Cue <n> | Edit Preset <id>");
        ++pos_;
        if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    ParseResult parse_delete() {
        pos_ = 1;
        Command cmd;
        if (!at_end() && peek() == "cue") {
            cmd.kind = Command::Kind::DeleteCue;
            ++pos_;
            if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
        } else if (!at_end() && peek() == "preset") {
            cmd.kind = Command::Kind::DeletePreset;
            ++pos_;
            if (at_end() || !parse_uint(peek(), cmd.id)) return fail("Se esperaba un ID de preset");
            ++pos_;
        } else if (!at_end() && (peek() == "exec" || peek() == "executor")) {
            return parse_exec(Command::Kind::DeleteExec, 1);
        } else if (!at_end() && peek() == "group") {
            cmd.kind = Command::Kind::DeleteGroup;
            ++pos_;
            if (at_end() || !parse_uint(peek(), cmd.id) || cmd.id == 0) return fail("Se esperaba un ID de grupo (> 0)");
            ++pos_;
        } else {
            return fail("Uso: Delete Cue <n> | Delete Preset <id> | Delete Exec <n> | Delete Group <n>");
        }
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    ParseResult parse_blind() {
        if (tokens_.size() == 1) return ok(Command{.kind = Command::Kind::Blind, .toggle = true});
        if (tokens_.size() != 2 || (tokens_[1] != "on" && tokens_[1] != "off")) return fail("Uso: Blind [On|Off]");
        return ok(Command{.kind = Command::Kind::Blind, .flag = tokens_[1] == "on"});
    }

    ParseResult parse_preview() {
        if (tokens_.size() == 2 && tokens_[1] == "off") return ok(Command{.kind = Command::Kind::PreviewCue, .flag = false});
        pos_ = 1;
        if (!at_end() && peek() == "cue") ++pos_;
        Command cmd{.kind = Command::Kind::PreviewCue, .flag = true};
        if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    ParseResult parse_goto() {
        pos_ = 1;
        if (!at_end() && peek() == "cue") ++pos_;
        Command cmd{.kind = Command::Kind::GotoCue};
        if (auto err = parse_cue_number(cmd.number); !err.empty()) return fail(std::move(err));
        if (!at_end() && peek() == "time") {
            if (auto err = parse_seconds("Time", cmd.fade); !err.empty()) return fail(std::move(err));
        }
        if (!at_end()) return fail("Token inesperado: '" + raw_[pos_] + "'");
        return ok(std::move(cmd));
    }

    std::string parse_range(bool add, Command& cmd) {
        if (at_end()) return "Se esperaba un ID de fixture";
        if (peek() == "all" && !quoted_[pos_]) {
            cmd.selection.push_back(SelectionOp{.add = add, .all = true});
            ++pos_;
            return {};
        }
        SelectionOp op{.add = add};
        const auto first = parse_sub_fixture(peek());
        if (!first || first->fixture_id < 0) return "ID de fixture inválido: '" + raw_[pos_] + "'";
        const bool dotted = peek().find('.') != std::string::npos; // "1.3" / "1.Main": celdas
        op.from = static_cast<uint32_t>(first->fixture_id);
        op.to = op.from;
        if (dotted) op.instance_from = op.instance_to = first->instance_id;
        ++pos_;
        if (!at_end() && peek() == "thru") {
            ++pos_;
            if (at_end()) return "Se esperaba un ID tras 'Thru'";
            const auto last = parse_sub_fixture(peek());
            if (!last) return "ID de fixture inválido: '" + raw_[pos_] + "'";
            const bool last_dotted = peek().find('.') != std::string::npos;
            if (dotted != last_dotted) return "Rango mixto: use \"1.1 Thru 1.6\" (celdas) o \"1 Thru 8\" (aparatos)";
            if (dotted) {
                if (last->fixture_id != first->fixture_id) return "Un rango de celdas debe ser del mismo aparato (1.1 Thru 1.6)";
                op.instance_to = last->instance_id;
            } else {
                op.to = static_cast<uint32_t>(last->fixture_id);
            }
            ++pos_;
        }
        cmd.selection.push_back(op);
        return {};
    }

    std::string parse_selection(Command& cmd) {
        if (auto err = parse_range(true, cmd); !err.empty()) return err;
        while (!at_end() && (peek() == "+" || peek() == "-")) {
            const bool add = peek() == "+";
            ++pos_;
            if (auto err = parse_range(add, cmd); !err.empty()) return err;
        }
        return {};
    }

    // "Preset 3" / "Preset 1.3" (tipo.id) / "Pal 3" / "Palette 3" / "P3"; la palabra clave ya está en pos_.
    std::string parse_preset_ref(Command& cmd) {
        std::string ref;
        if (is_color_shortcut(tokens_[pos_])) { // "C3": paleta de color 3 (= Preset 3.3)
            uint32_t id = 0;
            if (!parse_uint(tokens_[pos_].substr(1), id)) return "Paleta de color inválida: '" + raw_[pos_] + "'";
            cmd.preset_type = PresetType::Color;
            cmd.preset = id;
            ++pos_;
            return {};
        }
        if (tokens_[pos_].size() > 1 && tokens_[pos_].front() == 'p' && std::isdigit(static_cast<unsigned char>(tokens_[pos_][1]))) {
            ref = tokens_[pos_].substr(1);
        } else {
            ++pos_; // 'preset' / 'pal' / 'palette'
            if (at_end()) return "Se esperaba un ID de preset";
            ref = peek();
        }
        const std::size_t dot = ref.find('.');
        uint32_t id = 0;
        if (dot != std::string::npos) {
            uint32_t type = 0;
            if (!parse_uint(ref.substr(0, dot), type) || type < 1 || type > 4 || !parse_uint(ref.substr(dot + 1), id)) {
                return "Preset inválido: '" + ref + "' (use <tipo>.<id>: 1 Intensity, 2 Position, 3 Color, 4 Beam)";
            }
            constexpr PresetType kTypes[] = {PresetType::Intensity, PresetType::Position, PresetType::Color, PresetType::Beam};
            cmd.preset_type = kTypes[type - 1];
        } else if (!parse_uint(ref, id)) {
            return "Se esperaba un ID de preset";
        }
        cmd.preset = id;
        ++pos_;
        return {};
    }

    // "C1", "C2"...: atajo directo a la paleta de color (solo dígitos tras la "c").
    [[nodiscard]] static bool is_color_shortcut(const std::string& t) noexcept {
        return t.size() > 1 && t.front() == 'c' && std::all_of(t.begin() + 1, t.end(), [](unsigned char c) { return std::isdigit(c); });
    }

    [[nodiscard]] bool at_preset_keyword() const noexcept {
        const std::string& t = peek();
        if (quoted_[pos_]) return false;
        if (is_color_shortcut(t)) return true;
        if (t == "preset" || t == "pal" || t == "palette") return true;
        return t.size() > 1 && t.front() == 'p' && std::all_of(t.begin() + 1, t.end(), [](unsigned char c) { return std::isdigit(c) || c == '.'; }) &&
               std::isdigit(static_cast<unsigned char>(t[1]));
    }

    std::string parse_assignment(Command& cmd) {
        if (at_preset_keyword()) return parse_preset_ref(cmd);
        if ((peek() == "color" || peek() == "colour") && !quoted_[pos_] && pos_ + 1 < tokens_.size() && tokens_[pos_ + 1] != "at" &&
            (quoted_[pos_ + 1] || tokens_[pos_ + 1] != "preset")) {
            cmd.color_name = raw_[pos_ + 1]; // Color "Rojo" / Color Rojo / Color #FF0000
            pos_ += 2;
            return {};
        }
        if (peek() != "at") {
            const auto attr = attribute_from_name(peek());
            if (!attr) return "Atributo o comando desconocido: '" + raw_[pos_] + "'";
            cmd.attribute = attr;
            ++pos_;
            if (at_end() || peek() != "at") return "Se esperaba 'At' tras el atributo";
        }
        ++pos_; // 'at'
        if (at_end()) return "Se esperaba un valor tras 'At'";
        if (at_preset_keyword()) {
            if (cmd.attribute) return "'Preset' no admite un atributo explícito";
            return parse_preset_ref(cmd);
        }

        const std::string& v = peek();
        float percent = 0.0f;
        if (v == "full") {
            cmd.value = 1.0f;
        } else if (v == "zero") {
            cmd.value = 0.0f;
        } else if (parse_float(v, percent)) {
            if (percent < 0.0f || percent > 100.0f) return "Valor fuera de rango (0..100): '" + raw_[pos_] + "'";
            cmd.value = percent / 100.0f;
        } else {
            return "Valor inválido: '" + raw_[pos_] + "'";
        }
        ++pos_;
        return {};
    }

    std::vector<std::string> tokens_;
    std::vector<std::string> raw_;
    std::vector<bool> quoted_;
    std::size_t pos_ = 0;
};

const char* transport_name(TransportState s) noexcept {
    switch (s) {
    case TransportState::Stopped: return "Stopped";
    case TransportState::Playing: return "Playing";
    case TransportState::Paused: return "Paused";
    }
    return "?";
}

std::string list_cues(const Cuelist& cuelist, const PlaybackEngine* playback) {
    const auto current = playback ? playback->current_cue() : std::nullopt;
    std::string out = "Cuelist: " + std::to_string(cuelist.cues().size()) + " cue(s)";
    if (playback) {
        out += " | ";
        out += transport_name(playback->state());
        if (current) out += " en Cue " + format_number(*current);
        if (playback->fading()) {
            out += " (fade " + std::to_string(static_cast<int>(playback->progress() * 100.0f)) + "%)";
        }
    }
    for (const auto& cue : cuelist.cues()) {
        char line[224];
        const bool active = current && same_cue_number(*current, cue.number);
        char trigger[24];
        if (cue.trigger_type == TriggerType::Time) {
            std::snprintf(trigger, sizeof(trigger), "Time %.1fs", static_cast<double>(cue.trigger_time));
        } else {
            std::snprintf(trigger, sizeof(trigger), "%s", trigger_type_name(cue.trigger_type));
        }
        std::snprintf(line, sizeof(line), "\n %s %-6g %-16s %-10s in %.1fs  out %.1fs  delay %.1fs  %zu valor(es)",
                      active ? ">" : " ", static_cast<double>(cue.number), cue.name.c_str(), trigger,
                      static_cast<double>(cue.fade_in), static_cast<double>(cue.fade_out),
                      static_cast<double>(cue.delay), cue.value_count());
        out += line;
    }
    return out;
}

// Aplica la selección del comando (si la trae) y devuelve su descripción.
std::string apply_command_selection(const Command& command, Programmer& programmer, const PatchManager* patch = nullptr) {
    if (command.selection.empty()) return {};
    programmer.deselect_all();
    for (const auto& op : command.selection) {
        if (op.all) { // "Fixture All"
            if (!op.add) {
                programmer.deselect_all();
            } else if (patch) {
                for (const auto& f : patch->fixtures()) programmer.select_fixture(f.id);
            }
        } else if (op.instance_from >= 0) { // celdas de un aparato
            if (op.add) {
                programmer.select_instances(op.from, op.instance_from, op.instance_to);
            } else {
                programmer.deselect_instances(op.from, op.instance_from, op.instance_to);
            }
        } else if (op.add) {
            programmer.select_range(op.from, op.to);
        } else {
            programmer.deselect_range(op.from, op.to);
        }
    }
    // Aparatos distintos y, si hay sub-fixtures, cuántas celdas hay seleccionadas.
    std::vector<uint32_t> fixtures;
    std::size_t cells = 0;
    for (const uint32_t t : programmer.selection()) {
        if (std::find(fixtures.begin(), fixtures.end(), target_fixture(t)) == fixtures.end()) fixtures.push_back(target_fixture(t));
        if (target_instance(t) != 0) ++cells;
    }
    std::string msg = "Selección: " + std::to_string(fixtures.size()) + " fixture(s)";
    if (cells > 0) msg += ", " + std::to_string(cells) + " celda(s)";
    return msg;
}

// Minúsculas sin tildes ("Ámbar" -> "ambar") para comparar nombres de color.
std::string fold_name(std::string_view text) {
    // Segundo byte de UTF-8 (tras 0xC3) -> letra sin tilde, en minúscula y mayúscula.
    constexpr std::pair<unsigned char, char> kAccents[] = {{0xA1, 'a'}, {0xA9, 'e'}, {0xAD, 'i'}, {0xB3, 'o'}, {0xBA, 'u'}, {0xB1, 'n'}, {0xBC, 'u'},
                                                           {0x81, 'a'}, {0x89, 'e'}, {0x8D, 'i'}, {0x93, 'o'}, {0x9A, 'u'}, {0x91, 'n'}, {0x9C, 'u'}};
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == 0xC3 && i + 1 < text.size()) {
            const auto d = static_cast<unsigned char>(text[i + 1]);
            const auto it = std::find_if(std::begin(kAccents), std::end(kAccents), [&](const auto& a) { return a.first == d; });
            if (it != std::end(kAccents)) {
                out.push_back(it->second);
                ++i;
                continue;
            }
        }
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

struct BasicColor {
    std::string_view names; // alias separados por '|'
    float r, g, b;
};
constexpr BasicColor kBasicColors[] = {
    {"rojo|red", 1.0f, 0.0f, 0.0f},         {"verde|green", 0.0f, 1.0f, 0.0f},      {"azul|blue", 0.0f, 0.0f, 1.0f},
    {"blanco|white", 1.0f, 1.0f, 1.0f},     {"amarillo|yellow", 1.0f, 1.0f, 0.0f},  {"cian|cyan", 0.0f, 1.0f, 1.0f},
    {"magenta", 1.0f, 0.0f, 1.0f},          {"naranja|orange", 1.0f, 0.45f, 0.0f},  {"ambar|amber", 1.0f, 0.65f, 0.0f},
    {"rosa|pink", 1.0f, 0.4f, 0.7f},        {"violeta|purple", 0.55f, 0.1f, 1.0f},  {"lavanda|lavender", 0.6f, 0.5f, 1.0f},
    {"celeste|lightblue", 0.3f, 0.7f, 1.0f}, {"negro|black", 0.0f, 0.0f, 0.0f},
};

bool basic_color(std::string_view folded, float& r, float& g, float& b) {
    for (const auto& c : kBasicColors) {
        std::string_view rest = c.names;
        while (!rest.empty()) {
            const auto bar = rest.find('|');
            if (rest.substr(0, bar) == folded) {
                r = c.r;
                g = c.g;
                b = c.b;
                return true;
            }
            if (bar == std::string_view::npos) break;
            rest.remove_prefix(bar + 1);
        }
    }
    return false;
}

// Color "Rojo": primero un preset de Color con ese nombre (del show), después un color básico o "#RRGGBB".
std::string apply_color_name(const std::string& name, CommandContext& ctx) {
    Programmer& programmer = ctx.programmer;
    const std::string folded = fold_name(name);
    if (ctx.presets) {
        for (const auto& [id, preset] : ctx.presets->presets()) {
            if ((preset.type == PresetType::Color || preset.type == PresetType::All) && fold_name(preset.name) == folded) {
                const auto n = programmer.apply_preset_to_selected(preset);
                return "Color '" + preset.name + "' (Preset " + std::to_string(id) + "): " + std::to_string(n) + " valor(es) referenciados";
            }
        }
    }
    float r = 0.0f, g = 0.0f, b = 0.0f;
    if (const auto hex = parse_color_hex(name)) {
        r = static_cast<float>((*hex >> 24) & 0xFF) / 255.0f;
        g = static_cast<float>((*hex >> 16) & 0xFF) / 255.0f;
        b = static_cast<float>((*hex >> 8) & 0xFF) / 255.0f;
    } else if (!basic_color(folded, r, g, b)) {
        return "Error: color '" + name + "' desconocido (ni preset de color ni color básico)";
    }
    std::size_t n = programmer.set_attribute_for_selected(AttributeType::Red, r);
    programmer.set_attribute_for_selected(AttributeType::Green, g);
    programmer.set_attribute_for_selected(AttributeType::Blue, b);
    if (n == 0) return "Error: la selección no tiene color RGB";
    return "Color '" + name + "' en " + std::to_string(n) + " fixture(s)";
}

std::string execute_program(const Command& command, CommandContext& ctx) {
    Programmer& programmer = ctx.programmer;
    std::string msg;
    if (command.group) {
        if (!ctx.settings) return "Error: ajustes no disponibles";
        const FixtureGroup* g = find_group(ctx.settings->groups, command.group);
        if (!g) return "Error: Grupo " + std::to_string(command.group) + " no existe";
        programmer.deselect_all();
        std::size_t selected = 0;
        for (const uint32_t f : g->fixtures) {
            if ((!ctx.patch || ctx.patch->has_target(f)) && programmer.select_fixture(f)) ++selected;
        }
        msg = "Grupo " + std::to_string(g->id) + ": " + std::to_string(selected) + " luminaria(s)";
    } else {
        msg = apply_command_selection(command, programmer, ctx.patch);
    }
    if (command.cell_from >= 0) { // ". 2 Thru 4": celdas de los aparatos seleccionados
        std::vector<uint32_t> fixtures;
        for (const uint32_t t : programmer.selection()) {
            if (std::find(fixtures.begin(), fixtures.end(), target_fixture(t)) == fixtures.end()) fixtures.push_back(target_fixture(t));
        }
        if (fixtures.empty()) return "Error: no hay luminarias seleccionadas para elegir celdas";
        programmer.deselect_all();
        std::size_t cells = 0;
        for (const uint32_t f : fixtures) cells += programmer.select_instances(f, command.cell_from, command.cell_to);
        if (cells == 0) return "Error: los aparatos seleccionados no tienen esas celdas";
        msg = "Selección: " + std::to_string(cells) + " celda(s)";
    }
    const bool acts = command.value || command.preset || !command.color_name.empty();
    if (!msg.empty() && acts) msg += "; ";
    if (command.value) {
        const auto attr = command.attribute.value_or(AttributeType::Dimmer);
        const auto n = programmer.set_attribute_for_selected(attr, *command.value);
        msg += std::string(attribute_name(attr)) + " = " +
               std::to_string(static_cast<int>(*command.value * 100.0f + 0.5f)) + "% en " + std::to_string(n) +
               " fixture(s)";
    } else if (command.preset) {
        const Preset* preset = ctx.presets ? ctx.presets->get(*command.preset) : nullptr;
        if (!preset) return msg + "Error: Preset " + std::to_string(*command.preset) + " no existe";
        if (command.preset_type && preset->type != *command.preset_type && preset->type != PresetType::All) {
            return msg + "Error: el Preset " + std::to_string(preset->id) + " es de tipo " + std::string(preset_type_name(preset->type)) +
                   ", no " + std::string(preset_type_name(*command.preset_type));
        }
        const auto n = programmer.apply_preset_to_selected(*preset);
        msg += "Preset " + std::to_string(preset->id) + " '" + preset->name + "': " + std::to_string(n) +
               " valor(es) referenciados";
    } else if (!command.color_name.empty()) {
        msg += apply_color_name(command.color_name, ctx);
    }
    return msg;
}

} // namespace

ParseResult parse_command(std::string_view input) { return Parser(tokenize(input)).run(); }

std::string execute_command(const Command& command, Programmer& programmer) {
    CommandContext ctx{programmer};
    return execute_command(command, ctx);
}

namespace {

// Guarda el estado previo de las acciones deshacibles. Devuelve false si el comando no se registra.
void record_undo(const Command& command, CommandContext& ctx) {
    if (!ctx.undo || !ctx.cuelist || !ctx.presets || !ctx.patch) return;
    using K = Command::Kind;
    uint8_t scope = kUndoProgrammer;
    std::string label;
    switch (command.kind) {
    case K::Program: label = "Programación"; break;
    case K::Clear: label = "Clear"; scope = kUndoPatchValues; break;
    case K::Highlight: label = "Highlight"; break;
    case K::Solo: label = "Solo"; break;
    case K::Blind: label = "Blind"; break;
    case K::PreviewCue: return; // no modifica nada: sin punto de deshacer
    case K::Align: label = "Align"; break;
    case K::ClearAll: label = "Clear All"; scope = kUndoPatchValues; break;
    case K::KeepEvery: label = "Selección alterna"; break;
    case K::Knockout: label = "Knockout"; break;
    case K::Invert: label = "Invert"; break;
    case K::RecordPreset: label = "Record Preset " + std::to_string(command.id); scope = kUndoPresets; break;
    case K::DeletePreset: label = "Delete Preset " + std::to_string(command.id); scope = kUndoPresets; break;
    case K::RecordCue: label = "Record Cue " + format_number(command.number); scope = kUndoCues; break;
    case K::Update: label = "Update"; scope = kUndoCues; break;
    case K::EditCue: label = "Edit Cue " + format_number(command.number); break;
    case K::DeleteCue: label = "Delete Cue " + format_number(command.number); scope = kUndoCues; break;
    case K::LabelCue: label = "Label Cue " + format_number(command.number); scope = kUndoCues; break;
    case K::Renumber: label = "Renumber"; scope = kUndoCues; break;
    case K::UpdatePreset: label = "Update Preset " + std::to_string(command.id); scope = kUndoPresets; break;
    case K::RecordExec:
    case K::DeleteExec:
        if (!ctx.executors || !ctx.executors->cuelist(command.exec)) return;
        // Se deshace sobre la cuelist del ejecutor destino, no sobre la del seleccionado.
        ctx.undo->checkpoint((command.kind == K::DeleteExec ? "Delete Exec " : "Record Exec ") + format_executor_id(command.exec), kUndoCues, ctx.programmer,
                             *ctx.executors->cuelist(command.exec), *ctx.presets, *ctx.patch);
        return;
    default: return; // transporte, listados, show, ejecutores...: no se deshacen
    }
    ctx.undo->checkpoint(std::move(label), scope, ctx.programmer, *ctx.cuelist, *ctx.presets, *ctx.patch);
}

} // namespace

std::string execute_command(const Command& command, CommandContext& ctx) {
    // El transporte y las operaciones de cue actúan sobre el ejecutor seleccionado (Select Exec).
    CommandContext eff = ctx;
    if (ctx.executors) {
        eff.cuelist = ctx.executors->cuelist(ctx.executors->selected());
        eff.playback = ctx.executors->playback(ctx.executors->selected());
    }
    Programmer& programmer = eff.programmer;
    record_undo(command, eff);
    switch (command.kind) {
    case Command::Kind::Empty:
        return {};
    case Command::Kind::Program:
        return execute_program(command, eff);
    case Command::Kind::Stomp: {
        std::string msg = apply_command_selection(command, programmer, eff.patch);
        if (programmer.selection().empty()) return "Error: no hay luminarias seleccionadas";
        const auto n = programmer.stomp_selected(command.stomp_scope);
        if (!msg.empty()) msg += "; ";
        if (n == 0) return msg + "STOMP: no hay efectos activos de " + std::string(fx_stomp_scope_name(command.stomp_scope)) + " en la selección";
        return msg + "STOMP " + std::string(fx_stomp_scope_name(command.stomp_scope)) + ": " + std::to_string(n) + " atributo(s) frenados";
    }
    case Command::Kind::Clear:
        switch (programmer.clear(command.flag)) {
        case Programmer::ClearStep::Deselected: return "Clear: selección borrada";
        case Programmer::ClearStep::ValuesCleared: return "Clear: valores del programador borrados";
        case Programmer::ClearStep::Reset: return "Clear: fixtures a valores por defecto";
        }
        return {};
    case Command::Kind::ClearAll:
        programmer.clear_all(command.flag);
        return "Clear All: selección, valores del programador y patch a valores por defecto";
    case Command::Kind::KeepEvery: {
        const std::size_t n = programmer.keep_every(command.id, static_cast<std::size_t>(command.exec));
        const char* name = command.id == 3 ? "Thirds" : (command.exec == 0 ? "Odd" : "Even");
        return std::string(name) + ": " + std::to_string(n) + " luminaria(s) en la selección";
    }
    case Command::Kind::Knockout: {
        if (programmer.selection().empty()) return "Error: no hay luminarias seleccionadas";
        return "Knockout: " + std::to_string(programmer.clear_selected_values()) + " valor(es) del programador quitados de la selección";
    }
    case Command::Kind::Invert: {
        if (programmer.selection().empty()) return "Error: no hay luminarias seleccionadas";
        const auto attr = command.attribute.value_or(AttributeType::Pan);
        const std::size_t n = programmer.invert_selected(attr);
        if (n == 0) return std::string("Invert ") + std::string(attribute_name(attr)) + ": la selección no tiene ese atributo";
        return std::string("Invert ") + std::string(attribute_name(attr)) + ": " + std::to_string(n) + " fixture(s) invertidos";
    }
    case Command::Kind::Park:
        if (command.toggle) return "Unpark All: " + std::to_string(programmer.unpark_all()) + " fixture(s) liberados";
        if (programmer.selection().empty()) return "Error: no hay luminarias seleccionadas";
        return command.flag ? "Park: " + std::to_string(programmer.park_selected()) + " fixture(s) congelados"
                            : "Unpark: " + std::to_string(programmer.unpark_selected()) + " fixture(s) liberados";
    case Command::Kind::Delay:
        return "Delay " + format_number(command.value.value_or(0.0f)) + " s (solo espera dentro de un macro)";
    case Command::Kind::OffExec:
        if (!eff.executors) return "Error: ejecutores no disponibles";
        if (!eff.executors->valid(command.exec)) return exec_missing(command.exec);
        eff.executors->off(command.exec);
        return "Off Exec " + exec_label(command);
    case Command::Kind::FlashExec:
        if (!eff.executors) return "Error: ejecutores no disponibles";
        if (!eff.executors->valid(command.exec)) return exec_missing(command.exec);
        eff.executors->set_flash(command.exec, command.flag);
        return std::string("Flash Exec ") + exec_label(command) + (command.flag ? " On (Flash Exec <n> Off lo suelta)" : " Off");
    case Command::Kind::Highlight:
        programmer.set_highlight(command.flag);
        return command.flag ? "Highlight On" : "Highlight Off";
    case Command::Kind::Solo:
        programmer.set_solo(command.flag);
        return command.flag ? "Solo On" : "Solo Off";
    case Command::Kind::RecordPreset: {
        if (!eff.presets) return "Error: gestor de presets no disponible";
        if (!programmer.has_values()) return "Error: programador vacío, nada que grabar";
        const std::string name = command.name.empty() ? "Preset " + std::to_string(command.id) : command.name;
        Preset preset = programmer.to_preset(command.id, name);
        if (command.preset_type && *command.preset_type != PresetType::All) {
            // Solo la familia pedida (p. ej. grabar en el Pool de Color únicamente los atributos de color).
            for (auto fixture = preset.values.begin(); fixture != preset.values.end();) {
                std::erase_if(fixture->second, [&](const auto& kv) { return attribute_family(kv.first) != *command.preset_type; });
                fixture = fixture->second.empty() ? preset.values.erase(fixture) : std::next(fixture);
            }
            if (preset.values.empty()) return std::string("Error: el programador no tiene valores de tipo ") + std::string(preset_type_name(*command.preset_type));
        }
        if (command.preset_type) preset.type = *command.preset_type;
        const auto count = preset.value_count();
        const auto type = preset.type;
        const bool existed = eff.presets->get(command.id) != nullptr;
        eff.presets->store_or_update(std::move(preset));
        return std::string(existed ? "Preset actualizado: " : "Preset grabado: ") + std::to_string(command.id) +
               " '" + name + "' (" + std::string(preset_type_name(type)) + ", " + std::to_string(count) +
               " valor(es))";
    }
    case Command::Kind::RecordCue: {
        if (!eff.cuelist) return "Error: cuelist no disponible";
        if (!programmer.has_recordable()) return "Error: programador vacío, nada que grabar";
        // Sin tiempos explícitos se conservan los del cue existente.
        const Cue* existing = eff.cuelist->find(command.number);
        const float fade_in = command.fade.value_or(existing ? existing->fade_in : 0.0f);
        const float fade_out = command.fade.value_or(existing ? existing->fade_out : 0.0f);
        const float delay = command.delay.value_or(existing ? existing->delay : 0.0f);
        const auto mode = command.store_mode == StoreMode::Overwrite ? RecordMode::Overwrite : RecordMode::Merge;
        const Cue* cue =
            eff.cuelist->record_cue(command.number, programmer, fade_in, fade_out, delay, command.cue_only, mode);
        if (!cue) return "Error: número de cue inválido";
        const char* verb = !existing ? "Cue grabado: " : mode == RecordMode::Overwrite ? "Cue sobrescrito: " : "Cue fusionado: ";
        return std::string(verb) + format_number(cue->number) + " (" +
               std::to_string(cue->value_count()) + " valor(es), fade " + format_number(cue->fade_in) + "s" +
               (command.cue_only ? ", cue only" : "") + ")";
    }
    case Command::Kind::Go:
    case Command::Kind::Back:
    case Command::Kind::GotoCue: {
        if (!eff.playback) return "Error: playback no disponible";
        bool done = false;
        const bool was_awaiting = eff.playback->awaiting_restart();
        if (command.kind == Command::Kind::Go) done = eff.playback->go();
        if (command.kind == Command::Kind::Back) done = eff.playback->back();
        if (done && command.kind == Command::Kind::Go && eff.playback->awaiting_restart()) {
            return "Go: fin de lista · pulsa Go de nuevo para reiniciar el show";
        }
        if (done && command.kind == Command::Kind::Back && was_awaiting) return "Back: reinicio cancelado";
        if (command.kind == Command::Kind::GotoCue) done = eff.playback->goto_cue(command.number, command.fade);
        if (!done) {
            if (command.kind == Command::Kind::GotoCue) return "Error: Cue " + format_number(command.number) + " no existe";
            return command.kind == Command::Kind::Go ? "Go: no hay cue siguiente" : "Back: no hay cue anterior";
        }
        const auto current = eff.playback->current_cue();
        return std::string(command.kind == Command::Kind::Go ? "Go" : command.kind == Command::Kind::Back ? "Back"
                                                                                                         : "Goto") +
               " -> Cue " + (current ? format_number(*current) : "?");
    }
    case Command::Kind::Pause:
        if (!eff.playback) return "Error: playback no disponible";
        if (eff.playback->awaiting_restart() && !eff.playback->fading()) {
            eff.playback->pause();
            return "Pause: reinicio cancelado";
        }
        return eff.playback->pause() ? "Pause: crossfade congelado (Go para reanudar)" : "Pause: no hay crossfade en curso";
    case Command::Kind::Update: {
        if (!eff.cuelist) return "Error: cuelist no disponible";
        if (!programmer.has_values()) return "Error: programador vacío, nada que actualizar";
        // Destino: el indicado, el cargado con Edit o el que está en reproducción.
        std::optional<float> number;
        if (command.number > 0.0f) {
            number = command.number;
        } else if (programmer.editing_cue()) {
            number = programmer.editing_cue();
        } else if (eff.playback) {
            number = eff.playback->current_cue();
        }
        if (!number) return "Error: no hay cue activo (usa Update Cue <n>)";
        const Cue* existing = eff.cuelist->find(*number);
        if (!existing) return "Error: Cue " + format_number(*number) + " no existe";
        const Cue* cue = eff.cuelist->record_cue(*number, programmer, existing->fade_in, existing->fade_out,
                                                 existing->delay, command.cue_only, RecordMode::Merge);
        return "Cue " + format_number(cue->number) + " actualizado (" + std::to_string(cue->value_count()) + " valor(es)" +
               (command.cue_only ? ", cue only" : "") + ")";
    }
    case Command::Kind::EditCue: {
        if (!eff.cuelist) return "Error: cuelist no disponible";
        const Cue* cue = eff.cuelist->find(command.number);
        if (!cue) return "Error: Cue " + format_number(command.number) + " no existe";
        // Los valores grabados del cue pasan al programador (con sus referencias a preset) y sus fixtures
        // quedan seleccionados; Update los devuelve al cue.
        programmer.deselect_all();
        programmer.clear_values();
        std::size_t loaded = 0;
        for (const auto& [id, attrs] : cue->values) {
            bool any = false;
            for (const auto& [type, v] : attrs) {
                if (programmer.set_value(id, type, ProgrammerValue{v.raw_value, v.is_referenced, v.preset_id})) {
                    ++loaded;
                    any = true;
                }
            }
            if (any) programmer.select_fixture(id);
        }
        programmer.set_editing_cue(cue->number);
        return "Editando Cue " + format_number(cue->number) + ": " + std::to_string(loaded) +
               " valor(es) en el programador (Update para guardar)";
    }
    case Command::Kind::DeleteCue: {
        if (!eff.cuelist) return "Error: cuelist no disponible";
        if (!eff.cuelist->remove_cue(command.number)) return "Error: Cue " + format_number(command.number) + " no existe";
        if (programmer.editing_cue() && same_cue_number(*programmer.editing_cue(), command.number)) {
            programmer.set_editing_cue(std::nullopt);
        }
        return "Cue " + format_number(command.number) + " eliminado";
    }
    case Command::Kind::DeleteExec: {
        if (!eff.executors) return "Error: ejecutores no disponibles";
        if (!eff.executors->valid(command.exec)) return exec_missing(command.exec);
        eff.executors->clear(command.exec);
        return "Ejecutor " + exec_label(command) + " vaciado";
    }
    case Command::Kind::DeletePreset:
        if (!eff.presets) return "Error: gestor de presets no disponible";
        if (!eff.presets->remove(command.id)) return "Error: Preset " + std::to_string(command.id) + " no existe";
        return "Preset " + std::to_string(command.id) + " eliminado (los cues que lo referencian usan su valor grabado)";
    case Command::Kind::Oops: {
        if (!eff.undo || !eff.cuelist || !eff.presets || !eff.patch) return "Error: deshacer no disponible";
        const auto label = eff.undo->undo(programmer, *eff.presets, *eff.patch);
        if (!label) return "Oops: nada que deshacer";
        return "Oops: deshecho '" + *label + "' (" + std::to_string(eff.undo->size()) + " paso(s) más)";
    }
    case Command::Kind::Align: {
        if (command.align.empty()) {
            programmer.cycle_align();
        } else {
            programmer.set_align(*align_mode_from_name(command.align));
        }
        return std::string("Align ") + align_mode_name(programmer.align());
    }
    case Command::Kind::RecordExec: {
        if (!eff.executors) return "Error: ejecutores no disponibles";
        if (!eff.executors->valid(command.exec)) return exec_missing(command.exec);
        if (!programmer.has_recordable()) return "Error: programador vacío, nada que grabar";
        Cuelist* list = eff.executors->cuelist(command.exec);
        const float number = command.number > 0.0f ? command.number
                             : list->cues().empty()  ? 1.0f
                                                     : std::floor(list->cues().back().number) + 1.0f;
        const float fade = command.fade.value_or(0.0f);
        const Cue* cue = list->record_cue(number, programmer, fade, fade, 0.0f, false);
        return "Exec " + exec_label(command) + " (" + eff.executors->name(command.exec) + "): Cue " +
               format_number(cue->number) + " grabado (" + std::to_string(cue->value_count()) + " valor(es))";
    }
    case Command::Kind::SelectExec:
        if (!eff.executors) return "Error: ejecutores no disponibles";
        if (!eff.executors->select(command.exec)) return exec_missing(command.exec);
        return "Exec " + exec_label(command) + " (" + eff.executors->name(command.exec) +
               ") seleccionado: Go/Pause/Back y Record/Update/Edit/Delete Cue actúan sobre él";
    case Command::Kind::Renumber: {
        if (!eff.cuelist) return "Error: cuelist no disponible";
        std::vector<std::pair<float, float>> mapping;
        if (command.renumber_range) {
            float collision = 0.0f;
            if (!eff.cuelist->renumber_cues(command.range_from, command.range_to, command.number, command.step, &mapping, &collision)) {
                if (collision > 0.0f) return "CLI Error: Renumber collision with existing Cue " + format_number(collision);
                return "Error: no se pudo renumerar Cue " + format_number(command.range_from) + " Thru " +
                       format_number(command.range_to) + " (sin cues en el rango o colisión con otro cue)";
            }
        } else {
            mapping = eff.cuelist->renumber(command.number, command.step);
        }
        if (eff.playback) eff.playback->remap_cues(mapping);
        if (const auto editing = programmer.editing_cue()) {
            for (const auto& [from, to] : mapping) {
                if (same_cue_number(*editing, from)) {
                    programmer.set_editing_cue(to);
                    break;
                }
            }
        }
        if (command.renumber_range) {
            return "Renumber: " + std::to_string(mapping.size()) + " cue(s) del " + format_number(command.range_from) + " al " +
                   format_number(command.range_to) + " ahora desde " + format_number(command.number) + " con paso " +
                   format_number(command.step);
        }
        return "Renumber: " + std::to_string(mapping.size()) + " cue(s) desde " + format_number(command.number) +
               " con paso " + format_number(command.step);
    }
    case Command::Kind::LabelPreset: {
        if (!eff.presets) return "Error: gestor de presets no disponible";
        const Preset* existing = eff.presets->get(command.id);
        if (!existing) return "Error: Preset " + std::to_string(command.id) + " no existe";
        Preset renamed = *existing;
        renamed.name = command.name;
        eff.presets->update(std::move(renamed));
        return "Preset " + std::to_string(command.id) + " = '" + command.name + "'";
    }
    case Command::Kind::ColorPreset: {
        if (!eff.presets) return "Error: gestor de presets no disponible";
        const Preset* existing = eff.presets->get(command.id);
        if (!existing) return "Error: Preset " + std::to_string(command.id) + " no existe";
        const auto color = color_from_text(command.name);
        if (!color) return "Error: color inválido (usa #RRGGBB u Off)";
        Preset colored = *existing;
        colored.color = *color;
        eff.presets->update(std::move(colored));
        return "Preset " + std::to_string(command.id) + (*color ? " con color " + format_color_hex(*color) : " sin color");
    }
    case Command::Kind::EditPreset: {
        if (!eff.presets) return "Error: gestor de presets no disponible";
        const Preset* preset = eff.presets->get(command.id);
        if (!preset) return "Error: Preset " + std::to_string(command.id) + " no existe";
        // Los valores del preset pasan al programador y sus fixtures quedan seleccionados; Update Preset los devuelve.
        programmer.deselect_all();
        programmer.clear_values();
        std::size_t loaded = 0;
        for (const auto& [id, attrs] : preset->values) {
            bool any = false;
            for (const auto& [type, v] : attrs) {
                if (programmer.set_value(id, type, ProgrammerValue{v, false, 0})) {
                    ++loaded;
                    any = true;
                }
            }
            if (any) programmer.select_fixture(id);
        }
        return "Editando Preset " + std::to_string(command.id) + " '" + preset->name + "': " + std::to_string(loaded) +
               " valor(es) en el programador (Update Preset " + std::to_string(command.id) + " para guardar)";
    }
    case Command::Kind::StoreGroup: {
        if (!eff.settings) return "Error: ajustes no disponibles";
        const auto selection = programmer.selection();
        if (selection.empty()) return "Error: selecciona luminarias antes de guardar el grupo";
        const bool existed = find_group(eff.settings->groups, command.id) != nullptr;
        if (command.flag && !existed) return "Error: Grupo " + std::to_string(command.id) + " no existe";
        if (!store_group(eff.settings->groups, command.id, {selection.begin(), selection.end()}, command.name)) {
            return "Error: ID de grupo inválido (1.." + std::to_string(kMaxGroupId) + ")";
        }
        const FixtureGroup* g = find_group(eff.settings->groups, command.id);
        return std::string(existed ? "Grupo actualizado: " : "Grupo grabado: ") + std::to_string(g->id) + " '" + g->name + "' (" +
               std::to_string(g->fixtures.size()) + " luminaria(s))";
    }
    case Command::Kind::SelectGroup: {
        if (!eff.settings) return "Error: ajustes no disponibles";
        const FixtureGroup* g = find_group(eff.settings->groups, command.id);
        if (!g) return "Error: Grupo " + std::to_string(command.id) + " no existe";
        programmer.deselect_all();
        std::size_t selected = 0;
        for (const uint32_t f : g->fixtures) {
            if ((!eff.patch || eff.patch->has_target(f)) && programmer.select_fixture(f)) ++selected;
        }
        return "Grupo " + std::to_string(g->id) + " '" + g->name + "': " + std::to_string(selected) + " luminaria(s) seleccionada(s)";
    }
    case Command::Kind::FireMacro: {
        if (!eff.settings || !eff.executors) return "Error: ajustes o ejecutores no disponibles";
        const MacroDef* macro = find_macro(eff.settings->macros, command.id);
        const FactoryMacro* factory = macro ? nullptr : find_factory_macro(command.id);
        if (!macro && !factory) return "Error: Macro " + std::to_string(command.id) + " no existe";
        const auto lines = split_macro_commands(macro ? macro->text : std::string(factory->text));
        std::string script; // un solo guion: las esperas (Delay) solo frenan a este macro
        for (const auto& line : lines) script += line + '\n';
        eff.executors->queue_macro(std::move(script));
        return "Macro " + std::to_string(command.id) + " '" + (macro ? macro->name : std::string(factory->name)) + "': " +
               std::to_string(lines.size()) + " línea(s) en cola";
    }
    case Command::Kind::LabelGroup:
        if (!eff.settings || !rename_group(eff.settings->groups, command.id, command.name)) {
            return "Error: Grupo " + std::to_string(command.id) + " no existe";
        }
        return "Grupo " + std::to_string(command.id) + " = '" + command.name + "'";
    case Command::Kind::ColorGroup: {
        FixtureGroup* g = eff.settings ? find_group(eff.settings->groups, command.id) : nullptr;
        if (!g) return "Error: Grupo " + std::to_string(command.id) + " no existe";
        const auto color = color_from_text(command.name);
        if (!color) return "Error: color inválido (usa #RRGGBB u Off)";
        g->color = *color;
        return "Grupo " + std::to_string(command.id) + (*color ? " con color " + format_color_hex(*color) : " sin color");
    }
    case Command::Kind::DeleteGroup:
        if (!eff.settings || !remove_group(eff.settings->groups, command.id)) {
            return "Error: Grupo " + std::to_string(command.id) + " no existe";
        }
        return "Grupo " + std::to_string(command.id) + " eliminado";
    case Command::Kind::UpdatePreset: {
        if (!eff.presets) return "Error: gestor de presets no disponible";
        const Preset* existing = eff.presets->get(command.id);
        if (!existing) return "Error: Preset " + std::to_string(command.id) + " no existe";
        if (!programmer.has_values()) return "Error: programador vacío, nada que actualizar";
        // Fusionar el programador en el preset; los cues que lo referencian lo resuelven en vivo.
        Preset merged = *existing;
        const Preset incoming = programmer.to_preset(command.id, merged.name);
        for (const auto& [fixture, attrs] : incoming.values) {
            for (const auto& [type, v] : attrs) merged.values[fixture][type] = v;
        }
        if (merged.type != incoming.type) merged.type = PresetType::All;
        eff.presets->update(merged);
        return "Preset " + std::to_string(command.id) + " '" + merged.name + "' actualizado (" +
               std::to_string(merged.value_count()) + " valor(es)); los cues que lo usan cambian en vivo";
    }
    case Command::Kind::GrandMaster:
        if (!eff.executors) return "Error: ejecutores no disponibles";
        eff.executors->set_grand_master(command.value.value_or(1.0f));
        return "Grand Master " + std::to_string(static_cast<int>(eff.executors->grand_master() * 100.0f + 0.5f)) + "%";
    case Command::Kind::Blackout: {
        if (!eff.executors) return "Error: ejecutores no disponibles";
        const bool enable = command.toggle ? !eff.executors->blackout() : command.flag;
        eff.executors->set_blackout(enable);
        return enable ? "Blackout On" : "Blackout Off";
    }
    case Command::Kind::ProgramTime:
        programmer.set_program_time(command.flag, command.value.value_or(0.0f));
        return command.flag ? "Program Time " + format_number(command.value.value_or(0.0f)) + " s" : "Program Time Off";
    case Command::Kind::ExecTime:
        if (!eff.executors) return "Error: ejecutores no disponibles";
        eff.executors->set_exec_time(command.flag, command.value.value_or(0.0f));
        return command.flag ? "Exec Time " + format_number(command.value.value_or(0.0f)) + " s" : "Exec Time Off";
    case Command::Kind::GoExec:
        if (!eff.executors) return "Error: ejecutores no disponibles";
        if (!eff.executors->valid(command.exec)) return exec_missing(command.exec);
        if (!eff.executors->go(command.exec)) return "Exec " + exec_label(command) + ": no hay cue siguiente";
        return "Go Exec " + exec_label(command) + " -> Cue " +
               format_number(eff.executors->playback(command.exec)->current_cue().value_or(0.0f));
    case Command::Kind::PreviewCue: {
        if (!command.flag) return "Preview Off";
        if (!eff.playback) return "Error: playback no disponible";
        if (!eff.playback->preview_cue(command.number)) return "Error: Cue " + format_number(command.number) + " no existe";
        return "Preview Cue " + format_number(command.number); // la GUI dibuja el fantasma; el escenario no cambia
    }
    case Command::Kind::Blind: {
        const bool enable = command.toggle ? !programmer.blind() : command.flag;
        programmer.set_blind(enable);
        return enable ? "Blind On: el programador no sale al escenario" : "Blind Off";
    }
    case Command::Kind::LabelFixture:
        if (!eff.patch) return "Error: patch no disponible";
        if (!eff.patch->rename_fixture(command.id, command.name)) {
            return "Error: Fixture " + std::to_string(command.id) + " no existe";
        }
        return "Fixture " + std::to_string(command.id) + " = '" + eff.patch->get_fixture(command.id)->name + "'";
    case Command::Kind::LabelCue:
        if (!eff.cuelist) return "Error: cuelist no disponible";
        if (!eff.cuelist->set_cue_name(command.number, command.name)) {
            return "Error: Cue " + format_number(command.number) + " no existe";
        }
        return "Cue " + format_number(command.number) + " = '" + command.name + "'";
    case Command::Kind::ListCues:
        if (!eff.cuelist) return "Error: cuelist no disponible";
        return list_cues(*eff.cuelist, eff.playback);
    case Command::Kind::SaveShow:
    case Command::Kind::LoadShow: {
        if (!eff.patch || !eff.presets || !ctx.cuelist) return "Error: show no disponible";
        const std::string path = showfile_path(command.name);
        std::string error;
        const ShowExtras extras{eff.executors, eff.settings, &programmer.fx()};
        if (command.kind == Command::Kind::SaveShow) {
            if (!save_to_file(path, *eff.patch, *eff.presets, *ctx.cuelist, &error, extras)) return "Error al guardar: " + error;
            return "Show guardado en '" + path + "'";
        }
        if (!load_from_file(path, *eff.patch, *eff.presets, *ctx.cuelist, &error, extras)) return "Error al cargar: " + error;
        if (eff.undo) eff.undo->clear(); // el historial apunta a un show que ya no existe
        // El estado previo deja de ser válido: liberar playback y programador.
        if (eff.playback) eff.playback->stop();
        programmer.clear_focus();
        programmer.deselect_all();
        programmer.clear_values();
        return "Show cargado desde '" + path + "': " + std::to_string(eff.patch->fixtures().size()) + " fixture(s), " +
               std::to_string(eff.presets->presets().size()) + " preset(s), " +
               std::to_string(eff.cuelist->cues().size()) + " cue(s)";
    }
    }
    return {};
}

} // namespace cuedmx::core
