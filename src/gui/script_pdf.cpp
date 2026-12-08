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
#include <cstdio>
#include <string>

#include "cuedmx/gui/script_exporter.hpp"

// PDF teatral: generador mínimo propio (PDF 1.4, Helvetica estándar, sin dependencias). Columna izquierda con el texto
// dramático y columna técnica derecha de 136 pt con un recuadro vectorial por llamada.
namespace cuedmx::gui {
namespace {

constexpr float kMargin = 40.0f;
constexpr float kTechWidth = 136.0f;
constexpr float kColumnGap = 14.0f;
constexpr float kCueGap = 6.0f;
constexpr float kBoxRow = 15.0f;

struct Rgb {
    float r, g, b;
};
constexpr Rgb kAmber{0.898f, 0.663f, 0.235f};   // #e5a93c
constexpr Rgb kEmerald{0.063f, 0.725f, 0.506f}; // #10b981
constexpr Rgb kViolet{0.545f, 0.361f, 0.965f};  // #8b5cf6
constexpr Rgb kCyan{0.024f, 0.714f, 0.831f};    // #06b6d4

Rgb accent_of(core::NoteMarker kind) {
    switch (kind) {
    case core::NoteMarker::Play: return kEmerald;
    case core::NoteMarker::Video: return kViolet;
    case core::NoteMarker::All: return kCyan;
    default: return kAmber;
    }
}
Rgb tint(Rgb c, float a) { return {1.0f - (1.0f - c.r) * a, 1.0f - (1.0f - c.g) * a, 1.0f - (1.0f - c.b) * a}; } // 15 % sobre blanco
Rgb darken(Rgb c) { return {c.r * 0.55f, c.g * 0.55f, c.b * 0.55f}; } // legible sobre blanco

// Anchos Helvetica (AFM) de ASCII 32..126, en milésimas de em. Las letras acentuadas miden como su base.
constexpr std::array<int, 95> kWidths = {
    278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556,
    1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556,
    333, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584};

// UTF-8 -> WinAnsi (cp1252). Lo que no existe se sustituye por '?'.
std::string to_winansi(std::string_view in) {
    std::string out;
    for (std::size_t i = 0; i < in.size();) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        uint32_t cp = c;
        std::size_t len = 1;
        if (c >= 0xF0) cp = c & 0x07, len = 4;
        else if (c >= 0xE0) cp = c & 0x0F, len = 3;
        else if (c >= 0xC0) cp = c & 0x1F, len = 2;
        for (std::size_t k = 1; k < len && i + k < in.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(in[i + k]) & 0x3F);
        i += len;
        char byte = '?';
        if (cp == '\t') byte = ' ';
        else if (cp >= 32 && cp < 127) byte = static_cast<char>(cp);
        else if (cp >= 0xA0 && cp <= 0xFF) byte = static_cast<char>(cp);
        else if (cp == 0x2014) byte = static_cast<char>(0x97);
        else if (cp == 0x2013) byte = static_cast<char>(0x96);
        else if (cp == 0x2018) byte = static_cast<char>(0x91);
        else if (cp == 0x2019) byte = static_cast<char>(0x92);
        else if (cp == 0x201C) byte = static_cast<char>(0x93);
        else if (cp == 0x201D) byte = static_cast<char>(0x94);
        else if (cp == 0x2026) byte = static_cast<char>(0x85);
        else if (cp == 0x2022) byte = static_cast<char>(0x95);
        else if (cp == 0x20AC) byte = static_cast<char>(0x80);
        out.push_back(byte);
    }
    return out;
}

float text_width(const std::string& winansi, float size, bool bold) {
    float w = 0.0f;
    for (const unsigned char c : winansi) {
        const int v = c >= 32 && c < 127 ? kWidths[c - 32] : 556;
        w += static_cast<float>(v);
    }
    return w * size / 1000.0f * (bold ? 1.07f : 1.0f);
}

std::string pdf_escape(const std::string& winansi) {
    std::string out;
    for (const unsigned char c : winansi) {
        if (c == '(' || c == ')' || c == '\\') {
            out += '\\';
            out += static_cast<char>(c);
        } else if (c < 32 || c >= 127) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\%03o", c);
            out += buf;
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

std::string num3(float v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3f", static_cast<double>(v));
    return buf;
}

std::string num(float v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(v));
    return buf;
}

class Document {
public:
    Document(float w, float h, std::string title) : w_(w), h_(h), title_(std::move(title)) { new_page(); }

    [[nodiscard]] float width() const { return w_; }
    [[nodiscard]] float height() const { return h_; }
    [[nodiscard]] std::size_t pages() const { return pages_.size(); }

    void new_page() {
        finish_footer();
        pages_.emplace_back();
        footer_pending_ = true;
    }
    void color(Rgb c, bool stroke = false) {
        page() += num3(c.r) + " " + num3(c.g) + " " + num3(c.b) + (stroke ? " RG\n" : " rg\n");
    }
    // y medido desde arriba (línea base del texto).
    void text(float x, float y, const std::string& winansi, float size, bool bold, Rgb c) {
        color(c);
        page() += "BT /" + std::string(bold ? "F2" : "F1") + " " + num(size) + " Tf " + num(x) + " " + num(h_ - y) + " Td (" + pdf_escape(winansi) + ") Tj ET\n";
    }
    void box(float x, float y_top, float w, float h, Rgb fill, Rgb stroke) {
        color(fill);
        color(stroke, true);
        page() += "1 w " + num(x) + " " + num(h_ - y_top - h) + " " + num(w) + " " + num(h) + " re B\n";
    }
    void line(float x0, float y0, float x1, float y1, Rgb c) {
        color(c, true);
        page() += "0.5 w " + num(x0) + " " + num(h_ - y0) + " m " + num(x1) + " " + num(h_ - y1) + " l S\n";
    }

    [[nodiscard]] std::string finish() {
        finish_footer();
        std::vector<std::string> objects; // 1-based: 1 catálogo, 2 páginas, 3-4 fuentes, luego (página, contenido)
        objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
        std::string kids;
        for (std::size_t i = 0; i < pages_.size(); ++i) kids += std::to_string(5 + i * 2) + " 0 R ";
        objects.push_back("<< /Type /Pages /Count " + std::to_string(pages_.size()) + " /Kids [" + kids + "] >>");
        objects.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
        objects.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
        for (std::size_t i = 0; i < pages_.size(); ++i) {
            objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + num(w_) + " " + num(h_) +
                              "] /Resources << /Font << /F1 3 0 R /F2 4 0 R >> >> /Contents " + std::to_string(6 + i * 2) + " 0 R >>");
            objects.push_back("<< /Length " + std::to_string(pages_[i].size()) + " >>\nstream\n" + pages_[i] + "endstream");
        }
        std::string out = "%PDF-1.4\n";
        std::vector<std::size_t> offsets;
        for (std::size_t i = 0; i < objects.size(); ++i) {
            offsets.push_back(out.size());
            out += std::to_string(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }
        const std::size_t xref = out.size();
        out += "xref\n0 " + std::to_string(objects.size() + 1) + "\n0000000000 65535 f \n";
        for (const std::size_t off : offsets) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%010zu 00000 n \n", off);
            out += buf;
        }
        out += "trailer\n<< /Size " + std::to_string(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
        return out;
    }

private:
    std::string& page() { return pages_.back(); }
    void finish_footer() {
        if (!footer_pending_) return;
        footer_pending_ = false;
        const std::string label = to_winansi(title_) + "  -  p\xE1g. " + std::to_string(pages_.size());
        text(kMargin, h_ - 24.0f, label, 8.0f, false, {0.45f, 0.45f, 0.45f});
    }

    float w_, h_;
    std::string title_;
    std::vector<std::string> pages_;
    bool footer_pending_ = false;
};

// Parte el texto en líneas que caben en `width`.
std::vector<std::string> wrap(const std::string& text, float width, float size, bool bold) {
    std::vector<std::string> lines;
    std::string current;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find(' ', pos);
        end = end == std::string::npos ? text.size() : end + 1;
        const std::string word = text.substr(pos, end - pos);
        pos = end;
        if (!current.empty() && text_width(current + word, size, bold) > width) {
            lines.push_back(current);
            current.clear();
        }
        current += word;
    }
    if (!current.empty()) lines.push_back(current);
    return lines;
}

void strip_emphasis(std::string& s) { // **negrita** y *cursiva* se pierden en PDF plano
    for (std::size_t p; (p = s.find('*')) != std::string::npos;) s.erase(p, 1);
}

} // namespace

std::string script_to_pdf(const core::ShowScript& script, const std::vector<ExportCue>& cues_in, std::string_view title, PdfPaper paper) {
    const float page_w = paper == PdfPaper::Letter ? 612.0f : 595.0f;
    const float page_h = paper == PdfPaper::Letter ? 792.0f : 842.0f;
    const std::string doc_title = title.empty() ? "Libreto" : std::string(title);
    Document doc(page_w, page_h, doc_title);

    const float top = kMargin + 8.0f, bottom = page_h - kMargin - 12.0f;
    const float tech_x = page_w - kMargin - kTechWidth;
    const float left_w = tech_x - kColumnGap - kMargin;
    float y = top;       // cursor de la columna izquierda
    float tech_y = top;  // siguiente hueco libre de la columna técnica
    const Rgb ink{0.08f, 0.08f, 0.09f};

    const auto ensure = [&](float needed) {
        if (y + needed > bottom) {
            doc.new_page();
            y = top;
            tech_y = top;
        }
    };

    // Título.
    doc.text(kMargin, y + 16.0f, to_winansi(doc_title), 20.0f, true, ink);
    y += 30.0f;
    doc.line(kMargin, y - 6.0f, page_w - kMargin, y - 6.0f, {0.6f, 0.6f, 0.6f});
    y += 8.0f;
    tech_y = y;

    // Recuadros técnicos de una línea, apilados con CUE_GAP de separación.
    const auto place_calls = [&](const std::vector<core::NoteSegment>& segs, float line_y) {
        for (const auto& g : segs) {
            if (!g.cue) continue;
            std::vector<std::string> rows;
            if (g.kind == core::NoteMarker::All && !g.calls.empty()) {
                if (g.fallback_id) rows.push_back("Global " + format_cue_number(*g.fallback_id));
                for (const auto& c : g.calls) {
                    rows.push_back(std::string(c.kind == core::NoteMarker::Dmx ? "Luces" : c.kind == core::NoteMarker::Play ? "Audio" : core::marker_label(c.kind)) + " " +
                                   format_cue_number(c.number));
                }
            } else {
                rows.push_back(note_badge_label(g));
            }
            const float h = kBoxRow * static_cast<float>(rows.size());
            float box_y = std::max(line_y - 11.0f, tech_y);
            if (box_y + h > bottom) {
                doc.new_page();
                y = top;
                box_y = top;
            }
            const Rgb accent = accent_of(g.kind);
            doc.box(tech_x, box_y, kTechWidth, h, tint(accent, 0.15f), accent);
            for (std::size_t r = 0; r < rows.size(); ++r) {
                doc.text(tech_x + 6.0f, box_y + kBoxRow * static_cast<float>(r) + 10.5f, to_winansi(rows[r]), 9.0f, true, darken(accent));
            }
            tech_y = box_y + h + kCueGap;
        }
    };

    const std::string& text = script.script_text;
    std::size_t pos = 0;
    while (!text.empty() && pos <= text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();

        float size = 11.0f;
        bool bold = false, bullet = false;
        if (line.rfind("### ", 0) == 0) line.erase(0, 4), size = 12.0f, bold = true;
        else if (line.rfind("## ", 0) == 0) line.erase(0, 3), size = 14.0f, bold = true;
        else if (line.rfind("# ", 0) == 0) line.erase(0, 2), size = 17.0f, bold = true;
        else if (line.rfind("- ", 0) == 0 || line.rfind("* ", 0) == 0) line.erase(0, 2), bullet = true;

        const auto segs = core::parse_cue_links(line);
        std::string plain;
        bool has_call = false;
        for (const auto& g : segs) {
            if (g.cue) has_call = true;
            else plain += g.text;
        }
        strip_emphasis(plain);
        while (!plain.empty() && plain.back() == ' ') plain.pop_back();
        while (!plain.empty() && plain.front() == ' ') plain.erase(0, 1);

        const float lead = size * 1.35f;
        if (line.empty()) {
            y += 10.0f; // aire entre bloques dramáticos
        } else {
            const float indent = bullet ? 12.0f : 0.0f;
            const auto wrapped = wrap(to_winansi(plain), left_w - indent, size, bold);
            if (bold) y += 6.0f;
            ensure(lead * static_cast<float>(std::max<std::size_t>(wrapped.size(), 1)));
            const float line_top = y;
            if (bullet && !wrapped.empty()) doc.text(kMargin, y + size, "\x95", size, false, ink);
            for (const auto& w : wrapped) {
                doc.text(kMargin + indent, y + size, w, size, bold, bold ? Rgb{0.45f, 0.30f, 0.0f} : ink);
                y += lead;
            }
            if (wrapped.empty() && has_call) y += lead;
            y += 3.0f; // interlínea de párrafo
            if (has_call) place_calls(segs, line_top + size);
        }
        if (end == text.size()) break;
    }

    // Notas técnicas por cue (pie de cabina).
    auto cues = cues_in;
    std::sort(cues.begin(), cues.end(), [](const ExportCue& a, const ExportCue& b) { return a.number < b.number; });
    if (std::any_of(cues.begin(), cues.end(), [](const ExportCue& c) { return !c.prompt.empty(); })) {
        y += 14.0f;
        ensure(40.0f);
        doc.text(kMargin, y + 14.0f, "Notas t\xE9" "cnicas por cue", 14.0f, true, ink);
        y += 26.0f;
        for (const auto& c : cues) {
            if (c.prompt.empty()) continue;
            const std::string head = "Cue " + format_cue_number(c.number) + (c.name.empty() ? "" : " " + c.name) + ": " + c.prompt;
            for (const auto& w : wrap(to_winansi(head), left_w + kColumnGap + kTechWidth, 10.0f, false)) {
                ensure(14.0f);
                doc.text(kMargin, y + 10.0f, w, 10.0f, false, ink);
                y += 14.0f;
            }
        }
    }
    return doc.finish();
}

} // namespace cuedmx::gui
