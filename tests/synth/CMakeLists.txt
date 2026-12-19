solstice_add_test(synth SOURCES AssetDecoderTests.cpp EffectRackTests.cpp FilterProcessorTests.cpp LocalAssetResolverTests.cpp SourceProcessorTests.cpp)
target_compile_definitions(solstice_tests_synth PRIVATE SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(solstice_tests_synth
    PRIVATE
        solstice_preset
        solstice_juce
        solstice_juce_headers
)

solstice_add_test(synth NAME performance SOURCES PerformanceTests.cpp)
target_link_libraries(solstice_tests_performance PRIVATE solstice_preset solstice_juce solstice_juce_headers)

solstice_add_test(synth
    NAME synth_local_assets
    SOURCES LocalAssetTests.cpp
    LABELS localassets
)
target_link_libraries(solstice_tests_synth_local_assets PRIVATE solstice_preset solstice_win)
set_tests_properties(solstice_tests_synth_local_assets PROPERTIES SKIP_RETURN_CODE 77)
