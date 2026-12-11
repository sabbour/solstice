add_library(solstice_editor STATIC
    CatalogScan.cpp
    EditorController.cpp
    InstrumentCatalog.cpp
    PresetDocumentModel.cpp
    PresetHistory.cpp
    PresetSession.cpp
    PresetWiring.cpp
    StructureProjection.cpp
    WavetableCatalog.cpp)
target_include_directories(solstice_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_editor
    PUBLIC
        solstice_preset
        solstice_synth
        solstice_ui
        solstice_win)

get_target_property(_solstice_editor_links solstice_editor LINK_LIBRARIES)
foreach (forbidden IN ITEMS solstice_app solstice_host solstice_setup solstice_soundpacks)
    if ("${forbidden}" IN_LIST _solstice_editor_links)
        message(FATAL_ERROR "solstice_editor cannot link ${forbidden}")
    endif()
endforeach()
unset(_solstice_editor_links)
