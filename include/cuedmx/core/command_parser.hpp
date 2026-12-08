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
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"
#include "cuedmx/core/fx_engine.hpp"
#include "cuedmx/core/preset.hpp"

namespace cuedmx::core {

class Cuelist;
class ExecutorPool;
class PatchManager;
class UndoStack;
struct ShowSettings;
class PlaybackEngine;
class PresetManager;
class Programmer;

struct SelectionOp {
    bool add = true; // '+' / primer término: añadir; '-': quitar
    bool all = false; // "Fixture All": todos los fixtures del patch
    uint32_t from = 0;
    uint32_t to = 0;
    // Sub-fixtures ("1.1 Thru 1.6"): con instance_from >= 0 la operación afecta solo a las celdas instance_from..instance_to
    // del aparato `from` (0 = Master, "1.0" / "1.Main"). -1: aparato(s) entero(s), Master y celdas.
    int instance_from = -1;
    int instance_to = -1;
};

// Grabar sobre un cue existente. Ask: el cliente decide (la GUI pregunta; la CLI fusiona).
enum class StoreMode : uint8_t { Ask, Merge, Overwrite };

struct Command {
    enum class Kind : uint8_t {
        Empty,
        Program,
        Clear,
        Highlight,
        Solo,
        RecordPreset,
        RecordCue,
        Go,
        Pause,
        Back,
        GotoCue,
        PreviewCue,  // Preview Cue <n> | Preview Off: previsualización en la GUI (no toca el motor)
        ListCues,
        Update,
        LabelFixture,
        LabelCue,
        EditCue,
        DeleteCue,
        DeletePreset,
        DeleteExec,
        LabelPreset,
        ColorPreset,
        EditPreset,
        StoreGroup,  // Store Group <n> [nombre] (flag = true: Update Group, exige que exista)
        SelectGroup,
        LabelGroup,
        ColorGroup,
        DeleteGroup,
        FireMacro,
        Blind,
        Oops,
        Align,
        RecordExec,
        GoExec,
        FlashExec,
        SelectExec,
        Renumber,
        UpdatePreset,
        GrandMaster,
        Blackout,
        ProgramTime,
        ExecTime,
        SaveShow,
        LoadShow,
        Stomp,
        ClearAll,      // Clear All: borrado total inmediato (pulsación larga de CLEAR)
        KeepEvery,     // Odd / Even / Thirds: `id` = paso, `exec` = desplazamiento
        Knockout,      // quita los valores del programador de la selección, sin tocar el resto
        Invert,        // Invert Pan|Tilt (atributo en `attribute`)
        Park,          // Park / Unpark [All] (flag = true: Park; toggle = true: Unpark All)
        Delay,         // Delay <s>: espera dentro de un macro (value = s)
        OffExec,       // Off Exec <n>
    };

    Kind kind = Kind::Empty;
    std::vector<SelectionOp> selection{};   // vacío: se mantiene la selección actual
    std::optional<AttributeType> attribute{}; // sin atributo explícito: Dimmer
    std::optional<float> value{};           // normalizado 0..1
    std::optional<uint32_t> preset{};       // Program: aplicar preset referenciado
    bool flag = false;                      // On/Off para Highlight, Solo y Blind
    bool toggle = false;                    // Blind sin On/Off: alternar
    uint32_t id = 0;                        // RecordPreset / LabelFixture / DeletePreset
    float number = 0.0f;                    // RecordCue / GotoCue / EditCue / DeleteCue / Update (0 = por defecto)
    std::string name{};                     // RecordPreset / SaveShow / LoadShow
    std::optional<float> fade{};            // RecordCue (s)
    std::optional<float> delay{};           // RecordCue (s)
    bool cue_only = false;                  // RecordCue / Update
    StoreMode store_mode = StoreMode::Ask;  // RecordCue
    int exec = 0;                           // RecordExec / GoExec / SelectExec (1..32)
    float step = 1.0f;                      // Renumber (start en `number`)
    bool renumber_range = false;            // Renumber Cue <from> Thru <to> [At <start>] Step <t>
    float range_from = 0.0f;                // Renumber Cue: primer cue del rango
    float range_to = 0.0f;                  // Renumber Cue: último cue del rango
    FxStompScope stomp_scope = FxStompScope::All; // Stomp
    std::optional<PresetType> preset_type{};      // Record Preset ... Type <t>
    std::string align{};                    // Align: "<", ">", "><", "<>", "off" o vacío (ciclar)
    uint32_t group = 0;                     // Program: "Group <n> At ...": selecciona el grupo antes de asignar
    std::string color_name{};               // Program: Color "Rojo" (preset de color con ese nombre o color básico) o "#RRGGBB"
    int cell_from = -1;                     // Program: ". 2 Thru 4": celdas de los aparatos ya seleccionados
    int cell_to = -1;
};

struct ParseResult {
    bool ok = false;
    std::string error;
    Command command;
};

// Sintaxis (insensible a mayúsculas, salvo nombres):
//   Fixture <id>[.<celda>|.Main] [Thru <id>[.<celda>]] {(+|-) <id> [Thru <id>]}   ("Fixture 1.1 Thru 1.6": celdas 1 a 6 del aparato 1)
//   Fixture <id> [Thru <id>] {(+|-) <id> [Thru <id>]} [[<Atributo>] At <0..100|Full|Zero> | [At] Preset <id>]
//   [<Atributo>] At <valor> | Preset <id>
//   Clear | Highlight On|Off | Solo On|Off
//   Record Preset <id> [Nombre...] | Record Cue <n> [Fade <s>] [Delay <s>] [CueOnly]
//   Go | Pause | Back | Goto [Cue] <n> [Time <s>] | Preview Cue <n> | Preview Off | Cuelist | List Cues
//   Save Show [nombre] | Load Show [nombre]   (extensión .candileja.json)
//   Record Cue <n> [Fade <s>] [Delay <s>] [Overwrite|Merge] [CueOnly]
//   Update [Cue <n>] [CueOnly]   (fusiona el programador en el cue en edición, el activo o el indicado)
//   Edit Cue <n> | Delete Cue <n> | Delete Preset <id> | Blind [On|Off]
//   Oops | Align [< | > | >< | <> | Off] | Record Exec <n> [Cue <m>] [Fade <s>] | Go Exec <n> | Select Exec <n>
//   Go Cue <n> | Renumber [Start <s>] [Step <t>] | Renumber Cue <a> Thru <b> [At <s>] Step <t> | Update Preset <id>
//   GrandMaster At <0..100> | Blackout [On|Off] | ProgramTime <s>|Off | ExecTime <s>|Off
// Transporte y operaciones de cue actúan sobre el ejecutor seleccionado (por defecto el 1, la cuelist principal).
//   [Fixture <id> [Thru <id>] ] Stomp [Dimmer|Position|Color|All]   (frena los efectos de la selección)
//   Label Fixture <id> <nombre...> | Label Cue <n> <nombre...> | Label Preset <id> <nombre...> | Label Group <n> <nombre...>
//   Edit Preset <id> (vuelca el preset al programador; Update Preset <id> lo sobrescribe)
//   Color Preset <id> <#RRGGBB[AA]|Off> | Color Group <n> <#RRGGBB[AA]|Off>
//   Macro <n> (encola los comandos del macro del pool)
//   Record Preset <id> Type <Intensity|Position|Color|Beam|All> [nombre...] (solo graba esa familia de atributos)
//   Store Group <n> [nombre...] | Update Group <n> | Group <n> | Delete Group <n>
//   Terminador opcional: Please | Enter
// Sintaxis numérica rápida (teclado numérico): "1 Thru 5 @ 50 Enter", "1 + 3 @ Full", "@ 50" (sobre la selección), "1 . 3 @ 50"
//   (= 1.3, celda 3), ". 2 Thru 4 @ 50" (celdas 2 a 4 de los aparatos seleccionados). "@" equivale a "At".
// Sintaxis estándar de comando: "Fixture 1 Thru 10 At 80 Please", "Group 2 At Preset 1.3 Please" (Preset <tipo>.<id>: 1 Intensity, 2 Position,
//   3 Color, 4 Beam), "Fixture 1 + 3 + 5 Color "Rojo"" (preset de color con ese nombre o color básico; también #RRGGBB).
// Atajos de paletas directas: "P3" / "Pal 3" / "Palette 3" aplican el preset 3 a la selección; "Group 2 P3"; "Fixture All" / "All". "C3" = paleta de color 3 (Preset 3.3).
//   Odd | Even | Thirds [1|2|3] (filtran la selección) · Knockout · Invert Pan|Tilt · Park | Unpark [All] · Clear All
//   Off Exec <n> · Go Exec <n> · Select Exec <n> con "<página>.<n>" (páginas de 8): "Off Exec 1.3" = ejecutor 3
//   Delay <s> (solo tiene efecto dentro de un macro)
[[nodiscard]] ParseResult parse_command(std::string_view input);

// Subsistemas sobre los que actúa un comando. Los punteros nulos deshabilitan los comandos asociados.
struct CommandContext {
    Programmer& programmer;
    PatchManager* patch = nullptr;
    PresetManager* presets = nullptr;
    Cuelist* cuelist = nullptr;
    PlaybackEngine* playback = nullptr;
    ExecutorPool* executors = nullptr;
    ShowSettings* settings = nullptr;
    UndoStack* undo = nullptr; // si existe, las acciones de programación y borrado se pueden deshacer (Oops)
};

// Ejecuta un comando ya parseado y devuelve un mensaje de retroalimentación.
std::string execute_command(const Command& command, CommandContext& context);
std::string execute_command(const Command& command, Programmer& programmer);

} // namespace cuedmx::core
