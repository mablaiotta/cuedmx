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

#include "cuedmx/core/demo_show.hpp"

#include <memory>
#include <string>
#include <utility>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/showfile.hpp"

namespace cuedmx::core {

namespace {

using T = AttributeType;

constexpr int kCount = 6;
constexpr uint32_t kDimmerId = 1, kParId = 11, kHeadId = 101;

std::shared_ptr<const FixtureProfile> dimmer_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{"Genérico", "Dimmer", 1, {{.attribute = T::Dimmer, .offset = 0}}});
}

std::shared_ptr<const FixtureProfile> par_profile() {
    return std::make_shared<const FixtureProfile>(FixtureProfile{"Genérico", "Par LED RGBW", 5,
                                                                 {
                                                                     {.attribute = T::Dimmer, .offset = 0},
                                                                     {.attribute = T::Red, .offset = 1},
                                                                     {.attribute = T::Green, .offset = 2},
                                                                     {.attribute = T::Blue, .offset = 3},
                                                                     {.attribute = T::White, .offset = 4},
                                                                 }});
}

// Tramos iguales de `width` desde 0 con nombre y color de filtro.
std::vector<ChannelSlot> wheel(std::initializer_list<std::pair<const char*, uint32_t>> names, float width) {
    std::vector<ChannelSlot> slots;
    float from = 0.0f;
    for (const auto& [name, color] : names) {
        slots.push_back({name, from, from + width - 0.004f, color});
        from += width;
    }
    return slots;
}

std::shared_ptr<const FixtureProfile> head_profile() {
    FixtureProfile p{"Genérico", "Cabezal Spot/Beam", 9, {}};
    p.channels = {
        {.attribute = T::Pan, .offset = 0, .resolution = Resolution::Bit16, .default_value = 0.5f, .highlight_value = 0.5f},
        {.attribute = T::Tilt, .offset = 2, .resolution = Resolution::Bit16, .default_value = 0.5f, .highlight_value = 0.5f},
        {.attribute = T::Dimmer, .offset = 4},
        {.attribute = T::Shutter, .offset = 5, .default_value = 1.0f}, // abierto: el dimmer basta para encender
        {.attribute = T::ColorWheel, .offset = 6, .highlight_value = 0.0f,
         .slots = wheel({{"Abierto", 0xFFFFFFFFu}, {"Rojo", 0xE0312BFFu}, {"Naranja", 0xF08C28FFu}, {"Amarillo", 0xF0DC3CFFu},
                         {"Verde", 0x3CB45AFFu}, {"Cian", 0x32C8D2FFu}, {"Azul", 0x2B4FE0FFu}, {"Magenta", 0xD23CC8FFu}},
                        0.125f)},
        {.attribute = T::Gobo, .offset = 7, .highlight_value = 0.0f,
         .slots = wheel({{"Abierto", 0}, {"Gobo 1", 0}, {"Gobo 2", 0}, {"Gobo 3", 0}, {"Gobo 4", 0}, {"Gobo 5", 0},
                         {"Gobo 6", 0}, {"Gobo 7", 0}},
                        0.125f)},
        {.attribute = T::Zoom, .offset = 8, .default_value = 0.5f, .highlight_value = 0.5f},
    };
    return std::make_shared<const FixtureProfile>(std::move(p));
}

// Centro del tramo `index` de una rueda de 8 tramos.
constexpr float slot_value(int index) noexcept { return (static_cast<float>(index) + 0.5f) * 0.125f; }

using Look = std::vector<std::pair<uint32_t, std::vector<std::pair<AttributeType, float>>>>;

// `preset` > 0: los valores quedan referenciados a ese preset (el de una escena frecuente).
void add_cue(Cuelist& cuelist, float number, std::string name, float fade, std::string notes, const Look& look,
             uint32_t preset = 0) {
    Cue cue{.number = number, .name = std::move(name), .notes = std::move(notes), .fade_in = fade, .fade_out = fade};
    for (const auto& [id, attrs] : look) {
        for (const auto& [type, v] : attrs) cue.values[id][type] = CueChannelValue{v, preset != 0, preset};
    }
    cuelist.insert_cue(std::move(cue));
}

QuickScene scene(std::string name, const Look& look) {
    QuickScene q{std::move(name), {}};
    for (const auto& [id, attrs] : look) {
        for (const auto& [type, v] : attrs) q.values.push_back({id, type, v, 0});
    }
    return q;
}

// Mismos atributos para las 6 luminarias de un grupo.
void all(Look& look, uint32_t first, std::vector<std::pair<AttributeType, float>> attrs) {
    for (int i = 0; i < kCount; ++i) look.emplace_back(first + static_cast<uint32_t>(i), attrs);
}

} // namespace

void build_demo_show(PatchManager& patch, PresetManager& presets, Cuelist& cuelist, ShowSettings& settings) {
    patch = PatchManager{};
    presets.replace_all(PresetManager{});

    const auto dimmer = dimmer_profile(), par = par_profile(), head = head_profile();
    settings.layouts = {make_default_layout()};
    auto& positions = settings.layouts.front().positions;
    for (int i = 0; i < kCount; ++i) {
        const auto n = static_cast<uint32_t>(i);
        const float x = 0.2f + 0.12f * static_cast<float>(i); // de izquierda a derecha, vistos desde la sala
        const std::string number = std::to_string(i + 1);
        patch.patch_fixture(kDimmerId + n, "Frente " + number, dimmer, 0, static_cast<uint16_t>(i));
        patch.patch_fixture(kParId + n, "Contra " + number, par, 0, static_cast<uint16_t>(10 + 5 * i));
        patch.patch_fixture(kHeadId + n, "Móvil " + number, head, 0, static_cast<uint16_t>(100 + 10 * i));
        positions[kDimmerId + n] = {x, 0.7f};
        positions[kParId + n] = {x, 0.2f};
        positions[kHeadId + n] = {x, 0.48f};
        patch.set_layout_color(kDimmerId + n, 0x3C78DCFFu); // frontales: azul
        patch.set_layout_color(kParId + n, 0xF08C28FFu);    // contraluces: naranja
        patch.set_layout_color(kHeadId + n, 0x3CB45AFFu);   // móviles: verde
    }

    Look warm, front, show;
    all(warm, kDimmerId, {{T::Dimmer, 0.8f}});
    all(warm, kParId, {{T::Dimmer, 0.7f}, {T::Red, 1.0f}, {T::Green, 0.55f}, {T::Blue, 0.15f}, {T::White, 0.6f}});
    all(warm, kHeadId, {{T::Dimmer, 0.0f}, {T::Pan, 0.5f}, {T::Tilt, 0.5f}});
    all(front, kDimmerId, {{T::Dimmer, 1.0f}});
    all(front, kParId, {{T::Dimmer, 0.0f}});
    all(show, kDimmerId, {{T::Dimmer, 0.3f}});
    all(show, kParId, {{T::Dimmer, 1.0f}, {T::Red, 0.0f}, {T::Green, 0.2f}, {T::Blue, 1.0f}, {T::White, 0.0f}});
    for (int i = 0; i < kCount; ++i) {
        // Abanico de Pan hacia el escenario; rueda en Magenta y Gobo 2.
        const float pan = 0.35f + 0.06f * static_cast<float>(i);
        show.emplace_back(kHeadId + static_cast<uint32_t>(i),
                          std::vector<std::pair<AttributeType, float>>{{T::Dimmer, 1.0f}, {T::Pan, pan}, {T::Tilt, 0.32f},
                                                                       {T::ColorWheel, slot_value(7)}, {T::Gobo, slot_value(2)},
                                                                       {T::Zoom, 0.35f}});
    }

    Look night;
    all(night, kDimmerId, {{T::Dimmer, 0.1f}});
    all(night, kParId, {{T::Dimmer, 0.6f}, {T::Red, 0.0f}, {T::Green, 0.1f}, {T::Blue, 1.0f}, {T::White, 0.0f}});
    // Escenas frecuentes en los presets 1..3; los cues 1 y 2 las referencian.
    settings.quick_scenes = {scene("General", warm), scene("Noche Azul", night), scene("Frente Solo", front)};
    for (QuickScene& q : settings.quick_scenes) link_quick_scene(q, presets);

    Cuelist list;
    add_cue(list, 1.0f, "General Cálido", 3.0f, "Entrada del público", warm, settings.quick_scenes[0].preset_id);
    add_cue(list, 2.0f, "Frente Solo", 2.0f, "Monólogo: solo el frente (los móviles se reposicionan a oscuras: MIB)", front,
            settings.quick_scenes[2].preset_id);
    add_cue(list, 3.0f, "Show Luces", 4.0f, "Número musical", show);
    list.set_mib(true, kDefaultMibTime);
    cuelist.replace_all(std::move(list));

    settings.show_stage_references = true;
    settings.stage_zones = {{"Foro", 0.02f, 0.03f, 0.96f, 0.12f, 0x5A78B4C8u},
                            {"Centro", 0.3f, 0.36f, 0.4f, 0.26f, kDefaultZoneColor},
                            {"Proscenio", 0.02f, 0.9f, 0.96f, 0.08f, 0xB4783CC8u}};
}

} // namespace cuedmx::core
