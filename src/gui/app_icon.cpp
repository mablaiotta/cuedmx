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

#include "cuedmx/gui/app_icon.hpp"

#include <algorithm>
#include <cmath>

namespace cuedmx::gui {

namespace {

struct Rgba {
    float r = 0, g = 0, b = 0, a = 0; // premultiplicado
};

// Pinta `src` (color recto con opacidad `alpha`) sobre `dst` premultiplicado.
void over(Rgba& dst, float r, float g, float b, float alpha) {
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    dst.r = r * alpha + dst.r * (1.0f - alpha);
    dst.g = g * alpha + dst.g * (1.0f - alpha);
    dst.b = b * alpha + dst.b * (1.0f - alpha);
    dst.a = alpha + dst.a * (1.0f - alpha);
}

bool in_rounded_rect(float u, float v, float x0, float y0, float x1, float y1, float radius) {
    if (u < x0 || u > x1 || v < y0 || v > y1) return false;
    const float cx = std::clamp(u, x0 + radius, x1 - radius);
    const float cy = std::clamp(v, y0 + radius, y1 - radius);
    return (u - cx) * (u - cx) + (v - cy) * (v - cy) <= radius * radius;
}

// Imagotipo de CueDMX: squircle #0A0D12; arco neón ámbar #E5A93C (trazo ~10 %, terminales redondeadas) abierto por arriba
// (de 60° a 300° pasando por abajo); en la apertura, un proyector cenital grafito #252836 cuya lente proyecta hacia el piso
// un haz cónico en degradé ámbar #F59E0B -> translúcido.
Rgba sample(float u, float v) {
    Rgba c;
    if (!in_rounded_rect(u, v, 0.02f, 0.02f, 0.98f, 0.98f, 0.24f)) return c;
    over(c, 0.039f, 0.051f, 0.071f, 1.0f); // #0A0D12

    constexpr float kPi = 3.14159265f;
    constexpr float kRadius = 0.36f, kStroke = 0.10f;
    const float dx = u - 0.5f, dy = v - 0.5f;
    const float rr = std::hypot(dx, dy);

    // Haz de luz (bajo el arco): nace en la lente y se abre hacia el piso, recortado por el interior del arco.
    constexpr float kLensY = 0.31f, kFloorY = 0.79f;
    if (v >= kLensY && v <= kFloorY && rr < kRadius - kStroke * 0.5f) {
        const float t = (v - kLensY) / (kFloorY - kLensY); // 0 en la lente, 1 en el piso
        const float half = 0.04f + t * 0.10f;
        const float ax = std::fabs(dx);
        if (ax <= half) {
            const float edge = std::clamp((half - ax) / 0.03f, 0.0f, 1.0f);
            const float core = 1.0f - std::clamp(ax / half, 0.0f, 1.0f) * 0.40f;
            over(c, 0.961f, 0.620f, 0.043f, (0.95f - t * 0.75f) * edge * core); // #F59E0B -> translúcido
        }
    }
    // Piso iluminado donde cae el haz.
    {
        const float du = dx / 0.15f, dv = (v - kFloorY) / 0.028f;
        if (du * du + dv * dv <= 1.0f) over(c, 0.961f, 0.620f, 0.043f, 0.45f);
    }
    // Arco: ángulo desde arriba en sentido horario; trazo entre 60° y 300° (por abajo) con terminales redondeadas.
    float theta = std::atan2(dx, -dy);
    if (theta < 0.0f) theta += 2.0f * kPi;
    constexpr float kA0 = kPi / 3.0f, kA1 = 5.0f * kPi / 3.0f;
    bool on_arc = theta >= kA0 && theta <= kA1 && std::fabs(rr - kRadius) <= kStroke * 0.5f;
    for (const float a : {kA0, kA1}) {
        const float ex = kRadius * std::sin(a), ey = -kRadius * std::cos(a);
        if (std::hypot(dx - ex, dy - ey) <= kStroke * 0.5f) on_arc = true;
    }
    if (on_arc) over(c, 0.898f, 0.663f, 0.235f, 1.0f); // #E5A93C

    // Proyector cenital en la apertura: soporte, carcasa grafito y lente cálida.
    if (in_rounded_rect(u, v, 0.485f, 0.10f, 0.515f, 0.17f, 0.01f)) over(c, 0.145f, 0.157f, 0.212f, 1.0f);
    if (in_rounded_rect(u, v, 0.40f, 0.16f, 0.60f, 0.30f, 0.05f)) over(c, 0.145f, 0.157f, 0.212f, 1.0f); // #252836
    {
        const float du = dx / 0.075f, dv = (v - 0.295f) / 0.024f;
        if (du * du + dv * dv <= 1.0f) over(c, 1.0f, 0.86f, 0.52f, 1.0f); // lente
    }
    return c;
}

// Ícono del conversor de librerías: una librería de origen (gris) → flecha ámbar → librería convertida (ámbar).
Rgba sample_converter(float u, float v) {
    Rgba c;
    if (!in_rounded_rect(u, v, 0.02f, 0.02f, 0.98f, 0.98f, 0.20f)) return c;
    over(c, 0.067f, 0.075f, 0.090f, 1.0f);
    const auto document = [&](float x0, float x1, float r, float g, float b, float line) {
        if (in_rounded_rect(u, v, x0, 0.24f, x1, 0.76f, 0.04f)) {
            over(c, r, g, b, 1.0f);
            for (int i = 0; i < 3; ++i) { // renglones del archivo
                const float y = 0.36f + 0.12f * static_cast<float>(i);
                if (in_rounded_rect(u, v, x0 + 0.04f, y, x1 - 0.04f - (i == 2 ? 0.05f : 0.0f), y + 0.045f, 0.01f)) over(c, line, line, line, 0.55f);
            }
        }
    };
    document(0.10f, 0.36f, 0.30f, 0.32f, 0.38f, 1.0f);
    document(0.64f, 0.90f, 0.96f, 0.72f, 0.24f, 0.10f);
    if (in_rounded_rect(u, v, 0.39f, 0.47f, 0.53f, 0.53f, 0.02f)) over(c, 0.96f, 0.72f, 0.24f, 1.0f); // cuerpo de la flecha
    if (u >= 0.50f && u <= 0.61f && std::fabs(v - 0.5f) <= 0.11f * (0.61f - u) / 0.11f) over(c, 0.96f, 0.72f, 0.24f, 1.0f); // punta
    return c;
}

std::vector<uint8_t> render_icon(int size, Rgba (*sampler)(float, float)) {
    size = std::max(size, 1);
    constexpr int kSamples = 4; // 4 x 4 muestras por píxel
    std::vector<uint8_t> pixels(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4);
    const auto to_byte = [](float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            Rgba sum;
            for (int sy = 0; sy < kSamples; ++sy) {
                for (int sx = 0; sx < kSamples; ++sx) {
                    const float u = (static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSamples) / static_cast<float>(size);
                    const float v = (static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSamples) / static_cast<float>(size);
                    const Rgba s = sampler(u, v);
                    sum.r += s.r;
                    sum.g += s.g;
                    sum.b += s.b;
                    sum.a += s.a;
                }
            }
            constexpr float kInv = 1.0f / (kSamples * kSamples);
            const float a = sum.a * kInv;
            uint8_t* p = pixels.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)) * 4;
            p[0] = to_byte(a > 0.0f ? sum.r * kInv / a : 0.0f);
            p[1] = to_byte(a > 0.0f ? sum.g * kInv / a : 0.0f);
            p[2] = to_byte(a > 0.0f ? sum.b * kInv / a : 0.0f);
            p[3] = to_byte(a);
        }
    }
    return pixels;
}

} // namespace

std::vector<uint8_t> render_app_icon(int size) { return render_icon(size, sample); }
std::vector<uint8_t> render_converter_icon(int size) { return render_icon(size, sample_converter); }

} // namespace cuedmx::gui
