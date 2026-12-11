add_library(solstice_plugin STATIC
    PluginState.cpp
    SolsticeAudioProcessor.cpp)
target_include_directories(solstice_plugin PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_plugin
    PRIVATE
        solstice_juce
        solstice_juce_headers
        solstice_synth
        solstice_preset)

juce_add_plugin(SolsticeVST3
    PRODUCT_NAME "Solstice"
    COMPANY_NAME "Sabbour"
    BUNDLE_ID "com.sabbour.solstice.vst3"
    PLUGIN_MANUFACTURER_CODE SoLs
    PLUGIN_CODE Svs3
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(SolsticeVST3 PRIVATE PluginEntry.cpp)
target_compile_definitions(SolsticeVST3 PRIVATE
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(SolsticeVST3
    PRIVATE
        solstice_plugin
        solstice_juce)
