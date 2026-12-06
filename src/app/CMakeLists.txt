add_library(solstice_app STATIC
    CoverImage.cpp
    EditorViewState.cpp
    HostService.cpp
    OnboardingState.cpp
    PresetWiring.cpp
    SetupService.cpp
    SoundpackController.cpp
    PresetSession.cpp)
target_include_directories(solstice_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_app
    PUBLIC
        solstice_host
        solstice_preset
        solstice_setup
        solstice_soundpacks
        solstice_ui
        solstice_win)

juce_add_gui_app(Solstice PRODUCT_NAME "Solstice")
target_sources(Solstice PRIVATE Main.cpp)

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
add_dependencies(Solstice solstice-setup-helper)
add_custom_command(TARGET Solstice POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:solstice-setup-helper>
        $<TARGET_FILE_DIR:Solstice>/solstice-setup-helper.exe)
