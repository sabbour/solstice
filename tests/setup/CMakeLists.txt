solstice_add_test(setup SOURCES SetupTests.cpp SetupHelperCommandTests.cpp)
target_compile_definitions(solstice_tests_setup
    PRIVATE SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

solstice_add_test(
    setup
    NAME setup_realhost
    SOURCES RealHostTests.cpp
    LABELS realhost)
target_compile_definitions(solstice_tests_setup_realhost
    PRIVATE _CRT_SECURE_NO_WARNINGS)
