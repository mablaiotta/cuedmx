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


#include "cuedmx/core/layout_view.hpp"

#include <algorithm>
#include <utility>

namespace cuedmx::core {

LayoutView make_default_layout() {
    LayoutView v;
    v.id = 1;
    v.name = "General";
    v.auto_place = true;
    return v;
}

LayoutView* find_layout(std::vector<LayoutView>& layouts, uint32_t id) noexcept {
    const auto it = std::find_if(layouts.begin(), layouts.end(), [&](const LayoutView& v) { return v.id == id; });
    return it == layouts.end() ? nullptr : &*it;
}

const LayoutView* find_layout(const std::vector<LayoutView>& layouts, uint32_t id) noexcept {
    const auto it = std::find_if(layouts.begin(), layouts.end(), [&](const LayoutView& v) { return v.id == id; });
    return it == layouts.end() ? nullptr : &*it;
}

uint32_t next_layout_id(const std::vector<LayoutView>& layouts) noexcept {
    uint32_t id = 0;
    for (const auto& v : layouts) id = std::max(id, v.id);
    return id + 1;
}

uint32_t add_layout(std::vector<LayoutView>& layouts, std::string name, std::optional<uint32_t> copy_of) {
    if (layouts.size() >= kMaxLayouts) return 0;
    LayoutView view;
    if (copy_of) {
        const LayoutView* source = find_layout(layouts, *copy_of);
        if (!source) return 0;
        view = *source;
        if (name.empty()) name = source->name + " (copia)";
    }
    view.id = next_layout_id(layouts);
    view.name = name.empty() ? "Layout " + std::to_string(view.id) : std::move(name);
    layouts.push_back(std::move(view));
    return layouts.back().id;
}

bool rename_layout(std::vector<LayoutView>& layouts, uint32_t id, std::string name) {
    LayoutView* view = find_layout(layouts, id);
    const auto first = name.find_first_not_of(" \t");
    if (!view || first == std::string::npos) return false;
    view->name = name.substr(first, name.find_last_not_of(" \t") - first + 1);
    return true;
}

bool remove_layout(std::vector<LayoutView>& layouts, uint32_t id) {
    if (layouts.size() <= 1 || !find_layout(layouts, id)) return false;
    std::erase_if(layouts, [&](const LayoutView& v) { return v.id == id; });
    return true;
}

void normalize_layouts(std::vector<LayoutView>& layouts) {
    if (layouts.size() > kMaxLayouts) layouts.resize(kMaxLayouts);
    if (layouts.empty()) layouts.push_back(make_default_layout());
    // IDs únicos y distintos de 0: el repetido o nulo pasa a un ID libre.
    for (std::size_t i = 0; i < layouts.size(); ++i) {
        const bool duplicate = layouts[i].id == 0 || std::any_of(layouts.begin(), layouts.begin() + static_cast<std::ptrdiff_t>(i),
                                                                  [&](const LayoutView& v) { return v.id == layouts[i].id; });
        if (duplicate) layouts[i].id = next_layout_id(layouts);
        if (layouts[i].name.empty()) layouts[i].name = "Layout " + std::to_string(layouts[i].id);
        layouts[i].zoom = std::clamp(layouts[i].zoom, 0.1f, 10.0f);
    }
}

} // namespace cuedmx::core
