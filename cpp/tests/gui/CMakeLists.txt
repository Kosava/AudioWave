# cpp/tests/gui/CMakeLists.txt
# QtTest testovi GUI-ja i pluginova (nastali prevodom ranijih Python testova). Rade sa QT_QPA_PLATFORM=offscreen.

set(AW_GUI_TESTS
    test_themes
    test_playlist_view
    test_player
    test_main_window
    test_desktop
    test_plugins
    test_lyrics
    test_radio_finder
    test_gamepad
    test_theme_creator
    test_radio_stream
    test_error_guard
    test_audio_ui
    test_mini_player
    test_library_view
)
# Samo Linux: test_desktop (D-Bus: tray, MPRIS, obaveštenja), test_gamepad (evdev) i
# test_radio_stream (lažni ICY server na POSIX soketima).
if(NOT AUDIOWAVE_WITH_DBUS)
    list(REMOVE_ITEM AW_GUI_TESTS test_desktop)
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(REMOVE_ITEM AW_GUI_TESTS test_gamepad test_radio_stream)
endif()

# Korisnički pluginovi za test_plugins (deljene biblioteke protiv <audiowave/plugin_api.h>, bez aw_gui).
set(AW_PLUGIN_API_DIR ${PROJECT_SOURCE_DIR}/cpp/plugin_api)
function(aw_test_plugin target source)
    add_library(${target} MODULE ${source})
    set_target_properties(${target} PROPERTIES PREFIX "" AUTOMOC ON)
    target_include_directories(${target} PRIVATE ${AW_PLUGIN_API_DIR})
    target_link_libraries(${target} PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
    target_compile_definitions(${target} PRIVATE ${ARGN})
    if(AW_HAVE_NO_GNU_UNIQUE)
        target_compile_options(${target} PRIVATE -fno-gnu-unique)
    endif()
endfunction()
# Bez GNU „unique“ simbola biblioteka može stvarno da se izbaci iz memorije (Clang ih ne pravi).
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-fno-gnu-unique AW_HAVE_NO_GNU_UNIQUE)
aw_test_plugin(aw_test_hello_one plugins/hello.cpp HELLO_VERSION="one")
aw_test_plugin(aw_test_hello_two plugins/hello.cpp HELLO_VERSION="two")
aw_test_plugin(aw_test_broken plugins/broken.cpp)
aw_test_plugin(aw_test_notplugin plugins/notplugin.cpp)
aw_test_plugin(aw_test_now_playing_file ${PROJECT_SOURCE_DIR}/examples/plugins/now-playing-file/now_playing_file.cpp)

# Zajednička zaglavlja (D-Bus i ICY pomoćnici samo gde se grade testovi koji ih koriste).
set(AW_GUI_TEST_HEADERS gui_support.h http_support.h ../core/test_support.h)
if(AUDIOWAVE_WITH_DBUS)
    list(APPEND AW_GUI_TEST_HEADERS dbus_support.h)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND AW_GUI_TEST_HEADERS icy_support.h)
endif()

foreach(name IN LISTS AW_GUI_TESTS)
    add_executable(${name} ${name}.cpp ${AW_GUI_TEST_HEADERS})
    target_include_directories(${name} PRIVATE ../core)
    target_link_libraries(${name} PRIVATE aw_gui Qt6::Test)
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    target_compile_definitions(${name} PRIVATE AW_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
    if(name STREQUAL "test_plugins")
        add_dependencies(${name} aw_test_hello_one aw_test_hello_two aw_test_broken aw_test_notplugin
                         aw_test_now_playing_file)
        target_compile_definitions(${name} PRIVATE
            AW_HELLO_ONE="$<TARGET_FILE:aw_test_hello_one>"
            AW_HELLO_TWO="$<TARGET_FILE:aw_test_hello_two>"
            AW_BROKEN="$<TARGET_FILE:aw_test_broken>"
            AW_NOTPLUGIN="$<TARGET_FILE:aw_test_notplugin>"
            AW_NOW_PLAYING_FILE="$<TARGET_FILE:aw_test_now_playing_file>"
            AW_EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
    endif()
    add_test(NAME gui_${name} COMMAND ${name})
    # Testovi ne smeju da zavise od računara na kome rade: bez ekrana i sesijske magistrale,
    # sopstveni HOME/XDG folderi (ne čitaju se prava podešavanja i teme), bez korisničkih
    # AUDIOWAVE_* promenljivih i bez Qt tema/stilova radnog okruženja.
    # Na Windowsu umesto XDG foldera važi AUDIOWAVE_HOME (inače bi testovi pisali u %APPDATA%).
    set(home ${CMAKE_CURRENT_BINARY_DIR}/test-home/${name})
    file(MAKE_DIRECTORY ${home})
    set_tests_properties(gui_${name} PROPERTIES
        TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/audiowave-tests-no-bus;HOME=${home};XDG_CONFIG_HOME=${home}/.config;XDG_DATA_HOME=${home}/.local/share;XDG_CACHE_HOME=${home}/.cache;XDG_STATE_HOME=${home}/.local/state;AUDIOWAVE_TRAY=;AUDIOWAVE_TRAY_SCROLL=;QT_QPA_PLATFORMTHEME=;QT_STYLE_OVERRIDE=;QT_SCALE_FACTOR=;QT_SCREEN_SCALE_FACTORS=;QT_FONT_DPI=;AUDIOWAVE_HOME=${home}/appdata")
endforeach()
