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

#include "cuedmx/core/undo.hpp"

#include <algorithm>

#include "cuedmx/core/patch_manager.hpp"

namespace cuedmx::core {

void UndoStack::checkpoint(std::string label, uint8_t scope, const Programmer& programmer, Cuelist& cuelist,
                           const PresetManager& presets, const PatchManager& patch, std::chrono::milliseconds coalesce) {
    const auto now = std::chrono::steady_clock::now();
    if (coalesce.count() > 0 && !entries_.empty() && entries_.back().label == label &&
        now - entries_.back().time < coalesce) {
        entries_.back().time = now; // el arrastre continúa: se conserva el estado previo al primer cambio
        return;
    }
    Entry entry{.label = std::move(label), .time = now, .programmer = programmer.snapshot(), .cues = {}, .cues_target = nullptr,
                .presets = {}, .patch_values = {}};
    if (scope & kUndoCues) {
        entry.cues.emplace(cuelist.cues().begin(), cuelist.cues().end());
        entry.cues_target = &cuelist;
    }
    if (scope & kUndoPresets) entry.presets = presets.presets();
    if (scope & kUndoPatchValues) {
        entry.patch_values.emplace();
        for (const auto& f : patch.fixtures()) {
            auto& attrs = entry.patch_values->emplace_back(f.id, std::vector<std::pair<AttributeType, float>>{}).second;
            for (const auto& ch : f.profile->channels) {
                const bool seen = std::any_of(attrs.begin(), attrs.end(), [&](const auto& a) { return a.first == ch.attribute; });
                if (!seen && ch.attribute != AttributeType::Dummy) attrs.emplace_back(ch.attribute, f.get_attribute(ch.attribute));
            }
        }
    }
    entries_.push_back(std::move(entry));
    if (entries_.size() > kMaxDepth) entries_.pop_front();
}

std::optional<std::string> UndoStack::undo(Programmer& programmer, PresetManager& presets, PatchManager& patch) {
    if (entries_.empty()) return std::nullopt;
    Entry entry = std::move(entries_.back());
    entries_.pop_back();
    programmer.restore(entry.programmer);
    if (entry.cues && entry.cues_target) entry.cues_target->restore_cues(std::move(*entry.cues));
    if (entry.presets) presets.restore(std::move(*entry.presets));
    if (entry.patch_values) {
        for (const auto& [id, attrs] : *entry.patch_values) {
            Fixture* f = patch.get_fixture(id);
            if (!f) continue;
            for (const auto& [type, value] : attrs) f->set_attribute(type, value); // sin el atributo: no-op
        }
    }
    return entry.label;
}

std::optional<std::string> UndoStack::top_label() const {
    if (entries_.empty()) return std::nullopt;
    return entries_.back().label;
}

} // namespace cuedmx::core
