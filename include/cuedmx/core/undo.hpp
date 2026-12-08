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

#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/programmer.hpp"

namespace cuedmx::core {

class PatchManager;

// Partes del estado que un paso de deshacer debe restaurar (además del programador, siempre incluido).
enum UndoScope : uint8_t {
    kUndoProgrammer = 0,
    kUndoCues = 1 << 0,
    kUndoPresets = 1 << 1,
    kUndoPatchValues = 1 << 2, // valores base del patch (Clear paso 3)
};

// Pila de deshacer (OOPS): cada entrada guarda el estado previo a una acción.
class UndoStack {
public:
    static constexpr std::size_t kMaxDepth = 64;

    // Guarda el estado actual antes de una acción. Si la entrada superior tiene la misma etiqueta y se creó
    // hace menos de `coalesce`, no se añade otra (p. ej. arrastrar un fader genera un único paso).
    // `cuelist` es la que se restaurará al deshacer (puede ser la de cualquier ejecutor).
    void checkpoint(std::string label, uint8_t scope, const Programmer& programmer, Cuelist& cuelist,
                    const PresetManager& presets, const PatchManager& patch,
                    std::chrono::milliseconds coalesce = std::chrono::milliseconds(0));

    // Restaura la última entrada y devuelve su etiqueta; nullopt si la pila está vacía.
    std::optional<std::string> undo(Programmer& programmer, PresetManager& presets, PatchManager& patch);

    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] std::optional<std::string> top_label() const;
    void clear() noexcept { entries_.clear(); }

private:
    struct Entry {
        std::string label;
        std::chrono::steady_clock::time_point time;
        ProgrammerSnapshot programmer;
        std::optional<std::vector<Cue>> cues;
        Cuelist* cues_target = nullptr;
        std::optional<std::map<uint32_t, Preset>> presets;
        // Por atributo lógico (no por índice de canal): sobrevive a un Fixture Swap entre checkpoint y undo.
        std::optional<std::vector<std::pair<uint32_t, std::vector<std::pair<AttributeType, float>>>>> patch_values;
    };
    std::deque<Entry> entries_;
};

} // namespace cuedmx::core
