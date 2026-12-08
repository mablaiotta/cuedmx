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


#include "cuedmx/core/sub_fixture.hpp"

#include <charconv>

namespace cuedmx::core {

std::string format_sub_fixture(SubFixtureId id) {
    return id.instance_id == 0 ? std::to_string(id.fixture_id) : std::to_string(id.fixture_id) + "." + std::to_string(id.instance_id);
}

std::optional<SubFixtureId> parse_sub_fixture(std::string_view text) noexcept {
    const auto number = [](std::string_view s, int& out, int max) {
        if (s.empty() || s.size() > 7) return false;
        const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
        return ec == std::errc{} && ptr == s.data() + s.size() && out >= 0 && out <= max;
    };
    SubFixtureId id;
    const auto dot = text.find('.');
    if (!number(text.substr(0, dot), id.fixture_id, static_cast<int>(kMaxFixtureId))) return std::nullopt;
    if (dot == std::string_view::npos) return id;
    const std::string_view instance = text.substr(dot + 1);
    if (instance.size() == 4 && (instance[0] | 0x20) == 'm' && (instance[1] | 0x20) == 'a' && (instance[2] | 0x20) == 'i' &&
        (instance[3] | 0x20) == 'n') {
        return id; // Master
    }
    if (!number(instance, id.instance_id, kMaxInstances)) return std::nullopt;
    return id;
}

} // namespace cuedmx::core
