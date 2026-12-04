solstice_add_test(preset SOURCES PresetParserTests.cpp)
target_compile_definitions(solstice_tests_preset PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
