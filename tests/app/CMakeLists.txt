solstice_add_test(app SOURCES EditorViewStateTests.cpp HostServiceTests.cpp OnboardingStateTests.cpp)
# The editor state uses the UI fixtures, so the test links the JUCE object files.
target_link_libraries(solstice_tests_app PRIVATE solstice_juce)
