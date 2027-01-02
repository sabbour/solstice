add_library(solstice_soundpacks STATIC
    DraftStore.cpp
    PackInstaller.cpp
    PackagePlan.cpp
    SoundpackTypes.cpp
)

target_include_directories(solstice_soundpacks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_soundpacks PUBLIC solstice_preset solstice_win)
if (NOT WIN32)
    find_package(JPEG REQUIRED)
    find_package(PNG REQUIRED)
    target_link_libraries(solstice_soundpacks PRIVATE JPEG::JPEG PNG::PNG)
endif()
