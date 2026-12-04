add_library(solstice_host STATIC Host.cpp)
target_include_directories(solstice_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_host
    PRIVATE solstice_juce_headers
    INTERFACE solstice_juce solstice_win
)
