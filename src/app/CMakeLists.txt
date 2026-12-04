juce_add_gui_app(Solstice PRODUCT_NAME "Solstice")
target_sources(Solstice PRIVATE Main.cpp)
target_link_libraries(Solstice
    PRIVATE
        solstice_preset
        solstice_setup
        solstice_host
        solstice_ui
        solstice_juce
)
