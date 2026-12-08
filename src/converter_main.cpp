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


// cuedmx-converter: conversor portable de librerías de fixtures (sin red ni Art-Net).
//   cuedmx-converter --in ./fixtures/ --out qlc --dest ./export/
//   cuedmx-converter --in foco.cdjf --out gdtf --dest ./

#include <cstdio>
#include <cstring>
#include <string>

#include "cuedmx/converter/converter.hpp"
#include "cuedmx/version.hpp"
#ifdef CUEDMX_CONVERTER_GUI
#include "cuedmx/gui/converter_gui.hpp"
#endif

namespace {

void usage() {
    std::puts("CueDMX - Conversor de librerías (GNU AGPL v3, Matías Alejandro Blaiotta)\n"
              "Uso: cuedmx-converter --in <archivo|carpeta> --out <formato> [--dest <carpeta>] [--quiet]\n"
              "Formatos de salida (--out): cdjf (CueDMX), gdtf (GDTF / MA3), ma2 (grandMA2 .xml), qlc (QLC+ .qxf), fxt (Freestyler)\n"
              "Entradas reconocidas por extensión: .cdjf .json .gdtf .xml .qxf .fxt (una carpeta se recorre entera)\n"
              "  --dest   carpeta de salida (por defecto: .)\n"
              "  --list   muestra los formatos\n"
              "  --version");
}

} // namespace

int main(int argc, char** argv) {
    using namespace cuedmx::converter;
#ifdef CUEDMX_CONVERTER_GUI
    if (argc == 1) return cuedmx::gui::run_converter_gui(); // doble clic / sin flags: ventana ligera; con flags, CLI pura
#endif
    std::string in, out, dest = ".";
    bool quiet = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto next = [&](std::string& target) {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Falta el valor de %s\n", a.c_str());
                return false;
            }
            target = argv[++i];
            return true;
        };
        if (a == "--in" || a == "-i") {
            if (!next(in)) return 2;
        } else if (a == "--out" || a == "-o") {
            if (!next(out)) return 2;
        } else if (a == "--dest" || a == "-d") {
            if (!next(dest)) return 2;
        } else if (a == "--quiet" || a == "-q") {
            quiet = true;
        } else if (a == "--list") {
            for (int f = 0; f < kFormatCount; ++f) std::printf("%-5s %s\n", format_id(static_cast<Format>(f)), format_label(static_cast<Format>(f)));
            return 0;
        } else if (a == "--version" || a == "-v") {
            std::printf("cuedmx-converter %s\n", cuedmx::kVersionString);
            return 0;
        } else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        } else {
            std::fprintf(stderr, "Argumento desconocido: %s\n", a.c_str());
            usage();
            return 2;
        }
    }
    if (in.empty() || out.empty()) {
        usage();
        return 2;
    }
    const auto format = format_from_id(out);
    if (!format) {
        std::fprintf(stderr, "Formato de salida desconocido: %s (usa --list)\n", out.c_str());
        return 2;
    }
    const BatchResult r = convert_path(in, *format, dest);
    if (!quiet) {
        for (const auto& w : r.written) std::printf("  -> %s\n", w.c_str());
        for (const auto& m : r.messages) std::fprintf(stderr, "  ! %s\n", m.c_str());
    }
    std::printf("Convertidos: %d · Fallidos: %d · Omitidos: %d\n", r.converted, r.failed, r.skipped);
    return r.failed > 0 || r.converted == 0 ? 1 : 0;
}
