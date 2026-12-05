set(solstice_font_dir ${PROJECT_SOURCE_DIR}/assets/fonts/RedHatDisplay)
juce_add_binary_data(solstice_ui_fonts
    NAMESPACE SolsticeFonts
    HEADER_NAME SolsticeFonts.h
    SOURCES
        ${solstice_font_dir}/RedHatDisplay-Regular.ttf
        ${solstice_font_dir}/RedHatDisplay-Medium.ttf
        ${solstice_font_dir}/RedHatDisplay-SemiBold.ttf
        ${solstice_font_dir}/RedHatDisplay-Bold.ttf
)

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
    PRIVATE solstice_juce_headers solstice_ui_fonts
    INTERFACE solstice_juce
)