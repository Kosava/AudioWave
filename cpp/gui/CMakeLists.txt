# cpp/gui/CMakeLists.txt
# Qt Widgets GUI nad jezgrom (aw_core): teme, ikone, plejlista, plejer, glavni prozor, tray,
# MPRIS, Preferences, ekvilajzer, okvir za pluginove i ugrađeni pluginovi.
# Resursi (ikone, teme, base.qss) su u resources/ i ugrađuju se u program.

set(AW_RESOURCES_DIR ${PROJECT_SOURCE_DIR}/resources)
set(AW_PLUGIN_API_DIR ${PROJECT_SOURCE_DIR}/cpp/plugin_api)
set(AW_BUILTIN_PLUGINS_DIR ${PROJECT_SOURCE_DIR}/cpp/plugins/builtin)

add_library(aw_gui STATIC
    error_guard.cpp
    icons.cpp
    main_window.cpp
    themes/colors.cpp
    themes/palette.cpp
    themes/theme.cpp
    themes/theme_manager.cpp
    themes/wm_theme.cpp
    playlist/playlist_area.cpp
    playlist/playlist_filter.cpp
    playlist/playlist_mime.cpp
    playlist/playlist_model.cpp
    playlist/playlist_search.cpp
    playlist/playlist_tab_bar.cpp
    playlist/playlist_view.cpp
    playlist/compact_row_delegate.cpp
    playlist/station_icons.cpp
    player/cover_art.cpp
    player/player_bar.cpp
    player/radio_recorder.cpp
    player/music_services.cpp
    player/audio_monitor.cpp
    dialogs/audio_studio.cpp
    player/radio_tools.cpp
    player/seek_slider.cpp
    player/track_text.cpp
    player/up_next_panel.cpp
    player/volume_control.cpp
    dialogs/about_dialog.cpp
    dialogs/playlist_dialogs.cpp
    dialogs/shortcuts_dialog.cpp
    dialogs/track_info_dialog.cpp
    dialogs/tag_editor.cpp
    widgets/elided_label.cpp
    window/title_bar.cpp
    tray/tray.cpp
    tray/win_tray_wheel.cpp
    equalizer.cpp
    dialogs/preferences_dialog.cpp
    # faza 4: pluginovi (okvir) i ugrađeni pluginovi
    library/library_view.cpp
    library/home_view.cpp
    plugins/manifest.cpp
    plugins/plugin_context.cpp
    plugins/plugin_manager.cpp
    dialogs/plugin_manager_dialog.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/builtin_plugins.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/sleep-timer/sleep_timer.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/mini-player/mini_player.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/lyrics/lrc.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/lyrics/lrclib.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/lyrics/lyrics_store.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/lyrics/lyrics_panel.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/lyrics/lyrics_plugin.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/radio-finder/stations.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/radio-finder/radio_api.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/radio-finder/favicons.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/radio-finder/favorites.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/radio-finder/station_info.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/radio-finder/radio_panel.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/radio-finder/radio_finder_plugin.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/theme-creator/colormath.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/theme-creator/theme_editor.cpp
    ${AW_BUILTIN_PLUGINS_DIR}/theme-creator/theme_creator_plugin.cpp
)
# Linux: D-Bus (SNI tray, MPRIS, obaveštenja) i gamepad preko evdev-a.
if(AUDIOWAVE_WITH_DBUS)
    target_sources(aw_gui PRIVATE
        tray/sni_tray.cpp
        integration/mpris.cpp
        integration/notifications.cpp
        ${AW_BUILTIN_PLUGINS_DIR}/desktop/desktop_plugins.cpp)
    target_link_libraries(aw_gui PUBLIC Qt6::DBus)
    target_compile_definitions(aw_gui PUBLIC AW_HAVE_DBUS)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(aw_gui PRIVATE
        ${AW_BUILTIN_PLUGINS_DIR}/gamepad/linux_input.cpp
        ${AW_BUILTIN_PLUGINS_DIR}/gamepad/gamepad_mapper.cpp
        ${AW_BUILTIN_PLUGINS_DIR}/gamepad/gamepad_plugin.cpp)
    target_compile_definitions(aw_gui PUBLIC AW_HAVE_GAMEPAD)
    # X11: mini plejer proverava da li radi kompozitor (bez njega se prozor iseca po obliku kapsule).
    pkg_check_modules(XCB QUIET IMPORTED_TARGET xcb)
    if(XCB_FOUND)
        target_link_libraries(aw_gui PRIVATE PkgConfig::XCB)
        target_compile_definitions(aw_gui PRIVATE AW_HAVE_XCB)
    endif()
endif()
target_include_directories(aw_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${AW_PLUGIN_API_DIR} ${AW_BUILTIN_PLUGINS_DIR})
target_link_libraries(aw_gui PUBLIC aw_core Qt6::Gui Qt6::Widgets Qt6::Svg Qt6::Network)
target_compile_options(aw_gui PRIVATE -Wall -Wextra -Wpedantic)

file(GLOB AW_RESOURCE_FILES CONFIGURE_DEPENDS
    ${AW_RESOURCES_DIR}/audiowave.svg
    ${AW_RESOURCES_DIR}/icons/*.svg
    ${AW_RESOURCES_DIR}/themes/*.json
    ${AW_RESOURCES_DIR}/themes/*.qss)
# Statička biblioteka: resursi se registruju preko objektne biblioteke koja se linkuje u program i testove.
qt_add_resources(aw_gui aw_resources
    PREFIX "/"
    BASE ${AW_RESOURCES_DIR}
    FILES ${AW_RESOURCE_FILES}
    OUTPUT_TARGETS AW_RESOURCE_TARGETS)

# Manifesti ugrađenih pluginova (:/plugins/<id>/plugin.json).
file(GLOB AW_PLUGIN_MANIFESTS CONFIGURE_DEPENDS ${AW_BUILTIN_PLUGINS_DIR}/*/plugin.json)
if(NOT AUDIOWAVE_WITH_DBUS)
    list(FILTER AW_PLUGIN_MANIFESTS EXCLUDE REGEX "/(mpris|notifications)/plugin\\.json$")
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(FILTER AW_PLUGIN_MANIFESTS EXCLUDE REGEX "/gamepad/plugin\\.json$")
endif()
qt_add_resources(aw_gui aw_plugin_manifests
    PREFIX "/plugins"
    BASE ${AW_BUILTIN_PLUGINS_DIR}
    FILES ${AW_PLUGIN_MANIFESTS}
    OUTPUT_TARGETS AW_MANIFEST_TARGETS)

# Plejer sa prozorom.
# Na Windowsu: program bez konzole (WIN32), sa ikonom i podacima o verziji iz .rc fajla.
if(WIN32)
    configure_file(${PROJECT_SOURCE_DIR}/packaging/windows/audiowave.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/audiowave.rc @ONLY)
    add_executable(audiowave WIN32 ${PROJECT_SOURCE_DIR}/cpp/app/gui_main.cpp
                   ${CMAKE_CURRENT_BINARY_DIR}/audiowave.rc)
else()
    add_executable(audiowave ${PROJECT_SOURCE_DIR}/cpp/app/gui_main.cpp)
endif()
target_link_libraries(audiowave PRIVATE aw_gui)
target_compile_options(audiowave PRIVATE -Wall -Wextra -Wpedantic)
install(TARGETS audiowave RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
