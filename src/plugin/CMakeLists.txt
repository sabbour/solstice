add_library(solstice_plugin STATIC
    PluginEditorEngine.cpp
    PluginPaths.cpp
    PluginState.cpp
    SolsticeAudioProcessor.cpp
    SolsticeAudioProcessorEditor.cpp)
target_include_directories(solstice_plugin PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_plugin
    PUBLIC
        solstice_synth
    PRIVATE
        solstice_juce
        solstice_juce_headers
        solstice_editor
        solstice_preset)

get_target_property(_solstice_plugin_links solstice_plugin LINK_LIBRARIES)
foreach (forbidden IN ITEMS solstice_app solstice_host solstice_setup solstice_soundpacks)
    if ("${forbidden}" IN_LIST _solstice_plugin_links)
        message(FATAL_ERROR "solstice_plugin cannot link ${forbidden}")
    endif()
endforeach()
unset(_solstice_plugin_links)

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

get_target_property(_solstice_vst3_links SolsticeVST3 LINK_LIBRARIES)
foreach (forbidden IN ITEMS solstice_app solstice_host solstice_setup solstice_soundpacks)
    if ("${forbidden}" IN_LIST _solstice_vst3_links)
        message(FATAL_ERROR "SolsticeVST3 cannot link ${forbidden}")
    endif()
endforeach()
unset(_solstice_vst3_links)
