find_package(Python3 COMPONENTS Interpreter REQUIRED)

add_executable(solstice_factory_reference EXCLUDE_FROM_ALL FactoryReference.cpp)
target_link_libraries(solstice_factory_reference PRIVATE solstice_host solstice_juce)

solstice_add_test(host SOURCES Smoke.cpp PresetReloadTests.cpp HostMidiTests.cpp
    LiveOutputTests.cpp LiveAudioEngineTests.cpp LivePreviewTests.cpp DifferentialMetricTests.cpp
    DifferentialCampaign.cpp DifferentialCampaignTests.cpp DifferentialArtifactTests.cpp)
target_link_libraries(solstice_tests_host PRIVATE solstice_preset)
target_compile_definitions(solstice_tests_host PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

solstice_add_test(host
    NAME host_local_presets
    SOURCES LocalPresetTests.cpp
    LABELS localassets)
target_link_libraries(solstice_tests_host_local_presets PRIVATE solstice_preset solstice_win)
set_tests_properties(solstice_tests_host_local_presets PROPERTIES SKIP_RETURN_CODE 77)

solstice_add_test(host
    NAME host_realhost
    SOURCES RealHost.cpp
    LABELS realhost)
target_link_libraries(solstice_tests_host_realhost PRIVATE solstice_app solstice_preset)
target_compile_definitions(solstice_tests_host_realhost PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    _CRT_SECURE_NO_WARNINGS)

solstice_add_test(host NAME host_performance_realhost
    SOURCES PerformanceReference.cpp LABELS realhost)
target_include_directories(solstice_tests_host_performance_realhost PRIVATE "${PROJECT_SOURCE_DIR}/tests/performance")
target_link_libraries(solstice_tests_host_performance_realhost PRIVATE solstice_preset solstice_synth)
target_compile_definitions(solstice_tests_host_performance_realhost PRIVATE _CRT_SECURE_NO_WARNINGS)

solstice_add_test(host NAME host_differential
    SOURCES DifferentialProof.cpp DifferentialCampaign.cpp NO_CTEST)
target_link_libraries(solstice_tests_host_differential PRIVATE solstice_preset solstice_synth)
target_link_libraries(solstice_tests_host_differential PRIVATE solstice_version)
target_compile_definitions(solstice_tests_host_differential PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    _CRT_SECURE_NO_WARNINGS)
add_test(NAME host_effect_matrix COMMAND solstice_tests_host_differential
    "--test-case=effect matrix fixtures")
add_test(NAME host_source_matrix COMMAND solstice_tests_host_differential
    "--test-case=source matrix fixtures")
add_test(NAME host_route_398_width COMMAND solstice_tests_host_differential
    "--test-case=#398 Chorus Width fixtures preserve the retained inputs")
add_test(NAME host_route_398_fm COMMAND solstice_tests_host_differential
    "--test-case=#398 Macro FM fixtures preserve the retained inputs")
add_test(NAME host_route_398_filter2_dry_gain COMMAND solstice_tests_host_differential
    "--test-case=#398 Filter 2 dry-gain route matches a fixed send")
add_test(NAME host_route_398_math_quantise COMMAND solstice_tests_host_differential
    "--test-case=#398 Math Quantise route matches a fixed resolution")
set_tests_properties(host_route_398_filter2_dry_gain host_route_398_math_quantise
    PROPERTIES LABELS localassets SKIP_RETURN_CODE 77)
add_test(NAME host_route_398_lfo_fade COMMAND solstice_tests_host_differential
    "--test-case=#398 LFO Fade route matches a fixed Fade without assets")
add_test(NAME differential_modulation_close
    COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/differential/test_modulation_close.py")
add_test(NAME host_effect_routing_state_probe
    COMMAND "${Python3_EXECUTABLE}" -B
    "${PROJECT_SOURCE_DIR}/tools/vst3-probe/test_effect_routing_state.py")
