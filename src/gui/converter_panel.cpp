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

#include "cuedmx/gui/converter_panel.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdlib>
#include <system_error>

#include "cuedmx/converter/converter.hpp"

namespace cuedmx::gui {
namespace {

namespace fs = std::filesystem;
namespace cv = cuedmx::converter;

std::string lowered(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string base_name(const std::string& path) { return fs::path(path).filename().string(); }

constexpr const char* kInputExts = "cdjf;json;gdtf;xml;qxf;fxt";

} // namespace

// ----------------------------------------------------------------------------- FileBrowser

void FileBrowser::open(std::string title, Mode mode, std::string start_path, std::string extensions) {
    title_ = std::move(title);
    mode_ = mode;
    exts_.clear();
    for (std::size_t pos = 0; pos < extensions.size();) {
        std::size_t end = extensions.find(';', pos);
        if (end == std::string::npos) end = extensions.size();
        if (end > pos) exts_.push_back(lowered(extensions.substr(pos, end - pos)));
        pos = end + 1;
    }
    std::error_code ec;
    fs::path start = start_path;
    if (!start.empty() && fs::is_regular_file(start, ec)) start = start.parent_path();
    if (start.empty() || !fs::is_directory(start, ec)) start = fs::current_path(ec);
    dir_ = fs::absolute(start, ec);
    selected_.clear();
    refresh();
    want_open_ = true;
}

bool FileBrowser::accepts(const std::string& lower_name) const {
    if (exts_.empty()) return true;
    const std::size_t dot = lower_name.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string ext = lower_name.substr(dot + 1);
    return std::find(exts_.begin(), exts_.end(), ext) != exts_.end();
}

void FileBrowser::refresh() {
    entries_.clear();
    error_.clear();
    std::error_code ec;
    fs::directory_iterator it(dir_, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        error_ = "No se puede leer la carpeta: " + ec.message();
        return;
    }
    for (const auto& entry : it) {
        std::string name = entry.path().filename().string();
        if (name.empty() || name.front() == '.') continue;
        const bool dir = entry.is_directory(ec);
        if (dir || (mode_ == Mode::File && accepts(lowered(name)))) entries_.push_back({std::move(name), dir});
    }
    std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) {
        return a.directory != b.directory ? a.directory : lowered(a.name) < lowered(b.name);
    });
}

bool FileBrowser::draw(std::string& result) {
    if (want_open_) ImGui::OpenPopup(title_.c_str());
    want_open_ = false;
    const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(std::min(640.0f, work.x * 0.95f), std::min(440.0f, work.y * 0.95f)), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(title_.c_str(), nullptr, ImGuiWindowFlags_NoSavedSettings)) return false;

    bool confirmed = false;
    if (ImGui::Button("Subir") && dir_.has_parent_path() && dir_.parent_path() != dir_) {
        dir_ = dir_.parent_path();
        selected_.clear();
        refresh();
    }
    ImGui::SameLine();
    if (ImGui::Button("Ra\xC3\xADz") && dir_.has_root_path()) { // "/" o la unidad actual ("C:\\")
        dir_ = dir_.root_path();
        selected_.clear();
        refresh();
    }
    ImGui::SameLine();
    if (const char* home = std::getenv("HOME"); home && ImGui::Button("Inicio")) {
        dir_ = home;
        selected_.clear();
        refresh();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", dir_.string().c_str());
    if (mode_ == Mode::File && !exts_.empty()) {
        std::string shown;
        for (const auto& e : exts_) shown += (shown.empty() ? "." : ", .") + e;
        ImGui::TextDisabled("Se muestran solo: %s", shown.c_str());
    }

    const float footer = ImGui::GetFrameHeightWithSpacing() * 2.0f;
    if (ImGui::BeginChild("##entries", ImVec2(0, -footer), ImGuiChildFlags_Borders)) {
        if (!error_.empty()) ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.40f, 1.0f), "%s", error_.c_str());
        else if (entries_.empty()) ImGui::TextDisabled("(carpeta vacía o sin archivos compatibles)");
        for (const auto& e : entries_) {
            const std::string full = (dir_ / e.name).string();
            const std::string label = (e.directory ? "[carpeta] " : "") + e.name;
            if (ImGui::Selectable(label.c_str(), selected_ == full, ImGuiSelectableFlags_AllowDoubleClick)) {
                selected_ = full;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    if (e.directory) {
                        dir_ /= e.name;
                        selected_.clear();
                        refresh();
                        break;
                    }
                    if (mode_ == Mode::File) confirmed = true;
                }
            }
        }
    }
    ImGui::EndChild();

    ImGui::SetNextItemWidth(-ImGui::GetFontSize() * 18.0f);
    ImGui::InputTextWithHint("##sel", mode_ == Mode::File ? "ruta del archivo" : "ruta de la carpeta (vacío = la carpeta actual)", &selected_);
    ImGui::SameLine();
    std::error_code ec;
    const bool valid = mode_ == Mode::File ? (!selected_.empty() && fs::is_regular_file(selected_, ec))
                                           : (selected_.empty() || fs::is_directory(selected_, ec));
    ImGui::BeginDisabled(!valid);
    if (ImGui::Button(mode_ == Mode::File ? "Abrir" : "Elegir esta carpeta")) confirmed = true;
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool cancel = ImGui::Button("Cancelar") || ImGui::IsKeyPressed(ImGuiKey_Escape);

    if (confirmed && valid) {
        result = mode_ == Mode::Folder && selected_.empty() ? dir_.string() : selected_;
        ImGui::CloseCurrentPopup();
    } else if (cancel) {
        ImGui::CloseCurrentPopup();
        confirmed = false;
    } else {
        confirmed = false;
    }
    ImGui::EndPopup();
    return confirmed;
}

// ----------------------------------------------------------------------------- ConverterPanel

void ConverterPanel::log(std::string line, bool error) {
    log_.push_back({std::move(line), error});
    scroll_down_ = true;
}

void ConverterPanel::convert() {
    log_.clear();
    std::error_code ec;
    const bool is_dir = fs::is_directory(input_, ec);
    if (input_.empty() || !fs::exists(input_, ec)) {
        log("Error: no existe la entrada '" + input_ + "'", true);
        return;
    }
    const auto out = static_cast<cv::Format>(out_format_);
    const std::string dest = dest_.empty() ? "." : dest_;
    log("Convirtiendo " + base_name(input_) + " -> " + cv::format_label(out) + " en " + dest + " ...");

    cv::BatchResult r;
    if (!is_dir && in_format_ >= 0) {
        // Formato de entrada forzado: se lee el archivo con ese lector y se escribe con el de salida.
        cv::Model model;
        std::string error;
        if (!cv::read_library(input_, model, &error, static_cast<cv::Format>(in_format_))) {
            ++r.failed;
            r.messages.push_back(base_name(input_) + ": " + (error.empty() ? "lectura fallida" : error));
        } else if (!cv::write_library(model, out, dest, &r.written, &error)) {
            ++r.failed;
            r.messages.push_back(base_name(input_) + ": no se pudo escribir: " + error);
        } else {
            ++r.converted;
        }
    } else {
        r = cv::convert_path(input_, out, dest);
    }
    for (const auto& w : r.written) log("[OK] " + base_name(w));
    for (const auto& m : r.messages) log("[!] " + m, true);
    log("Convertidos: " + std::to_string(r.converted) + " · Fallidos: " + std::to_string(r.failed) + " · Omitidos: " + std::to_string(r.skipped),
        r.failed > 0);
}

void ConverterPanel::draw() {
    ImGui::TextDisabled("Formatos de entrada: .cdjf, .gdtf, .xml (grandMA2), .qxf (QLC+), .fxt (Freestyler)");
    ImGui::Spacing();
    if (ImGui::RadioButton("Archivo individual", !batch_)) batch_ = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Carpeta por lotes", batch_)) batch_ = true;

    const float browse_w = 190.0f * ImGui::GetFontSize() / 16.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(-browse_w - spacing);
    ImGui::InputTextWithHint("##in", batch_ ? "Carpeta de entrada" : "Archivo de entrada", &input_);
    ImGui::SameLine();
    if (ImGui::Button("Examinar archivo / carpeta...##in", ImVec2(browse_w, 0))) {
        browsing_ = Browse::Input;
        browser_.open(batch_ ? "Carpeta de entrada" : "Archivo de entrada", batch_ ? FileBrowser::Mode::Folder : FileBrowser::Mode::File, input_,
                      kInputExts);
    }

    ImGui::SetNextItemWidth(260.0f * ImGui::GetFontSize() / 16.0f);
    const char* in_label = in_format_ < 0 ? "Automático (por extensión)" : cv::format_label(static_cast<cv::Format>(in_format_));
    if (ImGui::BeginCombo("Formato de entrada", in_label)) {
        if (ImGui::Selectable("Automático (por extensión)", in_format_ < 0)) in_format_ = -1;
        for (int f = 0; f < cv::kFormatCount; ++f) {
            if (ImGui::Selectable(cv::format_label(static_cast<cv::Format>(f)), f == in_format_)) in_format_ = f;
        }
        ImGui::EndCombo();
    }
    ImGui::SetNextItemWidth(260.0f * ImGui::GetFontSize() / 16.0f);
    if (ImGui::BeginCombo("Formato de salida", cv::format_label(static_cast<cv::Format>(out_format_)))) {
        for (int f = 0; f < cv::kFormatCount; ++f) {
            if (ImGui::Selectable(cv::format_label(static_cast<cv::Format>(f)), f == out_format_)) out_format_ = f;
        }
        ImGui::EndCombo();
    }

    ImGui::SetNextItemWidth(-browse_w - spacing);
    ImGui::InputTextWithHint("##dest", "Carpeta de salida (por defecto fixtures/)", &dest_);
    ImGui::SameLine();
    if (ImGui::Button("Examinar destino...##dest", ImVec2(browse_w, 0))) {
        browsing_ = Browse::Dest;
        browser_.open("Carpeta de salida", FileBrowser::Mode::Folder, dest_);
    }

    std::string chosen;
    if (browser_.draw(chosen)) {
        (browsing_ == Browse::Input ? input_ : dest_) = chosen;
        browsing_ = Browse::None;
    }

    ImGui::Spacing();
    ImGui::BeginDisabled(input_.empty());
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.063f, 0.725f, 0.506f, 1.0f)); // esmeralda #10B981
    if (ImGui::Button("CONVERTIR", ImVec2(-FLT_MIN, 44.0f))) convert();
    ImGui::PopStyleColor();
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::SeparatorText("Registro");
    if (ImGui::BeginChild("##log", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
        for (const auto& line : log_) {
            if (line.error) ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.40f, 1.0f), "%s", line.text.c_str());
            else if (line.text.rfind("[OK]", 0) == 0) ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.55f, 1.0f), "%s", line.text.c_str());
            else ImGui::TextUnformatted(line.text.c_str());
        }
        if (scroll_down_) ImGui::SetScrollHereY(1.0f);
        scroll_down_ = false;
    }
    ImGui::EndChild();
}

} // namespace cuedmx::gui
