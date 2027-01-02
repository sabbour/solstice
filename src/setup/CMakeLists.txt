add_library(solstice_setup STATIC Setup.cpp SetupHelperCommand.cpp)
target_include_directories(solstice_setup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_setup PUBLIC solstice_win)

if (WIN32)
    add_executable(solstice-setup-helper WIN32 SetupHelper.cpp)
    target_link_libraries(solstice-setup-helper PRIVATE solstice_setup)
    target_link_options(solstice-setup-helper
        PRIVATE "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
    set_target_properties(solstice-setup-helper PROPERTIES OUTPUT_NAME "solstice-setup-helper")
endif()
