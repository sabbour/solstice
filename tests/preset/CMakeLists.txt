find_package(Python3 COMPONENTS Interpreter REQUIRED)

solstice_add_test(preset SOURCES CurveFileTests.cpp EffectChainFileTests.cpp PresetParserTests.cpp MultiModPresetTests.cpp EffectPresetTests.cpp)
target_compile_definitions(solstice_tests_preset PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

add_test(
    NAME schema_generator
    COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tools/schema/test_compile_schema.py"
)

add_test(
    NAME field_values_agreement
    COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tools/schema/test_field_values.py"
)
