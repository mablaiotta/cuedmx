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

#include <cmath>
#include <cstdio>
#include <string>

// Formato de duraciones largas (tiempo que lleva un cue en escena): "MM:SS" (< 1 h), "HH:MM:SS" (>= 1 h) y
// "Dd HH:MM:SS" (>= 24 h). Los valores negativos o no finitos se muestran como 00:00.
namespace cuedmx::core {

[[nodiscard]] inline std::string format_duration(double seconds) {
    const long long total = std::isfinite(seconds) && seconds > 0.0 ? static_cast<long long>(seconds) : 0;
    const long long days = total / 86400, hours = total / 3600 % 24, minutes = total / 60 % 60, secs = total % 60;
    char text[48];
    if (days > 0) {
        std::snprintf(text, sizeof text, "%lldd %02lld:%02lld:%02lld", days, hours, minutes, secs);
    } else if (total >= 3600) {
        std::snprintf(text, sizeof text, "%02lld:%02lld:%02lld", total / 3600, minutes, secs);
    } else {
        std::snprintf(text, sizeof text, "%02lld:%02lld", minutes, secs);
    }
    return text;
}

} // namespace cuedmx::core
