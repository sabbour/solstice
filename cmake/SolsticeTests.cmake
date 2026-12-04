function(solstice_add_test module)
    cmake_parse_arguments(TEST "" "" "SOURCES;LABELS" ${ARGN})

    if (NOT TEST_SOURCES)
        message(FATAL_ERROR "solstice_add_test(${module}) requires SOURCES.")
    endif()

    set(target "solstice_tests_${module}")
    add_executable(${target} ${TEST_SOURCES} ${PROJECT_SOURCE_DIR}/tests/DoctestMain.cpp)
    target_link_libraries(${target} PRIVATE doctest::doctest solstice_${module})
    if (module STREQUAL "host" OR module STREQUAL "ui")
        target_link_libraries(${target} PRIVATE solstice_juce)
    endif()

    add_test(NAME ${target} COMMAND ${target})
    if (TEST_LABELS)
        set_tests_properties(${target} PROPERTIES LABELS "${TEST_LABELS}")
    endif()

    if ("realhost" IN_LIST TEST_LABELS)
        target_compile_definitions(${target} PRIVATE SOLSTICE_REAL_HOST_TEST=1)
        set_tests_properties(${target} PROPERTIES SKIP_RETURN_CODE 77)
    endif()
endfunction()
