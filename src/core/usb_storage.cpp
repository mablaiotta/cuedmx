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


#include "cuedmx/core/usb_storage.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include "cuedmx/core/showfile.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace cuedmx::core {

namespace fs = std::filesystem;

namespace {

bool is_show_name(const std::string& name) { return name.ends_with(".json") && !is_fixture_profile_name(name); }
bool is_fixture_name(const std::string& name) { return is_fixture_profile_name(name) || name.ends_with(".gdtf"); }

template <typename Pred>
std::vector<std::string> list_files(const std::string& dir, Pred&& accept) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec) && accept(entry.path().filename().string())) out.push_back(entry.path().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool fail(std::string* error, std::string text) {
    if (error) *error = std::move(text);
    return false;
}

// Copia atómica (temporal + rename) de `src` a `dest_dir/<nombre de src>`; `accept` valida el nombre.
template <typename Pred>
bool copy_checked(const std::string& src, const std::string& dest_dir, Pred&& accept, std::string* dest_out, std::string* error) {
    std::error_code ec;
    const fs::path source(src);
    const std::string name = source.filename().string();
    if (name.empty() || !accept(name)) return fail(error, "tipo de archivo no válido: '" + name + "'");
    if (!fs::is_regular_file(source, ec)) return fail(error, "no existe el archivo '" + src + "'");
    fs::create_directories(dest_dir, ec);
    if (ec) return fail(error, "no se pudo crear '" + dest_dir + "'");
    const fs::path dest = fs::path(dest_dir) / name;
    if (fs::exists(dest, ec) && fs::equivalent(source, dest, ec)) return fail(error, "origen y destino son el mismo archivo");
    const fs::path tmp = dest.string() + ".tmp";
    fs::copy_file(source, tmp, fs::copy_options::overwrite_existing, ec);
    if (ec) return fail(error, "no se pudo copiar a '" + dest.string() + "': " + ec.message());
    fs::rename(tmp, dest, ec);
    if (ec) {
        std::error_code ignore;
        fs::remove(tmp, ignore);
        return fail(error, "no se pudo escribir '" + dest.string() + "': " + ec.message());
    }
    if (dest_out) *dest_out = dest.string();
    return true;
}

} // namespace

std::vector<UsbDrive> scan_mount_roots(const std::vector<std::string>& roots) {
    std::vector<UsbDrive> out;
    for (const auto& root : roots) {
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (!entry.is_directory(ec)) continue;
            out.push_back({entry.path().string(), entry.path().filename().string()});
        }
    }
    std::sort(out.begin(), out.end(), [](const UsbDrive& a, const UsbDrive& b) { return a.path < b.path; });
    return out;
}

std::vector<UsbDrive> scan_usb_drives() {
#ifdef _WIN32
    std::vector<UsbDrive> out;
    for (char letter = 'D'; letter <= 'Z'; ++letter) {
        const std::string root = std::string(1, letter) + ":\\";
        if (GetDriveTypeA(root.c_str()) != DRIVE_REMOVABLE) continue;
        char label[MAX_PATH + 1] = {};
        if (!GetVolumeInformationA(root.c_str(), label, sizeof(label), nullptr, nullptr, nullptr, nullptr, 0)) continue; // sin medio
        out.push_back({root, label[0] ? std::string(label) : "Unidad " + std::string(1, letter) + ":"});
    }
    return out;
#else
    const char* user = std::getenv("USER");
    if (!user || !*user) user = std::getenv("LOGNAME");
    if (!user || !*user) return {};
    return scan_mount_roots({std::string("/media/") + user, std::string("/run/media/") + user});
#endif
}

std::string usb_shows_dir(const std::string& drive_path) {
    return (fs::path(drive_path) / std::string(kUsbRootDir) / "shows").string();
}

std::string usb_fixtures_dir(const std::string& drive_path) {
    return (fs::path(drive_path) / std::string(kUsbRootDir) / "fixtures").string();
}

bool prepare_usb_folders(const std::string& drive_path, std::string* error) {
    std::error_code ec;
    if (drive_path.empty() || !fs::is_directory(drive_path, ec)) return fail(error, "unidad no disponible: '" + drive_path + "'");
    for (const auto& dir : {usb_shows_dir(drive_path), usb_fixtures_dir(drive_path)}) {
        fs::create_directories(dir, ec);
        if (ec || !fs::is_directory(dir)) return fail(error, "no se pudo crear '" + dir + "'");
    }
    return true;
}

namespace {
// Lista la carpeta actual y la heredada (CandilejaDMX/): a igual nombre de archivo manda la actual.
template <typename Pred>
std::vector<std::string> list_with_legacy(const std::string& drive_path, const char* sub, Pred pred) {
    auto out = list_files((fs::path(drive_path) / std::string(kUsbRootDir) / sub).string(), pred);
    for (auto& legacy : list_files((fs::path(drive_path) / std::string(kLegacyUsbRootDir) / sub).string(), pred)) {
        const auto name = fs::path(legacy).filename();
        if (std::none_of(out.begin(), out.end(), [&](const std::string& p) { return fs::path(p).filename() == name; })) out.push_back(std::move(legacy));
    }
    std::sort(out.begin(), out.end());
    return out;
}
} // namespace

std::vector<std::string> list_usb_shows(const std::string& drive_path) { return list_with_legacy(drive_path, "shows", is_show_name); }

std::vector<std::string> list_usb_fixtures(const std::string& drive_path) {
    return list_with_legacy(drive_path, "fixtures", is_fixture_name);
}

bool copy_show_to_usb(const std::string& local_file, const std::string& drive_path, std::string* error) {
    return prepare_usb_folders(drive_path, error) && copy_checked(local_file, usb_shows_dir(drive_path), is_show_name, nullptr, error);
}

bool copy_fixture_to_usb(const std::string& local_file, const std::string& drive_path, std::string* error) {
    return prepare_usb_folders(drive_path, error) &&
           copy_checked(local_file, usb_fixtures_dir(drive_path), is_fixture_name, nullptr, error);
}

bool copy_show_from_usb(const std::string& usb_file, const std::string& local_dir, std::string* dest_out, std::string* error) {
    return copy_checked(usb_file, local_dir, is_show_name, dest_out, error);
}

bool copy_fixture_from_usb(const std::string& usb_file, const std::string& local_dir, std::string* dest_out, std::string* error) {
    return copy_checked(usb_file, local_dir, is_fixture_name, dest_out, error);
}

} // namespace cuedmx::core
