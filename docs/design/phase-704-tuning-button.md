# Phase 704 design: Tuning button on the SEABOARD tab

Issue: [#704](https://github.com/sabbour/solstice/issues/704). Spec: [Find tuning from the playing view](../specs/MAQAM_TUNING.md#find-tuning-from-the-playing-view). Architecture: [ARCHITECTURE.md](../ARCHITECTURE.md). Visual contract: [Tuning button mocks](../../.impeccable/mocks/README.md#tuning-button).

## What this phase delivers

A player on the SEABOARD tab sees a `Tuning` button beside the `Seaboard` and `Perform` switch. The button shows the current tuning mode. A click, Enter, or Space opens the settings that already own tuning, with the keyboard focus on `Tuning mode`. The desktop application opens `Audio and MIDI Settings`. Solstice VST3 opens `MIDI Settings`. When the settings close, the focus goes back to the button.

The tuning behavior stays the same. The app menu path, the settings cards, the stored settings, the plug-in state, the preset bytes, and the audio path stay as they are. The phase adds one path to the existing controls and no second set of controls.

## Starting point

A user could not find Maqam and quarter-tone tuning from the place where the user plays. The only path is the app menu, then `Audio and MIDI Settings…` on the desktop or `MIDI Settings…` in the plug-in. These names describe devices and MIDI channels, so a player who looks for a scale or a tuning has no reason to open them. The playing views show tuning only after the user selects a mode: the `+50¢` row and strip in Quarter-tone keys, and the `−50¢` key labels in Maqam. In Standard, the SEABOARD tab gives no sign that tuning exists.

The SEABOARD tab has two views, and both are playing views. `SeaboardPage` shows the instrument and `PerformancePanel` shows the PERFORM view with the piano. Each view has its own `SegmentedSelector` view switch at `tokens::canvas::seaboard::viewSwitch` `{ 12, 42, 192, 44 }`, so the switch stays at the same place when the user changes the view. On the Seaboard view, the switch has explicit focus order 1. On the PERFORM view, the `Key` selector starts at x 328, which leaves the space from x 216 to x 316 free beside the switch.

`TopBarRegistration::menuCommand` handles `AppMenuCommand::AudioMidiSettings`. On the desktop, it calls `openDeviceSettings`, which shows `AudioMidiSettings` from `DesktopAudioSettings`. In the plug-in, it calls `showMidi`, which shows `MidiSettingsPanel`. Both cards already contain the `Tuning mode` selector and, in Maqam, the `Maqam profile` and `Tonic` selectors. Both cards return the focus to the menu button when they close. `TuningView.h` turns the stored `synth::TuningSettings` into the `ui::TuningModel` that the cards show. `EditorController` already sends the tuning to the piano and the Seaboard for their labels.

## Put the path where the player plays

The button goes on the SEABOARD tab because that tab is where a player strikes notes and where the tuning labels appear. It sits at the right of the view switch in both views, at the same place, so it does not move when the user changes the view. A new token `tokens::canvas::seaboard::tuningButton` `{ 216, 42, 100, 44 }` holds the caption `Tuning` and a 24 px button under it, on the same lines as `View` and its switch. The 12 px gap matches the gap between the switch and the left edge, and the 100 px width ends 12 px before `Key` on the PERFORM view, so no PERFORM control moves.

The top bar is not the place for the button. Its groups use the measured rectangles of the reference, and it also shows on the SYNTH, ROUTING, and EFFECTS pages, where the user edits a sound and does not play a performance. The Keytracking piano on those pages keeps its measured layout, as it does for the Quarter-tone row.

The button is a button and not a tuning selector. A copy of `Tuning mode`, `Maqam profile`, and `Tonic` on the page would give each setting two owners that must stay equal, and it would need its own Studio Player rule, reset rule, and hidden-group focus rule. The profile list also changes in [#705](https://github.com/sabbour/solstice/issues/705). A path to the one card keeps each tuning setting and each profile choice in one place.

The button text names the mode in a short form that fits in 100 px at the control value size. `Quarter tones` is the longest text at about 78 px. The profile and the tonic do not fit at this width without a move of `Key`, so the tooltip and the accessible name give the full setting.

| State | Button text | Tooltip and accessible name |
| --- | --- | --- |
| Standard | `Standard` | `Tuning: Standard. Opens Audio and MIDI Settings.` |
| Quarter-tone keys | `Quarter tones` | `Tuning: Quarter-tone keys. Opens Audio and MIDI Settings.` |
| Maqam | `Maqam` | `Tuning: Maqam, Rast (Upper Rast), C. Opens Audio and MIDI Settings.` |
| Hosted Studio Player plays | `Unavailable` | `Tuning modes require the Solstice engine. Opens Audio and MIDI Settings. The card takes the focus and gives the reason.` |

In the plug-in, the text names `MIDI Settings`. The profile name comes from the same profile names that the card shows, so a profile from #705 shows without a change to the button. The button stays enabled while hosted Studio Player plays, because the card shows the reason and the user can change the engine from the menu.

## Open the card at Tuning mode

Both views get one typed action and one model, so the UI components stay service-free. `SeaboardPage` and `PerformancePanel` each get `setTuningCallback(std::function<void()>)` and `setTuningButton(TuningButtonModel)`. `TuningButtonModel` holds the button text, the full setting, the card name, and the unavailable reason. `tuningButtonModel` makes it from the `ui::TuningModel` that the cards show. The `TuningButton` composite in `src/ui/panels` shows only when the callback is set, as the view switch does. It reuses `ActionButton` and the caption style of `View`, and it presses on Return and Space. It uses only the values in `Tokens.h`.

`EditorController` sets both callbacks to one function in the top bar registration. The top bar registration sets `EditorParts::showTuning`. On the desktop, it calls `EditorPlatform::openTuningSettings`, which `Main.cpp` sets to `DesktopAudioSettings::showTuning`. In the plug-in, it shows `MidiSettingsPanel`. Both paths call `AppShell::showModal` with the Tuning button as the opener and the card's `tuningFocusTarget()` as the focus. The menu path calls `showModal` without a focus, so it keeps the first control. `AppShell` gives the focus back to the opener when `Done` or Escape closes the card. This is the rule in [EDITOR_UI.md](../specs/EDITOR_UI.md) for each overlay. The menu path keeps its current focus and return.

While hosted Studio Player plays, the desktop card disables `Tuning mode`. A focus on the next enabled control would put the user on `Member channels` or an input check box with no word about tuning. For this reason, `TuningCardFocus` checks the tuning availability when the card shows. If the tuning is unavailable, the card itself takes the focus. The card sets `setWantsKeyboardFocus(true)` for this case only. Its accessible title is the card title, and its accessible description is `Tuning modes require the Solstice engine. Select the Solstice engine in the app menu.` A screen reader reads the title and the reason when the focus arrives. The card draws the focus ring on the reason text at the right of the selector, so a sighted keyboard user sees the same message. The disabled selector also gets the reason as its accessible description, so a screen reader that reads the card in browse mode finds it there. From the card, Tab goes to the first enabled control, and Escape and `Done` return the focus to the button as before. The plug-in never hosts Studio Player, so its card always has an enabled `Tuning mode`. The MIDI settings model reads `nativeAudio()` of the engine, so both cards use the same rule.

`EditorController` makes the `TuningButtonModel` from the same `synth::TuningSettings` and engine state that it sends to the piano and the Seaboard. A change in the card goes through the existing `setTuning` call, so the button text changes at the same time as the labels.

The keyboard order puts the button directly after the view switch. On the Seaboard view, Tab goes from `View` to `Tuning`, then to the preset selector, `Octave down`, the surface, and `Octave up`. On the PERFORM view, Tab goes from `View` to `Tuning`, then to `Key` and the controls after it. The Seaboard view still gives the focus to the surface when it opens, so Space still plays at once.

## Build order

```text
A Tuning button and focus path
```

The phase has one slice because the button, its model, and the focus target only make sense together.

### Slice A: Tuning button and focus path

Branch `ui/704-tuning-button`. Add the token, the button in both views, the typed model and action, the focus target in both cards, and the focus return. Update the gallery snapshots and add a Changeset.

Tests:

- A UI test sets each model in the table and checks the button text and the accessible name. A click, Enter, and Space each call the callback once.
- The layout contract test checks that `Tuning` follows `View` on the Seaboard view and the PERFORM view, at the token bounds, and that the PERFORM `Key` keeps its bounds.
- A headless editor test activates the button in the desktop shell and in the plug-in shell. It checks that the correct card opens with the focus on `Tuning mode`. It selects Maqam in the card and checks that the button shows `Maqam`. It presses Escape and checks that the focus is on the button. It opens the card from the app menu and checks the current focus and return.
- A headless editor test selects the hosted Studio Player engine and activates the button. It checks that the card has the focus, that its accessible description is the unavailable reason, and that the disabled `Tuning mode` selector has the same description. It presses Tab and checks that the focus is on the first enabled control. It presses Escape and checks that the focus is on the button. It opens the card from the app menu in the same state and checks that the menu focus is the same as on `main`.
- A desktop test with `SOLSTICE_DESKTOP_TESTS=1` uses only the keyboard: Tab from `View` to `Tuning`, Enter, Down to `Maqam`, and Escape. With hosted Studio Player, the same keys put the focus on the card with the reason, and Escape returns it to the button.
- The gallery adds `seaboard-tuning-button-canvas`, `seaboard-tuning-button-75`, `perform-tuning-button-canvas`, and `perform-tuning-button-75`. The other gallery states set no Tuning callback, so their snapshots stay the same. `dialog-audio-midi-maqam` already shows the card that the button opens.

## Not in this phase

- New Maqam profiles. [#705](https://github.com/sabbour/solstice/issues/705) adds them to the existing selector.
- A tuning control on the SYNTH, ROUTING, or EFFECTS pages and a keyboard shortcut.
