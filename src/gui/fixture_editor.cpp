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

#include "cuedmx/gui/fixture_editor.hpp"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <system_error>
#include <utility>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/showfile.hpp"
#include "cuedmx/engine.hpp"

namespace cuedmx::gui {

namespace {

constexpr const char* kProfileFilter = "Perfiles de Luminaria (*.cdjf, *.gdtf, *.json;*.candileja-fixture.json)";

// Nombre en minúsculas de un perfil que el importador entiende.
bool browser_accepts(const std::string& lower) {
    return lower.ends_with(".cdjf") || lower.ends_with(".gdtf") || lower.ends_with(".json");
}

// Medida de diseño (px a fuente de 16 px) escalada con la fuente actual.
float em(float px) { return px * ImGui::GetFontSize() / 16.0f; }

constexpr int kAttributeCount = core::kAttributeTypeCount;
const ImVec4 kErrorColor{0.95f, 0.38f, 0.35f, 1.0f};
const ImVec4 kOkColor{0.45f, 0.85f, 0.55f, 1.0f};

std::string sanitize(std::string_view s) {
    std::string out;
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '-' || c == '_') {
            out.push_back(static_cast<char>(std::tolower(u)));
        } else if (c == ' ' && !out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

// Slider 0..100 % sobre un valor normalizado.
bool percent_slider(const char* label, float& value) {
    float pct = value * 100.0f;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::SliderFloat(label, &pct, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) return false;
    value = pct / 100.0f;
    return true;
}

// Entrada de slot DMX en base 1 sobre un offset en base 0.
bool slot_input(const char* label, uint16_t& offset) {
    int slot = offset + 1;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::InputInt(label, &slot, 1, 10)) return false;
    offset = static_cast<uint16_t>(std::clamp(slot, 1, 512) - 1);
    return true;
}

} // namespace

FixtureEditor::FixtureEditor(Engine& engine) : engine_(engine) {
    new_profile();
    refresh_library();
}

void FixtureEditor::new_profile() {
    core::FixtureProfile p{.manufacturer = "Generic", .model = "Nuevo aparato", .footprint = 1, .channels = {}};
    p.channels.push_back({.attribute = core::AttributeType::Dimmer, .offset = 0});
    set_profile(std::move(p));
    path_.clear();
    path_manual_ = false;
}

void FixtureEditor::set_profile(core::FixtureProfile profile) {
    profile_ = std::move(profile);
    fine_auto_.assign(profile_.channels.size(), false);
    for (std::size_t i = 0; i < profile_.channels.size(); ++i) {
        const auto& ch = profile_.channels[i];
        fine_auto_[i] = ch.resolution == core::Resolution::Bit16 && ch.fine_offset == ch.offset + 1;
    }
    auto_footprint_ = profile_.footprint == core::required_footprint(profile_);
}

void FixtureEditor::sync_footprint() {
    for (std::size_t i = 0; i < profile_.channels.size(); ++i) {
        auto& ch = profile_.channels[i];
        if (ch.resolution == core::Resolution::Bit16 && fine_auto_[i]) ch.fine_offset = static_cast<uint16_t>(ch.offset + 1);
    }
    if (auto_footprint_) profile_.footprint = std::max<uint16_t>(core::required_footprint(profile_), 1);
}

void FixtureEditor::refresh_library() { library_ = core::scan_fixture_library(kFixtureLibraryDir); }

std::string FixtureEditor::default_path() const {
    // fixtures/<fabricante>_<aparato>.cdjf (sin fabricante: fixtures/<aparato>.cdjf).
    const std::string manufacturer = sanitize(profile_.manufacturer), model = sanitize(profile_.model);
    std::string stem = manufacturer.empty() || model.empty() ? manufacturer + model : manufacturer + "_" + model;
    if (stem.empty()) stem = "perfil";
    return (std::filesystem::path(kFixtureLibraryDir) / (stem + std::string(core::kFixtureProfileExtension))).string();
}

void FixtureEditor::set_status(std::string text, bool error) {
    status_ = std::move(text);
    status_error_ = error;
}

void FixtureEditor::draw() {
    if (!open_) return;
    ImGui::SetNextWindowSize(ImVec2(1040, 640), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Editor de Luminarias", &open_)) {
        ImGui::End();
        return;
    }
    sync_footprint();
    const auto errors = core::validate_profile(profile_);

    draw_files();
    ImGui::SeparatorText("Aparato");
    draw_header();
    ImGui::SeparatorText("Canales");
    draw_channels();
    sync_footprint();
    draw_slot_map(errors);

    if (!status_.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(status_error_ ? kErrorColor : kOkColor, "%s", status_.c_str());
    }
    if (!warnings_.empty() && ImGui::CollapsingHeader(("Avisos de la importación GDTF (" + std::to_string(warnings_.size()) + ")").c_str())) {
        for (const auto& w : warnings_) ImGui::BulletText("%s", w.c_str());
    }
    ImGui::TextDisabled("Para asignar este perfil a IDs, universos y direcciones: Herramientas > Asignación de Luces (Parcheo).");
    draw_file_browser();
    draw_gdtf_modes();
    ImGui::End();
}

void FixtureEditor::draw_files() {
    if (ImGui::Button("Crear Perfil")) {
        new_profile();
        warnings_.clear();
        set_status("Perfil nuevo", false);
    }
    ImGui::SetItemTooltip("Empieza un perfil vacío con un canal de Dimmer");
    ImGui::SameLine();
    // Editar Perfil: uno de la librería (fixtures/) o el de un fixture ya parcheado (para derivar variantes).
    if (ImGui::Button("Editar Perfil...")) {
        refresh_library();
        ImGui::OpenPopup("edit_profile");
    }
    if (ImGui::BeginPopup("edit_profile")) {
        ImGui::SeparatorText("Librería");
        if (library_.empty()) ImGui::TextDisabled("Sin perfiles en ./%s", kFixtureLibraryDir);
        for (std::size_t i = 0; i < library_.size(); ++i) {
            const auto& entry = library_[i];
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(entry.label.c_str())) {
                set_profile(entry.profile);
                // Un modo de .gdtf no se guarda sobre el .gdtf: "Guardar" propone la ruta por defecto en fixtures/.
                path_ = core::is_fixture_profile_name(entry.path) ? entry.path : std::string();
                path_manual_ = !path_.empty(); // un perfil existente se guarda sobre su propio archivo
                warnings_.clear();
                set_status("Cargado: " + entry.path, false);
            }
            ImGui::SetItemTooltip("%s", entry.path.c_str());
            ImGui::PopID();
        }
        ImGui::SeparatorText("Desde el show (patch)");
        struct Item {
            std::string label;
            std::shared_ptr<const core::FixtureProfile> profile;
        };
        const auto items = engine_.with_state([](Engine::State& s) {
            std::vector<Item> out;
            for (const auto& f : s.patch.fixtures()) {
                if (!f.profile) continue;
                out.push_back({std::to_string(f.id) + " · " + f.name + " (" + f.profile->model + ")", f.profile});
            }
            return out;
        });
        if (items.empty()) ImGui::TextDisabled("El show no tiene luminarias");
        for (const auto& item : items) {
            if (ImGui::Selectable(item.label.c_str())) {
                set_profile(*item.profile);
                path_.clear();
                warnings_.clear();
                set_status("Copiado desde el patch: " + item.profile->model, false);
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Importar...")) open_browser();
    ImGui::SetItemTooltip("Carga un perfil %s de cualquier carpeta (GDTF: canales, 8/16 bits, default y highlight)", kProfileFilter);

    // Ruta automática (fabricante + aparato) mientras el usuario no la edite a mano; un perfil nuevo la reactiva.
    if (path_.empty()) path_manual_ = false;
    if (!path_manual_) path_ = default_path();
    ImGui::SetNextItemWidth(-160);
    if (ImGui::InputText("##path", &path_)) path_manual_ = true;
    ImGui::SameLine();
    const auto errors = core::validate_profile(profile_);
    ImGui::BeginDisabled(!errors.empty());
    if (ImGui::Button("Exportar JSON", ImVec2(-FLT_MIN, 0))) {
        std::error_code ec;
        const auto parent = std::filesystem::path(path_).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent, ec);
        if (!core::is_fixture_profile_name(path_)) path_ += core::kFixtureProfileExtension;
        std::string error;
        if (core::save_profile_to_file(path_, profile_, &error)) {
            set_status("Exportado: " + path_, false);
            refresh_library();
        } else {
            set_status("Error al exportar: " + error, true);
        }
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Guarda el perfil en la librería (por defecto en ./%s/)", kFixtureLibraryDir);
    draw_usb(errors.empty());
}

// Exportar a USB / Importar de USB contra <pendrive>/CueDMX/fixtures/.
void FixtureEditor::draw_usb(bool profile_valid) {
    const auto open_usb = [&](bool import) {
        usb_drives_ = core::scan_usb_drives();
        usb_sel_ = 0;
        usb_import_ = import;
        ImGui::OpenPopup("usb_fixtures");
    };
    ImGui::BeginDisabled(!profile_valid);
    if (ImGui::Button("Exportar a USB")) open_usb(false);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Guarda el perfil en la librería y lo copia a CueDMX/fixtures/ del pendrive");
    ImGui::SameLine();
    if (ImGui::Button("Importar de USB")) open_usb(true);
    ImGui::SetItemTooltip("Copia un perfil (.cdjf, .candileja-fixture.json o .gdtf) del pendrive a ./%s/", kFixtureLibraryDir);

    if (!ImGui::BeginPopup("usb_fixtures")) return;
    ImGui::TextUnformatted(usb_import_ ? "Importar perfil desde USB" : "Exportar perfil a USB");
    if (usb_drives_.empty()) {
        ImGui::TextColored(kErrorColor, "No se detectó ningún pendrive.");
    } else {
        usb_sel_ = std::clamp(usb_sel_, 0, static_cast<int>(usb_drives_.size()) - 1);
        const auto& drive = usb_drives_[static_cast<std::size_t>(usb_sel_)];
        const std::string current = drive.label + " (" + drive.path + ")";
        ImGui::SetNextItemWidth(em(320));
        if (ImGui::BeginCombo("##usb_drive", current.c_str())) {
            for (int i = 0; i < static_cast<int>(usb_drives_.size()); ++i) {
                const auto& d = usb_drives_[static_cast<std::size_t>(i)];
                if (ImGui::Selectable((d.label + " (" + d.path + ")").c_str(), i == usb_sel_)) usb_sel_ = i;
            }
            ImGui::EndCombo();
        }
        if (usb_import_) {
            const auto files = core::list_usb_fixtures(drive.path);
            if (files.empty()) ImGui::TextDisabled("Sin perfiles en %s", core::usb_fixtures_dir(drive.path).c_str());
            for (const auto& file : files) {
                if (!ImGui::Selectable(std::filesystem::path(file).filename().string().c_str())) continue;
                std::string dest, error;
                if (!core::copy_fixture_from_usb(file, kFixtureLibraryDir, &dest, &error)) {
                    set_status("Error al importar de USB: " + error, true);
                } else if (core::is_fixture_profile_name(dest)) {
                    core::FixtureProfile loaded;
                    if (core::load_profile_from_file(dest, loaded, &error)) {
                        set_profile(std::move(loaded));
                        path_ = dest;
                        path_manual_ = true;
                        warnings_.clear();
                        set_status("Importado de USB: " + dest, false);
                    } else {
                        set_status("Copiado, pero el perfil no es válido: " + error, true);
                    }
                    refresh_library();
                } else {
                    refresh_library();
                    set_status("Copiado a " + dest + " (disponible en la librería)", false);
                }
                ImGui::CloseCurrentPopup();
            }
        } else {
            ImGui::TextDisabled("Destino: %s", core::usb_fixtures_dir(drive.path).c_str());
            if (ImGui::Button("Copiar al USB", ImVec2(em(160), 0))) {
                std::error_code ec;
                std::string error;
                if (const auto parent = std::filesystem::path(path_).parent_path(); !parent.empty()) {
                    std::filesystem::create_directories(parent, ec);
                }
                if (!core::is_fixture_profile_name(path_)) path_ += core::kFixtureProfileExtension;
                if (core::save_profile_to_file(path_, profile_, &error) && core::copy_fixture_to_usb(path_, drive.path, &error)) {
                    set_status("Exportado a USB: " + core::usb_fixtures_dir(drive.path), false);
                    refresh_library();
                } else {
                    set_status("Error al exportar a USB: " + error, true);
                }
                ImGui::CloseCurrentPopup();
            }
        }
    }
    if (ImGui::Button("Actualizar unidades")) usb_drives_ = core::scan_usb_drives();
    ImGui::EndPopup();
}

void FixtureEditor::open_browser() {
    std::error_code ec;
    if (browser_dir_.empty()) {
        browser_dir_ = std::filesystem::exists(kFixtureLibraryDir, ec) ? std::filesystem::absolute(kFixtureLibraryDir, ec)
                                                                       : std::filesystem::current_path(ec);
    }
    browser_path_.clear();
    refresh_browser();
    open_browser_ = true;
}

void FixtureEditor::refresh_browser() {
    browser_entries_.clear();
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(browser_dir_, std::filesystem::directory_options::skip_permission_denied, ec)) {
        std::string name = entry.path().filename().string();
        if (name.empty() || name.front() == '.') continue;
        const bool dir = entry.is_directory(ec);
        std::string lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (dir || browser_accepts(lower)) browser_entries_.push_back({std::move(name), dir});
    }
    std::sort(browser_entries_.begin(), browser_entries_.end(), [](const BrowserEntry& a, const BrowserEntry& b) {
        return a.directory != b.directory ? a.directory : a.name < b.name;
    });
}

void FixtureEditor::import_file(const std::string& path) {
    warnings_.clear();
    if (std::filesystem::path(path).extension() == ".gdtf") {
        core::gdtf::Import imported;
        std::string error;
        if (!core::gdtf::import_file(path, imported, &error)) {
            set_status("GDTF no importado: " + error, true);
            return;
        }
        gdtf_file_ = std::filesystem::path(path).filename().string();
        gdtf_modes_ = std::move(imported.modes);
        if (gdtf_modes_.size() == 1) {
            warnings_ = gdtf_modes_.front().warnings;
            set_profile(std::move(gdtf_modes_.front().profile));
            path_.clear();
            set_status("Importado de " + gdtf_file_ + (warnings_.empty() ? "" : " (con avisos)"), false);
            gdtf_modes_.clear();
        } else {
            open_gdtf_modes_ = true; // elegir modo DMX
        }
        return;
    }
    core::FixtureProfile loaded;
    std::string error;
    if (!core::load_profile_from_file(path, loaded, &error)) {
        set_status("JSON no importado: " + error, true);
        return;
    }
    set_profile(std::move(loaded));
    path_.clear(); // se exporta a la librería con el nombre por defecto
    set_status("Importado: " + path, false);
}

void FixtureEditor::draw_file_browser() {
    const char* title = "Seleccionar archivo";
    if (open_browser_) ImGui::OpenPopup(title);
    open_browser_ = false;
    ImGui::SetNextWindowSize(ImVec2(720, 460), ImGuiCond_Appearing);
    {
        const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
        ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(420.0f, work.x * 0.9f), 0.0f), ImVec2(work.x * 0.9f, work.y * 0.9f));
    }
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoSavedSettings)) return;
    ImGui::Text("Archivos: %s", kProfileFilter);
    if (ImGui::Button("Subir")) {
        browser_dir_ = browser_dir_.parent_path();
        refresh_browser();
    }
    ImGui::SameLine();
    if (ImGui::Button("Librería")) {
        std::error_code ec;
        browser_dir_ = std::filesystem::absolute(kFixtureLibraryDir, ec);
        refresh_browser();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", browser_dir_.string().c_str());
    std::string open_path;
    const float footer = ImGui::GetFrameHeightWithSpacing() * 2.0f;
    if (ImGui::BeginChild("entries", ImVec2(0, -footer), ImGuiChildFlags_Borders)) {
        if (browser_entries_.empty()) ImGui::TextDisabled("(sin perfiles en esta carpeta)");
        for (const auto& e : browser_entries_) {
            const std::string label = (e.directory ? "[carpeta] " : "") + e.name;
            const std::string full = (browser_dir_ / e.name).string();
            if (ImGui::Selectable(label.c_str(), browser_path_ == full, ImGuiSelectableFlags_AllowDoubleClick)) {
                browser_path_ = full;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    if (e.directory) {
                        browser_dir_ /= e.name;
                        browser_path_.clear();
                        refresh_browser();
                        break;
                    }
                    open_path = full;
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::SetNextItemWidth(-260);
    const bool enter = ImGui::InputTextWithHint("##browser_path", "ruta del archivo", &browser_path_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    std::error_code ec;
    const bool is_file = !browser_path_.empty() && std::filesystem::is_regular_file(browser_path_, ec);
    ImGui::BeginDisabled(!is_file);
    if ((ImGui::Button("Abrir", ImVec2(em(120), 0)) || enter) && is_file) open_path = browser_path_;
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancelar", ImVec2(em(120), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    if (!open_path.empty()) {
        ImGui::CloseCurrentPopup();
        import_file(open_path);
    }
    ImGui::EndPopup();
}

void FixtureEditor::draw_gdtf_modes() {
    const char* title = "Modo DMX del GDTF";
    if (open_gdtf_modes_) ImGui::OpenPopup(title);
    open_gdtf_modes_ = false;
    {
        const ImVec2 work = ImGui::GetMainViewport()->WorkSize;
        ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(420.0f, work.x * 0.9f), 0.0f), ImVec2(work.x * 0.9f, work.y * 0.9f));
    }
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::Text("%s tiene %zu modos DMX. Elige cuál importar:", gdtf_file_.c_str(), gdtf_modes_.size());
    for (std::size_t i = 0; i < gdtf_modes_.size(); ++i) {
        auto& m = gdtf_modes_[i];
        char label[256];
        std::snprintf(label, sizeof(label), "%s · %u canales%s##mode%zu", m.name.c_str(), m.profile.footprint,
                      m.warnings.empty() ? "" : " · con avisos", i);
        if (ImGui::Button(label, ImVec2(em(460), 0))) {
            warnings_ = m.warnings;
            set_profile(std::move(m.profile));
            path_.clear();
            set_status("Importado de " + gdtf_file_ + " (modo " + m.name + ")", false);
            gdtf_modes_.clear();
            ImGui::CloseCurrentPopup();
            break;
        }
    }
    if (ImGui::Button("Cancelar", ImVec2(em(460), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        gdtf_modes_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void FixtureEditor::draw_header() {
    const float half = ImGui::GetContentRegionAvail().x * 0.5f - 8.0f;
    ImGui::SetNextItemWidth(half);
    ImGui::InputText("Fabricante", &profile_.manufacturer);
    ImGui::SetItemTooltip("Marca del aparato. Solo se muestra como dato secundario; no da nombre a las luminarias.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(half - 60.0f);
    ImGui::InputText("Modelo", &profile_.model);
    ImGui::SetItemTooltip("Nombre del aparato (\"Dimmer\", \"Sharpy\"): es la base del nombre al parchear (\"Dimmer 1\", \"Dimmer 2\"...).");

    int footprint = profile_.footprint;
    ImGui::BeginDisabled(auto_footprint_);
    ImGui::SetNextItemWidth(140);
    if (ImGui::InputInt("Huella (canales)", &footprint, 1, 4)) profile_.footprint = static_cast<uint16_t>(std::clamp(footprint, 1, 512));
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Checkbox("Automática", &auto_footprint_);
    ImGui::SameLine();
    if (ImGui::Button("Auto-asignar slots")) {
        core::auto_assign_offsets(profile_);
        std::fill(fine_auto_.begin(), fine_auto_.end(), true);
        set_status("Slots reasignados en orden", false);
    }
    ImGui::SetItemTooltip("Numera los canales en orden; los de 16 bits ocupan Coarse y Fine contiguos.");
}

void FixtureEditor::draw_channels() {
    // Estirada al ancho del panel; si no entra, scroll horizontal (alto justo de las filas) en lugar de recortar.
    const ImGuiStyle& style = ImGui::GetStyle();
    const float min_w = em(24 + 110) + em(110) * 6.0f + style.CellPadding.x * 16.0f;
    const bool fit = min_w <= ImGui::GetContentRegionAvail().x;
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable |
                                  ImGuiTableFlags_SizingStretchProp | (fit ? ImGuiTableFlags_None : ImGuiTableFlags_ScrollX);
    const float rows_h = static_cast<float>(profile_.channels.size() + 1) * (ImGui::GetFrameHeight() + style.CellPadding.y * 2.0f) +
                         style.ScrollbarSize;
    std::size_t remove = profile_.channels.size();
    std::size_t move_up = profile_.channels.size();
    if (ImGui::BeginTable("channels", 10, flags, ImVec2(0, fit ? 0.0f : rows_h), fit ? 0.0f : min_w)) {
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, em(24));
        ImGui::TableSetupColumn("Atributo", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Etiqueta", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Inst.", ImGuiTableColumnFlags_WidthFixed, em(64));
        ImGui::TableSetupColumn("Resolución", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Coarse", ImGuiTableColumnFlags_WidthStretch, 0.9f);
        ImGui::TableSetupColumn("Fine", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableSetupColumn("Default", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Highlight", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, em(110));
        ImGui::TableHeadersRow();

        for (std::size_t i = 0; i < profile_.channels.size(); ++i) {
            auto& ch = profile_.channels[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%zu", i + 1);

            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            const auto attr_text = [](core::AttributeType type) {
                return std::string(core::attribute_label(type)) + " (" + std::string(core::attribute_name(type)) + ")";
            };
            if (ImGui::BeginCombo("##attr", attr_text(ch.attribute).c_str(), ImGuiComboFlags_HeightLarge)) {
                // Agrupados por familia (Dimmer, Position, Gobo, Color, Beam, Control).
                for (int fam = 0; fam < core::kAttributeFamilyCount; ++fam) {
                    const auto family = static_cast<core::AttributeFamily>(fam);
                    ImGui::SeparatorText(std::string(core::attribute_family_label(family)).c_str());
                    for (int a = 0; a < kAttributeCount; ++a) {
                        const auto type = static_cast<core::AttributeType>(a);
                        if (core::attribute_group(type) != family) continue;
                        if (ImGui::Selectable(attr_text(type).c_str(), type == ch.attribute)) {
                            ch.attribute = type;
                            if (type == core::AttributeType::Dummy) ch.highlight_value = ch.default_value;
                        }
                    }
                }
                ImGui::EndCombo();
            }
            if (ch.attribute == core::AttributeType::Dummy) {
                ImGui::SetItemTooltip("Dummy: reserva el canal DMX con su valor Default fijo; no lo cambian el programador, "
                                      "los cues, el Grand Master ni Clear");
            }

            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##name", core::attribute_label(ch.attribute).data(), &ch.name);
            ImGui::SetItemTooltip("Nombre del canal en los faders (p. ej. \"Reset / Lámpara\"); vacío: el del atributo");

            // Instancia: 0 = Master (atributos globales); 1..N = celda / píxel. Se direcciona como "Fixture 1.3".
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            int instance = ch.instance;
            if (ImGui::InputInt("##inst", &instance, 0, 0)) ch.instance = static_cast<uint16_t>(std::clamp(instance, 0, core::kMaxInstances));
            ImGui::SetItemTooltip("0 = Master (global del aparato). 1, 2, 3... = celda / píxel: se selecciona como \"Fixture 1.1 Thru 1.6\".\n"
                                  "Los canales de una misma celda comparten número.");

            ImGui::TableNextColumn();
            int res = ch.resolution == core::Resolution::Bit16 ? 1 : 0;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##res", &res, "8 bits\0" "16 bits\0")) {
                ch.resolution = res ? core::Resolution::Bit16 : core::Resolution::Bit8;
                fine_auto_[i] = res == 1;
                if (res) ch.fine_offset = static_cast<uint16_t>(ch.offset + 1);
            }

            ImGui::TableNextColumn();
            slot_input("##coarse", ch.offset);

            ImGui::TableNextColumn();
            if (ch.resolution == core::Resolution::Bit16) {
                bool automatic = fine_auto_[i];
                if (ImGui::Checkbox("##fine_auto", &automatic)) fine_auto_[i] = automatic;
                ImGui::SetItemTooltip("Automático: Fine = Coarse + 1");
                ImGui::SameLine();
                ImGui::BeginDisabled(fine_auto_[i]);
                slot_input("##fine", ch.fine_offset);
                ImGui::EndDisabled();
            } else {
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("-");
            }

            ImGui::TableNextColumn();
            percent_slider("##default", ch.default_value);
            ImGui::TableNextColumn();
            percent_slider("##highlight", ch.highlight_value);

            ImGui::TableNextColumn();
            ImGui::BeginDisabled(i == 0);
            if (ImGui::ArrowButton("##up", ImGuiDir_Up)) move_up = i;
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Quitar")) remove = i;
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (move_up < profile_.channels.size()) {
        std::swap(profile_.channels[move_up], profile_.channels[move_up - 1]);
        const bool tmp = fine_auto_[move_up];
        fine_auto_[move_up] = fine_auto_[move_up - 1];
        fine_auto_[move_up - 1] = tmp;
    }
    if (remove < profile_.channels.size()) {
        profile_.channels.erase(profile_.channels.begin() + static_cast<std::ptrdiff_t>(remove));
        fine_auto_.erase(fine_auto_.begin() + static_cast<std::ptrdiff_t>(remove));
    }
    if (ImGui::Button("+ Agregar canal")) {
        // Siguiente slot libre al final de la huella.
        profile_.channels.push_back({.attribute = core::AttributeType::Dimmer, .offset = core::required_footprint(profile_)});
        fine_auto_.push_back(false);
    }
}

void FixtureEditor::draw_slot_map(const std::vector<std::string>& errors) {
    // Mapa de slots DMX: qué canal ocupa cada uno (C = Coarse, F = Fine).
    if (profile_.footprint > 0 && profile_.footprint <= 512 &&
        ImGui::BeginTable("slots", std::min<int>(profile_.footprint, 16),
                          ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit)) {
        std::vector<std::string> labels(profile_.footprint, "·");
        for (const auto& ch : profile_.channels) {
            const std::string name = ch.name.empty() ? std::string(core::attribute_name(ch.attribute)) : ch.name;
            if (ch.offset < labels.size()) labels[ch.offset] = name + (ch.resolution == core::Resolution::Bit16 ? " C" : "");
            if (ch.resolution == core::Resolution::Bit16 && ch.fine_offset < labels.size()) labels[ch.fine_offset] = name + " F";
        }
        for (std::size_t s = 0; s < labels.size(); ++s) {
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%zu", s + 1);
            ImGui::TextUnformatted(labels[s].c_str());
        }
        ImGui::EndTable();
    }
    for (const auto& e : errors) ImGui::TextColored(kErrorColor, "• %s", e.c_str());
}

} // namespace cuedmx::gui
