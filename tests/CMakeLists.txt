add_subdirectory(preset)
add_subdirectory(win)
add_subdirectory(soundpacks)
add_subdirectory(setup)
add_subdirectory(host)
add_subdirectory(ui)
add_subdirectory(app)

add_test(NAME solstice_native_version
    COMMAND powershell.exe
        -NoProfile
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/NativeVersion.ps1"
        -PackageJson "${PROJECT_SOURCE_DIR}/package.json"
        -OutputDirectory "${CMAKE_CURRENT_BINARY_DIR}/native-version"
        -Solstice "$<TARGET_FILE:Solstice>"
        -Gallery "$<TARGET_FILE:solstice-component-gallery>")
set_tests_properties(solstice_native_version PROPERTIES TIMEOUT 60)
