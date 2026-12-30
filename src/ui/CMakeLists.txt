find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(ui_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(ui_control_catalog_source "${ui_generated_dir}/ControlCatalog.cpp")

add_custom_command(
    OUTPUT "${ui_control_catalog_source}"
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/schema/compile_controls.py"
        --schema "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.document.json"
        --matrix "${PROJECT_SOURCE_DIR}/docs/specs/CONTROL_MATRIX.md"
        --descriptions "${PROJECT_SOURCE_DIR}/src/ui/schema/help-descriptions.json"
        --layout "${PROJECT_SOURCE_DIR}/docs/specs/EDITOR_UI.md"
        --output "${ui_control_catalog_source}"
    DEPENDS
        "${PROJECT_SOURCE_DIR}/tools/schema/compile_controls.py"
        "${PROJECT_SOURCE_DIR}/preset-schema/2.0.11.document.json"
        "${PROJECT_SOURCE_DIR}/docs/specs/CONTROL_MATRIX.md"
        "${PROJECT_SOURCE_DIR}/src/ui/schema/help-descriptions.json"
        "${PROJECT_SOURCE_DIR}/docs/specs/EDITOR_UI.md"
    VERBATIM
)

set(solstice_font_dir ${PROJECT_SOURCE_DIR}/assets/fonts/RedHatDisplay)
juce_add_binary_data(solstice_ui_fonts
    NAMESPACE SolsticeFonts
    HEADER_NAME SolsticeFonts.h
    SOURCES
        ${solstice_font_dir}/RedHatDisplay-Regular.ttf
        ${solstice_font_dir}/RedHatDisplay-Medium.ttf
        ${solstice_font_dir}/RedHatDisplay-SemiBold.ttf
        ${solstice_font_dir}/RedHatDisplay-Bold.ttf
)

set(solstice_icon_dir ${PROJECT_SOURCE_DIR}/assets/icons)
juce_add_binary_data(solstice_ui_icons
    NAMESPACE SolsticeIcons
    HEADER_NAME SolsticeIcons.h
    SOURCES
        ${solstice_icon_dir}/add.svg
        ${solstice_icon_dir}/analyzer.svg
        ${solstice_icon_dir}/book.svg
        ${solstice_icon_dir}/check.svg
        ${solstice_icon_dir}/chevron.svg
        ${solstice_icon_dir}/chevron-left.svg
        ${solstice_icon_dir}/clear.svg
        ${solstice_icon_dir}/close.svg
        ${solstice_icon_dir}/collapse.svg
        ${solstice_icon_dir}/duplicate.svg
        ${solstice_icon_dir}/effect-bitcrusher.svg
        ${solstice_icon_dir}/effect-distortion.svg
        ${solstice_icon_dir}/effect-eq.svg
        ${solstice_icon_dir}/effect-chorus.svg
        ${solstice_icon_dir}/effect-delay.svg
        ${solstice_icon_dir}/effect-model-delay.svg
        ${solstice_icon_dir}/effect-grain-delay.svg
        ${solstice_icon_dir}/effect-room-reverb.svg
        ${solstice_icon_dir}/effect-big-reverb.svg
        ${solstice_icon_dir}/effect-filter.svg
        ${solstice_icon_dir}/effect-compressor.svg
        ${solstice_icon_dir}/effect-model-distortion.svg
        ${solstice_icon_dir}/effect-flanger.svg
        ${solstice_icon_dir}/effect-phaser.svg
        ${solstice_icon_dir}/effect-noise-gate.svg
        ${solstice_icon_dir}/effect-utility.svg
        ${solstice_icon_dir}/effects.svg
        ${solstice_icon_dir}/error.svg
        ${solstice_icon_dir}/expand.svg
        ${solstice_icon_dir}/faders.svg
        ${solstice_icon_dir}/external.svg
        ${solstice_icon_dir}/file.svg
        ${solstice_icon_dir}/folder.svg
        ${solstice_icon_dir}/import.svg
        ${solstice_icon_dir}/info.svg
        ${solstice_icon_dir}/keys.svg
        ${solstice_icon_dir}/keys-standard.svg
        ${solstice_icon_dir}/menu.svg
        ${solstice_icon_dir}/midi-reset.svg
        ${solstice_icon_dir}/redo.svg
        ${solstice_icon_dir}/remove.svg
        ${solstice_icon_dir}/reset.svg
        ${solstice_icon_dir}/save.svg
        ${solstice_icon_dir}/search.svg
        ${solstice_icon_dir}/seaboard.svg
        ${solstice_icon_dir}/settings.svg
        ${solstice_icon_dir}/routing.svg
        ${solstice_icon_dir}/synth.svg
        ${solstice_icon_dir}/undo.svg
        ${solstice_icon_dir}/warning.svg
        # The top bar draws the Solstice mark from the app icon source. About Solstice draws the banner.
        ${PROJECT_SOURCE_DIR}/assets/solstice-app-icon.svg
        ${PROJECT_SOURCE_DIR}/assets/about/solstice-about-banner.svg
        # The SEABOARD page draws the instrument body from this art.
        ${PROJECT_SOURCE_DIR}/assets/seaboard/seaboard-block.svg
        ${PROJECT_SOURCE_DIR}/assets/seaboard/seaboard-block-contrast.svg
)

add_library(solstice_ui STATIC
    Ui.cpp
    theme/SolsticeTheme.cpp
    shell/AppShell.cpp
    shell/HelpView.cpp
    components/ActionButton.cpp
    components/Chip.cpp
    components/Announcement.cpp
    components/ComboBox.cpp
    components/CropEditor.cpp
    components/CurveGraph.cpp
    components/EnvelopeGraph.cpp
    components/FieldFrame.cpp
    components/FileSelector.cpp
    components/HelpModel.cpp
    components/HorizontalSlider.cpp
    components/IconButton.cpp
    components/Icons.cpp
    components/Knob.cpp
    components/LfoGraph.cpp
    components/LinkButton.cpp
    components/ListRow.cpp
    components/MessageBanner.cpp
    components/NumberEditor.cpp
    components/PageLayout.cpp
    components/PathField.cpp
    components/PianoGestureTracker.cpp
    components/PianoKeyboard.cpp
    components/QuarterToneRow.cpp
    components/SeaboardSurface.cpp
    components/ProgressBar.cpp
    components/RoutingGraph.cpp
    components/ScrollPanel.cpp
    components/SectionTile.cpp
    components/SegmentedSelector.cpp
    components/SelectorMenu.cpp
    components/StatusBadge.cpp
    components/Stepper.cpp
    components/TabButton.cpp
    components/TagInput.cpp
    components/TextField.cpp
    components/TextLine.cpp
    components/Toggle.cpp
    components/Tooltip.cpp
    components/ValidationMessage.cpp
    components/ValueControl.cpp
    components/VerticalSlider.cpp
    components/XyPad.cpp
    panels/AboutPanel.cpp
    panels/AppMenu.cpp
    panels/AudioMidiSettings.cpp
    panels/MidiSettingsPanel.cpp
    panels/ControlFactory.cpp
    panels/CoverCropPanel.cpp
    panels/WorkflowPage.cpp
    panels/YouTubeSignInPage.cpp
    panels/ContentBrowser.cpp
    panels/EffectChain.cpp
    panels/EffectsPage.cpp
    panels/EditorPanelState.cpp
    panels/EnvelopeEditor.cpp
    panels/FilterCard.cpp
    panels/GlobalPanel.cpp
    panels/GlobalSettings.cpp
    panels/InstallConfirmation.cpp
    panels/InstallPage.cpp
    panels/InstallTarget.cpp
    panels/InstanceEditor.cpp
    panels/LfoEditor.cpp
    panels/LowerWorkspace.cpp
    panels/MacroPad.cpp
    panels/MathEditor.cpp
    panels/ModulationEditor.cpp
    panels/ModulationPopup.cpp
    panels/NewPresetPanel.cpp
    panels/OnboardingControls.cpp
    panels/OnboardingView.cpp
    panels/PackDetails.cpp
    panels/PianoKeytracking.cpp
    panels/PresetBrowserPage.cpp
    panels/PresetList.cpp
    panels/PrismJobTray.cpp
    panels/PrismPanel.cpp
    panels/RoutingPage.cpp
    panels/SaveAsPanel.cpp
    panels/SchemaControls.cpp
    panels/PerformancePanel.cpp
    panels/SeaboardPage.cpp
    panels/SoundpackLibrary.cpp
    panels/SoundpackModel.cpp
    panels/SourceParts.cpp
    panels/SourceCard.cpp
    panels/SourcePanel.cpp
    panels/SynthPage.cpp
    panels/TuningButton.cpp
    panels/UnsavedDialog.cpp
    schema/ControlValue.cpp
    schema/SourceControls.cpp
    "${ui_control_catalog_source}"
)
target_include_directories(solstice_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(solstice_ui
    PRIVATE solstice_juce_headers solstice_ui_fonts solstice_ui_icons
    PUBLIC solstice_preset
    INTERFACE solstice_juce
)
