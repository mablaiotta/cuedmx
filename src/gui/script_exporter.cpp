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

#include "cuedmx/gui/script_exporter.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace cuedmx::gui {

std::string format_cue_number(float number) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3f", static_cast<double>(number));
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

std::string html_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::string note_badge_label(const core::NoteSegment& segment) {
    if (segment.kind != core::NoteMarker::All || segment.calls.empty()) {
        return std::string(core::marker_label(segment.kind)) + " " + format_cue_number(segment.cue.value_or(0.0f));
    }
    std::string label = "Global";
    if (segment.fallback_id) label += " " + format_cue_number(*segment.fallback_id);
    for (std::size_t i = 0; i < segment.calls.size(); ++i) {
        const auto& call = segment.calls[i];
        const char* name = call.kind == core::NoteMarker::Dmx ? "Luces" : (call.kind == core::NoteMarker::Play ? "Audio" : core::marker_label(call.kind));
        label += (i == 0 && !segment.fallback_id ? " " : " \xC2\xB7 ") + std::string(name) + " " + format_cue_number(call.number);
    }
    return label;
}

namespace {

std::vector<ExportCue> sorted_cues(std::vector<ExportCue> cues) {
    std::sort(cues.begin(), cues.end(), [](const ExportCue& a, const ExportCue& b) { return a.number < b.number; });
    return cues;
}

// Línea con enlaces [cue X] -> <span class="cue">; el resto, escapado, con **negrita** y *cursiva* básicas.
std::string inline_html(std::string_view line) {
    std::string out;
    for (const auto& seg : core::parse_cue_links(line)) {
        if (seg.cue) {
            out += std::string("<span class=\"") + (seg.target ? "cue" : "aux") + "\">" + html_escape(note_badge_label(seg)) + "</span>";
            continue;
        }
        const std::string esc = html_escape(seg.text);
        bool bold = false, italic = false;
        for (std::size_t i = 0; i < esc.size();) {
            if (esc.compare(i, 2, "**") == 0) {
                out += bold ? "</strong>" : "<strong>";
                bold = !bold;
                i += 2;
            } else if (esc[i] == '*') {
                out += italic ? "</em>" : "<em>";
                italic = !italic;
                ++i;
            } else {
                out.push_back(esc[i++]);
            }
        }
        if (bold) out += "</strong>";
        if (italic) out += "</em>";
    }
    return out;
}

std::string markdown_body_to_html(std::string_view text) {
    std::string out;
    bool in_list = false;
    const auto close_list = [&] {
        if (in_list) out += "</ul>\n";
        in_list = false;
    };
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        pos = end + 1;
        if (line.starts_with("- ") || line.starts_with("* ")) {
            if (!in_list) out += "<ul>\n";
            in_list = true;
            out += "<li>" + inline_html(line.substr(2)) + "</li>\n";
        } else {
            close_list();
            if (line.starts_with("### ")) out += "<h3>" + inline_html(line.substr(4)) + "</h3>\n";
            else if (line.starts_with("## ")) out += "<h2>" + inline_html(line.substr(3)) + "</h2>\n";
            else if (line.starts_with("# ")) out += "<h1>" + inline_html(line.substr(2)) + "</h1>\n";
            else if (!line.empty()) out += "<p>" + inline_html(line) + "</p>\n";
        }
        if (end == text.size()) break;
    }
    close_list();
    return out;
}

} // namespace

std::string script_to_markdown(const core::ShowScript& script, const std::vector<ExportCue>& cues_in, std::string_view title) {
    std::string out = "# " + std::string(title.empty() ? "Libreto" : title) + "\n\n";
    out += script.script_text;
    if (!script.script_text.empty() && script.script_text.back() != '\n') out += '\n';
    const auto cues = sorted_cues(cues_in);
    const bool any_prompt = std::any_of(cues.begin(), cues.end(), [](const ExportCue& c) { return !c.prompt.empty(); });
    if (any_prompt) {
        out += "\n## Notas técnicas por cue\n\n";
        for (const auto& c : cues) {
            if (c.prompt.empty()) continue;
            out += "- [cue " + format_cue_number(c.number) + "]" + (c.name.empty() ? "" : " " + c.name) + ": " + c.prompt + "\n";
        }
    }
    return out;
}

std::string script_to_html(const core::ShowScript& script, const std::vector<ExportCue>& cues_in, std::string_view title) {
    const std::string name = html_escape(title.empty() ? "Libreto" : title);
    const auto cues = sorted_cues(cues_in);
    std::string out =
        "<!DOCTYPE html>\n<html lang=\"es\">\n<head>\n<meta charset=\"utf-8\">\n"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>" + name + " - Libreto</title>\n<style>\n"
        "body{font-family:Georgia,'Times New Roman',serif;background:#fff;color:#111;max-width:46rem;margin:2rem auto;padding:0 1rem;line-height:1.55}\n"
        "h1,h2,h3{font-family:'Helvetica Neue',Arial,sans-serif;line-height:1.2}\n"
        "h1{border-bottom:2px solid #111;padding-bottom:.3rem}\n"
        ".cue{font-family:'Helvetica Neue',Arial,sans-serif;font-size:.85em;font-weight:bold;color:#7a5200;background:#fdf1d6;"
        "border:1px solid #e5a93c;border-radius:.6em;padding:0 .45em;white-space:nowrap}\n"
        ".aux{font-family:'Helvetica Neue',Arial,sans-serif;font-size:.85em;font-weight:bold;color:#fff;background:#4b5563;"
        "border:1px solid #4b5563;border-radius:.6em;padding:0 .45em;white-space:nowrap}\n"
        ".prompt{border-left:4px solid #e5a93c;background:#faf6ec;padding:.4rem .8rem;margin:.4rem 0;font-family:'Helvetica Neue',Arial,sans-serif;font-size:.92em}\n"
        "table{border-collapse:collapse;width:100%;font-family:'Helvetica Neue',Arial,sans-serif;font-size:.9em}\n"
        "th,td{border:1px solid #bbb;padding:.3rem .5rem;text-align:left;vertical-align:top}\nth{background:#eee}\n"
        "@media print{body{max-width:none;margin:0;padding:0}.prompt,tr{break-inside:avoid}h2{break-after:avoid}a{color:inherit;text-decoration:none}}\n"
        "</style>\n</head>\n<body>\n<h1>" + name + "</h1>\n";
    out += markdown_body_to_html(script.script_text);
    if (!cues.empty()) {
        out += "<h2>Resumen de escenas</h2>\n<table>\n<tr><th>Cue</th><th>Escena</th><th>Nota técnica</th></tr>\n";
        for (const auto& c : cues) {
            out += "<tr><td><span class=\"cue\">Cue " + format_cue_number(c.number) + "</span></td><td>" + html_escape(c.name) + "</td><td>" +
                   (c.prompt.empty() ? std::string() : "<div class=\"prompt\">" + inline_html(c.prompt) + "</div>") + "</td></tr>\n";
        }
        out += "</table>\n";
    }
    out += "</body>\n</html>\n";
    return out;
}

bool write_text_file(const std::string& path, const std::string& content, std::string* error) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        if (error) *error = "no se pudo crear " + path;
        return false;
    }
    file << content;
    file.flush();
    if (!file) {
        if (error) *error = "error de escritura en " + path;
        return false;
    }
    return true;
}

} // namespace cuedmx::gui
