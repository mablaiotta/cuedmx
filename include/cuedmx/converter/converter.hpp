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

// Conversor universal de librerías de fixtures (CueDMX, GDTF, grandMA2, QLC+, Freestyler). Modelo intermedio común:
// el perfil de CueDMX (core::FixtureProfile) agrupado por fabricante, modelo y modos DMX.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/gdtf.hpp"

namespace cuedmx::converter {

enum class Format : uint8_t { CueDMX, Gdtf, Ma2, Qlc, Freestyler };
inline constexpr int kFormatCount = 5;

// Fabricante + nombre del aparato + modos DMX (cada uno con su FixtureProfile y avisos de conversión).
using Model = core::gdtf::Import;
using ModelMode = core::gdtf::Mode;

[[nodiscard]] const char* format_id(Format format) noexcept;        // "cdjf", "gdtf", "ma2", "qlc", "fxt" (opción --out)
[[nodiscard]] const char* format_label(Format format) noexcept;     // texto para menús
[[nodiscard]] const char* format_extension(Format format) noexcept; // ".cdjf", ".gdtf", ".xml", ".qxf", ".fxt"
[[nodiscard]] std::optional<Format> format_from_id(std::string_view id) noexcept; // id, extensión o alias ("ma3", "qlc+", "candileja"...)
// Por extensión: .cdjf/.json -> CueDMX, .gdtf, .xml -> grandMA2, .qxf, .fxt.
[[nodiscard]] std::optional<Format> detect_format(std::string_view path) noexcept;

// Lectura de un archivo (formato por extensión, o `format` si se indica). Si falla, `out` no se modifica.
bool read_library(const std::string& path, Model& out, std::string* error = nullptr, std::optional<Format> format = std::nullopt);
// Lectura desde memoria (para pruebas y GUI).
bool parse_library(std::string_view data, Format format, Model& out, std::string* error = nullptr);

// Serializa el modelo en `format` (un solo archivo; los formatos de un modo por archivo escriben varios). Devuelve pares
// {nombre de archivo, contenido}.
struct OutputFile {
    std::string name;
    std::string content;
};
bool serialize_library(const Model& model, Format format, std::vector<OutputFile>& out, std::string* error = nullptr);
// Escribe en `dest_dir` (se crea si falta) y añade las rutas escritas a `written`.
bool write_library(const Model& model, Format format, const std::string& dest_dir, std::vector<std::string>* written = nullptr,
                   std::string* error = nullptr);

struct BatchResult {
    int converted = 0;
    int failed = 0;
    int skipped = 0;
    std::vector<std::string> written;
    std::vector<std::string> messages; // avisos y errores por archivo
};
// `input` es un archivo o una carpeta (recursiva): convierte cada librería reconocida al formato de salida.
BatchResult convert_path(const std::string& input, Format output, const std::string& dest_dir);

} // namespace cuedmx::converter
