# SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
# SPDX-License-Identifier: AGPL-3.0-or-later
# CueDMX - instalables con CPack: .deb (Linux) y NSIS .exe (Windows). El .dmg de macOS y los portables salen de
# scripts/package_macos.sh y scripts/package_portable.sh (ver .github/workflows/release.yml).
#   cpack --config build/CPackConfig.cpack -G DEB   |   -G NSIS

set(CPACK_PACKAGE_NAME "cuedmx")
set(CPACK_PACKAGE_VENDOR "Cue Suite")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Consola de iluminación escénica DMX (Art-Net, sACN, USB)")
set(CPACK_PACKAGE_CONTACT "Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>")
set(CPACK_RESOURCE_FILE_LICENSE ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE)
set(CPACK_PACKAGE_FILE_NAME "CueDMX_${CMAKE_SYSTEM_NAME}_v${PROJECT_VERSION}")

set(cuedmx_tools cuedmx-engine cuedmx-converter)
if(CUEDMX_BUILD_GUI)
    list(APPEND cuedmx_tools cuedmx-gui)
endif()

if(WIN32)
    install(TARGETS ${cuedmx_tools} RUNTIME DESTINATION bin)
    install(DIRECTORY fixtures DESTINATION .)
    install(DIRECTORY docs DESTINATION . PATTERN "screenshots" EXCLUDE)
    install(FILES LICENSE README.md README.es.md THIRD_PARTY_NOTICES.md DESTINATION .)
    set(CPACK_PACKAGE_FILE_NAME "CueDMX_Windows_v${PROJECT_VERSION}_setup")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "CueDMX")
    set(CPACK_NSIS_DISPLAY_NAME "CueDMX ${PROJECT_VERSION}")
    set(CPACK_NSIS_MUI_ICON ${CMAKE_CURRENT_SOURCE_DIR}/src/gui/res/cuedmx.ico)
    set(CPACK_NSIS_MUI_UNIICON ${CMAKE_CURRENT_SOURCE_DIR}/src/gui/res/cuedmx.ico)
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\cuedmx-gui.exe")
    set(CPACK_NSIS_MODIFY_PATH OFF)
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    # La app usa rutas relativas (fixtures/, shows/): el acceso directo arranca en Documentos\CueDMX (carpeta escribible).
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "
        CreateDirectory \\\"$DOCUMENTS\\\\CueDMX\\\\shows\\\"
        IfFileExists \\\"$DOCUMENTS\\\\CueDMX\\\\fixtures\\\\*.*\\\" +2 0
        CopyFiles /SILENT \\\"$INSTDIR\\\\fixtures\\\" \\\"$DOCUMENTS\\\\CueDMX\\\"
        WriteRegStr HKCR \\\"CueDMX.Show\\\" \\\"\\\" \\\"Show de CueDMX\\\"
        WriteRegStr HKCR \\\"CueDMX.Show\\\\DefaultIcon\\\" \\\"\\\" \\\"$INSTDIR\\\\bin\\\\cuedmx-gui.exe,0\\\"
        WriteRegStr HKCR \\\"CueDMX.Show\\\\shell\\\\open\\\\command\\\" \\\"\\\" '\\\"$INSTDIR\\\\bin\\\\cuedmx-gui.exe\\\" \\\"%1\\\"'
        WriteRegStr HKCR \\\".json\\\\OpenWithProgids\\\" \\\"CueDMX.Show\\\" \\\"\\\"
        System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
    ")
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "
        DeleteRegKey HKCR \\\"CueDMX.Show\\\"
        DeleteRegValue HKCR \\\".json\\\\OpenWithProgids\\\" \\\"CueDMX.Show\\\"
    ")
    set(CPACK_NSIS_CREATE_ICONS_EXTRA "
        SetOutPath \\\"$DOCUMENTS\\\\CueDMX\\\"
        CreateShortCut \\\"$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\CueDMX.lnk\\\" \\\"$INSTDIR\\\\bin\\\\cuedmx-gui.exe\\\"
        CreateShortCut \\\"$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\Conversor de Librerías.lnk\\\" \\\"$INSTDIR\\\\bin\\\\cuedmx-converter.exe\\\"
        CreateShortCut \\\"$DESKTOP\\\\CueDMX.lnk\\\" \\\"$INSTDIR\\\\bin\\\\cuedmx-gui.exe\\\"
    ")
    set(CPACK_NSIS_DELETE_ICONS_EXTRA "
        Delete \\\"$SMPROGRAMS\\\\$START_MENU\\\\CueDMX.lnk\\\"
        Delete \\\"$SMPROGRAMS\\\\$START_MENU\\\\Conversor de Librerías.lnk\\\"
        Delete \\\"$DESKTOP\\\\CueDMX.lnk\\\"
    ")
    set(CPACK_GENERATOR NSIS)
elseif(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
    install(TARGETS ${cuedmx_tools} RUNTIME DESTINATION lib/cuedmx)
    # Lanzadores en /usr/bin: ejecutan desde ~/.local/share/cuedmx (ver packaging/linux/launcher.sh.in).
    foreach(tool IN LISTS cuedmx_tools)
        string(REPLACE "cuedmx-gui" "cuedmx" launcher_name ${tool})
        set(TOOL ${tool})
        configure_file(packaging/linux/launcher.sh.in ${CMAKE_BINARY_DIR}/launchers/${launcher_name} @ONLY)
        install(PROGRAMS ${CMAKE_BINARY_DIR}/launchers/${launcher_name} DESTINATION bin)
    endforeach()
    install(DIRECTORY fixtures docs DESTINATION share/cuedmx PATTERN "screenshots" EXCLUDE)
    install(FILES packaging/linux/cuedmx.desktop DESTINATION share/applications)
    install(FILES LICENSE DESTINATION share/doc/cuedmx RENAME copyright)
    install(FILES THIRD_PARTY_NOTICES.md DESTINATION share/doc/cuedmx)
    install(PROGRAMS scripts/install_udev_rules.sh DESTINATION share/cuedmx)
    if(CUEDMX_BUILD_GUI)
        # Íconos PNG: se generan con cuedmx-icon (mismo render procedimental de la app) como parte del build normal.
        set(icon_outputs "")
        foreach(size 16 32 48 64 128 256)
            set(png ${CMAKE_BINARY_DIR}/icons/${size}x${size}/cuedmx.png)
            add_custom_command(OUTPUT ${png}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/icons/${size}x${size}
                COMMAND cuedmx-icon ${png} ${size}
                DEPENDS cuedmx-icon VERBATIM)
            list(APPEND icon_outputs ${png})
            install(FILES ${png} DESTINATION share/icons/hicolor/${size}x${size}/apps)
        endforeach()
        add_custom_target(cuedmx_icons ALL DEPENDS ${icon_outputs})
    endif()
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
    set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/mablaiotta/cuedmx")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_GENERATOR DEB)
endif()

include(CPack)
