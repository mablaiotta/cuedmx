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

#include "cuedmx/gui/script_window.hpp"

#include <imgui.h>
#include <imgui_internal.h> // GetActiveID
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace cuedmx::gui {
namespace {

const ImVec4 kAmber(0.898f, 0.663f, 0.235f, 1.0f);   // #E5A93C
const ImVec4 kEmerald(0.063f, 0.725f, 0.506f, 1.0f); // #10B981
const ImVec4 kViolet(0.545f, 0.361f, 0.965f, 1.0f);  // #8B5CF6 (vídeo)
const ImVec4 kCyan(0.024f, 0.714f, 0.831f, 1.0f);    // #06B6D4 (global)

constexpr float kBadgeRounding = 4.0f;
constexpr float kBadgePadX = 6.0f;
constexpr float kBlockGap = 10.0f; // aire entre bloques dramáticos

const ImVec4& marker_accent(core::NoteMarker kind) {
    switch (kind) {
    case core::NoteMarker::Play: return kEmerald;
    case core::NoteMarker::Video: return kViolet;
    case core::NoteMarker::All: return kCyan;
    default: return kAmber;
    }
}

const char* satellite_of(core::NoteMarker kind) {
    return kind == core::NoteMarker::Play ? "CuePlay" : (kind == core::NoteMarker::Video ? "CueVideo" : "CueDMX");
}

const ImVec4 kHeading(0.961f, 0.620f, 0.043f, 1.0f);   // #f59e0b títulos de acto / escena
const ImVec4 kCharacter(0.647f, 0.953f, 0.988f, 1.0f); // #a5f3fc nombres de personaje
const ImVec4 kStage(0.443f, 0.443f, 0.478f, 1.0f);     // #71717a acotaciones
const ImVec4 kDialogue(0.957f, 0.957f, 0.961f, 1.0f);  // #f4f4f5 parlamentos

bool starts_with_word_ci(const std::string& s, const char* word) {
    const std::size_t n = std::char_traits<char>::length(word);
    if (s.size() < n) return false;
    for (std::size_t i = 0; i < n; ++i) {
        if (std::tolower(static_cast<unsigned char>(s[i])) != word[i]) return false;
    }
    return s.size() == n || !std::isalpha(static_cast<unsigned char>(s[n]));
}

// "ANA: texto" -> nombre ("ANA") y resto. El nombre va en mayúsculas, sin corchetes y de hasta 32 caracteres.
bool split_character(const std::string& line, std::string& name, std::string& rest) {
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos || colon == 0 || colon > 32) return false;
    bool letter = false;
    for (std::size_t i = 0; i < colon; ++i) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (std::isupper(c)) letter = true;
        else if (!(c >= 0x80 || std::isdigit(c) || c == ' ' || c == '.' || c == '-')) return false;
    }
    if (!letter) return false;
    name = line.substr(0, colon + 1);
    rest = line.substr(colon + 1);
    while (!rest.empty() && rest.front() == ' ') rest.erase(0, 1);
    return true;
}

bool same_cue(float a, float b) { return std::fabs(a - b) < 1e-4f; }

bool has_cue(const std::vector<core::NoteSegment>& segments, std::optional<float> cue) {
    return cue && std::any_of(segments.begin(), segments.end(), [&](const core::NoteSegment& g) {
        return g.target && same_cue(*g.target, *cue);
    });
}

std::string safe_file_stem(const std::string& title) {
    std::string out;
    for (const unsigned char c : title) out.push_back(std::isalnum(c) || c == '-' || c == '_' ? static_cast<char>(c) : '_');
    return out.empty() ? "libreto" : out;
}

// Maximizar / Restaurar en la barra de título, a la izquierda de la ✕. Icono dibujado con ImDrawList (no depende de la fuente).
bool title_maximize_button(bool maximized) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    const float th = w->TitleBarHeight;
    const ImVec2 size(th - 4.0f, th - 4.0f);
    const ImVec2 pos(w->Pos.x + w->Size.x - th * 2.0f - 4.0f, w->Pos.y + 2.0f);
    const ImVec2 saved = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(w->Pos, ImVec2(w->Pos.x + w->Size.x, w->Pos.y + th), false);
    ImGui::SetCursorScreenPos(pos);
    const bool clicked = ImGui::InvisibleButton("##maximize", size);
    ImDrawList* dl = w->DrawList;
    if (ImGui::IsItemHovered()) dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::GetColorU32(ImGuiCol_ButtonHovered), 4.0f);
    const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
    const float m = size.x * 0.28f, side = size.x - m * 2.0f;
    const ImVec2 a(pos.x + m, pos.y + m);
    if (maximized) {
        const float d = side * 0.28f;
        dl->AddRect(ImVec2(a.x, a.y + d), ImVec2(a.x + side - d, a.y + side), col, 1.0f, 0, 1.5f);
        dl->AddRect(ImVec2(a.x + d, a.y), ImVec2(a.x + side, a.y + side - d), col, 1.0f, 0, 1.5f);
    } else {
        dl->AddRect(a, ImVec2(a.x + side, a.y + side), col, 1.0f, 0, 1.5f);
    }
    ImGui::SetItemTooltip(maximized ? "Restaurar tama\xC3\xB1o" : "Maximizar");
    ImGui::PopClipRect();
    ImGui::SetCursorScreenPos(saved);
    return clicked;
}

} // namespace

bool draw_cue_line(const std::string& line, const ImVec4& text_color, const char* id, const std::function<void(float)>& jump,
                   const CueLineOptions& options) {
    const auto segments = core::parse_cue_links(line);
    if (!std::any_of(segments.begin(), segments.end(), [](const core::NoteSegment& g) { return g.cue.has_value(); })) return false;

    ImGui::PushID(id);
    const float left = ImGui::GetCursorScreenPos().x;
    const float right = left + ImGui::GetContentRegionAvail().x;
    float x = left;
    bool first = true;
    int item = 0;
    const auto place = [&](float width) {
        if (!first && (!options.wrap || x + width <= right)) {
            ImGui::SameLine(0.0f, 0.0f);
        } else if (!first) {
            x = left;
        }
        first = false;
        x += width;
    };
    for (const auto& g : segments) {
        if (g.cue) {
            const bool lighting = g.target.has_value();
            // Título en mayúsculas ("LUCES 1.0", "AUDIO 1.0") y, tras él, el nombre de la memoria en gris claro.
            std::string title;
            if (g.kind == core::NoteMarker::All && !g.calls.empty()) {
                title = note_badge_label(g);
            } else {
                title = g.prefix.empty() ? core::marker_label(g.kind) : g.prefix;
                title += " " + (g.id.empty() ? format_cue_number(*g.cue) : g.id);
            }
            for (char& c : title) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            const float gap = 6.0f;
            const float title_w = ImGui::CalcTextSize(title.c_str()).x;
            std::string desc = g.description;
            const float max_w = std::max(right - left, 160.0f);
            const auto fits = [&](const std::string& d) { return kBadgePadX * 2.0f + title_w + gap + ImGui::CalcTextSize(d.c_str()).x <= max_w; };
            if (!desc.empty() && !fits(desc)) {
                while (!desc.empty() && !fits(desc + "...")) {
                    do desc.pop_back(); while (!desc.empty() && (static_cast<unsigned char>(desc.back()) & 0xC0) == 0x80);
                }
                if (!desc.empty()) desc += "...";
            }
            const float desc_w = desc.empty() ? 0.0f : ImGui::CalcTextSize(desc.c_str()).x + gap;
            const ImVec2 size(title_w + desc_w + kBadgePadX * 2.0f, ImGui::GetTextLineHeight() + 4.0f);
            place(size.x + 4.0f);
            const bool active = lighting && options.highlight && same_cue(*options.highlight, *g.target);
            const ImVec4& accent = marker_accent(g.kind);
            ImGui::PushID(item++);
            ImGui::AlignTextToFramePadding();
            ImGui::InvisibleButton("##badge", size);
            const bool hovered = ImGui::IsItemHovered();
            const bool clicked = ImGui::IsItemClicked() && lighting && jump;
            // Relleno translúcido (15 %) y borde neto de 1 px: sin sombras ni resplandor.
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p0 = ImGui::GetItemRectMin(), p1 = ImGui::GetItemRectMax();
            const float alpha = active ? 0.35f : (hovered && lighting ? 0.25f : 0.15f);
            dl->AddRectFilled(p0, p1, ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, alpha)), kBadgeRounding);
            dl->AddRect(p0, p1, ImGui::GetColorU32(accent), kBadgeRounding, 0, 1.0f);
            dl->AddText(ImVec2(p0.x + kBadgePadX, p0.y + 2.0f), ImGui::GetColorU32(accent), title.c_str());
            if (!desc.empty()) dl->AddText(ImVec2(p0.x + kBadgePadX + title_w + gap, p0.y + 2.0f), ImGui::GetColorU32(ImVec4(0.831f, 0.831f, 0.847f, 1.0f)), desc.c_str()); // #d4d4d8
            if (hovered) {
                if (lighting) {
                    ImGui::SetTooltip("Saltar al Cue %s%s%s", format_cue_number(*g.target).c_str(), g.description.empty() ? "" : " - ", g.description.c_str());
                } else {
                    ImGui::SetTooltip("Llamada informativa: la dispara %s (Suite Cue)", satellite_of(g.kind == core::NoteMarker::All && !g.calls.empty() ? g.calls.front().kind : g.kind));
                }
            }
            ImGui::PopID();
            if (clicked) jump(*g.target);
            ImGui::SameLine(0.0f, 4.0f);
            first = false;
        } else {
            // Palabra a palabra, con su espacio final, para poder partir la línea entre palabras.
            for (std::size_t i = 0; i < g.text.size();) {
                std::size_t end = g.text.find(' ', i);
                end = end == std::string::npos ? g.text.size() : end + 1;
                const std::string word = g.text.substr(i, end - i);
                i = end;
                place(ImGui::CalcTextSize(word.c_str()).x);
                ImGui::AlignTextToFramePadding();
                ImGui::PushID(item++);
                ImGui::TextColored(text_color, "%s", word.c_str());
                ImGui::PopID();
            }
        }
    }
    ImGui::PopID();
    return true;
}

void ScriptWindow::draw(bool& open, const ScriptWindowInput& in, const ScriptWindowActions& act) {
    if (!open) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float unit = ImGui::GetFontSize();
    const ImVec2 default_size(std::min(960.0f, vp->WorkSize.x * 0.95f), std::min(600.0f, vp->WorkSize.y * 0.92f));
    if (maximized_) {
        ImGui::SetNextWindowPos(vp->WorkPos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
    } else if (restore_pending_) {
        restore_pending_ = false;
        const bool have_saved = saved_size_.x > 0.0f && saved_size_.y > 0.0f;
        ImGui::SetNextWindowSize(have_saved ? saved_size_ : default_size, ImGuiCond_Always);
        if (have_saved) ImGui::SetNextWindowPos(saved_pos_, ImGuiCond_Always);
        else ImGui::SetNextWindowPos(vp->GetWorkCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    } else {
        ImGui::SetNextWindowSize(default_size, ImGuiCond_Appearing);
        ImGui::SetNextWindowPos(vp->GetWorkCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    }
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.055f, 0.065f, 0.98f));
    const bool visible = ImGui::Begin("CueDMX \xE2\x80\x94 Libreto y Notas###script_window", &open,
                                      ImGuiWindowFlags_NoSavedSettings | (maximized_ ? ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize : 0));
    ImGui::PopStyleColor();
    if (!visible) {
        ImGui::End();
        return;
    }
    if (title_maximize_button(maximized_)) {
        if (!maximized_) saved_pos_ = ImGui::GetWindowPos(), saved_size_ = ImGui::GetWindowSize(); // posición flotante previa
        maximized_ = !maximized_;
        restore_pending_ = !maximized_;
    }

    core::ShowScript script = in.script;
    bool script_changed = false;
    const ImGuiStyle& style = ImGui::GetStyle();

    // ---- Cabecera: pestañas a la izquierda y controles a continuación (bajan de línea si no caben).
    float used = 0.0f;
    const float avail = ImGui::GetContentRegionAvail().x;
    const auto place = [&](float width) {
        if (used > 0.0f && used + style.ItemSpacing.x + width <= avail) {
            ImGui::SameLine();
            used += style.ItemSpacing.x + width;
        } else {
            used = width;
        }
    };
    const auto button_w = [&](const char* label) { return ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f; };
    const auto toggle = [&](const char* label, bool on, const ImVec4& color) {
        place(button_w(label));
        if (on) {
            ImGui::PushStyleColor(ImGuiCol_Button, color);
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.02f, 0.05f, 0.04f, 1.0f));
        }
        const bool pressed = ImGui::Button(label);
        if (on) ImGui::PopStyleColor(2);
        return pressed;
    };

    if (toggle("Libreto de Obra", tab_ == Tab::Script, kAmber)) tab_ = Tab::Script;
    if (toggle("Notas T\xC3\xA9" "cnicas del Cue Activo", tab_ == Tab::CueNotes, kAmber)) tab_ = Tab::CueNotes;
    if (toggle("Seguidor de Libreto", script.follow_cue, kEmerald)) {
        script.follow_cue = !script.follow_cue;
        script_changed = true;
    }
    ImGui::SetItemTooltip("Resalta y desplaza el libreto hasta la escena del cue en vivo");
    if (tab_ == Tab::Script && toggle("Editar", editing_, kAmber)) editing_ = !editing_;
    ImGui::SetItemTooltip(editing_ ? "Volver al visor formateado" : "Editar el texto del libreto");

    // Menú «Archivo de Guion»: botón con flecha dibujada (la fuente puede no traer ▼).
    {
        const char* label = "Archivo de Guion";
        const float arrow = unit * 0.9f;
        place(button_w(label) + arrow);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        if (ImGui::Button((std::string(label) + "      ##file").c_str(), ImVec2(button_w(label) + arrow, 0))) ImGui::OpenPopup("script_file_menu");
        const ImVec2 p1 = ImGui::GetItemRectMax();
        const float cx = p1.x - style.FramePadding.x - arrow * 0.35f, cy = (p0.y + p1.y) * 0.5f, r = unit * 0.28f;
        ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(cx - r, cy - r * 0.5f), ImVec2(cx + r, cy - r * 0.5f), ImVec2(cx, cy + r * 0.7f),
                                                      ImGui::GetColorU32(ImGuiCol_Text));
        if (ImGui::BeginPopup("script_file_menu")) {
            const bool linked = !script.linked_script_path.empty();
            if (ImGui::MenuItem("Vincular / Abrir archivo .cuescript.md...")) pending_ = Pending::OpenLink;
            if (ImGui::MenuItem("Guardar Libreto")) {
                if (linked) {
                    std::string error;
                    const bool ok = core::write_script_file(script.linked_script_path, script.script_text, &error);
                    if (ok) link_dirty_ = false;
                    if (act.notify) act.notify(ok ? "Libreto guardado en " + script.linked_script_path : "No se pudo guardar el libreto: " + error, ok);
                } else {
                    pending_ = Pending::CreateLink; // sin archivo enlazado: ofrece crear uno
                }
            }
            if (ImGui::MenuItem("Desvincular archivo externo", nullptr, false, linked)) {
                script.linked_script_path.clear();
                link_dirty_ = false;
                script_changed = true;
                if (act.notify) act.notify("Libreto desvinculado: el texto queda embebido en el show", true);
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Exportar como Markdown (.md)...")) pending_ = Pending::ExportMarkdown;
            if (ImGui::MenuItem("Exportar como HTML Teatral (.html)...")) pending_ = Pending::ExportHtml;
            if (ImGui::MenuItem("Exportar como PDF Teatral (.pdf)...")) pending_ = Pending::ExportPdf;
            if (ImGui::BeginMenu("Papel del PDF")) {
                if (ImGui::MenuItem("A4", nullptr, !pdf_letter_)) pdf_letter_ = false;
                if (ImGui::MenuItem("Letter", nullptr, pdf_letter_)) pdf_letter_ = true;
                ImGui::EndMenu();
            }
            ImGui::EndPopup();
        }
    }

    // Zoom de lectura: A - | XX px | A +
    {
        const float px = style.FontSizeBase * script.font_scale;
        char size_text[24];
        std::snprintf(size_text, sizeof size_text, "%d px", static_cast<int>(std::lround(px)));
        place(button_w("A -") + ImGui::CalcTextSize("000 px").x + button_w("A +") + style.ItemSpacing.x * 2.0f);
        if (ImGui::Button("A -") && script.font_scale > core::kMinScriptFontScale + 1e-4f) {
            script.font_scale = core::clamp_font_scale(script.font_scale - core::kScriptFontStep);
            script_changed = true;
        }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(size_text);
        ImGui::SameLine();
        if (ImGui::Button("A +") && script.font_scale < core::kMaxScriptFontScale - 1e-4f) {
            script.font_scale = core::clamp_font_scale(script.font_scale + core::kScriptFontStep);
            script_changed = true;
        }
    }
    ImGui::Separator();

    // Archivo enlazado: ruta y estado de sincronía.
    if (!script.linked_script_path.empty()) {
        ImGui::TextColored(ImVec4(0.55f, 0.58f, 0.62f, 1.0f), "Archivo: %s%s", script.linked_script_path.c_str(), link_dirty_ ? "  (cambios sin guardar)" : "");
    }

    // ---- Explorador interno de archivos / carpetas (abrir, crear o exportar).
    if (pending_ != Pending::None) {
        browser_purpose_ = pending_;
        pending_ = Pending::None;
        const std::string start = browser_purpose_ == Pending::OpenLink && !script.linked_script_path.empty() ? script.linked_script_path : ".";
        if (browser_purpose_ == Pending::OpenLink) browser_.open("Abrir archivo .cuescript.md", FileBrowser::Mode::File, start, "md");
        else if (browser_purpose_ == Pending::CreateLink) browser_.open("Carpeta del nuevo .cuescript.md", FileBrowser::Mode::Folder, start);
        else browser_.open(browser_purpose_ == Pending::ExportPdf ? "Carpeta del PDF teatral" : "Carpeta de exportaci\xC3\xB3n", FileBrowser::Mode::Folder, start);
    }
    if (std::string chosen; browser_.draw(chosen)) {
        std::string error;
        switch (browser_purpose_) {
        case Pending::OpenLink: {
            std::string text;
            if (core::read_script_file(chosen, text, &error)) {
                script.script_text = core::clamp_note(std::move(text), core::kMaxShowNotesLength);
                script.linked_script_path = chosen;
                link_dirty_ = false;
                script_changed = true;
                if (act.notify) act.notify("Libreto enlazado: " + chosen, true);
            } else if (act.notify) {
                act.notify("No se pudo abrir el libreto: " + error, false);
            }
            break;
        }
        case Pending::CreateLink: {
            const std::string path = chosen + "/" + safe_file_stem(in.title) + std::string(core::kLinkedScriptSuffix);
            const bool ok = core::write_script_file(path, script.script_text, &error);
            if (ok) {
                script.linked_script_path = path;
                link_dirty_ = false;
                script_changed = true;
            }
            if (act.notify) act.notify(ok ? "Libreto creado y enlazado: " + path : "No se pudo crear el libreto: " + error, ok);
            break;
        }
        case Pending::ExportMarkdown:
        case Pending::ExportHtml: {
            const bool html = browser_purpose_ == Pending::ExportHtml;
            const std::string path = chosen + "/" + safe_file_stem(in.title) + (html ? ".html" : ".md");
            const std::string content = html ? script_to_html(script, in.cues, in.title) : script_to_markdown(script, in.cues, in.title);
            const bool ok = write_text_file(path, content, &error);
            if (act.notify) act.notify(ok ? "Libreto exportado: " + path : "No se pudo exportar el libreto: " + error, ok);
            break;
        }
        case Pending::ExportPdf: {
            const std::string path = chosen + "/" + safe_file_stem(in.title) + ".pdf";
            const bool ok = write_text_file(path, script_to_pdf(script, in.cues, in.title, pdf_letter_ ? PdfPaper::Letter : PdfPaper::A4), &error);
            if (act.notify) act.notify(ok ? "Libreto exportado: " + path : "No se pudo exportar el PDF: " + error, ok);
            break;
        }
        case Pending::None: break;
        }
    }

    // ---- Cuerpo.
    const float body_h = std::max(ImGui::GetContentRegionAvail().y, unit * 6.0f); // nunca colapsa: si no cabe, la ventana desplaza
    ImGui::PushFont(nullptr, style.FontSizeBase * script.font_scale);
    if (tab_ == Tab::Script) {
        if (editing_) {
            const ImGuiID id = ImGui::GetID("##script_edit");
            if (ImGui::GetActiveID() != id) script_buf_ = script.script_text;
            if (ImGui::InputTextMultiline("##script_edit", &script_buf_, ImVec2(-FLT_MIN, body_h), ImGuiInputTextFlags_AllowTabInput)) {
                script.script_text = core::clamp_note(script_buf_, core::kMaxShowNotesLength);
                script_changed = true;
                if (!script.linked_script_path.empty()) link_dirty_ = true;
            }
        } else {
            ImGui::BeginChild("##script_view", ImVec2(-FLT_MIN, body_h), ImGuiChildFlags_Borders);
            {
            if (script.script_text.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.62f, 1.0f));
                ImGui::TextWrapped("El libreto est\xC3\xA1 vac\xC3\xADo. Pulsa Editar y pega el texto de la obra (admite Markdown: # t\xC3\xADtulo, - vi\xC3\xB1" "eta). "
                                   "Escribe [cue 5] o [cue 12.5] donde entra cada cue: se convierte en un bot\xC3\xB3n ámbar que arma o salta a ese cue.");
                ImGui::PopStyleColor();
            }
            const bool follow = script.follow_cue && in.active_cue.has_value();
            const bool active_changed = in.active_cue != last_active_;
            bool scrolled = false;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            std::size_t pos = 0;
            int index = 0;
            const std::string& text = script.script_text;
            while (!text.empty() && pos <= text.size()) {
                std::size_t end = text.find('\n', pos);
                if (end == std::string::npos) end = text.size();
                std::string line = text.substr(pos, end - pos);
                pos = end + 1;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                const auto segments = core::parse_cue_links(line);
                const bool match = follow && has_cue(segments, in.active_cue);
                if (match) dl->ChannelsSplit(2), dl->ChannelsSetCurrent(1);
                const float y0 = ImGui::GetCursorScreenPos().y;
                std::string body = line;
                float scale = 1.0f;
                bool bullet = false;
                if (line.rfind("## ", 0) == 0) body = line.substr(3), scale = 1.25f;
                else if (line.rfind("# ", 0) == 0) body = line.substr(2), scale = 1.5f;
                else if (line.rfind("- ", 0) == 0 || line.rfind("* ", 0) == 0) body = line.substr(2), bullet = true;
                else if (starts_with_word_ci(line, "acto")) scale = 1.4f;
                else if (starts_with_word_ci(line, "escena")) scale = 1.2f;
                const bool heading = scale != 1.0f;
                std::string character, spoken;
                const bool is_character = !heading && !bullet && split_character(body, character, spoken);
                const bool stage = !heading && !is_character && body.size() >= 2 && body.front() == '(' && body.back() == ')';
                const ImVec4 text_color = stage ? kStage : kDialogue;
                const std::string id = "ln" + std::to_string(index++);
                if (heading && index > 1) ImGui::Dummy(ImVec2(0.0f, 13.0f)); // respiro previo de títulos
                if (is_character) ImGui::Dummy(ImVec2(0.0f, 8.0f));          // inicio de turno de diálogo
                if (heading) ImGui::PushFont(nullptr, ImGui::GetFontSize() * scale);
                if (bullet) ImGui::Bullet();
                const CueLineOptions opts{true, in.active_cue};
                if (body.empty()) {
                    ImGui::Dummy(ImVec2(0.0f, kBlockGap));
                } else if (is_character) {
                    ImGui::TextColored(kCharacter, "%s", character.c_str());
                    if (!spoken.empty()) {
                        ImGui::SameLine(0.0f, 6.0f);
                        if (!draw_cue_line(spoken, kDialogue, id.c_str(), act.jump, opts)) {
                            ImGui::PushStyleColor(ImGuiCol_Text, kDialogue);
                            ImGui::TextWrapped("%s", spoken.c_str());
                            ImGui::PopStyleColor();
                        }
                    }
                } else if (!draw_cue_line(body, heading ? kHeading : text_color, id.c_str(), act.jump, opts)) {
                    ImGui::PushStyleColor(ImGuiCol_Text, heading ? kHeading : text_color);
                    ImGui::TextWrapped("%s", body.c_str());
                    ImGui::PopStyleColor();
                }
                if (heading) ImGui::PopFont();
                if (!body.empty()) ImGui::Dummy(ImVec2(0.0f, 5.0f)); // interlínea cómoda
                if (match) {
                    const float y1 = ImGui::GetCursorScreenPos().y;
                    const ImVec2 wp = ImGui::GetWindowPos();
                    dl->ChannelsSetCurrent(0);
                    dl->AddRectFilled(ImVec2(wp.x, y0 - 1.0f), ImVec2(wp.x + ImGui::GetWindowWidth(), y1 + 1.0f),
                                      ImGui::GetColorU32(ImVec4(kEmerald.x, kEmerald.y, kEmerald.z, 0.20f)), 4.0f);
                    dl->ChannelsMerge();
                    if (active_changed && !scrolled) {
                        ImGui::SetScrollFromPosY(y0 - ImGui::GetWindowPos().y + ImGui::GetScrollY() - ImGui::GetWindowHeight() * 0.3f, 0.0f);
                        scrolled = true;
                    }
                }
                if (end == text.size()) break;
            }
            }
            ImGui::EndChild();
        }
        last_active_ = in.active_cue;
    } else {
        last_active_ = in.active_cue;
        if (!in.active_cue) {
            ImGui::TextColored(ImVec4(0.55f, 0.58f, 0.62f, 1.0f), "No hay un cue en curso ni armado en el ejecutor activo. Pulsa GO para empezar.");
        } else {
            const float number = *in.active_cue;
            ImGui::TextColored(kEmerald, "Cue %s  %s", format_cue_number(number).c_str(), in.active_name.c_str());
            ImGui::TextColored(ImVec4(0.55f, 0.58f, 0.62f, 1.0f), "Nota t\xC3\xA9" "cnica de cabina (se guarda al escribir)");
            const ImGuiID id = ImGui::GetID("##prompt_edit");
            if (ImGui::GetActiveID() != id || !prompt_cue_ || !same_cue(*prompt_cue_, number)) prompt_buf_ = in.active_prompt;
            prompt_cue_ = number;
            const float h = std::max(unit * 4.0f, ImGui::GetContentRegionAvail().y - unit * 2.5f);
            if (ImGui::InputTextMultiline("##prompt_edit", &prompt_buf_, ImVec2(-FLT_MIN, h)) && act.set_prompt) {
                act.set_prompt(number, prompt_buf_);
            }
            const auto links = core::parse_cue_links(in.active_prompt);
            if (std::any_of(links.begin(), links.end(), [](const core::NoteSegment& g) { return g.cue.has_value(); })) {
                ImGui::TextColored(ImVec4(0.55f, 0.58f, 0.62f, 1.0f), "Llamadas:");
                draw_cue_line(in.active_prompt, ImGui::GetStyleColorVec4(ImGuiCol_Text), "prompt_links", act.jump);
            }
        }
    }
    ImGui::PopFont();
    if (script_changed && act.set_script) act.set_script(script);
    ImGui::End();
}

} // namespace cuedmx::gui
