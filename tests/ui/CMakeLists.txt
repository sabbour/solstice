solstice_add_test(ui SOURCES AppShellTests.cpp ControlCatalogTests.cpp ControlFactoryTests.cpp CurveGraphTests.cpp EditorPageTests.cpp ModulationEditorTests.cpp OnboardingTests.cpp PerformanceControlTests.cpp SchemaPanelTests.cpp SoundpackPanelTests.cpp SourceCompositeTests.cpp ValueControlTests.cpp WorkflowControlTests.cpp)
target_compile_definitions(solstice_tests_ui PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

solstice_add_test(ui NAME ui_cover_crop SOURCES CoverCropTests.cpp)

solstice_add_test(ui NAME ui_gallery SOURCES GallerySnapshotTests.cpp)
target_link_libraries(solstice_tests_ui_gallery PRIVATE solstice_gallery_sections)
target_compile_definitions(solstice_tests_ui_gallery
    PRIVATE SOLSTICE_SNAPSHOT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/snapshots")
