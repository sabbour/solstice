add_executable(solstice_win_busy_helper BusyHelper.cpp)
add_executable(solstice_win_crash_probe CrashProbe.cpp)
target_link_libraries(solstice_win_crash_probe PRIVATE solstice_win)
add_executable(solstice_win_crash_stall_helper CrashStallHelper.cpp)

solstice_add_test(win SOURCES RuntimeLogTests.cpp WinTests.cpp)
target_compile_definitions(solstice_tests_win
    PRIVATE
        SOLSTICE_WIN_BUSY_HELPER=L"$<TARGET_FILE:solstice_win_busy_helper>"
        SOLSTICE_WIN_CRASH_PROBE=L"$<TARGET_FILE:solstice_win_crash_probe>"
        SOLSTICE_WIN_CRASH_HELPER=L"$<TARGET_FILE:solstice-crash-helper>"
        SOLSTICE_WIN_CRASH_STALL_HELPER=L"$<TARGET_FILE:solstice_win_crash_stall_helper>")
add_dependencies(solstice_tests_win
    solstice_win_busy_helper solstice_win_crash_probe
    solstice_win_crash_stall_helper solstice-crash-helper)
