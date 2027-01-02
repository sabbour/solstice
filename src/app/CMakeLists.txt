add_library(solstice_app STATIC
    AppDiagnostics.cpp
    CoverImage.cpp
    DesktopAudioSettings.cpp
    DesktopEditorEngine.cpp
    DefaultCovers.cpp
    EditorViewState.cpp
    HostService.cpp
    LaunchArguments.cpp
    MainWindowSetup.cpp
    OnboardingState.cpp
    PrismAudition.cpp
    PrismCache.cpp
    PrismController.cpp
    PrismHeadless.cpp
    PrismJobRecords.cpp
    PrismJobRunner.cpp
    PrismJointMatch.cpp
    PrismLocalImport.cpp
    PrismMatch.cpp
    PrismSpectralScore.cpp
    PrismDeFormer.cpp
    PrismModelCache.cpp
    PrismNoteAnalysis.cpp
    PrismRefinement.cpp
    PrismSeparationInput.cpp
    PrismSeparation.cpp
    PrismSeparationOutput.cpp
    PrismStemChoice.cpp
    PrismYouTubeAuth.cpp
    PrismYouTubeBrowser.cpp
    PrismYouTubeImport.cpp
    PrismYouTubeSearch.cpp
    SetupService.cpp
    SoundpackController.cpp
    UpdateCheck.cpp)
target_include_directories(solstice_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_app
    PUBLIC
        solstice_editor
        solstice_host
        solstice_preset
        solstice_prism
        solstice_setup
        solstice_soundpacks
        solstice_synth
        solstice_ui
        solstice_version
        solstice_win)
target_link_libraries(solstice_app
    PRIVATE
        solstice_juce_headers
        solstice_onnxruntime)
if (WIN32)
    target_link_libraries(solstice_app PRIVATE winhttp)
endif()

# The default Soundpack covers stay private to app. DefaultCovers.h is their only interface.
set(solstice_cover_dir ${PROJECT_SOURCE_DIR}/assets/soundpack-covers)
juce_add_binary_data(solstice_app_covers
    NAMESPACE SolsticeCovers
    HEADER_NAME SolsticeCovers.h
    SOURCES
        ${solstice_cover_dir}/bauhaus-balance.jpg
        ${solstice_cover_dir}/brutalist-balconies.jpg
        ${solstice_cover_dir}/cyanotype-ferns.jpg
        ${solstice_cover_dir}/glitch-sphere.jpg
        ${solstice_cover_dir}/memphis-confetti.jpg
        ${solstice_cover_dir}/midcentury-boomerang.jpg
        ${solstice_cover_dir}/psychedelic-sun.jpg
        ${solstice_cover_dir}/riso-bloom.jpg
        ${solstice_cover_dir}/swiss-grid.jpg
        ${solstice_cover_dir}/vaporwave-sunset.jpg
        ${solstice_cover_dir}/watercolor-nebula.jpg
        ${solstice_cover_dir}/woodblock-moon-sea.jpg
)
target_link_libraries(solstice_app PRIVATE solstice_app_covers)

juce_add_gui_app(Solstice PRODUCT_NAME "Solstice")
target_sources(Solstice PRIVATE Main.cpp)
if (WIN32)
    set(solstice_manifest "${CMAKE_CURRENT_SOURCE_DIR}/Solstice.manifest")
    target_link_options(Solstice PRIVATE
        "$<$<CONFIG:Debug>:/INCREMENTAL:NO>"
        "$<$<CONFIG:Debug>:/MANIFEST:EMBED>"
        "/MANIFESTINPUT:${solstice_manifest}")
    set_property(TARGET Solstice APPEND PROPERTY LINK_DEPENDS "${solstice_manifest}")

    # The build renders the app icon from the tracked SVG. The window and the taskbar use the first icon in the EXE.
    set(solstice_icon_svg ${PROJECT_SOURCE_DIR}/assets/solstice-app-icon.svg)
    set(solstice_icon_ico ${CMAKE_CURRENT_BINARY_DIR}/solstice.ico)
    set(solstice_icon_rc ${CMAKE_CURRENT_BINARY_DIR}/SolsticeIcon.rc)
    add_custom_command(
        OUTPUT ${solstice_icon_ico}
        COMMAND solstice-app-icon ${solstice_icon_svg} ${solstice_icon_ico}
        DEPENDS solstice-app-icon ${solstice_icon_svg}
        COMMENT "Rendering the Solstice app icon"
        VERBATIM)
    file(CONFIGURE OUTPUT ${solstice_icon_rc} CONTENT "1 ICON \"@solstice_icon_ico@\"\n" @ONLY)
    set_source_files_properties(${solstice_icon_rc} PROPERTIES OBJECT_DEPENDS ${solstice_icon_ico})
    target_sources(Solstice PRIVATE ${solstice_icon_rc})
endif()

# The Soundpack install stop hook exists in Debug builds and in builds that set this option for manual recovery tests.
option(SOLSTICE_TEST_HOOKS "Compile the Soundpack install stop hook into Solstice" OFF)
target_compile_definitions(Solstice PRIVATE
    $<$<OR:$<CONFIG:Debug>,$<BOOL:${SOLSTICE_TEST_HOOKS}>>:SOLSTICE_TEST_HOOKS=1>)
target_link_libraries(Solstice
    PRIVATE
        solstice_app
        solstice_juce
        solstice_version
)
if (WIN32)
    add_dependencies(Solstice solstice-setup-helper solstice-crash-helper)
    add_custom_command(TARGET Solstice POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:solstice-setup-helper>
            $<TARGET_FILE_DIR:Solstice>/solstice-setup-helper.exe)
    add_custom_command(TARGET Solstice POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:solstice-crash-helper>
            $<TARGET_FILE_DIR:Solstice>/solstice-crash-helper.exe)
elseif (APPLE)
    set_target_properties(Solstice PROPERTIES
        BUILD_RPATH "@executable_path"
        INSTALL_RPATH "@executable_path"
        BUILD_WITH_INSTALL_RPATH ON)
else()
    set_target_properties(Solstice PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
        BUILD_WITH_INSTALL_RPATH ON)
endif()
add_custom_command(TARGET Solstice POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:Solstice>/prism
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/youtube-tools.json
        $<TARGET_FILE_DIR:Solstice>/prism/youtube-tools.json
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/separation-model.json
        $<TARGET_FILE_DIR:Solstice>/prism/separation-model.json
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/note-model.json
        $<TARGET_FILE_DIR:Solstice>/prism/note-model.json
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/muscriptor_worker.py
        $<TARGET_FILE_DIR:Solstice>/prism/muscriptor_worker.py
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/factory-match-model.json
        $<TARGET_FILE_DIR:Solstice>/prism/factory-match-model.json
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/factory-match-labels.json
        $<TARGET_FILE_DIR:Solstice>/prism/factory-match-labels.json
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/model.onnx
        $<TARGET_FILE_DIR:Solstice>/prism/model.onnx
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/deformer-runtime.json
        $<TARGET_FILE_DIR:Solstice>/prism/deformer-runtime.json
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${PROJECT_SOURCE_DIR}/tools/prism/deformer_worker.py
        $<TARGET_FILE_DIR:Solstice>/prism/deformer_worker.py
)
if (WIN32)
    add_custom_command(TARGET Solstice POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:solstice_onnxruntime>
            $<TARGET_FILE_DIR:Solstice>/onnxruntime.dll
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${SOLSTICE_VC_RUNTIME_FILES}
            $<TARGET_FILE_DIR:Solstice>)
elseif (APPLE)
    add_custom_command(TARGET Solstice POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SOLSTICE_ONNXRUNTIME_DIR}/lib/libonnxruntime.1.32.0.dylib"
            $<TARGET_FILE_DIR:Solstice>/libonnxruntime.1.32.0.dylib
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            libonnxruntime.1.32.0.dylib
            $<TARGET_FILE_DIR:Solstice>/libonnxruntime.1.dylib
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            libonnxruntime.1.dylib
            $<TARGET_FILE_DIR:Solstice>/libonnxruntime.dylib)
else()
    add_custom_command(TARGET Solstice POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SOLSTICE_ONNXRUNTIME_DIR}/lib/libonnxruntime.so.1.32.0"
            $<TARGET_FILE_DIR:Solstice>/libonnxruntime.so.1.32.0
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            libonnxruntime.so.1.32.0
            $<TARGET_FILE_DIR:Solstice>/libonnxruntime.so.1
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            libonnxruntime.so.1
            $<TARGET_FILE_DIR:Solstice>/libonnxruntime.so)
endif()

set(solstice_scratch_model_pin ${PROJECT_SOURCE_DIR}/tools/prism/scratch-match-model.json)
if(EXISTS ${solstice_scratch_model_pin})
    add_custom_command(TARGET Solstice POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${solstice_scratch_model_pin}
            ${PROJECT_SOURCE_DIR}/tools/prism/scratch-match-manifest.json
            ${PROJECT_SOURCE_DIR}/tools/prism/scratch-model.onnx
            $<TARGET_FILE_DIR:Solstice>/prism)
endif()
