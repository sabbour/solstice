add_library(solstice_editor STATIC
    CatalogScan.cpp
    EditorController.cpp
    EditorScale.cpp
    EditorView.cpp
    InstrumentCatalog.cpp
    LiveCurveMarkers.cpp
    LiveOutputView.cpp
    PresetCollections.cpp
    PresetDocumentModel.cpp
    PresetFolder.cpp
    PresetHistory.cpp
    PerformanceSettings.cpp
    PresetLibrary.cpp
    PresetSave.cpp
    PresetSession.cpp
    PresetWiring.cpp
    SoundpackTiles.cpp
    SourcePreviews.cpp
    StructureProjection.cpp
    WavetableCatalog.cpp
    registrations/EffectsRegistration.cpp
    registrations/GesturesRegistration.cpp
    registrations/GlobalRegistration.cpp
    registrations/HelpRegistration.cpp
    registrations/ModulationPopupRegistration.cpp
    registrations/PanelStateRegistration.cpp
    registrations/PresetBrowserRegistration.cpp
    registrations/RoutingRegistration.cpp
    registrations/SaveAsRegistration.cpp
    registrations/SynthRegistration.cpp
    registrations/TopBarRegistration.cpp
    registrations/UnsavedRegistration.cpp
    registrations/WorkspaceRegistration.cpp)
target_include_directories(solstice_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_editor
    PUBLIC
        solstice_preset
        solstice_synth
        solstice_ui
        solstice_win
    PRIVATE
        solstice_version)

get_target_property(_solstice_editor_links solstice_editor LINK_LIBRARIES)
foreach (forbidden IN ITEMS solstice_app solstice_host solstice_setup solstice_soundpacks)
    if ("${forbidden}" IN_LIST _solstice_editor_links)
        message(FATAL_ERROR "solstice_editor cannot link ${forbidden}")
    endif()
endforeach()
unset(_solstice_editor_links)
