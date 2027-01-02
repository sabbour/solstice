solstice_add_test(app SOURCES AuditionPianoTests.cpp EditorViewStateTests.cpp HostServiceTests.cpp InstrumentCatalogTests.cpp LaunchArgumentsTests.cpp LiveOutputViewTests.cpp MainWindowSetupTests.cpp OnboardingStateTests.cpp PanelStateRegistrationTests.cpp PresetBrowserRegistrationTests.cpp PresetCollectionsTests.cpp PresetLibraryTests.cpp PresetSessionTests.cpp PresetWiringTests.cpp PrismControllerTests.cpp PrismFoundationTests.cpp PrismHeadlessTests.cpp PrismLocalImportTests.cpp PrismMatchTests.cpp PrismModelCacheTests.cpp PrismRefinementTests.cpp PrismYouTubeImportTests.cpp PrismYouTubeSearchTests.cpp RuntimeLoggingTests.cpp SaveAsRegistrationTests.cpp SoundpackControllerTests.cpp TopBarRegistrationTests.cpp UnsavedNavigationTests.cpp UpdateCheckTests.cpp WavetableCatalogTests.cpp ../editor/RouteCurveFileTests.cpp)
# The editor state uses the UI fixtures, so the test links the JUCE object files.
target_link_libraries(solstice_tests_app PRIVATE solstice_juce)
target_compile_definitions(solstice_tests_app PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    SOLSTICE_JUCE_EXCEPTION_PROBE=L"$<TARGET_FILE:solstice_app_exception_probe>"
)
# The PRISM retry test calls separatePrismClip, so the test loads the pinned runtime and never the system copy.
function(solstice_stage_onnxruntime target)
    if (WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:solstice_onnxruntime>
                $<TARGET_FILE_DIR:${target}>/onnxruntime.dll)
    elseif (APPLE)
        set_target_properties(${target} PROPERTIES
            BUILD_RPATH "@executable_path"
            INSTALL_RPATH "@executable_path"
            BUILD_WITH_INSTALL_RPATH ON)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SOLSTICE_ONNXRUNTIME_DIR}/lib/libonnxruntime.1.32.0.dylib"
                $<TARGET_FILE_DIR:${target}>/libonnxruntime.1.32.0.dylib
            COMMAND ${CMAKE_COMMAND} -E create_symlink
                libonnxruntime.1.32.0.dylib
                $<TARGET_FILE_DIR:${target}>/libonnxruntime.1.dylib
            COMMAND ${CMAKE_COMMAND} -E create_symlink
                libonnxruntime.1.dylib
                $<TARGET_FILE_DIR:${target}>/libonnxruntime.dylib)
    else()
        set_target_properties(${target} PROPERTIES
            BUILD_RPATH "$ORIGIN"
            INSTALL_RPATH "$ORIGIN"
            BUILD_WITH_INSTALL_RPATH ON)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SOLSTICE_ONNXRUNTIME_DIR}/lib/libonnxruntime.so.1.32.0"
                $<TARGET_FILE_DIR:${target}>/libonnxruntime.so.1.32.0
            COMMAND ${CMAKE_COMMAND} -E create_symlink
                libonnxruntime.so.1.32.0
                $<TARGET_FILE_DIR:${target}>/libonnxruntime.so.1
            COMMAND ${CMAKE_COMMAND} -E create_symlink
                libonnxruntime.so.1
                $<TARGET_FILE_DIR:${target}>/libonnxruntime.so)
    endif()
endfunction()

solstice_stage_onnxruntime(solstice_tests_app)

solstice_add_test(
    app
    NAME prism_separation_smoke
    SOURCES PrismSeparationSmoke.cpp
    NO_CTEST)
target_link_libraries(solstice_tests_prism_separation_smoke PRIVATE solstice_juce)
target_compile_definitions(solstice_tests_prism_separation_smoke PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
solstice_stage_onnxruntime(solstice_tests_prism_separation_smoke)
if (WIN32)
    add_custom_command(TARGET solstice_tests_prism_separation_smoke POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${SOLSTICE_VC_RUNTIME_FILES}
            $<TARGET_FILE_DIR:solstice_tests_prism_separation_smoke>)
endif()

solstice_add_test(
    app
    NAME prism_note_analysis_smoke
    SOURCES PrismNoteAnalysisSmoke.cpp
    NO_CTEST)
target_link_libraries(solstice_tests_prism_note_analysis_smoke PRIVATE solstice_juce)
target_compile_definitions(solstice_tests_prism_note_analysis_smoke PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
solstice_stage_onnxruntime(solstice_tests_prism_note_analysis_smoke)
if (WIN32)
    add_custom_command(TARGET solstice_tests_prism_note_analysis_smoke POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${SOLSTICE_VC_RUNTIME_FILES}
            $<TARGET_FILE_DIR:solstice_tests_prism_note_analysis_smoke>)
endif()

add_executable(solstice_app_exception_probe WIN32 JuceExceptionProbe.cpp)
target_link_libraries(solstice_app_exception_probe PRIVATE solstice_app solstice_juce)
add_dependencies(solstice_tests_app solstice_app_exception_probe)
if (NOT WIN32)
    solstice_stage_onnxruntime(solstice_app_exception_probe)
endif()

add_executable(solstice_prism_synth_probe PrismSynthProbe.cpp)
target_link_libraries(solstice_prism_synth_probe PRIVATE solstice_app solstice_juce)
solstice_stage_onnxruntime(solstice_prism_synth_probe)

add_executable(solstice_prism_factory_probe PrismSynthProbe.cpp)
target_link_libraries(solstice_prism_factory_probe PRIVATE solstice_app solstice_juce)
solstice_stage_onnxruntime(solstice_prism_factory_probe)

add_executable(solstice_prism_render_probe PrismSynthProbe.cpp ${PROJECT_SOURCE_DIR}/src/app/PrismMatch.cpp)
target_compile_definitions(solstice_prism_render_probe PRIVATE SOLSTICE_PRISM_RENDER_ONLY=1)
target_include_directories(solstice_prism_render_probe PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(solstice_prism_render_probe PRIVATE solstice_host solstice_synth solstice_preset solstice_juce)
