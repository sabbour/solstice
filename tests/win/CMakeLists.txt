add_executable(solstice_win_busy_helper BusyHelper.cpp)

solstice_add_test(win SOURCES WinTests.cpp)
target_compile_definitions(solstice_tests_win
    PRIVATE SOLSTICE_WIN_BUSY_HELPER=L"$<TARGET_FILE:solstice_win_busy_helper>")
add_dependencies(solstice_tests_win solstice_win_busy_helper)
