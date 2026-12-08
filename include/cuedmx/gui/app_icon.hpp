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
#include <vector>

namespace cuedmx::gui {

// Isotipo de CueDMX: proyector cenital con su haz ámbar sobre fondo oscuro redondeado.
// Devuelve size x size píxeles RGBA (8 bits, alfa no premultiplicado, filas de arriba abajo), con antialiasing.
// Única fuente del dibujo: ícono de la ventana (GLFW), glifo de la barra de menús y cuedmx.ico (cuedmx-icon).
[[nodiscard]] std::vector<uint8_t> render_app_icon(int size);

// Ícono de cuedmx-converter (librería de origen -> flecha ámbar -> librería convertida). Mismo formato de salida.
[[nodiscard]] std::vector<uint8_t> render_converter_icon(int size);

} // namespace cuedmx::gui
