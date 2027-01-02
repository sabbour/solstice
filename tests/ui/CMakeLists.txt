solstice_add_test(ui SOURCES AppShellTests.cpp ContentBrowserTests.cpp ControlCatalogTests.cpp ControlFactoryTests.cpp CurveGraphTests.cpp EditorCanvasTests.cpp EditorPageTests.cpp ModulationEditorTests.cpp OnboardingTests.cpp PerformanceControlTests.cpp PerformancePanelTests.cpp SchemaPanelTests.cpp SoundpackPanelTests.cpp SourceCompositeTests.cpp ValueControlTests.cpp WorkflowControlTests.cpp)
target_compile_definitions(solstice_tests_ui PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

solstice_add_test(ui NAME ui_cover_crop SOURCES CoverCropTests.cpp)

solstice_add_test(ui NAME ui_gallery SOURCES GallerySnapshotTests.cpp NO_CTEST)
target_link_libraries(solstice_tests_ui_gallery PRIVATE solstice_gallery_sections)
target_compile_definitions(solstice_tests_ui_gallery
    PRIVATE SOLSTICE_SNAPSHOT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/snapshots")

find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME layout_fixture_generator
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/ui/test_compile_layout_contract.py")
set(layout_contract_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(layout_contract_header "${layout_contract_dir}/GeneratedLayoutContract.h")
add_custom_command(
    OUTPUT "${layout_contract_header}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/ui/compile_layout_contract.py"
        --controls "${CMAKE_CURRENT_SOURCE_DIR}/layout-controls.json"
        --controls "${CMAKE_CURRENT_SOURCE_DIR}/help-layout.json"
        --geometry "${CMAKE_CURRENT_SOURCE_DIR}/layout-geometry.json"
        --output "${layout_contract_header}"
    DEPENDS
        "${PROJECT_SOURCE_DIR}/tools/ui/compile_layout_contract.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/layout-controls.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/help-layout.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/layout-geometry.json"
    VERBATIM
)

solstice_add_test(ui NAME ui_layout_contract SOURCES LayoutContractTests.cpp CrossPanelTests.cpp EffectsContractTests.cpp GlobalContractTests.cpp PresetBrowserTests.cpp UnsavedDialogTests.cpp SaveAsPanelTests.cpp ModulationPopupContractTests.cpp HelpShellTests.cpp "${layout_contract_header}")
target_include_directories(solstice_tests_ui_layout_contract PRIVATE "${layout_contract_dir}")
# The editor slices register their gallery fixtures in the gallery library. The contract test reads the same fixtures.
target_link_libraries(solstice_tests_ui_layout_contract PRIVATE solstice_gallery_sections)
add_custom_command(
    TARGET solstice_tests_ui_layout_contract
    POST_BUILD
    COMMAND "$<TARGET_FILE:solstice_tests_ui_layout_contract>"
    VERBATIM
)

# The lower workspace tests read the same contract. They put no window on the desktop.
solstice_add_test(ui NAME ui_workspace SOURCES WorkspaceTests.cpp "${layout_contract_header}")
target_include_directories(solstice_tests_ui_workspace PRIVATE "${layout_contract_dir}")
target_link_libraries(solstice_tests_ui_workspace PRIVATE solstice_gallery_sections)
# The SYNTH contract cases send input straight to the components. They make no desktop window and take no focus.
solstice_add_test(ui NAME ui_synth_contract SOURCES SynthContractTests.cpp "${layout_contract_header}")
target_include_directories(solstice_tests_ui_synth_contract PRIVATE "${layout_contract_dir}")
target_link_libraries(solstice_tests_ui_synth_contract PRIVATE solstice_gallery_sections)

# The ROUTING contract cases send input straight to the components. They make no desktop window and take no focus.
solstice_add_test(ui NAME ui_routing_contract SOURCES RoutingContractTests.cpp "${layout_contract_header}")
target_include_directories(solstice_tests_ui_routing_contract PRIVATE "${layout_contract_dir}")
target_link_libraries(solstice_tests_ui_routing_contract PRIVATE solstice_gallery_sections)
