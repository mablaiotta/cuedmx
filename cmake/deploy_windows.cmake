# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# CueDMX - despliegue de la build Release de Windows (se ejecuta con `cmake -P` desde el target deploy_windows).
#
# Variables: CONFIG (configuración compilada), DEST (carpeta destino), SOURCE_DIR (raíz del repositorio) y
# BINARIES (ejecutables separados por ';').
#  - Los ejecutables se actualizan siempre que cambien (copy_if_different).
#  - fixtures/, shows/ y docs/ solo aportan los archivos que faltan en el destino: los shows y perfiles editados
#    en la carpeta de distribución nunca se pisan.

if(NOT CONFIG STREQUAL "Release")
    return()
endif()

file(MAKE_DIRECTORY "${DEST}")

foreach(binary IN LISTS BINARIES)
    if(EXISTS "${binary}")
        get_filename_component(name "${binary}" NAME)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${binary}" "${DEST}/${name}" RESULT_VARIABLE result)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "deploy_windows: no se pudo copiar ${name} a ${DEST}")
        endif()
    endif()
endforeach()

foreach(folder IN ITEMS fixtures shows docs)
    file(GLOB_RECURSE files RELATIVE "${SOURCE_DIR}/${folder}" "${SOURCE_DIR}/${folder}/*")
    foreach(file IN LISTS files)
        if(NOT EXISTS "${DEST}/${folder}/${file}")
            get_filename_component(dir "${DEST}/${folder}/${file}" DIRECTORY)
            file(MAKE_DIRECTORY "${dir}")
            file(COPY_FILE "${SOURCE_DIR}/${folder}/${file}" "${DEST}/${folder}/${file}")
            message(STATUS "deploy_windows: + ${folder}/${file}")
        endif()
    endforeach()
endforeach()
