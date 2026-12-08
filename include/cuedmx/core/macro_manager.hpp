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

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/macro_pool.hpp"

namespace cuedmx::core {

// Macros de fábrica : viven en el programa, no en el show. Se disparan con "Macro <id>" (ids a partir de
// kFactoryMacroBase, por encima de los del usuario) y se pueden copiar al pool del show para editarlas.
inline constexpr uint32_t kFactoryMacroBase = 9000;

struct FactoryMacro {
    uint32_t id;
    const char* name;
    const char* text; // comandos separados por ';' o salto de línea
    const char* description;
};

[[nodiscard]] std::span<const FactoryMacro> factory_macros() noexcept;
[[nodiscard]] const FactoryMacro* find_factory_macro(uint32_t id) noexcept;
// Copia una macro de fábrica al pool del usuario con el primer ID libre (0 si no existe o el pool está lleno).
uint32_t install_factory_macro(std::vector<MacroDef>& macros, uint32_t factory_id);

// Línea editable de un macro: un comando y, opcionalmente, una espera antes de seguir con la siguiente.
struct MacroLine {
    std::string command;
    float delay_after = 0.0f; // s; 0: sin espera

    bool operator==(const MacroLine&) const = default;
};

// "Delay <s>" -> segundos. false si la línea no es un Delay válido.
[[nodiscard]] bool parse_delay_line(std::string_view line, float& seconds) noexcept;
// Texto del macro (líneas separadas por ';' o salto de línea) <-> líneas editables. Un "Delay <s>" suelto pasa a ser la
// espera de la línea anterior (se suman); al principio, a una línea vacía.
[[nodiscard]] std::vector<MacroLine> macro_lines_from_text(const std::string& text);
[[nodiscard]] std::string macro_text_from_lines(const std::vector<MacroLine>& lines);
// Líneas de un guion (macro, botón ejecutor o CMD de un cue), conservando Delay y los comandos "Macro".
[[nodiscard]] std::vector<std::string> split_script(const std::string& text);

// Ejecuta guiones con esperas sin bloquear: cada guion avanza con update(); las líneas vencidas salen en orden para que
// quien llama las ejecute. Los guiones concurrentes son independientes. Se usa desde el hilo de 40 Hz.
class MacroRunner {
public:
    static constexpr std::size_t kMaxRuns = 32;
    static constexpr std::size_t kMaxLines = 64;

    // Inicia un guion; sus líneas anteriores al primer Delay salen en el siguiente update(). false si está lleno o vacío.
    bool start(std::vector<std::string> lines);
    bool start_text(const std::string& script) { return start(split_script(script)); }
    // Avanza `dt` s y añade a `due` las líneas (que no son Delay) que ya toca ejecutar.
    void update(float dt, std::vector<std::string>& due);
    void cancel_all() noexcept { runs_.clear(); }
    [[nodiscard]] std::size_t active() const noexcept { return runs_.size(); }

private:
    struct Run {
        std::vector<std::string> lines;
        std::size_t next = 0;
        float wait = 0.0f;
    };
    std::vector<Run> runs_;
};

} // namespace cuedmx::core
