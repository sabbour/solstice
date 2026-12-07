solstice_add_test(host SOURCES Smoke.cpp PresetReloadTests.cpp HostMidiTests.cpp)
target_link_libraries(solstice_tests_host PRIVATE solstice_preset)
target_compile_definitions(solstice_tests_host PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

solstice_add_test(host
    NAME host_realhost
    SOURCES RealHost.cpp
    LABELS realhost)
target_link_libraries(solstice_tests_host_realhost PRIVATE solstice_preset)
target_compile_definitions(solstice_tests_host_realhost PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    SOLSTICE_FACTORY_LIBRARY_TEST=1
    _CRT_SECURE_NO_WARNINGS)
