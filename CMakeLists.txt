# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
cmake_minimum_required(VERSION 3.21.1)

project(instaprobe VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTORCC ON)

option(INSTAPROBE_BUILD_TESTS "Build unit tests" ON)
# Update check: GitHub "latest release" endpoint of the repository that publishes the app.
set(INSTAPROBE_UPDATE_URL "https://api.github.com/repos/bitcrushtesting/instaprobeapp/releases/latest"
    CACHE STRING "Release API endpoint for the update check (empty disables it)")
# Usage statistics and problem reports go to <url>/usage and <url>/reports
# (docs/TELEMETRY.md), only with the user's consent. Empty: the app has no
# report server; reports can still be saved to a file.
set(INSTAPROBE_TELEMETRY_URL "https://bitcrushtesting.com/api/telemetry/v1"
    CACHE STRING "Base URL for usage statistics and problem reports (empty = none)")

# Svg: the icons are SVG; linking it makes deployment bundle the image plugin.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Svg Network Quick QuickControls2 Multimedia SerialPort Protobuf HttpServer)
if(INSTAPROBE_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

qt_standard_project_setup(REQUIRES 6.8 I18N_SOURCE_LANGUAGE en I18N_TRANSLATED_LANGUAGES de)

# Sources shared with the firmware (ip_frame codec, CAN protocol header).
# A copy lives in external/common (see external/common/README.md); a
# firmware checkout next to this repository (../common) or
# -DINSTAPROBE_COMMON_DIR=<path> can be used instead.
set(INSTAPROBE_COMMON_DIR "" CACHE PATH "Directory containing ip_frame/ and can_proto/ shared with the firmware")
if(NOT INSTAPROBE_COMMON_DIR)
    foreach(candidate ${CMAKE_CURRENT_SOURCE_DIR}/external/common
                      ${CMAKE_CURRENT_SOURCE_DIR}/../common)
        if(EXISTS ${candidate}/ip_frame/ip_frame.h AND EXISTS ${candidate}/can_proto/instaprobe_can.h)
            set(INSTAPROBE_COMMON_DIR ${candidate} CACHE PATH "" FORCE)
            break()
        endif()
    endforeach()
endif()
if(NOT EXISTS ${INSTAPROBE_COMMON_DIR}/ip_frame/ip_frame.h)
    message(FATAL_ERROR "Shared firmware sources (ip_frame/, can_proto/) not found. Copy the firmware "
                        "repository's common/ to external/common, or set INSTAPROBE_COMMON_DIR.")
endif()
message(STATUS "Shared firmware sources: ${INSTAPROBE_COMMON_DIR}")
set(IP_FRAME_DIR ${INSTAPROBE_COMMON_DIR}/ip_frame)

# ---------------------------------------------------------------------------
# Core: import, alignment, planning, vision. No QML, unit tested.
add_library(instaprobe_core STATIC
    src/core/testpoint.h src/core/testpoint.cpp
    src/core/kicadimport.h src/core/kicadimport.cpp
    src/core/boardtransform.h src/core/boardtransform.cpp
    src/core/machineconfig.h src/core/machineconfig.cpp
    src/core/testplan.h src/core/testplan.cpp
    src/core/padfinder.h src/core/padfinder.cpp
    src/core/simview.h src/core/simview.cpp
    src/core/stm32rom.h src/core/stm32rom.cpp
    src/core/canupdater.h src/core/canupdater.cpp
)
# CAN protocol header shared with the gantry/main firmware.
target_include_directories(instaprobe_core PUBLIC src/core ${INSTAPROBE_COMMON_DIR}/can_proto)
target_link_libraries(instaprobe_core PUBLIC Qt6::Core Qt6::Gui)

# Protocol: control.proto is shared with the firmware (nanopb), the host side
# uses QtProtobuf so no libprotobuf/abseil is needed.
add_library(instaprobe_proto STATIC)
qt_add_protobuf(instaprobe_proto
    PROTO_FILES control.proto
)

# ---------------------------------------------------------------------------
qt_add_executable(appinstaprobe
    src/main.cpp
    ${IP_FRAME_DIR}/ip_frame.h ${IP_FRAME_DIR}/ip_frame.c
    icons/icons.qrc
)
target_include_directories(appinstaprobe PRIVATE ${IP_FRAME_DIR} src/app)

set(INSTAPROBE_APP_SOURCES
    src/app/appcontroller.h src/app/appcontroller.cpp
    src/app/machinesettings.h src/app/machinesettings.cpp
    src/app/testpointmodel.h src/app/testpointmodel.cpp
    src/app/teststepmodel.h src/app/teststepmodel.cpp
    src/app/logmodel.h src/app/logmodel.cpp
    src/app/machinelink.h src/app/machinelink.cpp
    src/app/seriallink.h src/app/seriallink.cpp
    src/app/firmwareupdater.h src/app/firmwareupdater.cpp
    src/app/simulatedlink.h src/app/simulatedlink.cpp
    src/app/machine.h src/app/machine.cpp
    src/app/headcamera.h src/app/headcamera.cpp
    src/app/testrunner.h src/app/testrunner.cpp
    src/app/apiserver.h src/app/apiserver.cpp
    src/app/updatechecker.h src/app/updatechecker.cpp
    src/app/telemetry.h src/app/telemetry.cpp
    src/app/protocol.h
)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

# Translations: i18n/instaprobe_<lang>.ts, compiled into the binary.
# Refresh after changing UI strings:  cmake --build <build> --target update_translations
find_package(Qt6 REQUIRED COMPONENTS LinguistTools)
qt_add_translations(TARGETS appinstaprobe instaprobe_core
    TS_FILE_BASE instaprobe
    TS_FILE_DIR i18n
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -no-obsolete -locations none
)

# Licence texts, shown in Settings > About.
qt_add_resources(appinstaprobe "licenses"
    PREFIX /licenses
    BASE ${CMAKE_CURRENT_SOURCE_DIR}
    FILES LICENSE LICENSES/LGPL-3.0.txt LICENSES/LGPL-2.1.txt LICENSES/THIRD_PARTY_NOTICES.txt
)

qt_add_qml_module(appinstaprobe
    URI Instaprobe
    VERSION 1.0
    SOURCES
        ${INSTAPROBE_APP_SOURCES}
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/HeaderBar.qml
        qml/FooterBar.qml
        qml/Sidebar.qml
        qml/ControlPanel.qml
        qml/MeasurementPanel.qml
        qml/KeyboardShortcuts.qml
        qml/ShortcutsDialog.qml
        qml/RunPanel.qml
        qml/PanelFrame.qml
        qml/IconButton.qml
        qml/CameraGrid.qml
        qml/CameraFeed.qml
        qml/BoardView.qml
        qml/DataTable.qml
        qml/Testpoints.qml
        qml/TestSteps.qml
        qml/LogView.qml
        qml/NotificationPanel.qml
        qml/ImportDialog.qml
        qml/AlignmentDialog.qml
        qml/SettingsDialog.qml
        qml/FirmwareDialog.qml
        qml/ConsentDialog.qml
        qml/ProblemReportDialog.qml
        qml/ProbeUartDialog.qml
        qml/DiagnosticsDialog.qml
        qml/NumberField.qml
)

# Application icon
if(APPLE)
    set(INSTAPROBE_ICNS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/instaprobe.icns)
    set_source_files_properties(${INSTAPROBE_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(appinstaprobe PRIVATE ${INSTAPROBE_ICNS})
elseif(WIN32)
    set(INSTAPROBE_ICO ${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/instaprobe.ico)
    configure_file(packaging/windows/instaprobe.rc.in ${CMAKE_CURRENT_BINARY_DIR}/instaprobe.rc @ONLY)
    target_sources(appinstaprobe PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/instaprobe.rc)
endif()

if(APPLE)
    set(INSTAPROBE_OUTPUT_NAME Instaprobe)  # Instaprobe.app
else()
    set(INSTAPROBE_OUTPUT_NAME instaprobe)
endif()

set_target_properties(appinstaprobe PROPERTIES
    # Scan only qml/ for imports during deployment; by default the whole
    # source dir is scanned, including build trees inside it (CPack's DMG
    # staging there links /Applications).
    QT_QML_ROOT_PATH ${CMAKE_CURRENT_SOURCE_DIR}/qml
    OUTPUT_NAME ${INSTAPROBE_OUTPUT_NAME}
    MACOSX_BUNDLE_GUI_IDENTIFIER com.bitcrushtesting.instaprobe
    MACOSX_BUNDLE_BUNDLE_NAME Instaprobe
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)
target_compile_definitions(appinstaprobe PRIVATE
    INSTAPROBE_VERSION="${PROJECT_VERSION}"
    INSTAPROBE_UPDATE_URL="${INSTAPROBE_UPDATE_URL}"
    INSTAPROBE_TELEMETRY_URL="${INSTAPROBE_TELEMETRY_URL}")

target_link_libraries(appinstaprobe PRIVATE
    instaprobe_core
    instaprobe_proto
    Qt6::Core
    Qt6::Gui
    Qt6::Svg
    Qt6::Network
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Multimedia
    Qt6::SerialPort
    Qt6::Protobuf
    Qt6::HttpServer
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(instaprobe_core PRIVATE -Wall -Wextra)
    target_compile_options(appinstaprobe PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# Installation and packaging (see docs/PACKAGING.md)
include(GNUInstallDirs)
if(UNIX AND NOT APPLE)
    # Qt's deployment copies the Qt libraries next to the executable.
    set_target_properties(appinstaprobe PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
endif()

install(TARGETS appinstaprobe
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

option(INSTAPROBE_DEPLOY_QT "Bundle the Qt libraries, plugins and QML modules on install" ON)
if(INSTAPROBE_DEPLOY_QT)
    # windeployqt / macdeployqt / Qt's Linux deployment, driven by CMake.
    qt_generate_deploy_qml_app_script(
        TARGET appinstaprobe
        OUTPUT_SCRIPT INSTAPROBE_DEPLOY_SCRIPT
        NO_UNSUPPORTED_PLATFORM_ERROR
    )
    install(SCRIPT ${INSTAPROBE_DEPLOY_SCRIPT})
endif()

if(APPLE)
    set(INSTAPROBE_DATA_DIR ${INSTAPROBE_OUTPUT_NAME}.app/Contents/Resources)
elseif(WIN32)
    set(INSTAPROBE_DATA_DIR .)
    # MSVC runtime DLLs next to instaprobe.exe.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    include(InstallRequiredSystemLibraries)
else()
    set(INSTAPROBE_DATA_DIR ${CMAKE_INSTALL_DATADIR}/instaprobe)
    install(FILES packaging/linux/com.bitcrushtesting.instaprobe.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/linux/com.bitcrushtesting.instaprobe.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES packaging/icons/instaprobe.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
            RENAME com.bitcrushtesting.instaprobe.png)
endif()

# License, docs and the KiCad plugin travel with the application.
install(FILES LICENSE README.md docs/API.md docs/PROTOCOL.md docs/FT230X.md DESTINATION ${INSTAPROBE_DATA_DIR}/doc)
install(DIRECTORY LICENSES/ DESTINATION ${INSTAPROBE_DATA_DIR}/doc/licenses)
install(DIRECTORY kicad_plugin/ DESTINATION ${INSTAPROBE_DATA_DIR}/kicad_plugin
        PATTERN "tests" EXCLUDE PATTERN "__pycache__" EXCLUDE)

if(APPLE)
    # Must be the last install step: anything added to the bundle afterwards
    # breaks the seal.
    # Re-sign after deployment changed the bundle. Ad-hoc ("-") unless a
    # Developer ID is given (CODESIGN_IDENTITY env var at install time).
    install(CODE "set(INSTAPROBE_ENTITLEMENTS \"${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/entitlements.plist\")")
    install(CODE [[
        set(_identity "$ENV{CODESIGN_IDENTITY}")
        # Notarization needs the hardened runtime and a secure timestamp. Both
        # only work with a real Developer ID: ad-hoc signatures carry no team
        # ID, so the hardened runtime's library validation would refuse to
        # load the bundled Qt frameworks.
        set(_options --options runtime --timestamp)
        if(NOT _identity)
            set(_identity "-")
            set(_options --timestamp=none)
        endif()
        set(_bundle "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/Instaprobe.app")
        execute_process(COMMAND codesign --force --deep ${_options}
                                --entitlements "${INSTAPROBE_ENTITLEMENTS}"
                                --sign "${_identity}" "${_bundle}"
                        RESULT_VARIABLE _rc)
        if(NOT _rc EQUAL 0)
            message(FATAL_ERROR "codesign failed for ${_bundle}")
        endif()
    ]])
endif()

# CPack: NSIS installer + zip on Windows, DMG on macOS, tarball on Linux
# (the Linux AppImage is assembled from the same install tree, see
# packaging/linux/make-appimage.sh).
if(WIN32)
    set(INSTAPROBE_PACKAGE_PLATFORM windows-x64)
elseif(APPLE)
    list(LENGTH CMAKE_OSX_ARCHITECTURES _archs)
    if(_archs GREATER 1)
        set(INSTAPROBE_PACKAGE_PLATFORM macos-universal)
    else()
        set(INSTAPROBE_PACKAGE_PLATFORM macos-${CMAKE_SYSTEM_PROCESSOR})
    endif()
else()
    set(INSTAPROBE_PACKAGE_PLATFORM linux-${CMAKE_SYSTEM_PROCESSOR})
endif()

configure_file(LICENSE ${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt COPYONLY)
set(CPACK_PACKAGE_NAME Instaprobe)
set(CPACK_PACKAGE_VENDOR "Bitcrush QA FlexCo")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Control software for the instaprobe flying-probe tester")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_INSTALL_DIRECTORY Instaprobe)
set(CPACK_PACKAGE_FILE_NAME Instaprobe-${PROJECT_VERSION}-${INSTAPROBE_PACKAGE_PLATFORM})
set(CPACK_RESOURCE_FILE_LICENSE ${CMAKE_CURRENT_BINARY_DIR}/LICENSE.txt)
set(CPACK_PACKAGE_EXECUTABLES instaprobe Instaprobe)
set(CPACK_STRIP_FILES ON)
set(CPACK_POST_BUILD_SCRIPTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/cpack_cleanup.cmake)
if(WIN32)
    set(CPACK_GENERATOR NSIS ZIP)
    set(CPACK_NSIS_DISPLAY_NAME Instaprobe)
    set(CPACK_NSIS_PACKAGE_NAME "Instaprobe ${PROJECT_VERSION}")
    set(CPACK_NSIS_MUI_ICON ${INSTAPROBE_ICO})
    set(CPACK_NSIS_MUI_UNIICON ${INSTAPROBE_ICO})
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\instaprobe.exe")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY bin)
    set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY Instaprobe)
elseif(APPLE)
    set(CPACK_GENERATOR DragNDrop)
    set(CPACK_DMG_VOLUME_NAME Instaprobe)
else()
    set(CPACK_GENERATOR TGZ)
endif()
include(CPack)

# ---------------------------------------------------------------------------
if(INSTAPROBE_BUILD_TESTS)
    enable_testing()
    qt_add_executable(tst_core tests/tst_core.cpp)
    target_link_libraries(tst_core PRIVATE instaprobe_core Qt6::Test)
    target_compile_definitions(tst_core PRIVATE
        EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/examples")
    add_test(NAME tst_core COMMAND tst_core)
    set_tests_properties(tst_core PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Application logic against the simulator (no QML involved).
    qt_add_executable(tst_simulation
        tests/tst_simulation.cpp
        ${INSTAPROBE_APP_SOURCES}
        ${IP_FRAME_DIR}/ip_frame.c
    )
    target_include_directories(tst_simulation PRIVATE src/app ${IP_FRAME_DIR})
    target_link_libraries(tst_simulation PRIVATE
        instaprobe_core instaprobe_proto Qt6::Quick Qt6::Multimedia Qt6::SerialPort Qt6::Protobuf Qt6::HttpServer Qt6::Network Qt6::Test)
    target_compile_definitions(tst_simulation PRIVATE
        EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/examples" INSTAPROBE_VERSION="${PROJECT_VERSION}")
    add_test(NAME tst_simulation COMMAND tst_simulation)
    set_tests_properties(tst_simulation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 1200)

    # Firmware update: CAN updater against the real gantry bootloader (C,
    # simulated flash) and the STM32 ROM protocol against a simulated ROM.
    # Needs the gantry firmware sources, so it only runs where they exist.
    # e.g. -DINSTAPROBE_GANTRY_FW_DIR=<firmware checkout>/instaprobe_gantry
    set(INSTAPROBE_GANTRY_FW_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../instaprobe_gantry
        CACHE PATH "Gantry firmware sources (bootloader/bl.c) for tst_firmware")
    if(EXISTS ${INSTAPROBE_GANTRY_FW_DIR}/bootloader/bl.c)
        set(GANTRY_FW_DIR ${INSTAPROBE_GANTRY_FW_DIR})
        qt_add_executable(tst_firmware
            tests/tst_firmware.cpp
            ${GANTRY_FW_DIR}/bootloader/bl.c
        )
        target_include_directories(tst_firmware PRIVATE ${GANTRY_FW_DIR}/bootloader ${GANTRY_FW_DIR}/app)
        target_link_libraries(tst_firmware PRIVATE instaprobe_core Qt6::Test)
        add_test(NAME tst_firmware COMMAND tst_firmware)
        set_tests_properties(tst_firmware PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    else()
        message(STATUS "Gantry firmware sources not found: tst_firmware disabled")
    endif()

    # KiCad plugin (Python); the kipy adapter test is skipped without kicad-python.
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME kicad_plugin
                 COMMAND ${Python3_EXECUTABLE} -m unittest discover -s tests
                 WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/kicad_plugin)
    endif()

    add_executable(tst_ip_frame ${IP_FRAME_DIR}/test_ip_frame.c ${IP_FRAME_DIR}/ip_frame.c)
    add_test(NAME tst_ip_frame COMMAND tst_ip_frame)
endif()

qt_finalize_project()
