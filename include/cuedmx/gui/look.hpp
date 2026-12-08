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

struct ImFontAtlas;

// Apariencia compartida por cuedmx-gui y cuedmx-converter.
namespace cuedmx::gui {

// Añade al atlas la primera sans-serif TTF del sistema (Inter, Roboto, Noto Sans, DejaVu, Liberation; Segoe UI / Arial en
// Windows; Arial en macOS) con oversampling 2x2 y fusiona la fuente integrada de Dear ImGui como respaldo de glifos.
// Devuelve false (sin añadir nada) si no hay ninguna.
bool load_system_font(ImFontAtlas& atlas);

// Tema «Teatro Oscuro» (fondos #18181B / #1F1F23, controles #27272A, acento ámbar #F59E0B, bordes #2E2E33), redondeos y
// espaciados de la consola. `dpi` = factor de pantalla.
void apply_base_theme(float dpi);

} // namespace cuedmx::gui
