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
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cuedmx/core/fixture_profile.hpp"

// Importador GDTF (.gdtf = ZIP con description.xml). Sin dependencias: DEFLATE, ZIP y XML mínimos propios.
namespace cuedmx::core::gdtf {

inline constexpr std::size_t kMaxDescriptionSize = 32u * 1024u * 1024u; // límite anti "zip bomb"

// Un modo DMX del fixture, ya convertido a perfil de CueDMX.
struct Mode {
    std::string name;
    FixtureProfile profile;
    std::vector<std::string> warnings; // canales omitidos o atributos sin equivalente (importados como Dummy)
};

struct Import {
    std::string manufacturer;
    std::string name;
    std::vector<Mode> modes;
};

// Descomprime un flujo DEFLATE crudo (RFC 1951). Falla si los datos son inválidos o superan `max_out`.
bool inflate(std::span<const uint8_t> in, std::vector<uint8_t>& out, std::size_t max_out, std::string* error = nullptr);
// Extrae en memoria un archivo de un ZIP (métodos 0 "stored" y 8 "deflate"; sin ZIP64 ni cifrado).
bool zip_extract(std::span<const uint8_t> archive, std::string_view name, std::vector<uint8_t>& out,
                 std::string* error = nullptr);

// GDTF -> atributos de CueDMX ("ColorAdd_R" -> Red, "Gobo1PosRotate" -> GoboRotation...). Los atributos sin
// equivalente se importan como Dummy (reservan el canal con su valor por defecto).
[[nodiscard]] AttributeType map_attribute(std::string_view gdtf_attribute, bool* known = nullptr) noexcept;

// description.xml -> modos. Cada modo con canales válidos produce un perfil coherente (validate_profile).
bool parse_description(std::string_view xml, Import& out, std::string* error = nullptr);
bool import_archive(std::span<const uint8_t> archive, Import& out, std::string* error = nullptr);
bool import_file(const std::string& path, Import& out, std::string* error = nullptr);

} // namespace cuedmx::core::gdtf
