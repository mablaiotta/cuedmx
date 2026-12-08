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

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Layout Pool : varias vistas de planta del mismo patch, cada una con su cámara, sus posiciones de
// luminarias y sus objetos (etiquetas, rectángulos escénicos y botones de grupo / preset).
namespace cuedmx::core {

inline constexpr uint32_t kDefaultZoneColor = 0x968C64C8u;

// Objeto auxiliar del Layout 2D, en coordenadas libres del lienzo (como las luminarias; centro del objeto).
//  - Label: texto descriptivo ("Truss Frontal", "Vara 1").
//  - Rect: rectángulo escénico (límite de tarima / escenario), con texto opcional.
//  - GroupButton: celda que al pulsarla selecciona sus luminarias (`fixtures`).
//  - PresetButton: celda que al pulsarla aplica el preset `preset_id` a la selección actual.
enum class LayoutObjectKind : uint8_t { Label, Rect, GroupButton, PresetButton };

[[nodiscard]] std::string_view layout_object_kind_name(LayoutObjectKind kind) noexcept; // "label" | "rect" | "group" | "preset"
[[nodiscard]] bool layout_object_kind_from_name(std::string_view name, LayoutObjectKind& out) noexcept;

inline constexpr std::size_t kMaxLayoutObjects = 256;
inline constexpr float kLayoutObjectLimit = 100.0f; // tope de cordura de las coordenadas (el plano es libre)

struct LayoutObject {
    LayoutObjectKind kind = LayoutObjectKind::Label;
    std::string text;
    float x = 0.5f, y = 0.5f;   // centro
    float w = 0.15f, h = 0.08f; // tamaño (Rect y botones); la etiqueta usa el de su texto
    uint32_t color = kDefaultZoneColor;
    uint32_t preset_id = 0;         // PresetButton
    std::vector<uint32_t> fixtures; // GroupButton

    bool operator==(const LayoutObject&) const = default;
};

struct LayoutPosition {
    float x = 0.5f, y = 0.5f; // coordenadas libres del lienzo (fracción de su tamaño); el centro del aparato

    bool operator==(const LayoutPosition&) const = default;
};

inline constexpr std::size_t kMaxLayouts = 32;
inline constexpr std::size_t kMaxLayoutPositions = 8192;

struct LayoutView {
    uint32_t id = 1;
    std::string name;
    // true: muestra todo el patch y ubica en rejilla los aparatos sin posición propia (el layout "general" que crece solo
    // al parchear). false: solo los aparatos que tienen posición en este layout.
    bool auto_place = false;
    // Cámara. pan_x / pan_y son fracciones del tamaño de la vista (independientes de la resolución). camera_set = false:
    // vista centrada por defecto.
    bool camera_set = false;
    float pan_x = 0.0f, pan_y = 0.0f;
    float zoom = 1.0f;
    std::map<uint32_t, LayoutPosition> positions; // ID de fixture -> posición
    std::vector<LayoutObject> objects;

    bool operator==(const LayoutView&) const = default;
};

// Layout inicial de un show: "General" (auto_place) con ID 1.
[[nodiscard]] LayoutView make_default_layout();

// ---- Operaciones del pool (siempre queda al menos un layout) ----

[[nodiscard]] LayoutView* find_layout(std::vector<LayoutView>& layouts, uint32_t id) noexcept;
[[nodiscard]] const LayoutView* find_layout(const std::vector<LayoutView>& layouts, uint32_t id) noexcept;
// Siguiente ID libre (máximo + 1).
[[nodiscard]] uint32_t next_layout_id(const std::vector<LayoutView>& layouts) noexcept;
// Crea un layout vacío (o copia de `copy_of`, con "(copia)" si `name` va vacío). Devuelve su ID, o 0 si se alcanzó
// kMaxLayouts / `copy_of` no existe.
uint32_t add_layout(std::vector<LayoutView>& layouts, std::string name, std::optional<uint32_t> copy_of = std::nullopt);
// Nombre sin espacios sobrantes; vacío no permitido.
bool rename_layout(std::vector<LayoutView>& layouts, uint32_t id, std::string name);
// false si no existe o si es el único que queda.
bool remove_layout(std::vector<LayoutView>& layouts, uint32_t id);
// Garantiza al menos un layout (el general) y nombres / IDs válidos y únicos tras cargar un show.
void normalize_layouts(std::vector<LayoutView>& layouts);

} // namespace cuedmx::core
