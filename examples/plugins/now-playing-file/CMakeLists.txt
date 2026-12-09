# examples/plugins/now-playing-file/CMakeLists.txt
# Primer korisničkog plugina za AudioWave (C++/Qt6, plugin API 2).
#
#   cmake -B build -G Ninja && cmake --build build
#
# Zaglavlje <audiowave/plugin_api.h> instalira paket audiowave (/usr/include/audiowave);
# iz izvornog koda projekta: -DAUDIOWAVE_PLUGIN_API_DIR=<projekat>/cpp/plugin_api.
cmake_minimum_required(VERSION 3.24)
project(now_playing_file LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets)

if(NOT AUDIOWAVE_PLUGIN_API_DIR)
    find_path(AUDIOWAVE_PLUGIN_API_DIR audiowave/plugin_api.h PATH_SUFFIXES audiowave REQUIRED)
endif()

add_library(now-playing-file MODULE now_playing_file.cpp)
set_target_properties(now-playing-file PROPERTIES PREFIX "")   # now-playing-file.so, kao u plugin.json
target_include_directories(now-playing-file PRIVATE ${AUDIOWAVE_PLUGIN_API_DIR})
target_link_libraries(now-playing-file PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)

# GCC bi napravio GNU „unique“ simbole (Qt meta-tipovi), zbog kojih glibc nikad ne izbacuje
# biblioteku iz memorije. Bez njih isključen plugin stvarno oslobađa memoriju (Clang ih ne pravi).
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-fno-gnu-unique HAVE_NO_GNU_UNIQUE)
if(HAVE_NO_GNU_UNIQUE)
    target_compile_options(now-playing-file PRIVATE -fno-gnu-unique)
endif()
