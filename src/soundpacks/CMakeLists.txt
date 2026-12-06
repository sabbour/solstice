add_library(solstice_soundpacks STATIC
    DraftStore.cpp
    PackInstaller.cpp
    PackagePlan.cpp
    SoundpackPaths.cpp
    SoundpackTypes.cpp
)

target_include_directories(solstice_soundpacks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_soundpacks PUBLIC solstice_preset solstice_win)
