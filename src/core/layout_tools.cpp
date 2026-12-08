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


#include "cuedmx/core/layout_tools.hpp"

#include <algorithm>
#include <cmath>

namespace cuedmx::core {

void layout_align(std::span<LayoutPoint> points, LayoutAlign mode) noexcept {
    if (points.size() < 2) return;
    const bool on_y = mode == LayoutAlign::Top || mode == LayoutAlign::MiddleY || mode == LayoutAlign::Bottom;
    float lo = on_y ? points[0].y : points[0].x, hi = lo, sum = 0.0f;
    for (const auto& p : points) {
        const float v = on_y ? p.y : p.x;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        sum += v;
    }
    const float target = mode == LayoutAlign::Top || mode == LayoutAlign::Left      ? lo
                         : mode == LayoutAlign::Bottom || mode == LayoutAlign::Right ? hi
                                                                                     : sum / static_cast<float>(points.size());
    for (auto& p : points) (on_y ? p.y : p.x) = target;
}

void layout_distribute(std::span<LayoutPoint> points, bool along_x) noexcept {
    if (points.size() < 3) return;
    std::stable_sort(points.begin(), points.end(),
                     [&](const LayoutPoint& a, const LayoutPoint& b) { return along_x ? a.x < b.x : a.y < b.y; });
    const float first = along_x ? points.front().x : points.front().y, last = along_x ? points.back().x : points.back().y;
    const float step = (last - first) / static_cast<float>(points.size() - 1);
    for (std::size_t i = 0; i < points.size(); ++i) (along_x ? points[i].x : points[i].y) = first + step * static_cast<float>(i);
}

void layout_distribute_auto(std::span<LayoutPoint> points) noexcept {
    if (points.size() < 3) return;
    const auto [min_x, max_x] = std::minmax_element(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.x < b.x; });
    const auto [min_y, max_y] = std::minmax_element(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.y < b.y; });
    layout_distribute(points, max_x->x - min_x->x >= max_y->y - min_y->y);
}

void layout_space_by_step(std::span<LayoutPoint> points, float step, bool horizontal) noexcept {
    if (points.size() < 2 || !(step > 0.0f)) return;
    std::stable_sort(points.begin(), points.end(), [&](const LayoutPoint& a, const LayoutPoint& b) {
        const float ka = horizontal ? a.x : a.y, kb = horizontal ? b.x : b.y;
        return ka != kb ? ka < kb : a.id < b.id;
    });
    const float x0 = points.front().x, y0 = points.front().y;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const float offset = step * static_cast<float>(i);
        points[i].x = horizontal ? x0 + offset : x0;
        points[i].y = horizontal ? y0 : y0 + offset;
    }
}

void layout_align_to_first(std::span<LayoutPoint> points, bool match_y) noexcept {
    if (points.size() < 2) return;
    const float target = match_y ? points.front().y : points.front().x;
    for (auto& p : points) (match_y ? p.y : p.x) = target;
}

void layout_distribute_between_ends(std::span<LayoutPoint> points) noexcept {
    if (points.size() < 3) return;
    const float first = points.front().x;
    const float step = (points.back().x - first) / static_cast<float>(points.size() - 1);
    for (std::size_t i = 1; i + 1 < points.size(); ++i) points[i].x = first + step * static_cast<float>(i);
}

float layout_snap(float value, float step) noexcept {
    return step > 0.0f ? std::round(value / step) * step : value;
}

LayoutFit layout_fit(float min_x, float min_y, float max_x, float max_y, float view_w, float view_h, float margin_px, float zoom_min,
                     float zoom_max, float zoom_cap) noexcept {
    const float bw = std::max(max_x - min_x, 1e-4f), bh = std::max(max_y - min_y, 1e-4f);
    const float zx = std::max(view_w - 2.0f * margin_px, 1.0f) / (bw * view_w);
    const float zy = std::max(view_h - 2.0f * margin_px, 1.0f) / (bh * view_h);
    LayoutFit fit;
    fit.zoom = std::clamp(std::round(std::min({zx, zy, zoom_cap}) * 100.0f) / 100.0f, zoom_min, zoom_max);
    const float cx = (min_x + max_x) * 0.5f, cy = (min_y + max_y) * 0.5f;
    fit.pan_x = view_w * 0.5f - cx * view_w * fit.zoom;
    fit.pan_y = view_h * 0.5f - cy * view_h * fit.zoom;
    return fit;
}

} // namespace cuedmx::core
