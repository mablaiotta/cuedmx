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

#include "cuedmx/core/patch_manager.hpp"

#include "cuedmx/core/sub_fixture.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

namespace cuedmx::core {

namespace {

constexpr std::size_t base_index(uint16_t universe, uint16_t address) noexcept {
    return static_cast<std::size_t>(universe) * kChannelsPerUniverse + address;
}

auto lower_bound_id(auto& fixtures, uint32_t id) noexcept {
    return std::lower_bound(fixtures.begin(), fixtures.end(), id,
                            [](const Fixture& f, uint32_t key) { return f.id < key; });
}

// Perfil utilizable y huella dentro del universo.
bool valid_layout(const FixtureProfile* profile, uint16_t universe, uint16_t dmx_address) noexcept {
    if (!profile || profile->footprint == 0 || universe >= kUniverseCount) return false;
    if (static_cast<std::size_t>(dmx_address) + profile->footprint > kChannelsPerUniverse) return false;
    for (const auto& ch : profile->channels) {
        if (ch.offset >= profile->footprint) return false;
        if (ch.resolution == Resolution::Bit16 && ch.fine_offset >= profile->footprint) return false;
    }
    return true;
}

} // namespace

bool PatchManager::patch_fixture(uint32_t id, const std::string& name, std::shared_ptr<const FixtureProfile> profile,
                                 uint16_t universe, uint16_t dmx_address) {
    if (!valid_layout(profile.get(), universe, dmx_address)) return false;
    if (id > kMaxFixtureId) return false; // los bits altos del ID son la instancia de los sub-fixtures

    const auto it = lower_bound_id(fixtures_, id);
    if (it != fixtures_.end() && it->id == id) return false;

    const std::size_t base = base_index(universe, dmx_address);
    for (std::size_t i = 0; i < profile->footprint; ++i) {
        if (occupied_.test(base + i)) return false;
    }

    const auto inserted = fixtures_.emplace(it, id, name, std::move(profile), universe, dmx_address);
    mark(*inserted, true);
    return true;
}

bool PatchManager::unpatch_fixture(uint32_t id) {
    const auto it = lower_bound_id(fixtures_, id);
    if (it == fixtures_.end() || it->id != id) return false;
    mark(*it, false);
    fixtures_.erase(it);
    return true;
}

bool PatchManager::renumber_fixture(uint32_t from, uint32_t to) {
    if (to == 0 || to > kMaxFixtureId) return false;
    if (from == to) return get_fixture(from) != nullptr;
    const auto it = lower_bound_id(fixtures_, from);
    if (it == fixtures_.end() || it->id != from) return false;
    if (get_fixture(to)) return false;
    it->id = to;
    std::sort(fixtures_.begin(), fixtures_.end(), [](const Fixture& a, const Fixture& b) { return a.id < b.id; });
    revision_ = next_revision();
    return true;
}

bool PatchManager::move_fixture(uint32_t id, uint16_t universe, uint16_t dmx_address) {
    const Fixture* f = get_fixture(id);
    return f && repatch_fixture(id, f->profile, universe, dmx_address);
}

bool PatchManager::repatch_fixture(uint32_t id, std::shared_ptr<const FixtureProfile> profile, uint16_t universe,
                                   uint16_t dmx_address) {
    Fixture* f = get_fixture(id);
    if (!f || !valid_layout(profile.get(), universe, dmx_address)) return false;
    mark(*f, false);
    const std::size_t base = base_index(universe, dmx_address);
    for (std::size_t i = 0; i < profile->footprint; ++i) {
        if (occupied_.test(base + i)) {
            mark(*f, true);
            return false;
        }
    }
    if (profile != f->profile) {
        Fixture swapped(f->id, std::move(f->name), profile, universe, dmx_address);
        for (const auto& ch : profile->channels) {
            // Misma instancia si existe en el perfil anterior; si no, el valor global del atributo.
            if (f->has_attribute(ch.attribute, ch.instance)) {
                swapped.set_attribute(ch.attribute, ch.instance, f->get_attribute(ch.attribute, ch.instance));
            } else if (f->has_attribute(ch.attribute)) {
                swapped.set_attribute(ch.attribute, ch.instance, f->get_attribute(ch.attribute));
            }
        }
        swapped.layout_x = f->layout_x;
        swapped.layout_y = f->layout_y;
        swapped.layout_placed = f->layout_placed;
        swapped.layout_color = f->layout_color;
        *f = std::move(swapped);
    }
    f->universe = universe;
    f->dmx_address = dmx_address;
    mark(*f, true);
    return true;
}

bool PatchManager::rename_fixture(uint32_t id, std::string name) {
    Fixture* f = get_fixture(id);
    const auto first = name.find_first_not_of(" \t");
    if (!f || first == std::string::npos) return false;
    name = name.substr(first, name.find_last_not_of(" \t") - first + 1);
    f->name = std::move(name);
    return true;
}

bool PatchManager::set_layout_position(uint32_t id, float x, float y) {
    Fixture* f = get_fixture(id);
    if (!f) return false;
    if (!std::isfinite(x) || !std::isfinite(y)) return false;
    constexpr float kLimit = 100.0f; // tope de cordura: el plano es libre, no infinito
    f->layout_x = std::clamp(x, -kLimit, kLimit);
    f->layout_y = std::clamp(y, -kLimit, kLimit);
    f->layout_placed = true;
    return true;
}

bool PatchManager::set_layout_color(uint32_t id, uint32_t rgba) {
    Fixture* f = get_fixture(id);
    if (!f) return false;
    f->layout_color = rgba;
    return true;
}

void PatchManager::clear() noexcept {
    fixtures_.clear();
    occupied_.reset();
    revision_ = next_revision();
}

Fixture* PatchManager::get_fixture(uint32_t id) noexcept {
    id = target_fixture(id);
    const auto it = lower_bound_id(fixtures_, id);
    return (it != fixtures_.end() && it->id == id) ? &*it : nullptr;
}

const Fixture* PatchManager::get_fixture(uint32_t id) const noexcept {
    id = target_fixture(id);
    const auto it = lower_bound_id(fixtures_, id);
    return (it != fixtures_.end() && it->id == id) ? &*it : nullptr;
}

bool PatchManager::has_target(uint32_t target) const noexcept {
    const Fixture* f = get_fixture(target);
    return f && f->profile && static_cast<int>(target_instance(target)) <= f->profile->instance_count();
}

void PatchManager::render_all(UniverseBuffer& buffer) const noexcept {
    for (const auto& f : fixtures_) f.render(buffer);
}

void PatchManager::clear_all(UniverseBuffer& buffer) noexcept {
    reset_all();
    render_all(buffer);
}

void PatchManager::reset_all() noexcept {
    for (auto& f : fixtures_) f.reset_to_defaults();
}

uint64_t PatchManager::next_revision() noexcept {
    static std::atomic<uint64_t> counter{0};
    return ++counter;
}

void PatchManager::mark(const Fixture& f, bool used) noexcept {
    revision_ = next_revision();
    const std::size_t base = base_index(f.universe, f.dmx_address);
    for (std::size_t i = 0; i < f.profile->footprint; ++i) occupied_.set(base + i, used);
}

} // namespace cuedmx::core
