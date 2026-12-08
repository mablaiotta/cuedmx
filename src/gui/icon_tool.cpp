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

// cuedmx-icon: regenera src/gui/res/cuedmx.ico a partir de render_app_icon().
// Uso: cmake --build build --target cuedmx-icon && build/<config>/cuedmx-icon src/gui/res/cuedmx.ico
// Con una salida .png escribe un PNG RGBA (128x128 por defecto, o el tamaño dado como segundo argumento): lo usa
// scripts/install_desktop_icon.sh para el ícono del escritorio en Linux.
// El .ico se versiona en el repositorio para que la compilación cruzada (MinGW) no necesite ejecutar esta herramienta.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "cuedmx/gui/app_icon.hpp"

namespace {

void put16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>(v >> 8));
}

void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}

// Imagen DIB de 32 bits (BGRA, filas de abajo arriba) + máscara AND vacía: el alfa manda.
std::vector<uint8_t> dib(int size) {
    const auto rgba = cuedmx::gui::render_app_icon(size);
    const auto n = static_cast<uint32_t>(size);
    const uint32_t mask_row = ((n + 31) / 32) * 4;
    std::vector<uint8_t> out;
    put32(out, 40);
    put32(out, n);
    put32(out, n * 2); // color + máscara
    put16(out, 1);
    put16(out, 32);
    put32(out, 0); // BI_RGB
    put32(out, n * n * 4 + mask_row * n);
    for (int i = 0; i < 4; ++i) put32(out, 0);
    for (int y = size - 1; y >= 0; --y) {
        for (int x = 0; x < size; ++x) {
            const uint8_t* p = rgba.data() + (static_cast<std::size_t>(y) * n + static_cast<std::size_t>(x)) * 4;
            out.insert(out.end(), {p[2], p[1], p[0], p[3]});
        }
    }
    out.insert(out.end(), static_cast<std::size_t>(mask_row) * n, uint8_t{0});
    return out;
}

uint32_t crc32(const uint8_t* data, std::size_t size, uint32_t crc = 0) {
    crc = ~crc;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

void put32_be(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 3; i >= 0; --i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}

void png_chunk(std::vector<uint8_t>& file, const char (&type)[5], const std::vector<uint8_t>& data) {
    put32_be(file, static_cast<uint32_t>(data.size()));
    std::vector<uint8_t> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    file.insert(file.end(), body.begin(), body.end());
    put32_be(file, crc32(body.data(), body.size()));
}

// PNG RGBA de 8 bits sin compresión (bloques deflate "stored"): sin dependencias de zlib.
std::vector<uint8_t> png(int size) {
    const auto rgba = cuedmx::gui::render_app_icon(size);
    const auto n = static_cast<std::size_t>(size);
    std::vector<uint8_t> raw;
    for (std::size_t y = 0; y < n; ++y) {
        raw.push_back(0); // filtro None
        raw.insert(raw.end(), rgba.begin() + static_cast<std::ptrdiff_t>(y * n * 4), rgba.begin() + static_cast<std::ptrdiff_t>((y + 1) * n * 4));
    }
    std::vector<uint8_t> z{0x78, 0x01};
    for (std::size_t pos = 0; pos < raw.size();) {
        const std::size_t len = std::min<std::size_t>(65535, raw.size() - pos);
        z.push_back(pos + len >= raw.size() ? 1 : 0);
        put16(z, static_cast<uint16_t>(len));
        put16(z, static_cast<uint16_t>(~len));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos), raw.begin() + static_cast<std::ptrdiff_t>(pos + len));
        pos += len;
    }
    uint32_t a = 1, b = 0;
    for (const uint8_t v : raw) {
        a = (a + v) % 65521u;
        b = (b + a) % 65521u;
    }
    put32_be(z, (b << 16) | a);

    std::vector<uint8_t> file{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<uint8_t> ihdr;
    put32_be(ihdr, static_cast<uint32_t>(size));
    put32_be(ihdr, static_cast<uint32_t>(size));
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0}); // 8 bits, RGBA
    png_chunk(file, "IHDR", ihdr);
    png_chunk(file, "IDAT", z);
    png_chunk(file, "IEND", {});
    return file;
}

bool ends_with_png(const std::string& path) { return path.size() > 4 && path.compare(path.size() - 4, 4, ".png") == 0; }

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 || (argc == 2 && ends_with_png(argv[1]))) {
        if (!ends_with_png(argv[1])) {
            std::puts("Uso: cuedmx-icon <salida.ico> | <salida.png> [tamaño]");
            return 2;
        }
        const int size = argc == 3 ? std::atoi(argv[2]) : 128;
        if (size < 16 || size > 1024) {
            std::puts("Tamaño inválido (16..1024)");
            return 2;
        }
        const auto file = png(size);
        std::ofstream out(argv[1], std::ios::binary);
        out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        if (!out) {
            std::fprintf(stderr, "No se pudo escribir %s\n", argv[1]);
            return 1;
        }
        std::printf("%s: %zu bytes, %dx%d\n", argv[1], file.size(), size, size);
        return 0;
    }
    if (argc != 2) {
        std::puts("Uso: cuedmx-icon <salida.ico> | <salida.png> [tamaño]");
        return 2;
    }
    constexpr int kSizes[] = {16, 24, 32, 48, 64, 256};
    constexpr auto kCount = static_cast<uint16_t>(std::size(kSizes));
    std::vector<std::vector<uint8_t>> images;
    for (const int s : kSizes) images.push_back(dib(s));

    std::vector<uint8_t> file;
    put16(file, 0);
    put16(file, 1); // ícono
    put16(file, kCount);
    uint32_t offset = 6 + 16u * kCount;
    for (std::size_t i = 0; i < images.size(); ++i) {
        const int s = kSizes[i];
        file.push_back(static_cast<uint8_t>(s >= 256 ? 0 : s)); // 0 = 256
        file.push_back(static_cast<uint8_t>(s >= 256 ? 0 : s));
        file.push_back(0); // sin paleta
        file.push_back(0);
        put16(file, 1);
        put16(file, 32);
        put32(file, static_cast<uint32_t>(images[i].size()));
        put32(file, offset);
        offset += static_cast<uint32_t>(images[i].size());
    }
    for (const auto& img : images) file.insert(file.end(), img.begin(), img.end());

    std::ofstream out(argv[1], std::ios::binary);
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    if (!out) {
        std::fprintf(stderr, "No se pudo escribir %s\n", argv[1]);
        return 1;
    }
    std::printf("%s: %zu bytes, %u tamaños\n", argv[1], file.size(), static_cast<unsigned>(kCount));
    return 0;
}
