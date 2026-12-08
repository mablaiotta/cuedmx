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

#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>

// Lectura portable de float / double: std::from_chars de coma flotante no existe en libc++ de Apple Clang < 16
// (macOS). Mismo contrato que from_chars: sin espacios ni '+' al inicio, sin hex / inf / nan, y un rango excedido es error.
namespace cuedmx::core {

// Convierte el prefijo numérico de `text` y devuelve cuántos caracteres consumió (0 = no hay número válido; `out` intacto).
template <typename T>
[[nodiscard]] std::size_t parse_floating_prefix(std::string_view text, T& out) noexcept {
    static_assert(std::is_floating_point_v<T>);
    std::size_t n = 0;
    while (n < text.size() && (text[n] == '.' || text[n] == 'e' || text[n] == 'E' || text[n] == '+' || text[n] == '-' ||
                               (text[n] >= '0' && text[n] <= '9'))) {
        ++n;
    }
    if (n == 0 || !(text[0] == '.' || text[0] == '-' || (text[0] >= '0' && text[0] <= '9'))) return 0;
    try {
        const std::string buffer(text.substr(0, n)); // terminado en NUL para strtod
        char* end = nullptr;
        errno = 0;
        const double value = std::strtod(buffer.c_str(), &end);
        if (end == buffer.c_str() || errno == ERANGE) return 0;
        out = static_cast<T>(value);
        return static_cast<std::size_t>(end - buffer.c_str());
    } catch (...) {
        return 0;
    }
}

// Todo el texto debe ser un número.
template <typename T>
[[nodiscard]] bool parse_floating(std::string_view text, T& out) noexcept {
    T value{};
    if (parse_floating_prefix(text, value) != text.size()) return false;
    out = value;
    return true;
}

} // namespace cuedmx::core
