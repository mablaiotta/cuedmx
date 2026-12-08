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

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/gdtf.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/usb_storage.hpp"

namespace cuedmx {
class Engine;
}

namespace cuedmx::gui {

inline constexpr const char* kFixtureLibraryDir = "fixtures";

// Editor de Luminarias (Herramientas): crea/edita FixtureProfile (8/16 bits), lo exporta/importa como
// .candileja-fixture.json e importa .gdtf. El parcheo (ID -> universo/dirección) vive en la ventana de Patch.
class FixtureEditor {
public:
    explicit FixtureEditor(Engine& engine);

    void open() noexcept { open_ = true; }
    [[nodiscard]] bool is_open() const noexcept { return open_; }
    void draw(); // dentro de un frame ImGui

private:
    void new_profile();
    void set_profile(core::FixtureProfile profile);
    void sync_footprint();
    void refresh_library();
    void draw_header();
    void draw_channels();
    void draw_slot_map(const std::vector<std::string>& errors);
    void draw_files();
    void draw_file_browser();
    void draw_gdtf_modes();
    void draw_usb(bool profile_valid);
    void open_browser();
    void refresh_browser();
    void import_file(const std::string& path);
    void set_status(std::string text, bool error);
    [[nodiscard]] std::string default_path() const;

    Engine& engine_;
    bool open_ = false;
    core::FixtureProfile profile_;
    std::vector<bool> fine_auto_; // paralelo a profile_.channels: Fine = Coarse + 1
    bool auto_footprint_ = true;

    std::string path_;
    bool path_manual_ = false; // el usuario editó la ruta: no se sobrescribe con el nombre automático
    std::vector<core::LibraryEntry> library_;
    std::string status_;
    bool status_error_ = false;

    // Pendrives (CueDMX/fixtures/): Exportar a USB / Importar de USB.
    std::vector<core::UsbDrive> usb_drives_;
    int usb_sel_ = 0;
    bool usb_import_ = false;

    std::vector<std::string> warnings_; // avisos de la última importación GDTF

    // Selector de archivos propio (sin diálogos del sistema): carpeta actual y entradas filtradas por extensión.
    struct BrowserEntry {
        std::string name;
        bool directory = false;
    };
    bool open_browser_ = false;
    std::filesystem::path browser_dir_;
    std::string browser_path_;
    std::vector<BrowserEntry> browser_entries_;

    // GDTF con varios modos DMX: el usuario elige cuál cargar.
    bool open_gdtf_modes_ = false;
    std::vector<core::gdtf::Mode> gdtf_modes_;
    std::string gdtf_file_;
};

} // namespace cuedmx::gui
