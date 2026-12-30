# Phase 877 design: Live tuning

Issue: [#877](https://github.com/sabbour/solstice/issues/877). Spec: [Maqam tuning](../specs/MAQAM_TUNING.md#change-tuning-from-the-playing-view). Architecture: [Shared editor](../ARCHITECTURE.md#dependency-rules). Visual contract: [Tuning mocks](../../.impeccable/mocks/README.md#tuning-button).

## What this phase delivers

Players change tuning while the instrument stays visible and playable. The Tuning button beside View opens compact controls in both Seaboard and Perform. Both views use the same saved values as Settings.

## Starting point

`TuningButton` shows the current mode but opens the full settings card. That card blocks the instrument. `AudioMidiSettings` and `MidiSettingsPanel` already share selector models, choices, and typed actions. `applyTuningAction` converts those actions to native tuning settings. `EditorEngine::setTuning` reaches desktop persistence or plug-in project state.

## Use the free header space

Perform puts Key and Scale directly after the Tuning button. A panel immediately against the button covers these controls. The free header space between Scale and Clock accommodates two compact rows without a move of another control. The panel uses that space in both views. Its first row contains the mode and approximation text. Its second row contains the profile and tonic.

The selectors reuse the existing `ComboBox` primitive. Small frames show their value boxes without a separate caption row. Accessible names and tooltips retain each complete label and value. The controls fit the existing canvas and scale with the editor at its minimum size. Tokens own the panel bounds and selector widths.

`TuningButton` owns the panel and its open state. Its wider bounds pass pointer events through the empty area between the button and panel. The panel has no scrim and takes no modal focus. Thus instrument pointers, held notes, and Performance controls keep their existing paths.

## Keep one settings owner

The shared editor sends each panel action through `applyTuningAction` and `EditorEngine::setTuning`. A successful action refreshes both views and their key labels. The desktop engine uses the same host setting as Audio and MIDI Settings. The plug-in engine uses its processor setting, which the project codec already saves.

The panel receives availability with each model. Hosted Studio Player disables its selectors and shows the existing reason. The panel takes focus and announces that reason with the action to select the Solstice engine.

## Preserve keyboard access

The button handles click, Enter, and Space. Opening gives focus to the mode selector, or to the unavailable reason. Tab then follows mode, profile, and tonic. Escape closes the panel and returns focus to the button. A second activation also closes it. A view or page change closes both panels before the next page receives focus.

## Build order

### Slice A: Shared compact controls

Branch `ui/live-tuning` contains the panel, shared action path, focused tests, mocks, and Changeset.

The editor tests cover changes from both views, the shared saved value, key labels, unavailable actions, and page dismissal. UI tests cover the keyboard path, panel bounds, and pointer pass-through across the unchanged Key and Scale controls. Gallery cases capture each open panel at canvas size and 75% scale. The existing tuning and held-note tests cover the unchanged audio contract.

Native builds and gallery captures run in the coordinated shared build slot. The draft remains open until those results are available.
