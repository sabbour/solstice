# Gallery sections are a library, so the snapshot test renders the same fixtures as the app.
add_library(solstice_gallery_sections STATIC
    GallerySection.cpp
    GallerySections.cpp
    CoverCropSection.cpp
    EditingSection.cpp
    GraphSection.cpp
    InstallSection.cpp
    ModulationSection.cpp
    PerformanceSection.cpp
    RoutingSection.cpp
    ShellSection.cpp
    SourceSection.cpp
    ValueSection.cpp
    WorkflowSection.cpp
    editor/PanelStateRegistration.cpp
    editor/TopBarRegistration.cpp
    editor/SynthRegistration.cpp
    editor/RoutingRegistration.cpp
    editor/EffectsRegistration.cpp
    editor/WorkspaceRegistration.cpp
    editor/GlobalRegistration.cpp
    editor/ModulationPopupRegistration.cpp
    editor/GesturesRegistration.cpp
    editor/UnsavedRegistration.cpp
    editor/PresetBrowserRegistration.cpp
    editor/SaveAsRegistration.cpp
    editor/HelpRegistration.cpp
    editor/PerformanceFixture.cpp
)
target_include_directories(solstice_gallery_sections PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_gallery_sections
    PUBLIC solstice_ui
    PRIVATE solstice_juce_headers
)

juce_add_gui_app(solstice-component-gallery PRODUCT_NAME "Solstice Component Gallery")
target_sources(solstice-component-gallery PRIVATE Main.cpp)
target_link_libraries(solstice-component-gallery
    PRIVATE
        solstice_gallery_sections
        solstice_ui
        solstice_juce
        solstice_version
)
