add_library(solstice_ui STATIC
    Ui.cpp
    theme/SolsticeTheme.cpp
    shell/AppShell.cpp
    components/ActionButton.cpp
    components/MessageBanner.cpp
    components/PageLayout.cpp
    components/ProgressBar.cpp
    components/SectionTile.cpp
    components/StatusBadge.cpp
    components/TextLine.cpp
    panels/OnboardingControls.cpp
    panels/OnboardingView.cpp
)
target_include_directories(solstice_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_ui
    PRIVATE solstice_juce_headers
    INTERFACE solstice_juce
)