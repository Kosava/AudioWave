# CMakeLists.txt
# AudioWave — čist C++20 / Qt6 (Widgets). Gradi engine (miniaudio + FFmpeg), metapodatke
# (TagLib), jezgro (aw_core), GUI sa ugrađenim pluginovima (aw_gui), programe audiowave i
# audiowave-cli, zaglavlje za pluginove i testove. Radi na Linuxu i Windowsu (MSYS2 UCRT64,
# vidi packaging/windows/).
#
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAUDIOWAVE_BUILD_TESTS=ON
#   cmake --build build && ctest --test-dir build --output-on-failure
#   cmake --install build --prefix /usr
cmake_minimum_required(VERSION 3.24)
project(audiowave VERSION 0.4.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(AUDIOWAVE_BUILD_CORE "Build the C++/Qt6 core library and audiowave-cli" ON)
option(AUDIOWAVE_BUILD_GUI "Build the Qt6 Widgets player (audiowave), needs the core" ON)
option(AUDIOWAVE_BUILD_TESTS "Build the C++ test suites (Catch2 for the engine, QtTest for the core)" OFF)
# D-Bus (tray preko StatusNotifierItem, MPRIS, obaveštenja) postoji samo na Linuxu/BSD-u.
if(UNIX AND NOT APPLE)
    set(AW_DBUS_DEFAULT ON)
    set(AW_CLI_DEFAULT ON)
else()
    set(AW_DBUS_DEFAULT OFF)
    set(AW_CLI_DEFAULT OFF)
endif()
option(AUDIOWAVE_WITH_DBUS "Desktop integration over D-Bus: SNI tray, MPRIS, notifications" ${AW_DBUS_DEFAULT})
option(AUDIOWAVE_BUILD_CLI "Build audiowave-cli (terminal player, POSIX only)" ${AW_CLI_DEFAULT})

if(WIN32)
    # Windows zaglavlja: bez min/max makroa, samo osnovni API, UTF-16 (W) funkcije; M_PI iz <cmath>.
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _USE_MATH_DEFINES)
endif()

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavformat libavcodec libswresample libavutil)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib>=1.12)

if(AUDIOWAVE_BUILD_CORE)
    # Qt 6.4 je najstarija podržana verzija (Arch ima novije; i 6.11 radi).
    find_package(Qt6 6.4 REQUIRED COMPONENTS Core Network)
    pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3>=3.24)
    if(AUDIOWAVE_BUILD_GUI)
        find_package(Qt6 6.4 REQUIRED COMPONENTS Gui Widgets Svg Network)
        if(AUDIOWAVE_WITH_DBUS)
            find_package(Qt6 6.4 REQUIRED COMPONENTS DBus)
        endif()
    endif()
    if(AUDIOWAVE_BUILD_TESTS)
        find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
    endif()
    set(CMAKE_AUTOMOC ON)
endif()

if(AUDIOWAVE_BUILD_TESTS)
    enable_testing()
endif()

set(CMAKE_INSTALL_DOCDIR "share/doc/audiowave" CACHE PATH "Documentation directory")
include(GNUInstallDirs)
add_subdirectory(cpp)

# ---- instalacija (ostalo) --------------------------------------------------
if(AUDIOWAVE_BUILD_GUI AND AUDIOWAVE_BUILD_CORE)
    if(NOT WIN32)
        install(FILES data/audiowave.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES resources/audiowave.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    endif()
    # Zaglavlje za pisanje pluginova: #include <audiowave/plugin_api.h> (-I/usr/include/audiowave).
    install(FILES cpp/plugin_api/audiowave/plugin_api.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/audiowave/audiowave)
    install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
    install(DIRECTORY examples DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()
