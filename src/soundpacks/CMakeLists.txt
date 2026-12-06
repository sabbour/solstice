add_library(solstice_soundpacks STATIC
    SoundpackTypes.cpp
)

target_include_directories(solstice_soundpacks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
