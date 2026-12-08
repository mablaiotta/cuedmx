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

#include <imgui.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "cuedmx/core/notes.hpp"
#include "cuedmx/gui/converter_panel.hpp"
#include "cuedmx/gui/script_exporter.hpp"

// Ventana «CueDMX — Libreto y Notas»: libreto de la obra con llamadas [cue X] / [dmx: X] / [play: X] / [video: X] / [all: X]
// y notas técnicas del cue activo. Archivo maestro compartido .cuescript.md.
namespace cuedmx::gui {

struct CueLineOptions {
    bool wrap = true;                   // false: una sola línea (pie bajo el transporte)
    std::optional<float> highlight{};   // badge del cue indicado, con relleno más intenso
};

// Dibuja una línea de texto con las llamadas [cue X] como badges ámbar (#E5A93C) con borde. `jump` recibe el número del cue
// al hacer clic. Devuelve true si la línea tenía llamadas (y se dibujó); si no, no dibuja nada.
bool draw_cue_line(const std::string& line, const ImVec4& text_color, const char* id, const std::function<void(float)>& jump,
                   const CueLineOptions& options = {});

struct ScriptWindowInput {
    core::ShowScript script{};
    std::optional<float> active_cue{}; // cue en reproducción o, si no hay, el armado
    std::string active_name{};
    std::string active_prompt{};
    std::vector<ExportCue> cues{};     // cuelist del ejecutor activo (resumen de exportación)
    std::string title{};
};

struct ScriptWindowActions {
    std::function<void(float)> jump;                       // salta / arma ese cue en la cuelist del ejecutor activo
    std::function<void(const core::ShowScript&)> set_script; // el usuario cambió el libreto, el zoom o el seguidor
    std::function<void(float, const std::string&)> set_prompt; // pie técnico del cue (edición en tiempo real)
    std::function<void(const std::string&, bool)> notify;  // mensaje de estado (texto, éxito)
};

class ScriptWindow {
public:
    void draw(bool& open, const ScriptWindowInput& input, const ScriptWindowActions& actions);

private:
    enum class Tab { Script, CueNotes };
    enum class Pending { None, OpenLink, CreateLink, ExportMarkdown, ExportHtml, ExportPdf };

    Tab tab_ = Tab::Script;
    bool editing_ = false;
    std::string script_buf_, prompt_buf_;
    std::optional<float> last_active_;
    std::optional<float> prompt_cue_;
    FileBrowser browser_;
    Pending pending_ = Pending::None;          // acción del menú que abre el explorador
    Pending browser_purpose_ = Pending::None;  // para qué está abierto el explorador
    bool maximized_ = false;                   // ocupa toda el área de trabajo
    bool restore_pending_ = false;             // al restaurar, vuelve al tamaño y posición previos
    ImVec2 saved_pos_{}, saved_size_{};
    bool pdf_letter_ = false;                  // papel del PDF teatral: A4 (false) o Letter
    bool link_dirty_ = false;                  // texto editado y aún sin guardar en el .cuescript.md enlazado
};

} // namespace cuedmx::gui
