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


#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "cuedmx/core/cuelist.hpp"
#include "cuedmx/core/json.hpp"
#include "cuedmx/core/layout_tools.hpp"
#include "cuedmx/core/patch_manager.hpp"
#include "cuedmx/core/preset.hpp"
#include "cuedmx/core/showfile.hpp"

using namespace cuedmx::core;

namespace {

int g_failures = 0;

#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            std::fprintf(stderr, "%s:%d: FALLO: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                                          \
        }                                                                          \
    } while (0)

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) < eps; }

std::vector<LayoutPoint> sample() { return {{1, 0.2f, 0.7f}, {2, 0.6f, 0.1f}, {3, 0.9f, 0.4f}, {4, -0.5f, 1.3f}}; }

void test_align() {
    auto p = sample();
    layout_align(p, LayoutAlign::Top);
    for (const auto& q : p) CHECK(near(q.y, 0.1f)); // Y mínimo; X intactas
    CHECK(near(p[0].x, 0.2f) && near(p[3].x, -0.5f));
    p = sample();
    layout_align(p, LayoutAlign::Bottom);
    for (const auto& q : p) CHECK(near(q.y, 1.3f));
    p = sample();
    layout_align(p, LayoutAlign::MiddleY);
    for (const auto& q : p) CHECK(near(q.y, (0.7f + 0.1f + 0.4f + 1.3f) / 4.0f));
    p = sample();
    layout_align(p, LayoutAlign::Left);
    for (const auto& q : p) CHECK(near(q.x, -0.5f));
    CHECK(near(p[0].y, 0.7f)); // el otro eje no cambia
    p = sample();
    layout_align(p, LayoutAlign::Right);
    for (const auto& q : p) CHECK(near(q.x, 0.9f));
    p = sample();
    layout_align(p, LayoutAlign::MiddleX);
    for (const auto& q : p) CHECK(near(q.x, (0.2f + 0.6f + 0.9f - 0.5f) / 4.0f));

    std::vector<LayoutPoint> one{{7, 0.3f, 0.3f}};
    layout_align(one, LayoutAlign::Right);
    CHECK(near(one[0].x, 0.3f)); // una sola: sin cambios
}

void test_distribute() {
    std::vector<LayoutPoint> p{{1, 0.0f, 0.5f}, {2, 0.1f, 0.5f}, {3, 0.15f, 0.5f}, {4, 1.0f, 0.5f}};
    layout_distribute(p, true);
    CHECK(near(p[0].x, 0.0f) && near(p[1].x, 1.0f / 3.0f) && near(p[2].x, 2.0f / 3.0f) && near(p[3].x, 1.0f));
    for (const auto& q : p) CHECK(near(q.y, 0.5f));
    // Se reparte por orden de posición, no de selección.
    std::vector<LayoutPoint> shuffled{{9, 0.8f, 0.0f}, {5, 0.0f, 0.0f}, {6, 0.2f, 0.0f}};
    layout_distribute(shuffled, true);
    CHECK(shuffled[0].id == 5 && shuffled[1].id == 6 && shuffled[2].id == 9);
    CHECK(near(shuffled[0].x, 0.0f) && near(shuffled[1].x, 0.4f) && near(shuffled[2].x, 0.8f));
    // En Y y con coordenadas fuera de 0..1.
    std::vector<LayoutPoint> v{{1, 0.3f, -1.0f}, {2, 0.3f, 0.2f}, {3, 0.3f, 3.0f}};
    layout_distribute(v, false);
    CHECK(near(v[1].y, 1.0f) && near(v[0].y, -1.0f) && near(v[2].y, 3.0f));
    std::vector<LayoutPoint> two{{1, 0.0f, 0.0f}, {2, 0.5f, 0.0f}};
    layout_distribute(two, true);
    CHECK(near(two[0].x, 0.0f) && near(two[1].x, 0.5f)); // menos de 3: sin cambios
}

void test_distribute_auto() {
    // Fila horizontal (dx >= dy): reparte en X.
    std::vector<LayoutPoint> row{{1, 0.0f, 0.5f}, {2, 0.1f, 0.5f}, {3, 1.0f, 0.5f}};
    layout_distribute_auto(row);
    CHECK(near(row[1].x, 0.5f) && near(row[1].y, 0.5f));
    // Columna (dy > dx), incluso con todas en la misma X: reparte en Y.
    std::vector<LayoutPoint> col{{1, 0.2f, 0.0f}, {2, 0.2f, 0.1f}, {3, 0.2f, 0.8f}, {4, 0.2f, 0.9f}};
    layout_distribute_auto(col);
    CHECK(near(col[0].y, 0.0f) && near(col[1].y, 0.3f) && near(col[2].y, 0.6f) && near(col[3].y, 0.9f));
    for (const auto& q : col) CHECK(near(q.x, 0.2f));
}

void test_space_by_step() {
    // Horizontal: la primera (por X) queda fija; las demás a i * paso sobre su fila.
    std::vector<LayoutPoint> row{{3, 0.9f, 0.7f}, {1, 0.2f, 0.4f}, {2, 0.5f, 0.1f}};
    layout_space_by_step(row, 0.1f, true);
    CHECK(row[0].id == 1 && near(row[0].x, 0.2f) && near(row[0].y, 0.4f));
    CHECK(row[1].id == 2 && near(row[1].x, 0.3f) && near(row[1].y, 0.4f));
    CHECK(row[2].id == 3 && near(row[2].x, 0.4f) && near(row[2].y, 0.4f));
    // Vertical: columna desde la más alta.
    std::vector<LayoutPoint> col{{1, 0.5f, 0.6f}, {2, 0.1f, 0.2f}};
    layout_space_by_step(col, 0.25f, false);
    CHECK(col[0].id == 2 && near(col[0].y, 0.2f) && near(col[1].y, 0.45f) && near(col[1].x, 0.1f));
    // Empate de coordenada: desempata por id. Menos de 2 puntos o paso <= 0: sin cambios.
    std::vector<LayoutPoint> tie{{9, 0.3f, 0.0f}, {4, 0.3f, 1.0f}};
    layout_space_by_step(tie, 0.2f, true);
    CHECK(tie[0].id == 4 && near(tie[1].x, 0.5f) && near(tie[1].y, 1.0f));
    std::vector<LayoutPoint> one{{1, 0.3f, 0.3f}};
    layout_space_by_step(one, 0.2f, true);
    CHECK(near(one[0].x, 0.3f));
    std::vector<LayoutPoint> zero{{1, 0.0f, 0.0f}, {2, 0.9f, 0.9f}};
    layout_space_by_step(zero, 0.0f, true);
    CHECK(near(zero[1].x, 0.9f));
}

void test_fit() {
    // Cuatro luminarias en la mitad izquierda: el encuadre las agranda y las centra.
    const LayoutFit f = layout_fit(0.1f, 0.2f, 0.3f, 0.4f, 1000.0f, 600.0f, 70.0f, 0.5f, 3.0f, 2.0f);
    CHECK(f.zoom >= 1.0f && f.zoom <= 2.0f);
    // El centro del rectángulo cae en el centro de la vista.
    const float cx = f.pan_x + 0.2f * 1000.0f * f.zoom, cy = f.pan_y + 0.3f * 600.0f * f.zoom;
    CHECK(near(cx, 500.0f, 0.5f) && near(cy, 300.0f, 0.5f));
    // Cabe con margen: las esquinas quedan dentro de la vista.
    const float left = f.pan_x + 0.1f * 1000.0f * f.zoom, right = f.pan_x + 0.3f * 1000.0f * f.zoom;
    const float top = f.pan_y + 0.2f * 600.0f * f.zoom, bottom = f.pan_y + 0.4f * 600.0f * f.zoom;
    CHECK(left >= 69.0f && right <= 931.0f && top >= 69.0f && bottom <= 531.0f);

    // Rectángulo enorme (luminarias muy dispersas, con coordenadas negativas): se aleja.
    const LayoutFit wide = layout_fit(-3.0f, -2.0f, 4.0f, 3.0f, 1000.0f, 600.0f, 70.0f, 0.5f, 3.0f, 2.0f);
    CHECK(near(wide.zoom, 0.5f));
    // Una sola luminaria (rectángulo degenerado): no se amplía más que el tope.
    const LayoutFit single = layout_fit(0.5f, 0.5f, 0.5f, 0.5f, 1000.0f, 600.0f, 70.0f, 0.5f, 3.0f, 2.0f);
    CHECK(near(single.zoom, 2.0f) && near(single.pan_x + 0.5f * 1000.0f * single.zoom, 500.0f, 0.5f));
}

void test_objects_persistence() {
    PatchManager patch;
    PresetManager presets;
    Cuelist cuelist;
    ShowSettings settings;

    LayoutObject label{LayoutObjectKind::Label, "Truss Frontal", 0.5f, -0.2f, 0.0f, 0.0f, 0xE6E6EBFFu, 0, {}};
    LayoutObject rect{LayoutObjectKind::Rect, "Tarima", 0.4f, 0.8f, 0.6f, 0.2f, 0x336699C8u, 0, {}};
    LayoutObject group{LayoutObjectKind::GroupButton, "Frentes", 1.5f, 0.1f, 0.12f, 0.07f, 0x2E7D5BFFu, 0, {1, 2, 3}};
    LayoutObject preset{LayoutObjectKind::PresetButton, "Cálido", 0.9f, 0.9f, 0.1f, 0.06f, 0xC9822BFFu, 12, {}};
    settings.layouts.front().objects = {label, rect, group, preset};

    ShowExtras extras;
    extras.settings = &settings;
    const auto json = serialize_show(patch, presets, cuelist, extras);
    PatchManager patch2;
    PresetManager presets2;
    Cuelist cuelist2;
    ShowSettings loaded;
    ShowExtras extras2;
    extras2.settings = &loaded;
    std::string error;
    CHECK(deserialize_show(json, patch2, presets2, cuelist2, &error, extras2));
    const auto& loaded_objects = loaded.layouts.front().objects;
    CHECK(loaded_objects.size() == 4 && loaded_objects == settings.layouts.front().objects); // incluye posiciones fuera de 0..1
    CHECK(loaded_objects[2].fixtures == std::vector<uint32_t>({1, 2, 3}) && loaded_objects[3].preset_id == 12);

    // Shows de otras versiones (sin objetos) siguen cargando, sin objetos.
    ShowSettings plain;
    ShowExtras extras_plain;
    extras_plain.settings = &plain;
    const auto old_json = serialize_show(patch, presets, cuelist, extras_plain);
    ShowSettings old_loaded;
    old_loaded.layouts.front().objects = {label};
    ShowExtras extras_old;
    extras_old.settings = &old_loaded;
    CHECK(deserialize_show(old_json, patch2, presets2, cuelist2, &error, extras_old) && old_loaded.layouts.front().objects.empty());

    // Objetos corruptos: se rechaza el show completo.
    for (const char* bad : {R"([{"kind":"nope","text":"x","x":0,"y":0,"w":0.1,"h":0.1}])",
                            R"([{"kind":"rect","text":"x","x":1e9,"y":0,"w":0.1,"h":0.1}])",
                            R"([{"kind":"group","text":"x","x":0,"y":0,"w":0.1,"h":0.1}])",
                            R"({"kind":"label"})"}) {
        auto corrupt = serialize_show(patch, presets, cuelist, extras);
        auto parsed = json::parse(bad);
        CHECK(parsed.has_value());
        json::Value settings_copy = *corrupt.find("settings");
        json::Value layout_copy = json::Value::object();
        layout_copy.set("id", 1);
        layout_copy.set("name", "General");
        layout_copy.set("objects", *parsed);
        json::Value layouts_copy = json::Value::array();
        layouts_copy.push_back(std::move(layout_copy));
        settings_copy.set("layouts", std::move(layouts_copy));
        corrupt.set("settings", std::move(settings_copy));
        ShowSettings untouched;
        untouched.layouts.front().objects = {rect};
        ShowExtras extras_bad;
        extras_bad.settings = &untouched;
        CHECK(!deserialize_show(corrupt, patch2, presets2, cuelist2, &error, extras_bad) && !error.empty());
        CHECK(untouched.layouts.front().objects.size() == 1); // el estado anterior no se toca
    }

    LayoutObjectKind kind{};
    CHECK(layout_object_kind_from_name("group", kind) && kind == LayoutObjectKind::GroupButton && !layout_object_kind_from_name("x", kind));
    CHECK(layout_object_kind_name(LayoutObjectKind::PresetButton) == "preset");
}

void test_snap_and_align_first() {
    CHECK(layout_snap(0.26f, 0.25f) == 0.25f && layout_snap(0.40f, 0.25f) == 0.5f && layout_snap(0.33f, 0.0f) == 0.33f);
    std::vector<LayoutPoint> p{{1, 0.2f, 0.7f}, {2, 0.9f, 0.1f}, {3, 0.5f, 0.4f}};
    layout_align_to_first(p, true);
    CHECK(p[1].y == 0.7f && p[2].y == 0.7f && p[2].x == 0.5f);
    layout_align_to_first(p, false);
    CHECK(p[1].x == 0.2f && p[2].x == 0.2f);
    std::vector<LayoutPoint> d{{1, 0.0f, 0.0f}, {2, 0.9f, 0.3f}, {3, 1.0f, 0.5f}, {4, 0.1f, 0.2f}};
    layout_distribute_between_ends(d);
    CHECK(d[0].x == 0.0f && d[3].x == 0.1f && std::fabs(d[1].x - 0.0333333f) < 1e-4f && d[1].y == 0.3f);
}

} // namespace

int main() {
    test_snap_and_align_first();
    test_align();
    test_distribute();
    test_distribute_auto();
    test_space_by_step();
    test_fit();
    test_objects_persistence();
    if (g_failures) {
        std::fprintf(stderr, "%d fallo(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_layout: OK");
    return EXIT_SUCCESS;
}
