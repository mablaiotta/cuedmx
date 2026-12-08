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

// Almacenamiento USB (pendrives): detección de unidades extraíbles y copia de shows / perfiles de fixture.
// Estructura en el pendrive: <punto de montaje>/CueDMX/{shows,fixtures}/ (solo lectura: también CandilejaDMX/ de pendrives anteriores).
namespace cuedmx::core {

inline constexpr std::string_view kUsbRootDir = "CueDMX";
inline constexpr std::string_view kLegacyUsbRootDir = "CandilejaDMX"; // solo lectura

struct UsbDrive {
    std::string path;  // punto de montaje ("E:\\" en Windows, "/media/usuario/PEN" en Linux)
    std::string label; // etiqueta del volumen
};

// Unidades extraíbles. Windows: D:\ a Z:\ con DRIVE_REMOVABLE. POSIX: subcarpetas de /media/$USER y /run/media/$USER.
[[nodiscard]] std::vector<UsbDrive> scan_usb_drives();
// Cada subcarpeta de las `roots` es un punto de montaje (etiqueta = nombre de la carpeta). Ordenadas por ruta.
[[nodiscard]] std::vector<UsbDrive> scan_mount_roots(const std::vector<std::string>& roots);

[[nodiscard]] std::string usb_shows_dir(const std::string& drive_path);
[[nodiscard]] std::string usb_fixtures_dir(const std::string& drive_path);

// Crea <drive>/CueDMX/shows y /fixtures si faltan. false si `drive_path` no es una carpeta existente o falla la creación.
bool prepare_usb_folders(const std::string& drive_path, std::string* error = nullptr);

// Rutas completas, ordenadas (CueDMX/ y, si existe, la carpeta anterior CandilejaDMX/; a igual nombre manda CueDMX/). Vacío si no hay carpeta. Shows: *.json. Fixtures: *.candileja-fixture.json y *.gdtf.
[[nodiscard]] std::vector<std::string> list_usb_shows(const std::string& drive_path);
[[nodiscard]] std::vector<std::string> list_usb_fixtures(const std::string& drive_path);

// Copias (escritura atómica, sobrescriben). Solo se usa el nombre de archivo de `*_file`; la extensión debe ser la de un
// show / fixture. `dest_out` recibe la ruta del archivo creado.
bool copy_show_to_usb(const std::string& local_file, const std::string& drive_path, std::string* error = nullptr);
bool copy_fixture_to_usb(const std::string& local_file, const std::string& drive_path, std::string* error = nullptr);
bool copy_show_from_usb(const std::string& usb_file, const std::string& local_dir, std::string* dest_out = nullptr,
                        std::string* error = nullptr);
bool copy_fixture_from_usb(const std::string& usb_file, const std::string& local_dir, std::string* dest_out = nullptr,
                           std::string* error = nullptr);

} // namespace cuedmx::core
