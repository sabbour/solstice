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
