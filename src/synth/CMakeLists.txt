add_library(solstice_synth STATIC
    AssetDecoder.cpp
    ContentImport.cpp
    EffectRackModulation.cpp
    FilterProcessor.cpp
    LocalAssetResolver.cpp
    LiveOutput.cpp
    MidiTransformer.cpp
    Modulation.cpp
    PresetProcessorAdapter.cpp
    SourceProcessor.cpp
    RuntimePreset.cpp)
target_include_directories(solstice_synth PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_synth
    PRIVATE
        solstice_preset
        solstice_juce
        solstice_juce_headers
        solstice_win
)
