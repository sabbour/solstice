solstice_add_test(ui SOURCES ControlCatalogTests.cpp ControlFactoryTests.cpp CurveGraphTests.cpp OnboardingTests.cpp PerformanceControlTests.cpp SchemaPanelTests.cpp ValueControlTests.cpp WorkflowControlTests.cpp)

solstice_add_test(ui NAME ui_gallery SOURCES GallerySnapshotTests.cpp)
target_link_libraries(solstice_tests_ui_gallery PRIVATE solstice_gallery_sections)
target_compile_definitions(solstice_tests_ui_gallery
    PRIVATE SOLSTICE_SNAPSHOT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/snapshots")
