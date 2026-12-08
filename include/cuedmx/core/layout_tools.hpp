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

// Matemática del Layout 2D (sin dependencias de la GUI): alineación, distribución y encuadre ([ Fit ]).
namespace cuedmx::core {

struct LayoutPoint {
    uint32_t id = 0;
    float x = 0.0f, y = 0.0f; // coordenadas del lienzo (fracción de su tamaño; libres)
};

enum class LayoutAlign : uint8_t {
    Top,     // misma fila: Y mínimo
    MiddleY, // misma fila: Y promedio
    Bottom,  // misma fila: Y máximo
    Left,    // misma columna: X mínimo
    MiddleX, // misma columna: X promedio
    Right,   // misma columna: X máximo
};

// Lleva todos los puntos al mismo valor del eje elegido. Menos de 2 puntos: sin cambios.
void layout_align(std::span<LayoutPoint> points, LayoutAlign mode) noexcept;

// Reparte los puntos con espaciado homogéneo entre los dos extremos del eje (que no se mueven). Reordena `points` por
// ese eje. Menos de 3 puntos: sin cambios.
void layout_distribute(std::span<LayoutPoint> points, bool along_x) noexcept;

// Distribuye por el eje de mayor extensión de la selección (dx >= dy: en X; si no, en Y), con los extremos fijos y orden
// por posición. Menos de 3 puntos: sin cambios.
void layout_distribute_auto(std::span<LayoutPoint> points) noexcept;

// Espaciado fijo: ordena por posición en el eje (empate: por id), deja el primero donde está y coloca el i-ésimo a
// i * step del primero sobre ese eje, conservando la coordenada del otro eje del primero (fila / columna). Menos de 2 puntos
// o step <= 0: sin cambios.
void layout_space_by_step(std::span<LayoutPoint> points, float step, bool horizontal) noexcept;

// Alinea al primer punto de la lista: `match_y` iguala la Y (misma fila); si no, iguala la X (misma columna).
void layout_align_to_first(std::span<LayoutPoint> points, bool match_y) noexcept;

// Distribuye los puntos intermedios con espaciado homogéneo en X entre el primero y el último de la lista (en orden de
// selección; los extremos no se mueven). Menos de 3 puntos: sin cambios.
void layout_distribute_between_ends(std::span<LayoutPoint> points) noexcept;

// Redondea `value` al múltiplo más cercano de `step` (step <= 0: sin cambios).
[[nodiscard]] float layout_snap(float value, float step) noexcept;

struct LayoutFit {
    float zoom = 1.0f;
    float pan_x = 0.0f, pan_y = 0.0f; // desplazamiento (px) del origen del lienzo respecto a la esquina de la vista
};

// Zoom y desplazamiento que centran el rectángulo [min, max] (coordenadas del lienzo) en una vista de view_w x view_h px,
// con `margin_px` libres alrededor. El zoom se acota a [zoom_min, min(zoom_max, zoom_cap)] (una luminaria sola no se
// amplía sin límite).
[[nodiscard]] LayoutFit layout_fit(float min_x, float min_y, float max_x, float max_y, float view_w, float view_h, float margin_px,
                                   float zoom_min, float zoom_max, float zoom_cap) noexcept;

} // namespace cuedmx::core
