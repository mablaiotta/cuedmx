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

#include "cuedmx/core/number_parse.hpp"
#include "cuedmx/core/macro_manager.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>

namespace cuedmx::core {

namespace {

constexpr std::array<FactoryMacro, 15> kFactory{{
    {9001, "All Off", "Fixture All At Zero", "Intensidad a 0 en todos los fixtures (programador)"},
    {9002, "Stomp Effects", "Fixture All Stomp All; Clear", "Detiene todos los efectos que están corriendo"},
    {9003, "Odd", "Odd", "Se queda con los fixtures impares de la selección"},
    {9004, "Even", "Even", "Se queda con los fixtures pares de la selección"},
    {9005, "Thirds 1/3", "Thirds 1", "Primer tercio de la selección (1, 4, 7...)"},
    {9006, "Thirds 2/3", "Thirds 2", "Segundo tercio de la selección (2, 5, 8...)"},
    {9007, "Thirds 3/3", "Thirds 3", "Tercer tercio de la selección (3, 6, 9...)"},
    {9008, "Clear Active", "Knockout", "Quita lo programado en los fixtures seleccionados y mantiene la selección"},
    {9009, "Knockout", "Knockout; Clear", "Quita lo programado en los fixtures seleccionados y la deselecciona"},
    {9010, "Invert Pan", "Invert Pan", "Pan espejo (v -> 1 - v) en la selección"},
    {9011, "Invert Tilt", "Invert Tilt", "Tilt espejo (v -> 1 - v) en la selección"},
    {9012, "Park", "Park", "Congela la salida DMX actual de los fixtures seleccionados"},
    {9013, "Unpark", "Unpark", "Libera los fixtures seleccionados"},
    {9014, "Unpark All", "Unpark All", "Libera todos los fixtures congelados"},
    {9015, "Clear All", "Clear All", "Borrado total inmediato: selección, programador y patch por defecto"},
}};

std::string trim(std::string_view v) {
    const auto first = v.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return std::string(v.substr(first, v.find_last_not_of(" \t\r") - first + 1));
}

std::string format_seconds(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(v));
    return buf;
}

} // namespace

std::span<const FactoryMacro> factory_macros() noexcept { return kFactory; }

const FactoryMacro* find_factory_macro(uint32_t id) noexcept {
    const auto it = std::find_if(kFactory.begin(), kFactory.end(), [&](const FactoryMacro& m) { return m.id == id; });
    return it == kFactory.end() ? nullptr : &*it;
}

uint32_t install_factory_macro(std::vector<MacroDef>& macros, uint32_t factory_id) {
    const FactoryMacro* factory = find_factory_macro(factory_id);
    if (!factory) return 0;
    uint32_t id = 1;
    while (find_macro(macros, id)) ++id;
    if (id >= kFactoryMacroBase || !store_macro(macros, id, factory->name, factory->text)) return 0;
    return id;
}

bool parse_delay_line(std::string_view line, float& seconds) noexcept {
    const std::string text = trim(line);
    if (text.size() < 6 || (text.compare(0, 5, "Delay") != 0 && text.compare(0, 5, "delay") != 0 && text.compare(0, 5, "DELAY") != 0)) return false;
    if (text[5] != ' ' && text[5] != '\t') return false;
    const std::string arg = trim(std::string_view(text).substr(6));
    float v = 0.0f;
    if (!parse_floating(std::string_view(arg), v) || v < 0.0f) return false;
    seconds = v;
    return true;
}

std::vector<std::string> split_script(const std::string& text) {
    std::vector<std::string> out;
    std::string current;
    const auto flush = [&] {
        std::string line = trim(current);
        current.clear();
        if (!line.empty() && out.size() < MacroRunner::kMaxLines) out.push_back(std::move(line));
    };
    for (const char c : text) {
        if (c == ';' || c == '\n') {
            flush();
        } else {
            current.push_back(c);
        }
    }
    flush();
    return out;
}

std::vector<MacroLine> macro_lines_from_text(const std::string& text) {
    std::vector<MacroLine> out;
    for (const std::string& line : split_script(text)) {
        float seconds = 0.0f;
        if (parse_delay_line(line, seconds)) {
            if (out.empty()) out.push_back({});
            out.back().delay_after += seconds;
        } else {
            out.push_back({line, 0.0f});
        }
    }
    return out;
}

std::string macro_text_from_lines(const std::vector<MacroLine>& lines) {
    std::string out;
    const auto add = [&](const std::string& line) {
        if (!out.empty()) out += '\n';
        out += line;
    };
    for (const MacroLine& l : lines) {
        const std::string command = trim(l.command);
        if (!command.empty()) add(command);
        if (l.delay_after > 0.0f) add("Delay " + format_seconds(l.delay_after));
    }
    return out;
}

bool MacroRunner::start(std::vector<std::string> lines) {
    if (lines.empty() || runs_.size() >= kMaxRuns) return false;
    if (lines.size() > kMaxLines) lines.resize(kMaxLines);
    runs_.push_back({std::move(lines), 0, 0.0f});
    return true;
}

void MacroRunner::update(float dt, std::vector<std::string>& due) {
    for (Run& run : runs_) {
        run.wait -= dt;
        while (run.wait <= 0.0f && run.next < run.lines.size()) {
            const std::string& line = run.lines[run.next++];
            float seconds = 0.0f;
            if (parse_delay_line(line, seconds)) {
                run.wait += seconds; // el sobrante del tick cuenta para la siguiente espera
            } else {
                due.push_back(line);
            }
        }
    }
    std::erase_if(runs_, [](const Run& r) { return r.next >= r.lines.size() && r.wait <= 0.0f; });
}

} // namespace cuedmx::core
