# Solstice mock gallery

Use the PNGs as visual references. [`DESIGN.md`](../../DESIGN.md) defines the visual system. [`manifest.json`](manifest.json) records the mock goals, regions, states, and issues.

Use the [screen inventory](SCREENS.md) to find the spec, implementation slice, snapshot names, and status for each screen or state.

<a id="onboarding"></a>
## First-launch onboarding

![First-launch onboarding](00-onboarding.png)

- **Goal:** Verify paths, patch EXE and VST3, then enter the editor.
- **Issue:** #3
- **Spec:** [ONBOARDING.md](../../docs/specs/ONBOARDING.md)
- **Regions:** wordmark top bar, EXE status, VST3 status, Check Again, preset folders, Soundpack folder, patch action, continue action, status bar, Help toggle
- **States:** missing, original, patched, unsupported, busy, failed, ready, patch disabled, continue disabled

Onboarding uses the AppShell chrome without the editor tabs. The top bar shows only the wordmark and `Setup`. The EXE is `original` and ready to patch. The VST3 is `busy` because another app uses it, so its row shows `Check Again` and the note that tells you to close that app. `Patch EXE + VST3 (Admin)` stays disabled while a target is busy. The preset folder is ready. The Soundpacks folder is missing and offers `Create` and `Change`. `Continue to Synth Editor` stays disabled, and its caption names what remains. The status bar repeats the readiness and holds the `Help` toggle.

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
- **Specs:** [SOUNDPACKS.md](../../docs/specs/SOUNDPACKS.md), [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#install)
- **Regions:** top bar, pack library, New, Duplicate, Delete, Import, pack details, cover art, preset selector, preset type, package preview, install target, collision policy, validation, Install Selected, progress, patch badges
- **States:** draft, valid, invalid, selected, installing, waiting, backed-up, installed, failed

The page uses the same top bar as `SYNTH`. No editor tab is selected, and `INSTALL` has the selected state. The library shows one row for each pack state: installed with a backup, valid, draft, and invalid. Two packs have checks, so the action reads `Install Selected (2)`. Each preset row has its own `MPE` or `Standard` selector. The progress group shows the first pack at 60% and the second pack waiting, because Solstice installs each pack on its own. The status bar shows the read-only patch badges. Cover art is abstract Solstice art.

<a id="control-library"></a>
## Primitive control library

![Primitive control library](05-control-library.png)

- **Goal:** Define reusable native JUCE control primitives.
- **Issue:** #4
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#gestures-and-feedback)
- **Regions:** knobs, sliders, toggles, selectors, editors, buttons, badges, errors, lists, progress
- **States:** normal, hover, focus, active, selected, disabled, read-only, invalid, busy

<a id="structural-controls"></a>
## Structural synth controls

![Structural synth controls](06-structural-controls.png)

- **Goal:** Define reusable graph and domain composites.
- **Issue:** #4
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#lower-workspace)
- **Regions:** source card, filter card, envelope editor, LFO editor, 5D graph, mod connection, routing matrix, FX chain, wavetable slots, XY pad, keytracking piano, global controls
- **States:** normal, selected, disabled, empty, modified, dragging, playing, released

The keytracking piano shows two sounding notes with the Strike, Press, Glide, and Slide marks, and one released note with the Lift mark. The piano shows the Lift mark for 200 ms after release. If two notes sound on one key, the key splits into one lane for each note.

<a id="workflow-controls"></a>
## Workflow controls

![Workflow controls](07-workflow-controls.png)

- **Goal:** Define onboarding and installer workflow components.
- **Issue:** #4
- **Spec:** [SOUNDPACKS.md](../../docs/specs/SOUNDPACKS.md#preview-and-select-packs-for-installation)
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

<a id="preset-library-read-only"></a>
![Read-only editor for a play-only preset](08-preset-library-read-only.png)

A factory preset or a preset with a version other than 2.0.11 plays with read-only controls. A banner under the top bar names the source, the collection, and the version. `SAVE` does not show, and `SAVE AS` is not available for a version other than 2.0.11. The piano still plays.

<a id="preset-library-unsaved"></a>
![Unsaved changes dialog](08-preset-library-unsaved.png)

If the current preset has edits, Solstice asks before it loads another preset. The dialog title is `CHANGES WILL BE UNSAVED`. It offers `CANCEL`, `OK`, and the `IGNORE WARNINGS` switch. `CANCEL` has the focus.

<a id="preset-library-save-as"></a>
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

<a id="mod-matrix"></a>
## Mod matrix

![Mod matrix](11-mod-matrix.png)

- **Goal:** Read and change every modulation connection in the `MOD MATRIX` tab of the lower workspace.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#first-row)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS tab, MOD MATRIX tab, SOURCE, DESTINATION, AMOUNT, CURVE, scrollbar, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** MOD MATRIX selected, selected row, bipolar amount, modulation source dot, list scrolls

The page is `SYNTH`. The `MOD MATRIX` tab is selected, so the center of the first lower row shows the connections in place of the five curves. Each row has a source selector, the destination, an amount slider that fills from zero, the value, and a curve thumbnail. The rows show the `Filter 1 Cut` connections from the [modulation pop-up](#modulation-popup): `Keytracking 1` at `100 %`, `Env 2` at `51 %`, `LFO 1` at `-42 %`, and `Press` at `11 %`. `Macro 1` at `28 %` is below the fold, so the list scrolls. The `Env 2` row is selected.

<a id="selector-menus"></a>
## Selector menus

![Selector menus](12-selector-menus.png)

- **Goal:** Show each editor selector open, with its choices in Equator2 order and case.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#gestures-and-feedback), [FIELD_VALUES.md](../../docs/specs/FIELD_VALUES.md)
- **Regions:** SOURCE TYPE, NOISE TYPE, VOICE MODE, PRESET SLIDE MODE, FILTER TYPE tile grid, LFO WAVE SHAPE, EFFECT TYPE, CHAIN CONFIGURATION, FX MOD, ENVELOPE MODE, MATH OPERATION, FM MODULATOR, keyboard note
- **States:** closed, open, selected choice, focus

Each tile names the selector and the control that owns it. The closed selector is above its open menu. The selected choice has a lighter row, a cyan bar, and a check. The source type shows `WAVETABLE` in upper case when closed and `Wavetable`, `Sampler`, `Noise`, `Granular` in the menu. The filter type opens as a grid of 15 tiles, five in each row, from `LP12` to `WAVEFOLDER`. The LFO wave menu shows seven waveform buttons from `Square` to `Random SH`, with `Sine` selected. The effect type menu lists 17 choices from `Empty` to `Utility Gain`. `FX MOD` uses the same menu style and lists its four choices as text.

<a id="source-expanded"></a>
## Expanded Noise and Sampler sources

![Expanded Noise and Sampler sources](13-source-expanded.png)

- **Goal:** Edit an expanded Noise source, and show a Sampler or Granular source as read-only with its reason.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#source-rows), [HELP.md](../../docs/specs/HELP.md#understand-why-an-action-is-unavailable)
- **Regions:** top bar, NOISE center panel, noise type selector, Width, Density, source FILTER, Source 6 row, SAMPLER center panel, READ-ONLY badge, reason banner, Source 4 row, Help strip
- **States:** expanded source, accent badge and edge, read-only, powered off

The sheet shows two `SYNTH` top panels. In the upper panel, Source 6 is on and expanded, so its number badge and its left edge show the accent. The center shows the noise graph, the `White` noise type selector, and the `Width` and `Density` knobs, with the source `FILTER` below. In the lower panel, Source 4 is a Sampler and is expanded. Its type and its content `Nylon Guitar` stay visible. The Sampler controls use the read-only state, and a banner gives the reason: Solstice V1 edits Wavetable and Noise sources only. The Help strip gives the read-only reason for a field that Solstice does not edit yet. A Granular source uses the same state and reason.

<a id="effects-loaded"></a>
## Effects with a loaded slot

![Effects with a loaded slot](14-effects-loaded.png)

- **Goal:** Edit a loaded effect slot and its controls in Equator2 order, with the shared lower workspace below.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#effects)
- **Regions:** top bar, chain header, lane inputs, effect slots 1-12, selected slot, effect type selector, Bitcrusher controls, MACROS, MOD PANELS, MOD MATRIX, 5D curves, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** empty slot, loaded slot, selected slot, slot bypassed, slot enabled

The chain header shows `EFFECTS BYPASS` off and `CONFIGURATION` set to `Mixed`. Slot 1 holds `Bitcrusher` and is selected. Slot 2 holds `Room Reverb` and is on. Slot 7 holds `Chorus` and its power toggle is off. The other slots show `EMPTY`. The selected slot panel shows the power toggle, the `Bitcrusher` type selector, `Load...`, and the save icon. Its six knobs `Drive`, `Reduce`, `Crush`, `Tone`, `Level`, and `Dry / Wet` are in three staggered rows. The lower workspace is the same as on `SYNTH`.

<a id="synth-narrow"></a>
## Synth workspace, narrow

![Synth workspace, narrow](15-synth-narrow.png)

- **Goal:** Use `SYNTH` in a 600 px window: one column of tiles, compact tabs, and a scrolling page.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#synth), [DESIGN.md](../../DESIGN.md#shape-and-spacing)
- **Regions:** two-row top bar, compact tabs, SOURCE 1, SOURCE 2, SOURCE 3, WAVETABLE, FM, RING MOD, FILTER, SOURCE 4 header, scrollbar
- **States:** narrow layout, expanded source, powered off, scrolled to top

The window is 600 logical px wide, below the 960 px breakpoint. The image shows it at 1.5x. The top bar keeps every control in the same order on two rows. The tabs are compact, with each icon above its name, and `SYNTH` is selected. The tiles stack in one column in reading order: Sources 1 to 3, the expanded source, then Sources 4 to 6, the two filters, and the lower workspace. The page scrolls, and Source 4 starts at the bottom edge.

<a id="routing-narrow"></a>
## Routing workspace, narrow

![Routing workspace, narrow](16-routing-narrow.png)

- **Goal:** Use `ROUTING` in a 600 px window: one column of tiles, compact tabs, and a scrolling page.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#routing), [DESIGN.md](../../DESIGN.md#shape-and-spacing)
- **Regions:** two-row top bar, compact tabs, SOURCE 1 sends, SOURCE 2 sends, SOURCE 3 sends, FILTER CONFIGURATION, RING MOD, SOURCE 4 header, scrollbar
- **States:** narrow layout, hover value, selected configuration, powered off, scrolled to top

Each source tile keeps its header and its five sends `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry` in one row. The Source 1 `Filter 1` knob shows `-9.5 dB` in place of its label during hover. The four `FILTER CONFIGURATION` tiles stay in one row, and `SERIAL` is selected. `RING MOD` follows, then Sources 4 to 6, the filter outputs, and the lower workspace.

<a id="effects-narrow"></a>
## Effects workspace, narrow

![Effects workspace, narrow](17-effects-narrow.png)

- **Goal:** Use `EFFECTS` in a 600 px window: one column of tiles, slots in three columns, and a scrolling page.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#effects), [DESIGN.md](../../DESIGN.md#shape-and-spacing)
- **Regions:** two-row top bar, compact tabs, chain header, lane inputs, effect slots 1-12, selected slot, Bitcrusher controls, scrollbar
- **States:** narrow layout, loaded slot, selected slot, empty slot, scrolled to top

The chain header stays on one row. The lane inputs `FX 1`, `FX 2`, and `DRY` sit in one row. The 12 slots reflow to three columns and four rows, in slot order, and keep the 96 px minimum column width. The selected slot panel follows the slots and keeps the staggered Bitcrusher knobs. The lower workspace is below the fold.

<a id="about"></a>
## Version and credits

![Version and credits](20-about.png)

- **Goal:** Show the version, the license, the credits, and the third-party licenses from the Solstice wordmark.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar)
- **Regions:** wordmark opener, ABOUT SOLSTICE modal, version, LICENSE, CREDITS, THIRD-PARTY LICENSES, Manual, Close
- **States:** focus on opener, modal open

The wordmark opens this modal in place of the ROLI logo action. The panel gives the version and links to the [MIT license](../../LICENSE) for Solstice code. `CREDITS` names JUCE 8, the VST3 SDK, and Red Hat Display. Use the [third-party notices](../../THIRD_PARTY_NOTICES.md) for dependency and binary license terms. `Open Third-Party Licenses` shows the full license texts. `Manual` opens the manual. Focus returns to the wordmark when the modal closes.

<a id="app-menu"></a>
## App menu

![App menu](21-app-menu.png)

- **Goal:** Open the app commands from the menu icon: Open, audio and MIDI settings, animation, the manual, and support.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar)
- **Regions:** menu icon, Open…, Audio and MIDI Settings…, Animation, Manual, Support
- **States:** menu open, hover row, toggle on, external link

The menu drops from the menu icon over the `SYNTH` page without a scrim. `Open…` loads a preset file from outside the library and asks first if the preset has edits. `Audio and MIDI Settings…` opens the settings modal. `Animation` is a switch that turns interface motion on or off. `Manual` and `Support` open in the browser, so they show an external-link mark.

<a id="audio-midi-settings"></a>
## Audio and MIDI settings

![Audio and MIDI settings](22-audio-midi-settings.png)

- **Goal:** Choose the audio output, sample rate, and buffer size, test the output, and enable MIDI inputs with their MPE state.
- **Issue:** #5, for #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar), [VST3_HOST.md](../../docs/specs/VST3_HOST.md)
- **Regions:** AUDIO OUTPUT, Driver type, Output device, Sample rate, Buffer size, Test tone, MIDI INPUTS, MPE badge, Reset to Defaults, Done
- **States:** modal open, input enabled, input disabled, MPE input, Standard input, meter active

The modal opens over the current page with a scrim. `Play Test Tone` sends a short tone to the selected output, and the meter shows its level. Each MIDI input has a check box and a badge. `MPE` marks an input that sends per-note gestures. `Standard` marks an input that does not. A green dot shows an input that sends notes now.

<a id="new-preset"></a>
## New preset

![New preset](23-new-preset.png)

- **Goal:** Start a preset from a blank preset or a template, and protect the current edits.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar), [PRESET_EDITING.md](../../docs/specs/PRESET_EDITING.md), [PRESET_LIBRARY.md](../../docs/specs/PRESET_LIBRARY.md)
- **Regions:** NEW opener, Blank preset, TEMPLATES, type column, Cancel, Create, unsaved note
- **States:** focus on opener, blank selected, unsaved edits, modal open

`NEW` opens this chooser. `Blank preset` starts from the `init MPE` baseline and is selected by default. Each template row shows its type. The current preset has edits, so the note at the bottom tells you that `Create` asks before it replaces them. That question uses the `CHANGES WILL BE UNSAVED` dialog. The template names are fixtures until a spec defines the template set.

<a id="vst3-states"></a>
## VST3 status in the top bar

![VST3 status in the top bar](24-vst3-states.png)

- **Goal:** Show VST3 Loading, VST3 Ready, and VST3 Error with Select VST3 at normal and narrow widths.
- **Issue:** #5, for #66 and #63
- **Specs:** [VST3_HOST.md](../../docs/specs/VST3_HOST.md), [HELP.md](../../docs/specs/HELP.md)
- **Regions:** top bar, INSTALL, VST3 status, Select VST3, error tooltip, narrow two-row top bar
- **States:** loading, ready, error, focus on Select VST3, tooltip shown, narrow

The status sits under `INSTALL` at the right of the top bar. `VST3 Loading` uses the information color and a spinner. `VST3 Ready` uses the success color. `VST3 Error` uses the error color and adds `Select VST3`, and the preset field gives up width for the button. The tooltip names the error and points to `Select VST3`. At the narrow width the top bar wraps into two rows, as in the narrow synth mock. `INSTALL`, the status, and `Select VST3` stay visible.

<a id="prism-empty"></a>
## PRISM panel: choose a source

![PRISM panel: choose a source](30-prism-empty.png)

- **Goal:** Open the PRISM panel beside the real editor and choose a source: drop a file, search YouTube, or reuse a recent source.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#open-the-panel-and-choose-audio)
- **Regions:** top bar PRISM entry (active), SYNTH page narrowed, unchanged, PRISM panel header and close, drop zone with Open file, YouTube search field, YouTube results with Use, RECENT SOURCES, audio stays local note
- **States:** panel open, no source, search results, recent sources

The panel opens beside the unchanged SYNTH page. You can drop an audio file, open a file, or search YouTube and select **Use** on a result. **RECENT SOURCES** lists the source library, so you can reuse a source to match another instrument. One line says that audio stays on this computer and that only the search text goes to YouTube.

The `PRISM` entry opens and closes the panel beside the editor. The editor narrows to make room. At narrow widths the panel becomes a bottom sheet.

<a id="prism-clips"></a>
## PRISM panel: mark clips

![PRISM panel: mark clips](31-prism-clips.png)

- **Goal:** Scrub the source waveform and mark clips of the same sound. Marking starts separation, stem choice, and note detection in the background.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#mark-clips-and-start-a-match)
- **Regions:** source row with Change, overview strip and zoomed waveform, numbered clip regions 1-3, playhead and scrub, Loop, CLIPS list with start, end, length, stage row Separate, Notes, Match, inline progress and Cancel, Stem chip (auto) and other stems, Notes chips (note and Hz), dimmed match area, Stop, Save As, Discard
- **States:** clips marked, separating, stem chosen automatically, notes found, match not started

You scrub the source waveform and drag across it to mark clips of the same sound. The clips have numbers, and the **CLIPS** list shows the start, end, and length of each one. When you mark a clip, PRISM starts the background work. It separates only those clips with HTDemucs 6s, chooses the stem, and detects the notes. The stage row and the progress bar show the current stage, and **Cancel** stops the job. The **Stem** chip shows the automatic choice: the stem with the most energy at the clip pitches. One click on another stem chip changes it. The **Notes** chips show the note and its frequency in Hz. The editor stays usable during the work.

<a id="prism-matching"></a>
## PRISM panel: matching in progress

![PRISM panel: matching in progress](32-prism-matching.png)

- **Goal:** Show matching in the real editor: SYNTH controls move to each new best candidate, changed controls carry a PRISM marker, and the Changes list fills.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#play-and-refine-the-candidate)
- **Regions:** preset selector with *, PRISM markers on changed controls, focus ring on the selected change, tooltip with reason, stage row and progress, Match score with start score, A/B Reference and Solstice, Loop, audition Root, +3rd, +5th, +Oct, CHANGES list (label, old to new, reason, clear or estimate), Stop, Save As (disabled), Discard
- **States:** matching, live preview paused, change selected, searching remaining blocks

During matching, the real controls move to each new best candidate, and the preset name shows `*`. Each control that PRISM changes has a small cyan PRISM marker. When you select a line in **CHANGES**, Solstice moves to that control and shows the focus ring. The tooltip of the control gives the reason, for example "Cut 1.0 kHz → 3.2 kHz. Highs fall away above 2-3 kHz in the reference." Each line in **CHANGES** shows the Equator2 label, the old and new values, a short reason, and the word **clear** or **estimate**. The match score rises from the score of the start preset. Live preview pauses while PRISM plays candidates. **Stop** keeps the best result.

<a id="prism-done"></a>
## PRISM panel: match done

![PRISM panel: match done](33-prism-done.png)

- **Goal:** Review the finished match in A/B, read the reason for each change in the Help strip, and save the result to My presets.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#play-and-refine-the-candidate)
- **Regions:** PRISM markers on changed controls, focused control with focus ring, Help strip with the reason, stages done, Match 91 / 100 from start 41, A/B with B Solstice selected, CHANGES list with six changes, no editable field note (amber), Save As, Keep matching, Discard
- **States:** done, live preview on, change selected, Save As ready

When matching is done, all stages show a check and live preview starts again. In A/B, **B Solstice** plays the result at the same loop position as the reference. The Help strip shows the reason for the control that has focus and tells you that PRISM keeps a value that you set. If a part of the sound has no editable field, an amber line tells you that the value of the start preset stays. **Save As** saves the result as a new preset in **My presets**. **Keep matching** continues the search. **Discard** goes back to the preset from before PRISM started.

<a id="prism-states"></a>
## PRISM states sheet

![PRISM states sheet](34-prism-states.png)

- **Goal:** Show the narrow layout and the PRISM panel states.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#keep-working-during-a-job)
- **Regions:** narrow bottom sheet, pinned control, download failed, separation cancelled, no editable field and insufficient evidence, reuse a source
- **States:** bottom sheet, pinned, download failed, separation cancelled, no editable field, insufficient evidence, reuse cached stems

The states sheet shows six states:

- The narrow bottom sheet, with the score, A/B, the changes, **Save As**, and **Discard**.
- A pinned control. When you change a control during matching, PRISM keeps your value: "You set this. PRISM keeps it."
- A failed download, with **Retry**, **Sign in to YouTube**, and **Open file**.
- Cancelled separation. The clips stay marked, and **Start again** runs the separation again.
- A part with no editable field, and a part with insufficient evidence, for example when the clips end before the reverb tail.
- A recent source used again for another instrument. The earlier clips show as dim outlines. The new clips use the cached stems, so PRISM does not download or separate the audio again.
