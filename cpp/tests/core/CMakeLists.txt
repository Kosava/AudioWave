# cpp/tests/core/CMakeLists.txt
# QtTest testovi C++ jezgra (nastali prevodom ranijih Python testova).

set(AW_CORE_TESTS
    test_settings
    test_playlist
    test_formats
    test_search
    test_playback
    test_library
    test_integration
    test_audio_effects
    test_library_catalog
)

foreach(name IN LISTS AW_CORE_TESTS)
    add_executable(${name} ${name}.cpp test_support.h)
    target_link_libraries(${name} PRIVATE aw_core Qt6::Test)
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    add_test(NAME core_${name} COMMAND ${name})
    set(home ${CMAKE_CURRENT_BINARY_DIR}/test-home/${name})
    file(MAKE_DIRECTORY ${home})
    # Testovi nikad ne diraju pravu D-Bus sesiju ni podešavanja korisnika.
    set_tests_properties(core_${name} PROPERTIES
        TIMEOUT 120
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/audiowave-tests-no-bus;AUDIOWAVE_HOME=${home}")
endforeach()
