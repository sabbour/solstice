add_subdirectory(preset)
add_subdirectory(prism)
add_subdirectory(synth)
add_subdirectory(plugin)
add_subdirectory(win)
add_subdirectory(soundpacks)
add_subdirectory(setup)
add_subdirectory(host)
add_subdirectory(ui)
add_subdirectory(editor)
add_subdirectory(app)

add_test(NAME solstice_windows_promotion
    COMMAND powershell.exe -NoProfile -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/release/WindowsPromotion.ps1")

add_test(NAME solstice_workflow_decision
    COMMAND python "${CMAKE_CURRENT_SOURCE_DIR}/release/test_workflow_decision.py")

add_test(NAME solstice_dev_publication
    COMMAND powershell.exe
        -NoProfile
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/release/DevPublication.ps1"
        -SourceDirectory "${PROJECT_SOURCE_DIR}"
        -OutputDirectory "${CMAKE_CURRENT_BINARY_DIR}/dev-publication")
set_tests_properties(solstice_dev_publication PROPERTIES TIMEOUT 120)

add_test(NAME solstice_build_stamp_and_dev_record
    COMMAND powershell.exe
        -NoProfile
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/release/BuildStampAndDevRecord.ps1"
        -Executable "$<TARGET_FILE:Solstice>"
        -Channel "${SOLSTICE_BUILD_CHANNEL}"
        -PackageJson "${PROJECT_SOURCE_DIR}/package.json"
        -SourceDirectory "${PROJECT_SOURCE_DIR}"
        -OutputDirectory "${CMAKE_CURRENT_BINARY_DIR}/build-stamp")
set_tests_properties(solstice_build_stamp_and_dev_record PROPERTIES TIMEOUT 120)

add_test(NAME solstice_release_paths
    COMMAND powershell.exe
        -NoProfile
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/release/ReleasePaths.ps1")
set_tests_properties(solstice_release_paths PROPERTIES TIMEOUT 120)

add_test(NAME solstice_native_version
    COMMAND powershell.exe
        -NoProfile
        -ExecutionPolicy Bypass
        -File "${CMAKE_CURRENT_SOURCE_DIR}/NativeVersion.ps1"
        -PackageJson "${PROJECT_SOURCE_DIR}/package.json"
        -SourceDirectory "${PROJECT_SOURCE_DIR}"
        -BuildDirectory "${PROJECT_BINARY_DIR}"
        -CMake "${CMAKE_COMMAND}"
        -OutputDirectory "${CMAKE_CURRENT_BINARY_DIR}/native-version"
        -Solstice "$<TARGET_FILE:Solstice>"
        -Gallery "$<TARGET_FILE:solstice-component-gallery>")
set_tests_properties(solstice_native_version PROPERTIES TIMEOUT 1200)
