add_library(solstice_win STATIC Win.cpp)
target_include_directories(solstice_win PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_win PUBLIC bcrypt shell32 ole32 rstrtmgr)
