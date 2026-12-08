# CueDMX - genera src/gui/res/font_patch.hpp (glifo "Ó" corregido para la fuente por defecto de Dear ImGui).
# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# La fuente vectorial embebida en Dear ImGui (ProggyForever, licencia MIT, https://github.com/ocornut/proggyforever)
# mapea U+00D3 (Ó) al glifo de la "O" sin acento. Este script arma una fuente mínima con un único glifo "Oacute"
# = contornos de la "O" + el acento agudo tomado de "Aacute" (la fuente es monoespaciada: el acento ya está centrado
# en la celda) y la vuelca como array C++. gui_app.cpp la fusiona sobre la fuente por defecto.
#
# Uso (herramienta de desarrollo, no se ejecuta al compilar):
#   pip install fonttools
#   python src/gui/res/make_font_patch.py ProggyForever-Regular.ttf src/gui/res/font_patch.hpp

import io
import sys

from fontTools.subset import Options, Subsetter
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables import ttProgram
from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates

OACUTE = 0xD3


def contours(glyf, name):
    coords, ends, flags = glyf[name].getCoordinates(glyf)
    out, start = [], 0
    for end in ends:
        out.append([(tuple(coords[i]), flags[i] & 1) for i in range(start, end + 1)])
        start = end + 1
    return out


def main(src, dst):
    font = TTFont(src)
    glyf = font['glyf']
    # Acento = contornos de "Aacute" que quedan enteros por encima de la altura de las mayúsculas ("A").
    glyf['A'].recalcBounds(glyf)
    cap_height = glyf['A'].yMax
    accent = [c for c in contours(glyf, 'Aacute') if min(pt[1] for pt, _ in c) >= cap_height]
    if not accent:
        sys.exit('No se encontró el acento en Aacute')

    # Glifo simple con los puntos tal cual (sobre la curva / de control cuadráticos), sin reinterpretar contornos.
    points, flags, ends = [], [], []
    for contour in contours(glyf, 'O') + accent:
        for pt, on in contour:
            points.append(pt)
            flags.append(on)
        ends.append(len(points) - 1)
    glyph = Glyph()
    glyph.numberOfContours = len(ends)
    glyph.coordinates = GlyphCoordinates(points)
    glyph.flags = bytearray(flags)
    glyph.endPtsOfContours = ends
    glyph.program = ttProgram.Program()
    glyph.program.fromBytecode(b'')
    glyph.recalcBounds(glyf)
    glyf['Oacute'] = glyph
    order = font.getGlyphOrder()
    if 'Oacute' not in order:
        font.setGlyphOrder(order + ['Oacute'])
    font['hmtx']['Oacute'] = font['hmtx']['O']
    for table in font['cmap'].tables:
        if table.isUnicode() and OACUTE in table.cmap:
            table.cmap[OACUTE] = 'Oacute'

    options = Options()
    options.notdef_outline = False
    options.name_IDs = []
    options.hinting = False
    options.layout_features = []
    subsetter = Subsetter(options)
    subsetter.populate(unicodes=[OACUTE])
    subsetter.subset(font)
    buffer = io.BytesIO()
    font.save(buffer)
    data = buffer.getvalue()

    lines = []
    for i in range(0, len(data), 20):
        lines.append('    ' + ', '.join(f'0x{b:02X}' for b in data[i:i + 20]) + ',')
    with open(dst, 'w', encoding='utf-8', newline='\r\n') as out:
        out.write('// SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>\n')
        out.write('// SPDX-License-Identifier: AGPL-3.0-or-later AND MIT\n')
        out.write('// Generado por src/gui/res/make_font_patch.py: no editar a mano.\n')
        out.write('// Glifo "Ó" (U+00D3) para la fuente por defecto de Dear ImGui (ProggyForever, licencia MIT), cuya\n')
        out.write('// tabla de caracteres lo asigna a la "O" sin acento.\n')
        out.write('#pragma once\n\n#include <cstdint>\n\nnamespace cuedmx::gui {\n\n')
        out.write(f'inline constexpr uint8_t kFontPatchOacute[{len(data)}] = {{\n')
        out.write('\n'.join(lines) + '\n};\n\n} // namespace cuedmx::gui\n')
    print(f'{dst}: {len(data)} bytes')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit('Uso: make_font_patch.py <ProggyForever-Regular.ttf> <font_patch.hpp>')
    main(sys.argv[1], sys.argv[2])
