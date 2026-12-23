add_library(solstice_win STATIC CrashCapture.cpp RuntimeLog.cpp SafeProcess.cpp WebView2Browser.cpp Win.cpp WindowsNames.cpp)
target_include_directories(solstice_win PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_win PUBLIC bcrypt crypt32 shell32 ole32 rstrtmgr)
target_link_libraries(solstice_win PRIVATE solstice_webview2 version)

add_executable(solstice-crash-helper WIN32 CrashHelper.cpp)
target_link_libraries(solstice-crash-helper PRIVATE dbghelp shell32)
set_target_properties(solstice-crash-helper PROPERTIES OUTPUT_NAME "solstice-crash-helper")
