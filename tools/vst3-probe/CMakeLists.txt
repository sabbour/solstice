add_executable(solstice-vst3-probe main.cpp)
target_link_libraries(solstice-vst3-probe PRIVATE
    solstice_host
    solstice_juce
    solstice_preset)
if (WIN32)
    target_link_libraries(solstice-vst3-probe PRIVATE psapi)
endif()
