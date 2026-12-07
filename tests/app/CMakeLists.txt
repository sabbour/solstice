solstice_add_test(app SOURCES EditorViewStateTests.cpp HostServiceTests.cpp MainWindowSetupTests.cpp OnboardingStateTests.cpp PanelStateRegistrationTests.cpp PresetBrowserRegistrationTests.cpp PresetCollectionsTests.cpp PresetLibraryTests.cpp PresetSessionTests.cpp PresetWiringTests.cpp SaveAsRegistrationTests.cpp SoundpackControllerTests.cpp TopBarRegistrationTests.cpp UnsavedNavigationTests.cpp)
# The editor state uses the UI fixtures, so the test links the JUCE object files.
target_link_libraries(solstice_tests_app PRIVATE solstice_juce)
target_compile_definitions(solstice_tests_app PRIVATE
    SOLSTICE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
