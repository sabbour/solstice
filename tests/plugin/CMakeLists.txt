solstice_add_test(plugin
    SOURCES PluginEditorTests.cpp PluginStateTests.cpp ProcessorTests.cpp ../editor/RouteCurveFileTests.cpp
        ../editor/ExpressionCurveFileTests.cpp)
target_link_libraries(
    solstice_tests_plugin
    PRIVATE solstice_juce solstice_editor solstice_preset)

set(solstice_vst3_path_header
    "${CMAKE_CURRENT_BINARY_DIR}/SolsticeVST3Path.h")
file(GENERATE
    OUTPUT "${solstice_vst3_path_header}"
    CONTENT
        "inline constexpr char solsticeVst3Path[] = R\"solstice($<TARGET_FILE:SolsticeVST3_VST3>)solstice\";\n")

add_executable(solstice_tests_plugin_host
    HostLoadTests.cpp
    ${PROJECT_SOURCE_DIR}/tests/DoctestMain.cpp)
target_include_directories(solstice_tests_plugin_host
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(solstice_tests_plugin_host
    PRIVATE doctest::doctest solstice_juce solstice_plugin solstice_preset)
add_dependencies(solstice_tests_plugin_host SolsticeVST3_VST3)
add_test(
    NAME solstice_tests_plugin_host
    COMMAND solstice_tests_plugin_host)
