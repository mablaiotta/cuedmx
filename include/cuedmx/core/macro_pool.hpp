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

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace cuedmx::core {

inline constexpr uint32_t kMaxMacroId = 8999; // 9000+: macros de fábrica (macro_manager.hpp)
inline constexpr std::size_t kMaxMacroNameLength = 48;
inline constexpr std::size_t kMaxMacroTextLength = 1024;
inline constexpr std::size_t kMaxMacroCommands = 32; // incluye las líneas Delay

// Macro del pool: secuencia de comandos CLI (separados por ';' o salto de línea) que se encolan en el ciclo de 40 Hz.
struct MacroDef {
    uint32_t id = 0;
    std::string name{};
    uint32_t color = 0;   // 0xRRGGBBAA; 0: sin color
    std::string text{};   // "Group 1; Fixture 1 At 50"

    bool operator==(const MacroDef&) const = default;
};

// Divide el texto en comandos no vacíos (recortados). Ignora los que empiezan por "Macro" para impedir bucles.
[[nodiscard]] inline std::vector<std::string> split_macro_commands(const std::string& text) {
    std::vector<std::string> out;
    std::string current;
    const auto flush = [&] {
        const auto first = current.find_first_not_of(" \t\r");
        if (first != std::string::npos) {
            std::string line = current.substr(first, current.find_last_not_of(" \t\r") - first + 1);
            std::string head;
            for (const char c : line) {
                if (c == ' ') break;
                head.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c));
            }
            if (head != "macro" && out.size() < kMaxMacroCommands) out.push_back(std::move(line));
        }
        current.clear();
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

[[nodiscard]] inline MacroDef* find_macro(std::vector<MacroDef>& macros, uint32_t id) noexcept {
    const auto it = std::find_if(macros.begin(), macros.end(), [&](const MacroDef& m) { return m.id == id; });
    return it == macros.end() ? nullptr : &*it;
}
[[nodiscard]] inline const MacroDef* find_macro(const std::vector<MacroDef>& macros, uint32_t id) noexcept {
    const auto it = std::find_if(macros.begin(), macros.end(), [&](const MacroDef& m) { return m.id == id; });
    return it == macros.end() ? nullptr : &*it;
}

// Crea o sustituye el macro `id` (conserva el color de uno existente). false si el ID, el texto o el nombre no son válidos.
inline bool store_macro(std::vector<MacroDef>& macros, uint32_t id, std::string name, std::string text) {
    if (id == 0 || id > kMaxMacroId || text.size() > kMaxMacroTextLength || split_macro_commands(text).empty()) return false;
    if (name.size() > kMaxMacroNameLength) name.resize(kMaxMacroNameLength);
    if (name.empty()) name = "Macro " + std::to_string(id);
    if (MacroDef* m = find_macro(macros, id)) {
        m->name = std::move(name);
        m->text = std::move(text);
        return true;
    }
    MacroDef m{.id = id, .name = std::move(name), .color = 0, .text = std::move(text)};
    macros.insert(std::lower_bound(macros.begin(), macros.end(), id, [](const MacroDef& a, uint32_t v) { return a.id < v; }), std::move(m));
    return true;
}

inline bool remove_macro(std::vector<MacroDef>& macros, uint32_t id) {
    return std::erase_if(macros, [&](const MacroDef& m) { return m.id == id; }) != 0;
}

} // namespace cuedmx::core
