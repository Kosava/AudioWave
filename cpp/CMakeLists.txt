# cpp/CMakeLists.txt
# Native part: miniaudio (output), FFmpeg (decoding), engine library, metadata,
# C++/Qt6 core (aw_core), audiowave-cli, Qt Widgets GUI (aw_gui, audiowave) and tests.

# ---- miniaudio -----------------------------------------------------------
add_library(aw_miniaudio STATIC engine/miniaudio_impl.c)
target_include_directories(aw_miniaudio SYSTEM PUBLIC third_party)
target_compile_definitions(aw_miniaudio PUBLIC
    MA_NO_DECODING MA_NO_ENCODING MA_NO_GENERATION
    MA_NO_RESOURCE_MANAGER MA_NO_NODE_GRAPH MA_NO_ENGINE)
target_link_libraries(aw_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX)
    target_link_libraries(aw_miniaudio PUBLIC m)
endif()

# ---- engine library ------------------------------------------------------
add_library(aw_engine STATIC engine/decoder.cpp engine/engine.cpp engine/equalizer.cpp)
target_include_directories(aw_engine PUBLIC engine)
target_link_libraries(aw_engine PUBLIC PkgConfig::FFMPEG PRIVATE aw_miniaudio)
target_compile_options(aw_engine PRIVATE -Wall -Wextra -Wpedantic)

# ---- metadata (TagLib + FFmpeg) -----------------------------------------
add_library(aw_metadata STATIC metadata/tag_reader.cpp metadata/cover_reader.cpp)
target_include_directories(aw_metadata PUBLIC metadata)
target_link_libraries(aw_metadata PUBLIC PkgConfig::TAGLIB PkgConfig::FFMPEG)
target_compile_options(aw_metadata PRIVATE -Wall -Wextra)

# ---- C++/Qt6 core --------------------------------------------------------
if(AUDIOWAVE_BUILD_CORE)
    add_library(aw_core STATIC
        core/app/logging.cpp
        core/app/single_instance.cpp
        core/util/atomic_write.cpp
        core/util/file_stat.cpp
        core/util/log.cpp
        core/util/natural_sort.cpp
        core/util/time_format.cpp
        core/model/formats.cpp
        core/model/track.cpp
        core/settings/config.cpp
        core/settings/paths.cpp
        core/settings/plugin_settings.cpp
        core/playlist/availability.cpp
        core/playlist/commands.cpp
        core/playlist/history.cpp
        core/playlist/manager.cpp
        core/playlist/playlist.cpp
        core/playlist/search.cpp
        core/playlist/sorting.cpp
        core/playlist/serializers/awpl.cpp
        core/playlist/serializers/base.cpp
        core/playlist/serializers/io.cpp
        core/playlist/serializers/m3u.cpp
        core/playlist/serializers/pls.cpp
        core/playback/audio_effects.cpp
        core/playback/controller.cpp
        core/playback/equalizer_curve.cpp
        core/playback/native_engine.cpp
        core/playback/player_api.cpp
        core/playback/playlist_player.cpp
        core/playback/queue.cpp
        core/playback/waveform.cpp
        core/session/session_store.cpp
        core/library/folder_scan.cpp
        core/library/library_catalog.cpp
        core/library/listening.cpp
        core/library/library_database.cpp
        core/library/library_service.cpp
        core/library/library_search.cpp
        core/library/metadata_service.cpp
        core/library/scan_job.cpp
        core/library/tag_data.cpp
        core/library/tag_edit.cpp
    )
    target_include_directories(aw_core PUBLIC core)
    target_link_libraries(aw_core
        PUBLIC Qt6::Core Qt6::Network aw_engine aw_metadata
        PRIVATE PkgConfig::SQLITE3)
    target_compile_definitions(aw_core PUBLIC
        QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII
        AW_VERSION="${PROJECT_VERSION}")
    target_compile_options(aw_core PRIVATE -Wall -Wextra -Wpedantic)

    # Plejer u terminalu nad jezgrom (bez prozora; korisno za proveru zvuka i skripte). POSIX terminal.
    if(AUDIOWAVE_BUILD_CLI)
        add_executable(audiowave-cli app/cli_main.cpp)
        target_link_libraries(audiowave-cli PRIVATE aw_core)
        target_compile_options(audiowave-cli PRIVATE -Wall -Wextra -Wpedantic)
        install(TARGETS audiowave-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()

    # Glavni prozor: biblioteka aw_gui (sa ugrađenim pluginovima) i program audiowave.
    if(AUDIOWAVE_BUILD_GUI)
        add_subdirectory(gui)
    endif()
endif()

# ---- tests ---------------------------------------------------------------
if(AUDIOWAVE_BUILD_TESTS)
    find_package(Catch2 3 QUIET)
    if(Catch2_FOUND)
        add_executable(aw_engine_tests
            tests/test_ring_buffer.cpp
            tests/test_decoder.cpp
            tests/test_engine.cpp
            tests/test_equalizer.cpp
            tests/test_dsp.cpp
            tests/test_metadata.cpp)
        target_link_libraries(aw_engine_tests PRIVATE aw_engine aw_metadata Catch2::Catch2WithMain)
        include(Catch)
        # Testovi zvuka u realnom vremenu ([realtime]) rade sami, da ih opterećenje drugih testova ne ometa.
        catch_discover_tests(aw_engine_tests TEST_SPEC "~[realtime]")
        catch_discover_tests(aw_engine_tests TEST_SPEC "[realtime]" PROPERTIES RUN_SERIAL TRUE)
    else()
        message(STATUS "Catch2 3 not found: engine tests (aw_engine_tests) are skipped")
    endif()

    if(AUDIOWAVE_BUILD_CORE)
        add_subdirectory(tests/core)
        if(AUDIOWAVE_BUILD_GUI)
            add_subdirectory(tests/gui)
        endif()
    endif()
endif()
