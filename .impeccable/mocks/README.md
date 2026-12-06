# Solstice mock gallery

The PNG is the visual reference. Palette and typography are specified in [`DESIGN.md`](../../DESIGN.md); raster mocks remain visual references, not token-perfect renders.

The entries below are the text contract used by issues, tests, implementation, and agents. Machine-readable data lives in [`manifest.json`](manifest.json). [`DESIGN.md`](../../DESIGN.md) owns the visual system.

<a id="onboarding"></a>
## First-launch onboarding

![First-launch onboarding](00-onboarding.png)

- **Goal:** Verify paths, patch EXE and VST3, then enter the editor.
- **Issue:** #3
- **Regions:** EXE status, VST3 status, preset folders, Soundpack folder, patch action, continue action
- **States:** missing, original, patched, unsupported, busy, failed, ready

<a id="synth"></a>
## Synth workspace

![Synth workspace](01-synth.png)

- **Goal:** Edit the six sources, the expanded source, both filters, and the shared lower workspace in the Equator2 layout.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS, MOD MATRIX, 5D curves, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** default, expanded source, powered off, hover value, edited, playing

The top bar follows the order in the editor spec, from the wordmark to the menu icon. `INSTALL` and the VST3 status sit apart at the right. The preset name shows `*` because the preset has an edit, so `SAVE` shows. Source 1 is expanded in the center. Sources 2 to 6 are off and dim. The `FILTER 1` `Cut` knob shows its value `1.0 kHz` in place of its label during hover.

The lower workspace is the same on `SYNTH`, `ROUTING`, and `EFFECTS`. The keytracking piano shows the [MPE gestures](../../docs/specs/MPE_PIANO.md) of each note that sounds. Two keys show Press as a cyan fill from the bottom, Strike as a red bar at the top, Glide as an orange line with a tick, and Slide as a green diamond. A third key shows Lift as a violet up arrow after its release.

<a id="routing"></a>
## Routing workspace

![Routing workspace](02-routing.png)

- **Goal:** Send each source, the ring mod signal, and both filters to FX 1, FX 2, and Dry, and pick the filter configuration.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#routing)
- **Regions:** top bar, source sends 1-3, source sends 4-6, FILTER CONFIGURATION, RING MOD, FILTER 1 sends, OUTPUTS (VCAS), FILTER 2 sends, shared lower workspace
- **States:** default, selected configuration, powered off, hover value, modulated send, filter off

Each source row has `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry`. Filter sends have a bright arc, and FX and dry sends have a grey arc. The `FILTER 1` `FX 1` knob has a dashed ring because a modulation source drives it. `FILTER 2` is off and dim.

<a id="effects-global"></a>
## Effects and global settings

![Effects and global settings](03-effects-global.png)

- **Goal:** Edit the effect chain and the 12 effect slots, and open `GLOBAL PRESET SETTINGS` as a modal.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#effects)
- **Regions:** top bar, chain header, lane inputs, effect slots 1-12, selected slot, Bitcrusher controls, shared lower workspace, GLOBAL PRESET SETTINGS modal
- **States:** empty slot, loaded slot, selected slot, modal open, portamento dimmed in Poly

Slot 1 holds `Bitcrusher`, and the panel at the right shows its six knobs in three staggered rows. The modal opens under the top bar with a scrim over the page. `VOICE MODE` is `Poly`, so the voice count shows `16 Voices` and the portamento row is dim.

<a id="soundpacks"></a>
## Soundpack library and install

![Soundpack library and install](04-install-patch.png)

- **Goal:** Create multiple packs, select presets and cover art, then install selected packs.
- **Issue:** #7
- **Regions:** pack library, pack details, cover art, preset selector, package preview, validation, install target, progress
- **States:** draft, valid, invalid, selected, installing, backed-up, installed, failed

<a id="control-library"></a>
## Primitive control library

![Primitive control library](05-control-library.png)

- **Goal:** Define reusable native JUCE control primitives.
- **Issue:** #4
- **Regions:** knobs, sliders, toggles, selectors, editors, buttons, badges, errors, lists, progress
- **States:** normal, hover, focus, active, selected, disabled, read-only, invalid, busy

<a id="structural-controls"></a>
## Structural synth controls

![Structural synth controls](06-structural-controls.png)

- **Goal:** Define reusable graph and domain composites.
- **Issue:** #4
- **Regions:** source card, filter card, envelope editor, LFO editor, 5D graph, mod connection, routing matrix, FX chain, wavetable slots, XY pad, keytracking piano, global controls
- **States:** normal, selected, disabled, empty, modified, dragging, playing, released

The keytracking piano shows two sounding notes with the Strike, Press, Glide, and Slide marks, and one released note with the Lift mark. The piano shows the Lift mark for 200 ms after release. If two notes sound on one key, the key splits into one lane for each note.

<a id="workflow-controls"></a>
## Workflow controls

![Workflow controls](07-workflow-controls.png)

- **Goal:** Define onboarding and installer workflow components.
- **Issue:** #4
- **Regions:** navigation, preset picker, hash status, patch progress, pack list, preset list, file path, cover crop, package tree, validation, confirmation, install progress
- **States:** normal, focus, selected, disabled, busy, empty, invalid

<a id="preset-library"></a>
## Preset library

![Preset library](08-preset-library.png)

- **Goal:** Find, audition, and load presets in the Equator2 browser layout, and protect edits with Save As and the unsaved dialog.
- **Issue:** #66, after #57
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#preset-browser), [PRESET_LIBRARY.md](../../docs/specs/PRESET_LIBRARY.md)
- **Regions:** top bar, library and Soundpacks, FILTERS, preset list, PRESET INFO, piano, read-only banner, CHANGES WILL BE UNSAVED dialog, SAVE AS panel
- **States:** browse, selected row, favorite, play-only, read-only editor, unsaved dialog, Save As, Update

The browser replaces the top panel and the lower workspace. The top bar stays, and the three editor tabs show as unselected. The four columns are the Soundpacks, `FILTERS`, the preset list, and `PRESET INFO`. A `C-2` to `C8` piano spans the bottom. The `MPE` chip is on, so the count shows `1`. User presets show the person icon after the type icon. Soundpack tiles use abstract Solstice art.

![Read-only editor for a play-only preset](08-preset-library-read-only.png)

A factory preset or a preset with a version other than 2.0.11 plays with read-only controls. A banner under the top bar names the source, the collection, and the version. `SAVE` does not show, and `SAVE AS` is not available for a version other than 2.0.11. The piano still plays.

![Unsaved changes dialog](08-preset-library-unsaved.png)

If the current preset has edits, Solstice asks before it loads another preset. The dialog title is `CHANGES WILL BE UNSAVED`. It offers `CANCEL`, `OK`, and the `IGNORE WARNINGS` switch. `CANCEL` has the focus.

![Save As with an existing name](08-preset-library-save-as.png)

`SAVE AS` puts the tag groups on the left and the name, description, and actions on the right. The name matches a preset in My presets, so the action is `Update` and a note tells you that it replaces the file. The target path shows under the description.

<a id="modulation-popup"></a>
## Modulation pop-up

![Modulation pop-up](09-modulation-popup.png)

- **Goal:** Add, change, and delete the modulation connections of one knob.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#right-click-modulation-pop-up)
- **Regions:** opener knob, SOURCE, DESTINATION, AMOUNT, DELETE, add row, close
- **States:** focus on opener, bipolar amount, empty add row, modal open

A right-click on the `FILTER 1` `Cut` knob opens the pop-up. Each connection has a source selector, the destination, an amount slider that fills from zero, and `DELETE`. The last row adds a connection. The opener keeps its focus ring, so focus can return to it when the pop-up closes.

<a id="help"></a>
## Context help

![Context help](10-help.png)

- **Goal:** Explain the focused control with a tooltip and the Help strip without covering a control.
- **Issue:** #66, for #63
- **Specs:** [HELP.md](../../docs/specs/HELP.md), [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md)
- **Regions:** focused control, tooltip, Help strip, status bar, Help toggle
- **States:** keyboard focus, tooltip shown, strip open

The `MATH 1` `Source 1` knob has keyboard focus. Its tooltip sits in the clear space under the operation selector and gives the value, the range, and the effect at each end. The Help strip sits above the status bar in its own space. It names the topic, explains it, gives a way to hear the change, and lists related controls. The `Help` toggle in the status bar is on.
