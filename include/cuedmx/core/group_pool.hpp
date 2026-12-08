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

inline constexpr uint32_t kMaxGroupId = 9999;
inline constexpr std::size_t kMaxGroupNameLength = 48;

// Grupo del pool: selección de fixtures con nombre y color identificador (0xRRGGBBAA; 0 = sin color).
struct FixtureGroup {
    uint32_t id = 0;
    std::string name{};
    uint32_t color = 0;
    std::vector<uint32_t> fixtures{}; // en orden de selección

    bool operator==(const FixtureGroup&) const = default;
};

// Pool de grupos ordenado por ID. Funciones libres sobre el vector para guardarlo tal cual en ShowSettings.
[[nodiscard]] inline FixtureGroup* find_group(std::vector<FixtureGroup>& groups, uint32_t id) noexcept {
    const auto it = std::find_if(groups.begin(), groups.end(), [&](const FixtureGroup& g) { return g.id == id; });
    return it == groups.end() ? nullptr : &*it;
}
[[nodiscard]] inline const FixtureGroup* find_group(const std::vector<FixtureGroup>& groups, uint32_t id) noexcept {
    const auto it = std::find_if(groups.begin(), groups.end(), [&](const FixtureGroup& g) { return g.id == id; });
    return it == groups.end() ? nullptr : &*it;
}

// Crea el grupo `id` o, si existe, sustituye sus fixtures (conserva nombre y color salvo que `name` no esté vacío).
// false si el ID no está en 1..kMaxGroupId o `fixtures` está vacío.
inline bool store_group(std::vector<FixtureGroup>& groups, uint32_t id, std::vector<uint32_t> fixtures, std::string name = {}) {
    if (id == 0 || id > kMaxGroupId || fixtures.empty()) return false;
    if (name.size() > kMaxGroupNameLength) name.resize(kMaxGroupNameLength);
    if (FixtureGroup* g = find_group(groups, id)) {
        g->fixtures = std::move(fixtures);
        if (!name.empty()) g->name = std::move(name);
        return true;
    }
    FixtureGroup g{.id = id, .name = name.empty() ? "Grupo " + std::to_string(id) : std::move(name), .fixtures = std::move(fixtures)};
    groups.insert(std::lower_bound(groups.begin(), groups.end(), id, [](const FixtureGroup& a, uint32_t v) { return a.id < v; }), std::move(g));
    return true;
}

inline bool remove_group(std::vector<FixtureGroup>& groups, uint32_t id) {
    return std::erase_if(groups, [&](const FixtureGroup& g) { return g.id == id; }) != 0;
}

inline bool rename_group(std::vector<FixtureGroup>& groups, uint32_t id, std::string name) {
    FixtureGroup* g = find_group(groups, id);
    if (!g || name.empty()) return false;
    if (name.size() > kMaxGroupNameLength) name.resize(kMaxGroupNameLength);
    g->name = std::move(name);
    return true;
}

} // namespace cuedmx::core
