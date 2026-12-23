solstice_add_test(app SOURCES AuditionPianoTests.cpp EditorViewStateTests.cpp HostServiceTests.cpp InstrumentCatalogTests.cpp LaunchArgumentsTests.cpp LiveOutputViewTests.cpp MainWindowSetupTests.cpp OnboardingStateTests.cpp PanelStateRegistrationTests.cpp PresetBrowserRegistrationTests.cpp PresetCollectionsTests.cpp PresetLibraryTests.cpp PresetSessionTests.cpp PresetWiringTests.cpp PrismControllerTests.cpp PrismFoundationTests.cpp PrismLocalImportTests.cpp PrismMatchTests.cpp PrismModelCacheTests.cpp PrismYouTubeImportTests.cpp PrismYouTubeSearchTests.cpp RuntimeLoggingTests.cpp SaveAsRegistrationTests.cpp SoundpackControllerTests.cpp TopBarRegistrationTests.cpp UnsavedNavigationTests.cpp UpdateCheckTests.cpp WavetableCatalogTests.cpp)
# The editor state uses the UI fixtures, so the test links the JUCE object files.
target_link_libraries(solstice_tests_app PRIVATE solstice_juce)
target_compile_definitions(solstice_tests_app PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    SOLSTICE_JUCE_EXCEPTION_PROBE=L"$<TARGET_FILE:solstice_app_exception_probe>"
)
# The PRISM retry test calls separatePrismClip, so the test loads the pinned runtime and never the system copy.
add_custom_command(TARGET solstice_tests_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:solstice_onnxruntime>
        $<TARGET_FILE_DIR:solstice_tests_app>/onnxruntime.dll)

solstice_add_test(
    app
    NAME prism_separation_smoke
    SOURCES PrismSeparationSmoke.cpp
    NO_CTEST)
target_link_libraries(solstice_tests_prism_separation_smoke PRIVATE solstice_juce)
target_compile_definitions(solstice_tests_prism_separation_smoke PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_custom_command(TARGET solstice_tests_prism_separation_smoke POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:solstice_onnxruntime>
        $<TARGET_FILE_DIR:solstice_tests_prism_separation_smoke>/onnxruntime.dll
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${SOLSTICE_VC_RUNTIME_FILES}
        $<TARGET_FILE_DIR:solstice_tests_prism_separation_smoke>)

solstice_add_test(
    app
    NAME prism_note_analysis_smoke
    SOURCES PrismNoteAnalysisSmoke.cpp
    NO_CTEST)
target_link_libraries(solstice_tests_prism_note_analysis_smoke PRIVATE solstice_juce)
target_compile_definitions(solstice_tests_prism_note_analysis_smoke PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_custom_command(TARGET solstice_tests_prism_note_analysis_smoke POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:solstice_onnxruntime>
        $<TARGET_FILE_DIR:solstice_tests_prism_note_analysis_smoke>/onnxruntime.dll
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${SOLSTICE_VC_RUNTIME_FILES}
        $<TARGET_FILE_DIR:solstice_tests_prism_note_analysis_smoke>)

add_executable(solstice_app_exception_probe WIN32 JuceExceptionProbe.cpp)
target_link_libraries(solstice_app_exception_probe PRIVATE solstice_app solstice_juce)
add_dependencies(solstice_tests_app solstice_app_exception_probe)

add_executable(solstice_prism_synth_probe PrismSynthProbe.cpp)
target_link_libraries(solstice_prism_synth_probe PRIVATE solstice_app solstice_juce)
add_custom_command(TARGET solstice_prism_synth_probe POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:solstice_onnxruntime>
        $<TARGET_FILE_DIR:solstice_prism_synth_probe>/onnxruntime.dll)

add_executable(solstice_prism_factory_probe PrismSynthProbe.cpp)
target_link_libraries(solstice_prism_factory_probe PRIVATE solstice_app solstice_juce)
add_custom_command(TARGET solstice_prism_factory_probe POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:solstice_onnxruntime>
        $<TARGET_FILE_DIR:solstice_prism_factory_probe>/onnxruntime.dll)

add_executable(solstice_prism_render_probe PrismSynthProbe.cpp ${PROJECT_SOURCE_DIR}/src/app/PrismMatch.cpp)
target_compile_definitions(solstice_prism_render_probe PRIVATE SOLSTICE_PRISM_RENDER_ONLY=1)
target_include_directories(solstice_prism_render_probe PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(solstice_prism_render_probe PRIVATE solstice_host solstice_synth solstice_preset solstice_juce)

# Local PRISM diagnosis: renders an installed preset in Equator2.vst3.
add_executable(solstice_prism_vendor_probe PrismVendorProbe.cpp)
target_link_libraries(solstice_prism_vendor_probe PRIVATE solstice_app solstice_juce)
