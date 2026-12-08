# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later

cmake_minimum_required(VERSION 3.25)
project(cuedmx VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# MSVC: runtime C++ estático (/MT) para que el portable .zip no necesite vcruntime140.dll ni el redistribuible de VC++.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

find_package(Threads REQUIRED)

add_library(cuedmx_core STATIC
    src/engine.cpp
    src/engine_remote.cpp
    src/core/universe_buffer.cpp
    src/core/ticker.cpp
    src/core/fixture.cpp
    src/core/patch_manager.cpp
    src/core/programmer.cpp
    src/core/command_parser.cpp
    src/core/preset.cpp
    src/core/cuelist.cpp
    src/core/playback_engine.cpp
    src/core/undo.cpp
    src/core/executor.cpp
    src/core/fixture_profile.cpp
    src/core/fx_engine.cpp
    src/core/sub_fixture.cpp
    src/core/layout_view.cpp
    src/core/layout_tools.cpp
    src/core/json.cpp
    src/core/showfile.cpp
    src/core/gdtf.cpp
    src/core/converter/converter.cpp
    src/core/converter/xml.cpp
    src/core/converter/format_xml.cpp
    src/core/converter/format_gdtf.cpp
    src/core/demo_show.cpp
    src/core/macro_manager.cpp
    src/core/shortcuts_manager.cpp
    src/net/web_server.cpp
    src/net/discovery.cpp
    src/net/artnet_sender.cpp
    src/net/sacn_sender.cpp
    src/net/osc_sender.cpp
    src/net/usb_dmx_sender.cpp
    src/core/usb_storage.cpp
    src/io/midi_input.cpp
    src/io/midi_output.cpp
    src/io/midi_mapping.cpp
)
target_include_directories(cuedmx_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(cuedmx_core PUBLIC Threads::Threads)

# CueDMX Remote: la SPA (src/net/remote/remote.{html,css,js}) se une en una sola página y se embebe como literales de
# < 16 KB (límite de MSVC), cortados en saltos de línea. configure_file solo reescribe la cabecera si el contenido cambia.
set(CUEDMX_REMOTE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/net/remote)
foreach(part remote.html remote.css remote.js)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CUEDMX_REMOTE_DIR}/${part})
endforeach()
file(READ ${CUEDMX_REMOTE_DIR}/remote.html remote_page)
file(READ ${CUEDMX_REMOTE_DIR}/remote.css remote_css)
file(READ ${CUEDMX_REMOTE_DIR}/remote.js remote_js)
string(REPLACE "@@CSS@@" "${remote_css}" remote_page "${remote_page}")
string(REPLACE "@@JS@@" "${remote_js}" remote_page "${remote_page}")
set(remote_literals "")
string(LENGTH "${remote_page}" remote_left)
while(remote_left GREATER 0)
    string(SUBSTRING "${remote_page}" 0 12000 remote_chunk)
    string(LENGTH "${remote_chunk}" remote_chunk_len)
    if(remote_chunk_len LESS remote_left)
        string(FIND "${remote_chunk}" "\n" remote_cut REVERSE)
        math(EXPR remote_chunk_len "${remote_cut} + 1")
        string(SUBSTRING "${remote_page}" 0 ${remote_chunk_len} remote_chunk)
    endif()
    string(APPEND remote_literals "    R\"CUEDMX_UI(${remote_chunk})CUEDMX_UI\"\n")
    string(SUBSTRING "${remote_page}" ${remote_chunk_len} -1 remote_page)
    string(LENGTH "${remote_page}" remote_left)
endwhile()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/remote_ui.hpp.tmp
    "#pragma once\n#include <string_view>\nnamespace cuedmx::net {\n"
    "inline constexpr std::string_view kRemoteIndexHtml =\n${remote_literals};\n}\n")
configure_file(${CMAKE_CURRENT_BINARY_DIR}/remote_ui.hpp.tmp
               ${CMAKE_CURRENT_BINARY_DIR}/generated/cuedmx/net/remote_ui.hpp COPYONLY)
target_include_directories(cuedmx_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

# MIDI en Linux: ALSA (secuenciador), solo en Linux/BSD (nunca en macOS ni Windows). Si falta libasound2-dev, la entrada y
# la salida MIDI compilan como no disponibles. Los includes de ALSA están protegidos con __linux__ && CUEDMX_HAS_ALSA.
if(UNIX AND NOT APPLE)
    find_package(ALSA)
    if(ALSA_FOUND)
        target_link_libraries(cuedmx_core PUBLIC ALSA::ALSA)
        target_compile_definitions(cuedmx_core PUBLIC CUEDMX_HAS_ALSA)
    else()
        message(STATUS "ALSA no encontrado: la entrada MIDI no estará disponible (apt install libasound2-dev)")
    endif()
endif()

if(MSVC)
    target_compile_options(cuedmx_core PUBLIC /W4 /permissive- /utf-8)
else()
    target_compile_options(cuedmx_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

# macOS: std::jthread / std::stop_token (Ticker, servidor web) siguen siendo "experimentales" en libc++ y requieren
# -fexperimental-library (Apple Clang 15+ / LLVM 18+). Se activa solo si el compilador lo admite.
if(APPLE)
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag(-fexperimental-library CUEDMX_HAS_EXPERIMENTAL_LIBRARY)
    if(CUEDMX_HAS_EXPERIMENTAL_LIBRARY)
        target_compile_options(cuedmx_core PUBLIC -fexperimental-library)
        target_link_options(cuedmx_core PUBLIC -fexperimental-library)
    endif()
endif()

if(WIN32)
    target_compile_definitions(cuedmx_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
    # PUBLIC: se propaga a cuedmx-engine y cuedmx-gui sin tener que repetirlo en cada target.
    target_link_libraries(cuedmx_core PUBLIC ws2_32 winmm iphlpapi advapi32)
endif()

add_executable(cuedmx-converter src/converter_main.cpp)
target_link_libraries(cuedmx-converter PRIVATE cuedmx_core)

add_executable(cuedmx-engine src/main.cpp)
target_link_libraries(cuedmx-engine PRIVATE cuedmx_core)

option(CUEDMX_BUILD_TESTS "Compilar pruebas unitarias" ON)
if(CUEDMX_BUILD_TESTS)
    enable_testing()
    add_executable(test_executors tests/test_executors.cpp)
    target_link_libraries(test_executors PRIVATE cuedmx_core)
    add_test(NAME test_executors COMMAND test_executors)
    # El exportador de libreto vive en src/gui pero no usa ImGui: se prueba sin compilar la GUI.
    add_executable(test_script_notes tests/test_script_notes.cpp src/gui/script_exporter.cpp src/gui/script_pdf.cpp)
    target_link_libraries(test_script_notes PRIVATE cuedmx_core)
    add_test(NAME test_script_notes COMMAND test_script_notes)
    add_executable(test_patch tests/test_patch.cpp)
    target_link_libraries(test_patch PRIVATE cuedmx_core)
    add_test(NAME test_patch COMMAND test_patch)
    add_executable(test_programmer tests/test_programmer.cpp)
    target_link_libraries(test_programmer PRIVATE cuedmx_core)
    add_test(NAME test_programmer COMMAND test_programmer)
    add_executable(test_cuelist tests/test_cuelist.cpp)
    target_link_libraries(test_cuelist PRIVATE cuedmx_core)
    add_test(NAME test_cuelist COMMAND test_cuelist)
    add_executable(test_showfile tests/test_showfile.cpp)
    target_link_libraries(test_showfile PRIVATE cuedmx_core)
    add_test(NAME test_showfile COMMAND test_showfile)
    add_executable(test_gdtf tests/test_gdtf.cpp)
    target_link_libraries(test_gdtf PRIVATE cuedmx_core)
    add_test(NAME test_gdtf COMMAND test_gdtf)
    add_executable(test_sacn tests/test_sacn.cpp)
    target_link_libraries(test_sacn PRIVATE cuedmx_core)
    add_test(NAME test_sacn COMMAND test_sacn)
    add_executable(test_usb_storage tests/test_usb_storage.cpp)
    target_link_libraries(test_usb_storage PRIVATE cuedmx_core)
    add_test(NAME test_usb_storage COMMAND test_usb_storage)
    add_executable(test_usb_dmx tests/test_usb_dmx.cpp)
    target_link_libraries(test_usb_dmx PRIVATE cuedmx_core)
    add_test(NAME test_usb_dmx COMMAND test_usb_dmx)
    add_executable(test_midi_mapping tests/test_midi_mapping.cpp)
    target_link_libraries(test_midi_mapping PRIVATE cuedmx_core)
    add_test(NAME test_midi_mapping COMMAND test_midi_mapping)
    add_executable(test_fx_engine tests/test_fx_engine.cpp)
    target_link_libraries(test_fx_engine PRIVATE cuedmx_core)
    add_test(NAME test_fx_engine COMMAND test_fx_engine)
    add_executable(test_layout tests/test_layout.cpp)
    target_link_libraries(test_layout PRIVATE cuedmx_core)
    add_test(NAME test_layout COMMAND test_layout)
    add_executable(test_sub_fixtures tests/test_sub_fixtures.cpp)
    target_link_libraries(test_sub_fixtures PRIVATE cuedmx_core)
    add_test(NAME test_sub_fixtures COMMAND test_sub_fixtures)
    add_executable(test_command_line tests/test_command_line.cpp)
    target_link_libraries(test_command_line PRIVATE cuedmx_core)
    add_test(NAME test_command_line COMMAND test_command_line)
    add_executable(test_shortcuts tests/test_shortcuts.cpp)
    target_link_libraries(test_shortcuts PRIVATE cuedmx_core)
    add_test(NAME test_shortcuts COMMAND test_shortcuts)
    add_executable(test_converter tests/test_converter.cpp)
    target_link_libraries(test_converter PRIVATE cuedmx_core)
    add_test(NAME test_converter COMMAND test_converter)
    add_executable(test_remote tests/test_remote.cpp)
    target_link_libraries(test_remote PRIVATE cuedmx_core)
    add_test(NAME test_remote COMMAND test_remote)

    add_executable(test_discovery tests/test_discovery.cpp)
    target_link_libraries(test_discovery PRIVATE cuedmx_core)
    add_test(NAME test_discovery COMMAND test_discovery)
    set_tests_properties(test_discovery PROPERTIES TIMEOUT 60)
    add_executable(test_theater_simulation tests/test_theater_simulation.cpp)
    target_link_libraries(test_theater_simulation PRIVATE cuedmx_core)
    add_test(NAME test_theater_simulation COMMAND test_theater_simulation)
    set_tests_properties(test_theater_simulation PROPERTIES TIMEOUT 300)
    add_executable(test_stress_256_universes tests/test_stress_256_universes.cpp)
    target_link_libraries(test_stress_256_universes PRIVATE cuedmx_core)
    add_test(NAME test_stress_256_universes COMMAND test_stress_256_universes)
    set_tests_properties(test_stress_256_universes PROPERTIES TIMEOUT 300)
endif()

# --- cuedmx-gui: Dear ImGui (docking) + GLFW + OpenGL3 -------------------------------------------
option(CUEDMX_BUILD_GUI "Compilar cuedmx-gui (Dear ImGui + GLFW + OpenGL3)" ON)
if(CUEDMX_BUILD_GUI)
    include(FetchContent)
    find_package(OpenGL REQUIRED)

    find_package(glfw3 3.3 CONFIG QUIET)
    if(NOT glfw3_FOUND)
        message(STATUS "GLFW del sistema no encontrado: se compila GLFW 3.4 vía FetchContent")
        set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(glfw
            GIT_REPOSITORY https://github.com/glfw/glfw.git
            GIT_TAG 3.4
            GIT_SHALLOW TRUE
            SYSTEM)
        FetchContent_MakeAvailable(glfw)
    endif()

    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.92.9b-docking
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(imgui)

    # Dear ImGui como librería aparte: sus fuentes no heredan nuestros flags de advertencias.
    add_library(cuedmx_imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
        ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
    )
    target_include_directories(cuedmx_imgui SYSTEM PUBLIC
        ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${imgui_SOURCE_DIR}/misc/cpp)
    target_link_libraries(cuedmx_imgui PUBLIC glfw OpenGL::GL)

    # WIN32: subsistema gráfico en Windows (sin ventana de consola; en MinGW añade -mwindows). Se conserva `main()` como
    # punto de entrada: el CRT de MinGW lo llama también con -mwindows. cuedmx-engine sigue siendo de consola.
    add_executable(cuedmx-gui WIN32
        src/gui/main_gui.cpp
        src/gui/gui_app.cpp
        src/gui/fixture_editor.cpp
        src/gui/converter_panel.cpp
        src/gui/script_window.cpp
        src/gui/script_exporter.cpp
        src/gui/script_pdf.cpp
        src/gui/app_icon.cpp
        src/gui/look.cpp
    )
    target_link_libraries(cuedmx-gui PRIVATE cuedmx_core cuedmx_imgui)
    if(APPLE)
        # GLFW y OpenGL en macOS: frameworks del sistema. OpenGL está obsoleto desde macOS 10.14 pero sigue disponible.
        find_library(COCOA_LIB Cocoa REQUIRED)
        find_library(IOKIT_LIB IOKit REQUIRED)
        find_library(CORE_FOUNDATION CoreFoundation REQUIRED)
        find_library(OPENGL_LIB OpenGL REQUIRED)
        target_link_libraries(cuedmx-gui PRIVATE ${COCOA_LIB} ${IOKIT_LIB} ${CORE_FOUNDATION} ${OPENGL_LIB})
        target_compile_definitions(cuedmx-gui PRIVATE GL_SILENCE_DEPRECATION)
        target_compile_definitions(cuedmx_imgui PUBLIC GL_SILENCE_DEPRECATION)
    endif()
    if(TARGET test_theater_simulation)
        # La simulación de teatro prueba el cambio de vistas con la API real de ajustes de Dear ImGui (sin ventana ni GPU).
        target_link_libraries(test_theater_simulation PRIVATE cuedmx_imgui)
        target_compile_definitions(test_theater_simulation PRIVATE CUEDMX_TEST_IMGUI)
    endif()
    if(MSVC)
        target_link_options(cuedmx-gui PRIVATE /ENTRY:mainCRTStartup) # MSVC con /SUBSYSTEM:WINDOWS busca WinMain
    endif()
    if(WIN32)
        # Ícono del .exe (Explorador, barra de tareas); GLFW toma el recurso "GLFW_ICON" para sus ventanas.
        enable_language(RC)
        target_sources(cuedmx-gui PRIVATE src/gui/res/cuedmx.rc)
    endif()

    # cuedmx-converter sin argumentos abre una ventana ligera (ImGui + GLFW): sin motor, red ni temporizador.
    target_sources(cuedmx-converter PRIVATE src/gui/converter_gui.cpp src/gui/converter_panel.cpp src/gui/look.cpp src/gui/app_icon.cpp)
    target_link_libraries(cuedmx-converter PRIVATE cuedmx_imgui)
    target_compile_definitions(cuedmx-converter PRIVATE CUEDMX_CONVERTER_GUI)
    if(APPLE)
        target_link_libraries(cuedmx-converter PRIVATE ${COCOA_LIB} ${IOKIT_LIB} ${CORE_FOUNDATION} ${OPENGL_LIB})
        target_compile_definitions(cuedmx-converter PRIVATE GL_SILENCE_DEPRECATION)
    endif()

    # Regenera src/gui/res/cuedmx.ico desde render_app_icon() (no se compila por defecto; el .ico va versionado).
    add_executable(cuedmx-icon EXCLUDE_FROM_ALL src/gui/icon_tool.cpp src/gui/app_icon.cpp)
    target_link_libraries(cuedmx-icon PRIVATE cuedmx_core)

    # Manual de usuario embebido (Ayuda -> Manual). Literales de < 16 KB (límite de MSVC) cortados en saltos de
    # línea para no partir caracteres UTF-8; configure_file solo reescribe la cabecera si el contenido cambia.
    set(CUEDMX_MANUAL ${CMAKE_CURRENT_SOURCE_DIR}/docs/MANUAL_DE_USUARIO.md)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CUEDMX_MANUAL})
    file(READ ${CUEDMX_MANUAL} manual_text)
    set(manual_literals "")
    string(LENGTH "${manual_text}" manual_left)
    while(manual_left GREATER 0)
        string(SUBSTRING "${manual_text}" 0 12000 manual_chunk)
        string(LENGTH "${manual_chunk}" manual_chunk_len)
        if(manual_chunk_len LESS manual_left)
            string(FIND "${manual_chunk}" "\n" manual_cut REVERSE)
            math(EXPR manual_chunk_len "${manual_cut} + 1")
            string(SUBSTRING "${manual_text}" 0 ${manual_chunk_len} manual_chunk)
        endif()
        string(APPEND manual_literals "    R\"CUEDMX_MANUAL(${manual_chunk})CUEDMX_MANUAL\"\n")
        string(SUBSTRING "${manual_text}" ${manual_chunk_len} -1 manual_text)
        string(LENGTH "${manual_text}" manual_left)
    endwhile()
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/manual_text.hpp.tmp
        "#pragma once\n#include <string_view>\nnamespace cuedmx::gui {\n"
        "inline constexpr std::string_view kManualText =\n${manual_literals};\n}\n")
    configure_file(${CMAKE_CURRENT_BINARY_DIR}/manual_text.hpp.tmp
                   ${CMAKE_CURRENT_BINARY_DIR}/generated/cuedmx/gui/manual_text.hpp COPYONLY)
    target_include_directories(cuedmx-gui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
endif()

# Despliegue en Windows: tras cada build Release, cuedmx-gui.exe y cuedmx-engine.exe se actualizan en
# CueDMX_Windows/ (fixtures/, shows/ y docs/ solo aportan los archivos que falten; ver cmake/deploy_windows.cmake).
if(WIN32)
    set(CUEDMX_DEPLOY_DIR ${CMAKE_SOURCE_DIR}/CueDMX_Windows)
    set(deploy_binaries $<TARGET_FILE:cuedmx-engine> $<TARGET_FILE:cuedmx-converter>)
    if(CUEDMX_BUILD_GUI)
        list(APPEND deploy_binaries $<TARGET_FILE:cuedmx-gui>)
    endif()
    add_custom_target(deploy_windows ALL
        COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -DDEST=${CUEDMX_DEPLOY_DIR} -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
                "-DBINARIES=${deploy_binaries}" -P ${CMAKE_SOURCE_DIR}/cmake/deploy_windows.cmake
        COMMENT "Despliegue Release en CueDMX_Windows"
        VERBATIM)
    add_dependencies(deploy_windows cuedmx-engine cuedmx-converter)
    if(CUEDMX_BUILD_GUI)
        add_dependencies(deploy_windows cuedmx-gui)
    endif()
endif()

# Instalables (.deb / NSIS) con CPack; ver cmake/packaging.cmake.
include(cmake/packaging.cmake)
