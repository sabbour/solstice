add_library(solstice_ui STATIC Ui.cpp)
target_include_directories(solstice_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_ui
    PRIVATE solstice_juce_headers
    INTERFACE solstice_juce
)
