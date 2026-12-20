add_library(solstice_host STATIC
    FieldProof.cpp
    HostSession.cpp
    HostMidi.cpp
    LiveAudio.cpp
    LiveAudioEngine.cpp
    LivePreview.cpp
    PerformanceParameters.cpp
    PresetReload.cpp
    PresetStateAdapter.cpp)
target_include_directories(solstice_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(solstice_juce PRIVATE JUCE_PLUGINHOST_VST3=1)
target_link_libraries(solstice_host
    PRIVATE solstice_juce_headers solstice_preset solstice_synth
    INTERFACE solstice_juce solstice_win
)
