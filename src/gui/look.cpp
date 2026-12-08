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


#include "cuedmx/gui/look.hpp"

#include <imgui.h>

#include <algorithm>
#include <fstream>
#include <iterator>

namespace cuedmx::gui {

bool load_system_font(ImFontAtlas& atlas) {
    static constexpr const char* kCandidates[] = {
#if defined(_WIN32)
        "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf",
#elif defined(__APPLE__)
        "/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf",
#else
        "/usr/share/fonts/inter/Inter-Regular.ttf", "/usr/share/fonts/truetype/inter/Inter-Regular.ttf",
        "/usr/share/fonts/TTF/Roboto-Regular.ttf", "/usr/share/fonts/truetype/roboto/Roboto-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
    };
    for (const char* path : kCandidates) {
        if (!std::ifstream(path, std::ios::binary).good()) continue;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.RasterizerDensity = 1.0f;
        if (!atlas.AddFontFromFileTTF(path, 0.0f, &cfg)) continue;
        ImFontConfig fallback;
        fallback.MergeMode = true; // símbolos que la TTF no trae (flechas, viñetas...)
        atlas.AddFontDefaultVector(&fallback);
        return true;
    }
    return false;
}

namespace {
constexpr ImVec4 hex(unsigned rgb, float alpha = 1.0f) {
    return ImVec4(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                  static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}
} // namespace

void apply_base_theme(float dpi) {
    ImGuiStyle& style = ImGui::GetStyle();
    const float font_base = style.FontSizeBase;
    style = ImGuiStyle();
    style.FontSizeBase = font_base;
    ImGui::StyleColorsDark();
    style.WindowRounding = 6.0f;
    style.ChildRounding = 6.0f;
    style.FrameRounding = 5.0f;
    style.PopupRounding = 6.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 4.0f;
    style.TabRounding = 6.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.ScrollbarSize = 13.0f;
    style.GrabMinSize = 11.0f;
    style.WindowPadding = ImVec2(10, 10);
    style.FramePadding = ImVec2(10, 6);
    style.ItemSpacing = ImVec2(8, 8);
    style.ItemInnerSpacing = ImVec2(6, 6);
    style.CellPadding = ImVec2(6, 4);
    style.SeparatorTextBorderSize = 1.0f;
    const ImVec4 accent = hex(0xF59E0B);
    const ImVec4 cyan = hex(0x06B6D4); // cian de la suite Cue
    const auto accent_a = [&](float a) { return ImVec4(accent.x, accent.y, accent.z, a); };
    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = hex(0xF4F4F5);
    c[ImGuiCol_TextDisabled] = hex(0x6B6B76);
    c[ImGuiCol_WindowBg] = hex(0x090B10);
    c[ImGuiCol_ChildBg] = hex(0x10141D);
    c[ImGuiCol_PopupBg] = hex(0x111827, 0.98f);
    c[ImGuiCol_Border] = hex(0x1E293B);
    c[ImGuiCol_FrameBg] = hex(0x1E293B);
    c[ImGuiCol_FrameBgHovered] = hex(0x334155);
    c[ImGuiCol_FrameBgActive] = cyan;
    c[ImGuiCol_TitleBg] = hex(0x0F172A);
    c[ImGuiCol_TitleBgActive] = hex(0x1E293B);
    c[ImGuiCol_MenuBarBg] = hex(0x0F172A);
    c[ImGuiCol_ScrollbarBg] = hex(0x090B10, 0.6f);
    c[ImGuiCol_ScrollbarGrab] = hex(0x3F3F46);
    c[ImGuiCol_ScrollbarGrabHovered] = hex(0x52525B);
    c[ImGuiCol_ScrollbarGrabActive] = hex(0x71717A);
    c[ImGuiCol_CheckMark] = cyan;
    c[ImGuiCol_SliderGrab] = accent;
    c[ImGuiCol_SliderGrabActive] = cyan;
    c[ImGuiCol_Button] = hex(0x2F2F35);
    c[ImGuiCol_ButtonHovered] = hex(0x3F3F46);
    c[ImGuiCol_ButtonActive] = hex(0x52525B);
    c[ImGuiCol_Header] = accent_a(0.24f);
    c[ImGuiCol_HeaderHovered] = accent_a(0.38f);
    c[ImGuiCol_HeaderActive] = accent_a(0.52f);
    c[ImGuiCol_Separator] = hex(0x1E293B);
    c[ImGuiCol_Tab] = hex(0x0D1117);
    c[ImGuiCol_TabHovered] = hex(0x253347);
    c[ImGuiCol_TabSelected] = hex(0x1E293B);
    c[ImGuiCol_TabSelectedOverline] = hex(0x00F0FF);
    c[ImGuiCol_TabDimmed] = hex(0x0D1117);
    c[ImGuiCol_TabDimmedSelected] = hex(0x1E293B);
    c[ImGuiCol_TabDimmedSelectedOverline] = hex(0x06B6D4);
    c[ImGuiCol_TextSelectedBg] = accent_a(0.35f);
    c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_NavWindowingHighlight] = ImVec4(0, 0, 0, 0);
    style.ScaleAllSizes(dpi);
    style.FontScaleDpi = dpi;
}

} // namespace cuedmx::gui
