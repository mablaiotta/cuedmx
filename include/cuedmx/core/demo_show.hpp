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

namespace cuedmx::core {

class Cuelist;
class PatchManager;
class PresetManager;
struct ShowSettings;

// Show Demo Escolar (Universo 1):
//  - 6 dimmers de frente (IDs 1-6, DMX 1-6)
//  - 6 Par LED RGBW con dimmer (IDs 11-16, DMX 11-40, 5 canales)
//  - 6 cabezales Spot/Beam con Pan/Tilt 16 bits, rueda de color, gobos, obturador y zoom (IDs 101-106, DMX 101-154)
// con la planta ubicada en la Layout View (colores identificadores y zonas Foro / Centro / Proscenio), MIB activo
// en la cuelist, 3 cues (General Cálido, Frente Solo, Show Luces) y 3 escenas frecuentes (presets 1-3, referenciados
// por los cues 1 y 2). Sustituye patch, presets, cues, zonas y escenas; conserva el PIN y la red de `settings`. No toca
// el buffer DMX.
void build_demo_show(PatchManager& patch, PresetManager& presets, Cuelist& cuelist, ShowSettings& settings);

} // namespace cuedmx::core
