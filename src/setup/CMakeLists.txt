add_library(solstice_setup STATIC Setup.cpp)
target_include_directories(solstice_setup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_setup PUBLIC solstice_win)
