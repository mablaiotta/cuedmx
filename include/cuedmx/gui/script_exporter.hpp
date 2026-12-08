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

#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/notes.hpp"

// Exportación del libreto (Markdown e HTML imprimible). Sin Dear ImGui: solo depende de core/notes.
namespace cuedmx::gui {

// Un cue tal como lo necesita el libreto: número, nombre y pie técnico de cabina.
struct ExportCue {
    float number = 0.0f;
    std::string name{};
    std::string prompt{};
};

// Libreto en Markdown plano, con las llamadas [cue X] intactas y, si hay pies técnicos, un resumen por cue al final.
[[nodiscard]] std::string script_to_markdown(const core::ShowScript& script, const std::vector<ExportCue>& cues, std::string_view title);
// Página HTML autónoma lista para imprimir o guardar en PDF (CSS @media print embebido, fondo blanco).
[[nodiscard]] std::string script_to_html(const core::ShowScript& script, const std::vector<ExportCue>& cues, std::string_view title);
// PDF teatral (A4 o Letter vertical): texto dramático a la izquierda y columna técnica de 136 pt con un recuadro de color por llamada.
enum class PdfPaper { A4, Letter };
[[nodiscard]] std::string script_to_pdf(const core::ShowScript& script, const std::vector<ExportCue>& cues, std::string_view title,
                                        PdfPaper paper = PdfPaper::A4);
[[nodiscard]] std::string html_escape(std::string_view text);
// Escribe `content` en `path`. Si falla, `error` explica por qué.
bool write_text_file(const std::string& path, const std::string& content, std::string* error = nullptr);
// "12" / "12.5" (sin ceros sobrantes).
[[nodiscard]] std::string format_cue_number(float number);
// Texto del badge de una llamada del libreto: "Cue 2", "Play 3", "Global 5" o "Global Audio 1 \xC2\xB7 Luces 2" (compuesta).
[[nodiscard]] std::string note_badge_label(const core::NoteSegment& segment);

} // namespace cuedmx::gui
