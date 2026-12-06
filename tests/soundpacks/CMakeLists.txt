solstice_add_test(soundpacks SOURCES
    DraftStoreTests.cpp
    PackagePlanTests.cpp
    PackInstallerTests.cpp
)
target_compile_definitions(solstice_tests_soundpacks PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
