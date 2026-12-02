# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.21)

project(QQVia VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_library(qqvia_core STATIC
    src/core/definition.cpp
    src/core/definition.h
    src/core/definitionstore.cpp
    src/core/definitionstore.h
    src/core/demo.cpp
    src/core/demo.h
    src/core/hid.cpp
    src/core/hid.h
    src/core/keycodes.cpp
    src/core/keycodes.h
    src/core/macros.cpp
    src/core/macros.h
    src/core/via.cpp
    src/core/via.h
    data/qqvia.qrc
)

target_include_directories(qqvia_core PUBLIC src)
target_link_libraries(qqvia_core PUBLIC Qt6::Core Qt6::Gui)
target_compile_definitions(qqvia_core PUBLIC
    QQVIA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    QQVIA_VERSION="${PROJECT_VERSION}"
)

add_executable(qqvia
    src/main.cpp
    src/ui/keyboardview.cpp
    src/ui/keyboardview.h
    src/ui/keycodepicker.cpp
    src/ui/keycodepicker.h
    src/ui/mainwindow.cpp
    src/ui/mainwindow.h
    src/ui/theme.cpp
    src/ui/theme.h
    src/ui/uicommon.cpp
    src/ui/uicommon.h
)
target_link_libraries(qqvia PRIVATE qqvia_core Qt6::Widgets)

option(QQVIA_SYSTEM_THEME_DEFAULT
       "Start with the system Qt theme instead of the built-in dark theme" ON)
if(QQVIA_SYSTEM_THEME_DEFAULT)
    target_compile_definitions(qqvia PRIVATE QQVIA_SYSTEM_THEME_DEFAULT=1)
endif()

add_executable(qqvia_coretest tools/coretest.cpp)
target_link_libraries(qqvia_coretest PRIVATE qqvia_core)

include(GNUInstallDirs)
set(CMAKE_INSTALL_DOCDIR ${CMAKE_INSTALL_DATADIR}/doc/qqvia)

install(TARGETS qqvia RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/org.qqvia.QQVia.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES packaging/org.qqvia.QQVia.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES data/qqvia.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps
        RENAME org.qqvia.QQVia.png)
install(FILES data/qqvia.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME org.qqvia.QQVia.svg)
install(FILES data/qqvia-symbolic.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME org.qqvia.QQVia-symbolic.svg)
install(DIRECTORY definitions/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/qqvia/definitions)
install(FILES README.md LICENSE THIRD_PARTY_NOTICES.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR})
install(DIRECTORY LICENSES/
        DESTINATION ${CMAKE_INSTALL_DOCDIR}/LICENSES)
install(FILES data/README.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR}
        RENAME data-README.md)
install(DIRECTORY docs/
        DESTINATION ${CMAKE_INSTALL_DOCDIR})
