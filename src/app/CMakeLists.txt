add_library(solstice_app STATIC
    OnboardingState.cpp
    SetupService.cpp)
target_include_directories(solstice_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_app
    PUBLIC
        solstice_setup
        solstice_ui)

juce_add_gui_app(Solstice PRODUCT_NAME "Solstice")
target_sources(Solstice PRIVATE Main.cpp)
target_link_libraries(Solstice
    PRIVATE
        solstice_app
        solstice_preset
        solstice_host
        solstice_juce
)
