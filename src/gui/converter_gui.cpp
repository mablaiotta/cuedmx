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


#include "cuedmx/gui/converter_gui.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_stdlib.h>

#include <cfloat>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "cuedmx/gui/app_icon.hpp"
#include "cuedmx/gui/look.hpp"
#include "cuedmx/gui/converter_panel.hpp"
#include "cuedmx/version.hpp"

namespace cuedmx::gui {
namespace {

void draw(ConverterPanel& panel) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f); // la ventana ocupa todo el cuadro de la plataforma
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##converter", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);
    panel.draw();
    ImGui::End();
}

// Ícono de la ventana (barra de tareas / conmutador). macOS lo toma del bundle; GLFW 3.4 en Wayland no admite íconos.
void set_window_icon([[maybe_unused]] GLFWwindow* window) {
#if !defined(__APPLE__)
#if GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR == 4
    if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) return;
#endif
    constexpr int kSizes[] = {16, 32, 48, 64, 128};
    std::vector<std::vector<uint8_t>> pixels;
    std::vector<GLFWimage> images;
    for (const int size : kSizes) pixels.push_back(render_converter_icon(size));
    for (std::size_t i = 0; i < pixels.size(); ++i) images.push_back({kSizes[i], kSizes[i], pixels[i].data()});
    glfwSetWindowIcon(window, static_cast<int>(images.size()), images.data());
#endif
}

} // namespace

int run_converter_gui() {
    if (!glfwInit()) {
        std::fputs("No se pudo iniciar GLFW\n", stderr);
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE); // requerido por NSGL
    glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_SAMPLES, 0);
    const std::string title = std::string("CueDMX - Conversor de Librerías ") + cuedmx::kVersionString;
    GLFWwindow* window = glfwCreateWindow(680, 520, title.c_str(), nullptr, nullptr);
    if (!window) {
        std::fputs("No se pudo crear la ventana (¿hay entorno gráfico?)\n", stderr);
        glfwTerminate();
        return 1;
    }
    set_window_icon(window);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    float xscale = 1.0f, yscale = 1.0f;
    glfwGetWindowContentScale(window, &xscale, &yscale);
    const bool system_font = load_system_font(*io.Fonts); // sans-serif del sistema; si no hay, la fuente de Dear ImGui
    ImGui::GetStyle().FontSizeBase = system_font ? 15.0f : 16.0f;
    apply_base_theme(std::max(1.0f, xscale));
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    ConverterPanel state;
    while (!glfwWindowShouldClose(window)) {
        glfwWaitEventsTimeout(0.1);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        draw(state);
        ImGui::Render();
        int w = 0, h = 0;
        glfwGetFramebufferSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.06f, 0.07f, 0.08f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}

} // namespace cuedmx::gui
