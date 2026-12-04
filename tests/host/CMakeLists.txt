solstice_add_test(host SOURCES Smoke.cpp)
target_compile_definitions(solstice_tests_host PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
