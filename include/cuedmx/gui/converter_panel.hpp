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

#include <filesystem>
#include <string>
#include <vector>

// Panel del conversor de librerías en Dear ImGui, compartido por cuedmx-gui (ventana) y cuedmx-converter (ventana ligera).
// Incluye un explorador de archivos interno (sin diálogos nativos del SO: funciona igual en Wayland, X11, Windows y macOS).
namespace cuedmx::gui {

// Explorador modal: selecciona un archivo (filtrado por extensiones) o una carpeta.
class FileBrowser {
public:
    enum class Mode { File, Folder };

    void open(std::string title, Mode mode, std::string start_path, std::string extensions = {});
    // Dibujar cada fotograma. Devuelve true una sola vez, al confirmar; la ruta queda en `result`.
    bool draw(std::string& result);

private:
    struct Entry {
        std::string name;
        bool directory = false;
    };
    void refresh();
    [[nodiscard]] bool accepts(const std::string& lower_name) const;

    std::string title_ = "Seleccionar";
    Mode mode_ = Mode::File;
    std::vector<std::string> exts_; // sin punto, en minúsculas; vacío = todos
    std::filesystem::path dir_;
    std::string selected_;
    std::string error_;
    std::vector<Entry> entries_;
    bool want_open_ = false;
};

class ConverterPanel {
public:
    // Contenido completo del conversor dentro de la ventana ImGui actual.
    void draw();

private:
    enum class Browse { None, Input, Dest };
    void convert();
    void log(std::string line, bool error = false);

    bool batch_ = false;      // false: archivo individual, true: carpeta por lotes
    std::string input_;
    std::string dest_ = "fixtures";
    int in_format_ = -1;      // -1 = detección automática por extensión
    int out_format_ = 0;
    FileBrowser browser_;
    Browse browsing_ = Browse::None;
    struct Line {
        std::string text;
        bool error;
    };
    std::vector<Line> log_;
    bool scroll_down_ = false;
};

} // namespace cuedmx::gui
