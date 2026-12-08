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


#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "cuedmx/core/showfile.hpp"
#include "cuedmx/core/usb_storage.hpp"

using namespace cuedmx::core;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

void write_file(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

std::string read_file(const fs::path& path) {
    std::ifstream in(path);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

} // namespace

int main() {
    const fs::path base = fs::temp_directory_path() / ("cuedmx_usb_test_" + std::to_string(std::rand()));
    fs::remove_all(base);
    const fs::path media = base / "media", pen = media / "PENDRIVE", local = base / "local";
    fs::create_directories(pen);
    fs::create_directories(media / "OTRO");
    write_file(media / "suelto.txt", "no es una unidad"); // un archivo no es un punto de montaje

    // Detección por raíces de montaje.
    const auto drives = scan_mount_roots({media.string(), (base / "no_existe").string()});
    CHECK(drives.size() == 2 && drives[0].label == "OTRO" && drives[1].label == "PENDRIVE" && drives[1].path == pen.string());
    CHECK(scan_usb_drives().size() < 1000); // no debe fallar en ningún equipo

    // Jerarquía CueDMX/{shows,fixtures}.
    std::string error;
    CHECK(!prepare_usb_folders((base / "ausente").string(), &error) && !error.empty());
    CHECK(prepare_usb_folders(pen.string(), &error));
    CHECK(fs::is_directory(pen / "CueDMX" / "shows") && fs::is_directory(pen / "CueDMX" / "fixtures"));
    CHECK(usb_shows_dir(pen.string()) == (pen / "CueDMX" / "shows").string());
    CHECK(prepare_usb_folders(pen.string())); // idempotente
    CHECK(list_usb_shows(pen.string()).empty() && list_usb_fixtures(pen.string()).empty());

    // Show: local -> USB -> local.
    write_file(local / "gira.candileja.json", "{\"show\":1}");
    CHECK(copy_show_to_usb((local / "gira.candileja.json").string(), pen.string(), &error));
    const auto shows = list_usb_shows(pen.string());
    CHECK(shows.size() == 1 && fs::path(shows[0]).filename() == "gira.candileja.json");
    std::string dest;
    CHECK(copy_show_from_usb(shows[0], (base / "recibidos").string(), &dest, &error));
    CHECK(read_file(dest) == "{\"show\":1}" && !fs::exists(dest + ".tmp"));
    write_file(local / "gira.candileja.json", "{\"show\":2}"); // sobrescribe
    CHECK(copy_show_to_usb((local / "gira.candileja.json").string(), pen.string(), &error));
    CHECK(read_file(shows[0]) == "{\"show\":2}");

    // Fixtures: .candileja-fixture.json y .gdtf; los shows y archivos ajenos no se mezclan.
    write_file(local / "par.candileja-fixture.json", "{}");
    write_file(local / "foco.cdjf", "{}");
    write_file(local / "cabezal.gdtf", "zip");
    write_file(local / "notas.txt", "x");
    CHECK(copy_fixture_to_usb((local / "par.candileja-fixture.json").string(), pen.string(), &error));
    CHECK(copy_fixture_to_usb((local / "cabezal.gdtf").string(), pen.string(), &error));
    CHECK(!copy_fixture_to_usb((local / "notas.txt").string(), pen.string(), &error) && !error.empty());
    CHECK(!copy_show_to_usb((local / "par.candileja-fixture.json").string(), pen.string(), &error)); // un perfil no es un show
    CHECK(copy_fixture_to_usb((local / "foco.cdjf").string(), pen.string(), &error));
    CHECK(!copy_show_to_usb((local / "foco.cdjf").string(), pen.string(), &error));
    CHECK(list_usb_fixtures(pen.string()).size() == 3 && list_usb_shows(pen.string()).size() == 1);
    CHECK(copy_fixture_from_usb(list_usb_fixtures(pen.string())[2], (base / "fixtures_local").string(), &dest, &error));
    CHECK(fs::exists(dest));
    CHECK(!copy_show_from_usb((local / "no_existe.candileja.json").string(), (base / "x").string(), nullptr, &error));

    // Pendrive anterior (CandilejaDMX/): se lee de forma transparente; a igual nombre manda CueDMX/.
    const fs::path old_pen = base / "pen_antiguo";
    fs::create_directories(old_pen / "CandilejaDMX" / "shows");
    fs::create_directories(old_pen / "CueDMX" / "shows");
    for (const char* f : {"CandilejaDMX/shows/viejo.candileja.json", "CandilejaDMX/shows/comun.candileja.json", "CueDMX/shows/comun.candileja.json"}) std::ofstream(old_pen / f) << "{}";
    const auto old_shows = list_usb_shows(old_pen.string());
    CHECK(old_shows.size() == 2);
    CHECK(std::any_of(old_shows.begin(), old_shows.end(), [](const std::string& p) { return p.find("viejo") != std::string::npos; }));
    CHECK(std::any_of(old_shows.begin(), old_shows.end(), [](const std::string& p) { return p.find("CueDMX") != std::string::npos && p.find("comun") != std::string::npos; }));

    fs::remove_all(base);
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_usb_storage: OK");
    return EXIT_SUCCESS;
}
