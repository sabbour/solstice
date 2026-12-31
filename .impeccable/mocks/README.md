# Solstice mock gallery

Use the PNGs as visual references. [`DESIGN.md`](../../DESIGN.md) defines the visual system. [`manifest.json`](manifest.json) records the mock goals, regions, states, and issues.

Use the [screen inventory](SCREENS.md) to find the spec, implementation slice, snapshot names, and status for each screen or state.

<a id="onboarding"></a>
## ROLI Setup

![First-launch onboarding](00-onboarding.png)

- **Goal:** Inspect paths, patch EXE and VST3, then return to the editor.
- **Issue:** #3
- **Spec:** [ONBOARDING.md](../../docs/specs/ONBOARDING.md)
- **Regions:** wordmark top bar, EXE status, VST3 status, Check Again, preset folders, Soundpack folder, patch action, continue action, status bar, Help toggle
- **States:** missing, original, patched, unsupported, busy, failed, ready, patch disabled, continue disabled

ROLI Setup uses the AppShell chrome without the editor tabs. The editor opens without this page unless a pair patch journal remains. The EXE and VST3 rows show the current file state. `Patch (administrator needed)` stays disabled while a target is busy. The preset folder is ready and offers `Change`. The Soundpacks folder is missing and offers `Create`. The Soundpacks row has no `Change`, because Solstice resolves the Public Documents root. `Return to Editor` stays available unless recovery is pending or the recovery journal cannot be checked. Solstice keeps the open preset and unsaved edits.

<a id="synth"></a>
## Synth workspace

![Synth workspace](01-synth.png)

- **Goal:** Edit the six sources, the expanded source, both filters, and the shared lower workspace in the Equator2 layout.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS, MOD MATRIX, 5D curves, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** default, expanded source, powered off, hover value, edited, playing

The top bar follows the order in the editor spec, from the wordmark to the menu icon. `INSTALL` and the VST3 status sit apart at the right. The preset name shows `*` because the preset has an edit, so `SAVE` shows. Source 1 is expanded in the center. Sources 2 to 6 are off and dim. The `FILTER 1` `Cut` knob shows its value `1.0 kHz` in place of its label during hover. A route moves the cutoff, so the knob shows the base tick and the route span on the inner edge of the track. While a note plays on the native engine, a dot on the track shows the cutoff of the newest voice.

The lower workspace is the same on `SYNTH`, `ROUTING`, and `EFFECTS`. The keytracking piano shows the [MPE gestures](../../docs/specs/MPE_PIANO.md) of each note that sounds. Two keys show Press as a cyan fill from the bottom, Strike as a red bar at the top, Glide as an orange line with a tick, and Slide as a green diamond. A third key shows Lift as a violet up arrow after its release.

The Keytracking curve and the full piano fill the note strip. The `SEABOARD` tab at the start of the center group opens the [Seaboard Block page](#seaboard-block).

## Seaboard Block

![Seaboard Block](seaboard-block.png)

- **Goal:** Play a chord by touch on a full instrument page, bend one note across the keywaves, see the five gestures from the screen and from an MPE instrument, and choose a preset without leaving the page.
- **Issue:** #393
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#seaboard-block-page), [MPE_PIANO.md](../../docs/specs/MPE_PIANO.md#play-the-seaboard-block)
- **Regions:** top bar with the selected `SEABOARD` tab, dark page, preset selector, instrument body, Octave down, keywaves, sharp ridges, upper glide ribbon, lower glide ribbon, Octave up
- **States:** idle, focus, disabled, mixed input, release, reduced motion, octave limit, preset list

The top bar is the only chrome. The page under it keeps the dark window color, and one dark Seaboard Block sits at its center. A compact preset selector box sits above the body, centred over the seven centre keywaves. It shows `init MPE`, the open preset, and opens the presets of `<` and `>` under the box. The body is twice as wide as it is high, has rounded corners, a soft rim, and a soft shadow. Twenty-five contoured keywaves fill the body between two smooth glide ribbons. Ten sharp ridges rise in groups of two and three, each with a light line down its centre. Each ridge drops on a curved shoulder, and its soft shadow bends into the groove of its lower keywave. The art comes from [`assets/seaboard/seaboard-block.svg`](../../assets/seaboard/README.md). A subtle chevron sits in each side bezel beside the upper ribbon. The page has no text, card, panel, or synth control.

The chord has four notes. `C3` from the screen bends up two keywaves, so the orange Glide line on both ribbons runs from `C3` to a tick at `D3`. Its green Slide light sits high with a glowing trail from the bottom of the field, inside a large soft cyan Press circle. An MPE instrument holds a second `C3` in its own lane. `E3` holds with light pressure, so its Press circle is small. The MPE instrument strikes `G3`, which opens a red Strike bloom. A violet Lift ripple grows and fades at the last position of a released `A3`, while its Press circle dissolves.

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
- **Regions:** top bar, pack library, New, Duplicate, Delete, Import, pack details, Name, Pack ID, Version, Author, Description, cover art, Save Pack, preset selector, preset type, package preview, read-only install target, collision policy, validation, Install Selected, progress, patch badges, ROLI folder, Open ROLI folder, ROLI Setup
- **States:** draft, valid, invalid, selected, installing, waiting, backed-up, installed, failed

The page uses the same top bar as `SYNTH`. No editor tab is selected, and `INSTALL` has the selected state. The library shows one row for each pack state: installed with a backup, valid, draft, and invalid. Two packs have checks, so the action reads `Install Selected (2)`. **PACK DETAILS** shows `Name`, `Pack ID`, `Version`, `Author`, `Description`, the cover art, and `Save Pack`. `Target` shows the resolved Soundpacks root as read-only text with no browse button. Each preset row has its own `MPE` or `Standard` selector. The progress group shows the first pack at 60% and the second pack waiting, because Solstice installs each pack on its own. The status bar shows the read-only patch badges. **ROLI FOLDER** shows `C:\Users\Public\Documents\ROLI` and `Open ROLI folder` next to `ROLI Setup`. Cover art is abstract Solstice art.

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
- **Regions:** top bar, library and Soundpacks, FILTERS, preset list, PRESET INFO, piano, read-only banner, unsaved dialog, SAVE AS panel
- **States:** browse, selected row, favorite, play-only, read-only editor, unsaved dialog, Save As, Update

The browser replaces the top panel and the lower workspace. The top bar stays, and the three editor tabs show as unselected. The four columns are the Soundpacks, `FILTERS`, the preset list, and `PRESET INFO`. A `C-2` to `C8` piano spans the bottom. The `MPE` chip is on, so the count shows `1`. Each row shows the `MPE` type icon, piano keys with black keys. A `Standard` row shows piano keys with no black keys. User presets show the person icon after the type icon.

One click on a preset row loads it. If the current preset has edits, Solstice opens the unsaved dialog first. Soundpack tiles use abstract Solstice art.

<a id="preset-library-read-only"></a>
![Read-only editor for a play-only preset](08-preset-library-read-only.png)

A factory preset or a preset with a version other than 2.0.11 plays with read-only controls. A banner under the top bar names the source, the collection, and the version. `SAVE` does not show, and `SAVE AS` is not available for a version other than 2.0.11. The piano still plays.

<a id="preset-library-unsaved"></a>
![Unsaved changes dialog](08-preset-library-unsaved.png)

The `Unsaved preset` dialog asks `Save the current preset before this action?` It offers `Save`, `Discard`, and `Cancel`. `Cancel` gets initial focus. If a save fails, the current preset and its edits stay open.

The PNG still shows the discard-only warning. The [screen inventory](SCREENS.md) records the image update.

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

Each tile names the selector and the control that owns it. The closed selector is above its open menu. The selected choice has a lighter row, a cyan bar, and a check. The source type shows `WAVETABLE` in upper case when closed and `Wavetable`, `Sampler`, `Noise`, `Granular` in the menu. The filter type opens as a grid of 15 tiles, five in each row, from `LP12` to `WAVEFOLDER`. The LFO wave menu shows seven waveform buttons from `Square` to `Random SH`, with `Sine` selected. The effect type menu lists 17 choices from `Empty` to `Utility Gain`. On EFFECTS, the same field opens the [effect type panel](#effect-type-panel) of tiles. `FX MOD` uses the same menu style and lists its four choices as text.

<a id="source-expanded"></a>
## Expanded Noise and Sampler sources

![Expanded Noise and Sampler sources](13-source-expanded.png)

- **Goal:** Edit an expanded Noise source, and show a Sampler or Granular source as read-only with its reason.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#source-rows), [HELP.md](../../docs/specs/HELP.md#understand-why-an-action-is-unavailable)
- **Regions:** top bar, NOISE center panel, noise type selector, Width, Density, source FILTER, Source 6 row, SAMPLER center panel, READ-ONLY badge, reason banner, Source 4 row, Help strip
- **States:** expanded source, accent badge and edge, read-only, powered off

The sheet shows two `SYNTH` top panels. In the upper panel, Source 6 is on and expanded, so its number badge and its left edge show the accent. The center shows the noise graph, the `White` noise type selector, and the `Width` and `Density` knobs, with the source `FILTER` below. In the lower panel, Source 4 is a Sampler and is expanded. Its type and its content `Nylon Guitar` stay visible. The mock shows the Sampler controls in the read-only state with a reason banner. Phase 7 Slice D replaces this state: the stored Sampler and Granular fields are editable, and the panel has no badge or banner. Only a source of an unknown type stays read-only.

<a id="content-browser"></a>
## Source content browser

![Source content browser](25-content-browser.png)

- **Goal:** Find a wavetable or sample set by origin, category, or search, load it into the source, and add user files.
- **Issue:** #622
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#content-browser)
- **Regions:** SOUNDPACKS FACTORY USER filters, search field, refresh, close, category list, item list, drop target, file path and folder button
- **States:** FACTORY filter, current item, Single Cycle first

The browser opens over the source area when you click the content name of Source 1. `FACTORY` is on because the current wavetable `Digital` is a Factory Library file. The category list starts with `Single Cycle` and includes `Equator1`. With no category selected, the item list shows all Factory items in name order, and `Digital` has the accent edge. The drop target reads `DROP WAVETABLES HERE`. The footer shows the file path of `Digital` next to the folder button. Sources 4 to 6 open the browser to the left of the content name.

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
## Synth workspace, narrow (obsolete)

![Synth workspace, narrow](15-synth-narrow.png)

- **Goal:** Use `SYNTH` in a 600 px window: one column of tiles, compact tabs, and a scrolling page.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#synth), [DESIGN.md](../../DESIGN.md#shape-and-spacing)
- **Regions:** two-row top bar, compact tabs, SOURCE 1, SOURCE 2, SOURCE 3, WAVETABLE, FM, RING MOD, FILTER, SOURCE 4 header, scrollbar
- **States:** narrow layout, expanded source, powered off, scrolled to top

The window is 600 logical px wide, below the 960 px breakpoint. The image shows it at 1.5x. The top bar keeps every control in the same order on two rows. The tabs are compact, with each icon above its name, and `SYNTH` is selected. The tiles stack in one column in reading order: Sources 1 to 3, the expanded source, then Sources 4 to 6, the two filters, and the lower workspace. The page scrolls, and Source 4 starts at the bottom edge.

<a id="routing-narrow"></a>
## Routing workspace, narrow (obsolete)

![Routing workspace, narrow](16-routing-narrow.png)

- **Goal:** Use `ROUTING` in a 600 px window: one column of tiles, compact tabs, and a scrolling page.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#routing), [DESIGN.md](../../DESIGN.md#shape-and-spacing)
- **Regions:** two-row top bar, compact tabs, SOURCE 1 sends, SOURCE 2 sends, SOURCE 3 sends, FILTER CONFIGURATION, RING MOD, SOURCE 4 header, scrollbar
- **States:** narrow layout, hover value, selected configuration, powered off, scrolled to top

Each source tile keeps its header and its five sends `Filter 1`, `Filter 2`, `FX 1`, `FX 2`, and `Dry` in one row. The Source 1 `Filter 1` knob shows `-9.5 dB` in place of its label during hover. The four `FILTER CONFIGURATION` tiles stay in one row, and `SERIAL` is selected. `RING MOD` follows, then Sources 4 to 6, the filter outputs, and the lower workspace.

<a id="effects-narrow"></a>
## Effects workspace, narrow (obsolete)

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

- **Goal:** Show the build, the licenses, and the feedback link under the Solstice banner, from the Solstice wordmark.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar)
- **Regions:** banner, Close, version, build, credits, Licenses, feedback, GitHub Issues, trademark note
- **States:** modal open

The wordmark opens `About Solstice` over the `SYNTH` page. The scrim covers the full window. The panel is 504 px wide with 12 px padding, on the window color with a hairline border. The [banner](../../assets/about/README.md) fills the top at 480 by 127 px. It shows the `SOLSTICE` letters over a low sun, light bands, and sun paths. `Close` is a compact icon button in the top-right corner of the banner.

The text under the banner is centered. `Version 0.1.0-alpha.4` uses the item title style. `Build 54fb69e` uses the caption style. The credits line and the feedback line use the detail style. Their links `Licenses` and `GitHub Issues` use primary ink, medium weight, and an underline. A hairline separates the trademark note, which uses the caption style on two lines. [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar) gives the exact strings and link targets.

<a id="app-menu"></a>
## App menu

![App menu](21-app-menu.png)

- **Goal:** Open the app commands from the menu icon: Open, audio and MIDI settings, the manual, and support.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar)
- **Regions:** menu icon, Open…, Audio and MIDI Settings…, Manual, Support
- **States:** menu open, hover row, external link

The menu drops from the menu icon over the `SYNTH` page without a scrim. `Open…` loads a preset file from outside the library and asks first if the preset has edits. `Audio and MIDI Settings…` opens the settings modal. `Manual` and `Support` open in the browser, so they show an external-link mark.

![App menu with an update](21-app-menu-update.png)

A Stable or Dev release build of the desktop app adds `Check for Updates` after `Support`. After a check finds a newer release, `View Release` follows with the offered version at its right end, for example `0.3.10` or `Dev 0.1.0`, and an external-link mark. Its help gives the full Dev build commit, the installer name, and the SHA-256 digest. The rows are disabled while a check runs. A local build and the VST3 have no update rows. [UPDATES.md](../../docs/specs/UPDATES.md) gives the behavior.

<a id="audio-midi-settings"></a>
## Audio and MIDI settings

![Audio and MIDI settings](22-audio-midi-settings.png)

- **Goal:** Choose the audio output, sample rate, and buffer size, test the output, and enable MIDI inputs with their MPE state.
- **Issue:** #5, for #66, #428, and #488
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar), [VST3_HOST.md](../../docs/specs/VST3_HOST.md)
- **Regions:** AUDIO OUTPUT, Driver type, Output device, Sample rate, Buffer size, Test tone, MIDI INPUTS, MPE, Zone, Member channels, Tuning mode, Reset to Defaults, Done
- **States:** modal open, input enabled, input disabled, meter active, Standard tuning

The modal opens over the current page with a scrim. `Play Test Tone` sends a short tone to the selected output, and the meter shows its level. `MPE`, `Zone`, and `Member channels` set one MPE layout for all inputs. `Tuning mode` sits on its own line under them, because it applies with and without MPE. It starts in `Standard`. While the hosted Studio Player plays, the selector is disabled and `Tuning modes require the Solstice engine` shows at its right. [Maqam tuning](#maqam-tuning) shows the Maqam state. Each MIDI input has a check box. A green dot shows an input that sends notes now.

<a id="new-preset"></a>
## New preset

![New preset](23-new-preset.png)

- **Goal:** Start a preset from a blank preset or a template, and protect the current edits.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar), [PRESET_EDITING.md](../../docs/specs/PRESET_EDITING.md), [PRESET_LIBRARY.md](../../docs/specs/PRESET_LIBRARY.md)
- **Regions:** NEW opener, Blank preset, TEMPLATES, type column, Cancel, Create, unsaved note
- **States:** focus on opener, blank selected, unsaved edits, modal open

`NEW` opens this chooser. `Blank preset` starts from the `init MPE` baseline and is selected by default. Each template row shows its type. The current preset has edits, so the note at the bottom tells you that `Create` asks before it replaces them. `Create` opens the [unsaved dialog](#preset-library-unsaved). The template names are fixtures until a spec defines the template set.

<a id="vst3-states"></a>
## VST3 status in the top bar

![VST3 status in the top bar](24-vst3-states.png)

- **Goal:** Show VST3 Loading, VST3 Ready, and VST3 Error with Select VST3 at normal and narrow widths.
- **Issue:** #5, for #66 and #63
- **Specs:** [VST3_HOST.md](../../docs/specs/VST3_HOST.md), [HELP.md](../../docs/specs/HELP.md)
- **Regions:** top bar, INSTALL, VST3 status, Select VST3, error tooltip, narrow two-row top bar
- **States:** loading, ready, error, focus on Select VST3, tooltip shown, narrow

The status sits under `INSTALL` at the right of the top bar. `VST3 Loading` uses the information color and a spinner. `VST3 Ready` uses the success color. `VST3 Error` uses the error color and adds `Select VST3`. The tooltip names the error and points to `Select VST3`. The two-row examples in this image are obsolete. The fixed canvas scales one top bar row, with the status and recovery button still visible.

<a id="prism-empty"></a>
## PRISM panel: choose a source

![PRISM panel: choose a source](30-prism-empty.png)

- **Goal:** Open the PRISM panel beside the real editor and choose a source: drop a file, search YouTube, or reuse a recent source.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#open-prism-and-choose-audio)
- **Regions:** top bar PRISM entry (active), SYNTH page narrowed, unchanged, PRISM panel header and close, drop zone with Open file, YouTube search field, YouTube results with Use, RECENT SOURCES, audio stays local note
- **States:** panel open, no source, search results, recent sources

The panel opens beside the unchanged SYNTH page. You can drop an audio file, open a file, or search YouTube and select **Use** on a result. **RECENT SOURCES** lists the source library, so you can reuse a source to match another instrument. One line says that audio stays on this computer and that only the search text goes to YouTube.

The `PRISM` entry opens and closes the panel beside the editor. The editor narrows to make room. At narrow widths the panel becomes a bottom sheet. [Mock 79](#prism-full-page) replaces this layout with a full PRISM page.

<a id="prism-local-source"></a>
## PRISM panel: local WAV source

![PRISM panel: local WAV source](39-prism-local-source.png)

- **Goal:** Import a local WAV file from the PRISM panel, see its waveform, and reopen a cached source without a new import.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#open-prism-and-choose-audio)
- **Regions:** top bar PRISM entry (selected), SYNTH page at its canvas layout, PRISM header and close, drop target with Open file, import row with Cancel, error banner, SOURCE WAVEFORM with name, format, and time axis, RECENT SOURCES, audio stays local note
- **States:** source open, importing, import error

This image is the gallery render of the first playable slice. The canvas grows by the panel width, so the SYNTH page keeps its measured layout. The panel takes the full canvas height beside the top bar. YouTube search, clips, and the bottom sheet come in later slices.
<a id="prism-youtube-source"></a>
## PRISM panel: YouTube source

![PRISM panel: YouTube source](40-prism-youtube-source.png)

- **Goal:** Search YouTube or paste a link at once, get the tools on first use, confirm permission for one result, and import it as a cached source.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#open-prism-and-choose-audio)
- **Regions:** YOUTUBE section with the search and link field, Search, and the first-use caption, up to six result rows with thumbnail, title, channel, duration, source badge, and Import, permission checkbox, SOURCE WAVEFORM of the imported recording, RECENT SOURCES
- **States:** before the first tool download, results with permission, recording imported

The image puts the source column of three full-page gallery renders side by side. The tool download, the search, and the import use the same activity row and **Cancel** as a local import. Each row shows its thumbnail when it loads. The last row in the middle render shows the empty frame of a thumbnail that is still loading.

<a id="prism-clip-stems"></a>
## PRISM panel: one clip and its stems

![PRISM panel: one clip and its stems](41-prism-clip-stems.png)

- **Goal:** Mark one clip on the source waveform, separate it in the background with **Cancel**, and select one of its six cached stems.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** SOURCE WAVEFORM with the clip hint, the marked clip and its caption, separation row with Cancel, STEMS chips with the selected stem and its caption, RECENT SOURCES
- **States:** no clip, separating, stems ready with the automatic choice selected and its caption

The image puts the PRISM panel of three gallery renders side by side. Differences from mock 31: one clip, no clip numbers or **CLIPS** list, no playhead or **Loop**, no stage row or progress bar, and no note chips. The stems show as chips below the waveform after the separation ends. The third render shows the automatic choice: the chosen chip is selected, and the caption says that PRISM chose it by its energy at the clip pitches.

<a id="prism-notes"></a>
## PRISM panel: notes of the selected stem

![PRISM panel: notes of the selected stem](42-prism-notes.png)

- **Goal:** Show the notes that Basic Pitch finds in the selected stem, with the pitch, the frequency in Hz, and the start and end in the source.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** STEMS chips with the selected stem, NOTES with the note count and one line for each note, amber no-notes message, stopped-analysis caption, RECENT SOURCES
- **States:** notes found in Other, no notes in Bass, note analysis stopped

The image puts the PRISM panel of three gallery renders side by side. Each note line reads like "A4, 440.0 Hz, 0:12.05 to 0:12.62". The times use the source clock, like the clip caption. The panel shows the first six notes and gives the total in the caption. Differences from mocks 31 and 35: one clip, note lines instead of note chips, no stage row, and no **Change clip** or **Change stem** buttons. The stem chips stay above the message.

<a id="prism-match"></a>
## PRISM panel: match of the selected stem

![PRISM panel: match of the selected stem](43-prism-match.png)

- **Goal:** Show the score of the editor preset, the best score, and each control that the candidate changes, and make clear that the editor preset did not change.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** NOTES of Other, MATCH with the score line, one or two change lines, and the caption, RECENT SOURCES
- **States:** better Filter 1 Cutoff found, better Filter 1 Cutoff and Amp Envelope Release found, factory candidate with no better edit, Filter 1 off in the preset, preset changed during or after the match

The image puts the PRISM panel of five gallery renders side by side. The score line reads like "Score 48 → 96" and the change line like "Filter 1 Cutoff 105 Hz → 1.5 kHz". The second render shows a candidate that changes two controls. Its second change line uses the same style below the first, for example "Amp Envelope Release 8 ms → 0.39 s". The third render shows a factory candidate that no predicted edit improved. The score line reads "Score 48", the change line reads "No predicted edit improved the factory preset.", and the caption reads "This is a candidate. The editor preset did not change." This factory candidate has the same actions as a better candidate: **Open Candidate**, **Save As**, **Play Reference**, **Play Candidate**, **Stop**, **Loop**, and **Root**, **+3rd**, **+5th**, and **+Oct** from A4, as in mocks 44, 48, and 76. **Save As** needs My presets. **Open Candidate** needs an open editor and is not available for a pair result. The audition actions need the hosted player and the reference and candidate audio. Differences from mocks 32 and 33: at most two controls, no stage row or progress bar, no **Changes** list with reasons, and no **Discard**. The candidate stays out of the editor.

<a id="prism-save-candidate"></a>
## PRISM panel: save the candidate

![PRISM panel: save the candidate](44-prism-save-candidate.png)

- **Goal:** Let the user keep a better candidate as a new preset in **My presets** while the editor preset and its unsaved edits stay open.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** MATCH with the score line and **Save As** on one row, the change line, and the caption
- **States:** better Filter 1 Cutoff found with **Save As**, and the same result after a save to **My presets**

The image puts the PRISM panel of three gallery renders side by side. **Save As** is a secondary action button at the right of the score line. It opens the existing **SAVE AS** panel with the open preset name and " PRISM" after it. After a save, the caption reads like "Saved to My presets as Night Keys PRISM. The editor preset did not change." Differences from mock 33: one control, no A/B, **Stop**, or **Discard**, and the candidate stays out of the editor.

<a id="prism-audition"></a>
## PRISM panel: play the reference and the candidate

![PRISM panel: play the reference and the candidate](48-prism-audition.png)

- **Goal:** Let the user hear the selected stem and the candidate at the same level before a save, while live preview pauses.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** MATCH with **Play Reference**, **Play Candidate**, **Stop**, and the **Loop** switch below the change line, **Root**, **+3rd**, **+5th**, and **+Oct** below them, and the caption
- **States:** a better candidate with nothing playing, the same result while the candidate plays with **Loop** on, and the same result while **+5th** plays

The image puts the PRISM panel of two gallery renders side by side. The three compact action buttons sit on one row. The sound that plays has the primary style, and **Stop** is enabled only during playback. The **Loop** switch follows **Stop** on the same row. During a loop, the caption reads like "Looping the candidate. Live sound is paused until you select Stop." Without **Loop**, it reads like "Playing the candidate. Live sound is paused until it stops." The four note actions are compact action buttons on the next row. The note that plays has the primary style, and the caption names it and its pitch, for example "Playing +5th, E5, on the candidate. Live sound is paused until it stops." A note above MIDI note 127 is disabled. Differences from mock 33: two buttons in place of the **Reference** and **Solstice** toggle, **Loop** is a switch, and the note actions are action buttons on their own row.

<a id="prism-two-clips"></a>
## PRISM panel: two clips of one source

![PRISM panel: two clips of one source](49-prism-two-clips.png)

- **Goal:** Let the user mark a second clip of the same sound with a gap after the first, and select which clip the stems, notes, and match use.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** waveform with the selected clip and the outlined other clip, numbered clip caption, the **Clip 1** and **Clip 2** chips, and the STEMS, NOTES, and MATCH of the selected clip
- **States:** two marked clips with clip 2 selected and an Improved match, and clip 1 marked with an empty clip 2 slot selected

The image puts the PRISM panel of two gallery renders side by side. The selected clip has the tint and the focus edges. The other marked clip has the tint and a thin outline. The chip row below the caption shows one chip for each clip slot, and the selected chip has the selected style. With one marked clip, **Add clip** shows after the **Clip 1** chip. The caption starts with the clip number, for example "Clip 2: 0:27.0 to 0:28.5, 1.5 s." An empty slot asks the user to drag a clip and leave a gap between the two clips. Differences from mock 31: at most two clips, chips in place of the **CLIPS** list, no overview strip, playhead, scrub, or **Loop**, and no stage row.

<a id="prism-match-both"></a>
## PRISM panel: match both clips

![PRISM panel: match both clips](50-prism-match-both.png)

- **Goal:** Find one candidate that fits both clips of a source, and show that neither clip gets worse.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** the clip chips with **Match both clips**, MATCH with the combined score line, the score line of each clip, the Cut and R change lines, **Save As**, and A/B of the selected clip
- **States:** one Improved candidate for both clips with clip 2 selected

The image shows the PRISM panel of one gallery render. **Match both clips** shows after the **Clip 2** chip when both clips have a selected stem and notes. The score line reads like "Score 47 → 100". The line below it gives the score of each clip, for example "Clip 1 46 → 100, Clip 2 48 → 100", and uses the style of the change lines. The caption says that A/B plays the selected clip. Differences from mock 43: a second score line, no **Open Candidate**, and no **Root**, **+3rd**, **+5th**, or **+Oct** for the pair candidate. A factory candidate that no predicted edit improved reads "No predicted edit improved the factory preset for both clips." A result without a candidate that is not better for both clips names the clip that got worse.

<a id="prism-clips"></a>
## PRISM panel: mark clips

![PRISM panel: mark clips](31-prism-clips.png)

- **Goal:** Scrub the source waveform and mark clips of the same sound. Marking starts separation, stem choice, and note detection in the background.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#mark-clips-and-start-a-match)
- **Regions:** source row with Change, overview strip and zoomed waveform, numbered clip regions 1-3, playhead and scrub, Loop, CLIPS list with start, end, length, stage row Separate, Notes, Match, inline progress and Cancel, Stem chip (auto) and other stems, Notes chips (note and Hz), dimmed match area, Stop, Save As, Discard
- **States:** clips marked, separating, stem chosen automatically, notes found, match not started

You scrub the source waveform and drag across it to mark clips of the same sound. The clips have numbers, and the **CLIPS** list shows the start, end, and length of each one. When you mark a clip, PRISM starts the background work. It separates only those clips with HTDemucs 6s, chooses the stem, and detects the notes. The stage row and the progress bar show the current stage, and **Cancel** stops the job. The **Stem** chip shows the automatic choice: the stem with the largest part of the energy at the clip pitches. One click on another stem chip changes it. The **Notes** chips show the note and its frequency in Hz. The editor stays usable during the work.

<a id="prism-matching"></a>
## PRISM panel: matching in progress

![PRISM panel: matching in progress](32-prism-matching.png)

- **Goal:** Show matching in the real editor: SYNTH controls move to each new best candidate, changed controls carry a PRISM marker, and the Changes list fills.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#play-and-refine-the-candidate)
- **Regions:** preset selector with *, PRISM markers on changed controls, focus ring on the selected change, tooltip with reason, stage row and progress, Match score with start score, A/B Reference and Solstice, Loop, audition Root, +3rd, +5th, +Oct, CHANGES list (label, old to new, reason, clear or estimate), Stop, Save As (disabled), Discard
- **States:** matching, live preview paused, change selected, searching remaining blocks

During matching, the real controls move to each new best candidate, and the preset name shows `*`. Each control that PRISM changes has a small cyan PRISM marker. When you select a line in **CHANGES**, Solstice moves to that control and shows the focus ring. The tooltip of the control gives the reason, for example "Cut 1.0 kHz → 3.2 kHz: highs fall away above 2–3 kHz in the reference." Each line in **CHANGES** shows the Equator2 label, the old and new values, a short reason, and the word **clear** or **estimate**. The match score rises from the score of the start preset. Live preview pauses while you play a candidate in A/B or audition. **Stop** keeps the best result.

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
- Cancelled separation. The clips stay marked, and **Retry** runs the separation again.
- A part with no editable field, and a part with insufficient evidence, for example when the clips end before the reverb tail.
- A recent source used again for another instrument. The earlier clips show as dim outlines. PRISM uses its local copy of the audio, so it does not download the audio again. Clips with cached stems skip separation and show **Cached stems**. New clips still need separation.

<a id="prism-no-notes"></a>
## PRISM panel: no detected notes

![PRISM panel: no detected notes](35-prism-no-notes.png)

- **Goal:** Tell the user that a clip has no detected notes and ask for a different clip or stem before matching starts.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#mark-clips-and-start-a-match)
- **Regions:** SYNTH page narrowed, unchanged, source row with Change, source waveform with clips 1-3, stage row with Notes warning, stopped progress bar, Stem chip (auto) and other stems, Notes chips for each clip, clip 3 none, amber message with Change clip and Change stem, dimmed match area, CHANGES empty, Stop, Save As, Discard
- **States:** separation done, no notes in a clip, match not started

Separation is done, but note detection found no notes in clip 3. The **Notes** stage shows an amber warning, and the clip 3 chip reads **none**. An amber message asks you to mark a different part of the song or select a different stem. **Change clip** and **Change stem** go to those controls. Matching starts when each clip has notes, so the match area stays dim and **CHANGES** is empty. The editor stays usable.

<a id="prism-job-tray"></a>
## Shell job tray with running and finished jobs

![Shell job tray with running and finished jobs](36-prism-job-tray.png)

- **Goal:** Show running and finished PRISM jobs in the shell tray after the PRISM panel closes. Each running job has progress and Cancel. A failed or cancelled job has Retry.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#keep-working-during-a-job)
- **Regions:** top bar PRISM entry with running-job badge 2, full-width SYNTH page, usable, JOBS tray header with running count and close, RUNNING rows Match and Separate with progress, time left, and Cancel, FINISHED rows Notes and Download with Done, failed Download with Retry, cancelled Separate with Retry, Clear finished, footer note
- **States:** panel closed, two jobs running, jobs done, job failed, job cancelled

The PRISM panel is closed, and the **SYNTH** page uses the full width. The **PRISM** entry in the top bar shows a badge with the number of running jobs. The **JOBS** tray opens from the badge. **RUNNING** shows a match and a separation, each with its progress, time left, and **Cancel**. **FINISHED** keeps the outcome of each job: done notes and downloads, a failed download with **Retry**, and a cancelled separation with **Retry**. **Retry** runs the job again from its recorded inputs. **Clear finished** removes the finished rows.

<a id="prism-job-tray-slice"></a>
## Shell job tray: the active job and the last result

![Shell job tray: the active job and the last result](75-prism-job-tray-slice.png)

- **Goal:** Show the active PRISM job with **Cancel** and the result of the last job while the PRISM panel is closed.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** top bar PRISM entry with the running-job badge 1, **JOBS** tray header with the running count and close, current job row with **Cancel**, last result row
- **States:** separation running with an import done, match cancelling with a note analysis failed

The image puts the top right of two gallery renders side by side. The tray sits below the top bar at the right edge of the canvas, over the editor page. The current row has the busy dot, the job title and detail, the **Running** or **Cancelling** status, and **Cancel**. **Cancel** is disabled while the job cancels. The last row shows **Done**, **Stopped**, or **Failed** and the reason. Differences from mock 36: one running job and one result, no progress bar, time left, **Retry**, **Clear finished**, or footer note, and the tray shows without a click on the badge.

<a id="prism-open-candidate"></a>
## PRISM panel: open the candidate in the editor

![PRISM panel: open the candidate in the editor](76-prism-open-candidate.png)

- **Goal:** Let the user play and edit a better candidate with the real controls, and then keep it with **SAVE AS** or go back to the earlier preset with **Discard**.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** MATCH with the score line and **Open Candidate** and **Save As** on one row, the change line, and the caption
- **States:** better Filter 1 Cutoff found with **Open Candidate** and **Save As**, and the same result after it opened in the editor with **Discard**

The image puts the PRISM panel of two gallery renders side by side. **Open Candidate** is a secondary action button to the left of **Save As** on the score line. After the open, **Discard** takes their place, and the caption reads "The candidate is open in the editor. SAVE AS keeps it as a new preset. Discard opens the earlier preset again." The editor shows the candidate as an unsaved preset without a file. Differences from mock 33: one control, no A/B, pins, or match updates of the open candidate.

<a id="prism-job-interrupted"></a>
## Shell job tray: interrupted job after restart

![Shell job tray: interrupted job after restart](37-prism-interrupted.png)

- **Goal:** After a restart, show a job that stopped when Solstice closed. The job does not resume. Start again reuses the completed parts.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#keep-working-during-a-job)
- **Regions:** top bar PRISM entry without badge, full-width SYNTH page, usable, JOBS tray header with interrupted count, INTERRUPTED row Separate with stopped progress, reason text, saved stems note, Start again, FINISHED rows, footer note
- **States:** after restart, no job running, job interrupted, completed parts cached

Solstice closed during a separation job. After the restart, the tray shows the job as **Interrupted**. The job did not resume, so the **PRISM** entry has no badge. Clip 1 is done and clip 2 is not. **Start again** uses the saved stems for clip 1 and separates only clip 2. Jobs do not start again on their own.

<a id="prism-interrupted-slice"></a>
## Shell job tray: a separation that stopped at exit

![Shell job tray: a separation that stopped at exit](77-prism-interrupted-slice.png)

- **Goal:** After a restart, show that a clip separation stopped when Solstice closed, before the user opens PRISM.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** top bar PRISM entry without a badge, **JOBS** tray header with "0 running", interrupted row with its close button
- **States:** after a restart, no job running, one separation interrupted

The image shows the top right of the gallery render. The row says "Separating a clip" with the **Interrupted** status in the warning tone and the reason below. It gives no source name. The row has no **Cancel**, and its close button removes the row and its record. The tray close button does not show, because no job of this session shows. Differences from mock 37: no clip progress, **Start again**, **Retry**, FINISHED rows, or footer note.

<a id="prism-interrupted-retry-slice"></a>
## Shell job tray: Retry for an interrupted separation

![Shell job tray: Retry for an interrupted separation](78-prism-interrupted-retry-slice.png)

- **Goal:** After a restart, let the user separate the recorded clip again from the tray without a new mark.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#delivery)
- **Regions:** top bar PRISM entry without a badge, **JOBS** tray header with "0 running", interrupted row with **Retry** and its close button
- **States:** after a restart, no job running, one separation interrupted with a version 2 record

The image shows the top right of the gallery render. The row of mock 77 adds **Retry** before its close button. The text column becomes shorter, and the tooltip gives the full reason. **Retry** shows only when the record keeps the clip inputs. A record of an earlier version shows as in mock 77. While a job runs, **Retry** is disabled. Differences from mock 37: no clip progress, **Start again**, FINISHED rows, or footer note.

<a id="prism-full-page"></a>
## PRISM full page

![PRISM full page](79-prism-full-page.png)

- **Goal:** Open PRISM as a full page from the top bar, so the editor pages keep their full width. The header tells the goal, the current step, the selected clip and stem, and the next action.
- **Issue:** #561, #694
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#open-prism-and-choose-audio)
- **Regions:** top bar PRISM entry (selected), PRISM title and goal, step, selection, and next action lines, source column with drop target and RECENT SOURCES, SOURCE WAVEFORM with the marked clip, STEMS, NOTES, MATCH with the score help, CHANGES, audio stays local note
- **States:** full canvas with a match at step 4 of 4, narrow page in one column at step 2 of 4

The image puts two gallery renders side by side. On the full canvas, the source column sits at the left, and the waveform, stems, notes, and match use the rest of the width. The page has no close button, because the top bar tabs, **INSTALL**, and the preset name leave it. Below the narrow breakpoint, the page shows one column: the drop target, the waveform, and then the recent sources. The preset banner does not show on the PRISM page. Below the title, one line tells the goal. On the full canvas, the status block sits above the work area. It shows the step, such as **STEP 4 OF 4: MATCH**, the selected clip, stem, and source, and a **Next:** line with the next action. On the narrow page, the status block is below the goal line. Below the score, a caption tells that the reference is the selected stem of the clip, the candidate is a preset copy with the proposed changes, and the score from 0 to 100 shows how close the two sound. When another page shows, the **JOBS** tray shows the PRISM jobs as in mock 75. Differences from mocks 30 and 39: no side panel or close button, and the editor pages keep their width.

<a id="prism-youtube-sign-in-needed"></a>
## PRISM: YouTube asks for a sign-in

![PRISM: YouTube asks for a sign-in](80-prism-youtube-sign-in-needed.png)

- **Goal:** Show that YouTube refused an import without a sign-in, and offer Sign in to YouTube on the sign-in line.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#open-prism-and-choose-audio)
- **Regions:** error banner with the sign-in reason, YOUTUBE title, sign-in line with Sign in to YouTube (primary), search field, result rows, permission checkbox
- **States:** not signed in, sign-in needed after a refused import, signed in with Sign out

The sign-in line shows below the **YOUTUBE** title when PRISM knows the saved sign-in. It reads "Not signed in. Some videos need a sign-in." with **Sign in to YouTube**, or "Signed in to YouTube." with **Sign out**. After YouTube refuses an import, the banner gives the reason and **Sign in to YouTube** has the primary style.

<a id="prism-youtube-sign-in-page"></a>
## PRISM: Sign in to YouTube page

![PRISM: Sign in to YouTube page](81-prism-youtube-sign-in-page.png)

- **Goal:** Sign in to YouTube in a browser view inside Solstice, as in Mizan, then go back to PRISM.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#open-prism-and-choose-audio)
- **Regions:** Sign in to YouTube title, status line, Cancel, browser view with the Google sign-in page
- **States:** sign-in page open, saving the sign-in, browser cannot start

The page shows in AppShell in place of PRISM. The browser view fills the page below the status line and shows the Google sign-in page of YouTube. The page closes when it saves an active sign-in. **Cancel** goes back to PRISM and saves nothing. The gallery render shows a well in place of the browser view.
<a id="prism-separator"></a>
## PRISM: choose the separator

![PRISM: choose the separator](82-prism-separator.png)

- **Goal:** Choose HTDemucs or DeFormer for each clip, choose the match mode, and see the stems and the progress of the DeFormer download.
- **Issue:** #495, #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#choose-the-separator)
- **Regions:** SOURCE WAVEFORM with the marked clip, clip chip, SEPARATOR with HTDemucs and DeFormer, DeFormer caption, MATCH MODE with Factory and From scratch, TIME LIMIT in seconds, match mode caption, STEMS with 12 chips in wrapped rows, activity row with progress bar
- **States:** DeFormer selected with its stems, From scratch matching while render 16 plays, first DeFormer download with progress

The image shows DeFormer and From scratch selected. The **SEPARATOR** row shows below the clip chips. The selected segment is the model of the selected clip. A change makes a separated clip wait for **Start analysis** again. The caption tells that DeFormer takes about one minute for each second of audio and that the first use downloads about 330 MB. The row is disabled while a job runs.

The **MATCH MODE** row below it shows **Factory** and **From scratch**. A mode change stops a running match and starts it again in the new mode. **TIME LIMIT** starts at 300 seconds. A change to the limit applies to the next match. When time runs out, the caption tells you if PRISM kept a candidate.

The waveform keeps its full height. The graph and its buttons sit directly above MATCH, beside the clip settings. On narrow pages they follow the settings. The line tracks the best score by render count. The header shows the best score, current score, elapsed seconds and active limit. Select **+60 s** or **Stop and keep** to control the search. Select a dot or its **Play** button to hear one of the three latest improvements. **Stop audio** ends playback.

**STEMS** shows one chip for each stem, and the chips wrap into more rows. During the first DeFormer download, a progress bar shows below the activity row. The **JOBS** tray shows the same bar below the current job.

<a id="prism-transport"></a>
## PRISM: listen, scrub, and mark clips with Space

![PRISM: listen, scrub, and mark clips with Space](83-prism-transport.png)

- **Goal:** Play and scrub the whole source, mark clips with Space while it plays, hear each clip and stem, and separate only when the clips are final.
- **Issue:** #638
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#mark-clips-and-start-a-match)
- **Regions:** SOURCE WAVEFORM with the time strip and the playhead, clip start of Space with the tint to the playhead, transport row with Play or Pause, the time, Play clip, Play stem, and the key caption, clip chips, settings and Start analysis
- **States:** source plays with a clip start from Space, two clips wait for Start analysis, selected stem plays

The image is the gallery render while the source plays. The time strip at the top of the waveform holds the playhead handle, and a thin line runs down from it. Space set a clip start at 0:37.0, so a focus line marks it and the tint runs to the playhead. **Pause** has the primary style while the source plays, and the time shows the playhead and the length. The caption at the end of the row tells that the next Space sets the end and that Escape drops the start. One **Start analysis** button below the separator, mode and time limit starts both clips. A separation error wraps above the button. After separation, **Play stem** shows beside **Play clip**, and the audio that plays shows **Stop clip** or **Stop stem**.

<a id="prism-changes"></a>
## PRISM: the Changes list and the marked controls

![PRISM: the Changes list and the marked controls](84-prism-changes.png)

- **Goal:** Tell the user why each control changed, take the user to the real control, and keep the values that the user sets in an open candidate.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#play-and-refine-the-candidate)
- **Regions:** MATCH with the score and the audition buttons, CHANGES with one row for each changed control, the reason, and the clear or estimate badge, the FILTER 1 and AMP ENV controls of SYNTH with the PRISM diamond and the pin
- **States:** better Cut and R with one clear and one estimate change, open candidate with two changed controls and one pinned control

The image puts two gallery renders side by side. At the left, **CHANGES** follows the audition buttons. Each row gives the control with its old and new value, the reason, and a badge. A row is a list row, so a click or Return opens the editor page of the control and gives it focus. At the right, the open candidate shows a diamond before **Cut** and **R**, because PRISM changed them, and a pin before **Res**, because the user set it. The tooltip and the Help strip of a marked control start with "PRISM." and give the same reason as the row. Differences from mock 33: the rows have no pin button, the list follows the audition buttons, and the evidence is a badge in place of a word after the reason.
<a id="prism-discard-pins"></a>
## PRISM: confirm before discarding pinned edits

![PRISM: confirm before discarding pinned edits](38-prism-discard-pinned.png)

- **Goal:** Before Discard removes a candidate with pinned edits, list the pinned controls and ask. Keep closes the message and the match continues.
- **Issue:** #68
- **Spec:** [PRISM.md](../../docs/specs/PRISM.md#play-and-refine-the-candidate)
- **Regions:** scrim over the window, pinned markers on Filter 1 Cut and Amp Env R, CHANGES rows marked pinned, Discard in the panel with focus, modal title and text, pinned control list, Keep (default) and Discard, close
- **States:** matching, pinned edits, confirmation open

During a match, you set Filter 1 `Cut` and Amp Env `R`. Both controls show a pin, and **CHANGES** marks them **pinned**. When you select **Discard**, a message lists the pinned controls and asks first. **Keep** is the default and the cancel action. It closes the message, and the match and your edits stay. **Discard** stops the match and opens the preset from before PRISM started.

<a id="onboarding-recovery"></a>
## Onboarding: pending pair recovery

![Onboarding: pending pair recovery](40-onboarding-recovery.png)

- **Goal:** Show that the last patch stopped and let the user recover both targets as a pair before patching again.
- **Issue:** #3
- **Spec:** [ONBOARDING.md](../../docs/specs/ONBOARDING.md#patch-both-targets)
- **Regions:** recovery banner, Recover EXE + VST3 (Admin), EXE status, VST3 status, disabled patch action, folders, disabled continue action, status bar, Help toggle
- **States:** pending recovery, EXE patched, VST3 original, patch disabled, continue disabled, folders ready

The pair journal shows that the last patch stopped between the two targets. An amber banner under the subtitle says "The last patch stopped before it completed." and holds **Recover EXE + VST3 (Admin)**. The EXE row shows `patched` and the VST3 row shows `original`, and both rows show `pending recovery`. **Patch (administrator needed)** stays disabled until the pair recovery completes. Both folders are ready, but **Continue to Synth Editor** stays disabled because the targets do not match. This banner recovers only the EXE and VST3 pair. Soundpack recovery uses its own per-pack journal on `INSTALL`.

<a id="install-cover-crop"></a>
## INSTALL: cover art crop

![INSTALL: cover art crop](41-install-cover-crop.png)

- **Goal:** Choose the 13:20 portrait part of the cover image that the pack shows, with a live preview on the Studio Player card and the Equator2 tile.
- **Issue:** #7
- **Spec:** [SOUNDPACKS.md](../../docs/specs/SOUNDPACKS.md#add-presets-and-cover-art)
- **Regions:** scrim, modal panel, image well, crop frame, corner handles, Zoom slider, source file, Studio Player card preview, Equator2 tile preview, Reset Crop, keyboard hint, Cancel, Apply Crop
- **States:** crop handle focus, zoomed, outside crop dimmed

**Crop** on the pack details tile opens the **Crop Cover Art** panel over `INSTALL`. The image well shows the source image and a 13:20 portrait crop frame with four native corner handles. The part outside the frame is dim. One handle has the focus ring. Arrow keys move the frame, and `+` and `−` change the zoom. The **Zoom** slider shows `140 %`. Under it, the source file name and size show. The right column shows the crop on an 84 × 114 px Studio Player card and on a 92 × 131 px Equator2 tile, side by side. Each card cuts the crop as its host does, draws the host gradient from 7% black at the top to 70% black at the bottom, and shows the white pack name over the lower part. The Studio Player card also shows `by Solstice` under the name. **Reset Crop** selects the largest centered 13:20 crop in the source. **Apply Crop** keeps the crop, and **Cancel** closes the panel without a change.

<a id="install-confirm"></a>
## INSTALL: batch confirmation with replacement

![INSTALL: batch confirmation with replacement](42-install-confirm.png)

- **Goal:** Confirm the selected packs as one batch and approve the replacement of an installed pack and its backup.
- **Issue:** #7
- **Specs:** [SOUNDPACKS.md](../../docs/specs/SOUNDPACKS.md#preview-and-select-packs-for-installation), [SOUNDPACKS.md](../../docs/specs/SOUNDPACKS.md#install-or-replace-a-pack)
- **Regions:** scrim, modal panel, target, new pack row, replacement row, backup path, replacement approval checkbox, batch validation, snapshot note, Cancel, Install 2 Packs
- **States:** new pack, replaces installed pack, approval pending, install disabled, batch valid

**Install Selected** opens one confirmation for the batch. The panel shows the Soundpacks target and one row for each selected pack. `Solstice Starter` is a new pack. `Night Keys` replaces an installed pack, so its row has an amber edge. The row tells the user that the installed version moves to a timestamped backup and that Solstice keeps the backup. It shows the backup path and the checkbox **Replace Night Keys and keep the backup**. The batch validation line confirms unique UUIDs and no pack ID collisions. A note tells the user that Solstice freezes the packs as they are now. **Install 2 Packs** stays disabled until the user approves the replacement.

The app shows the actual backup path under `ROLI\.solstice-soundpacks\` in the backup path field. The mock uses a shorter example path.

A pack with the **Skip** policy shows the installed version and installs nothing. If every selected pack skips, the install button stays disabled. A pack that cannot install shows its path and error, and the install button stays disabled. Escape and **Cancel** close the panel and release the preview.

<a id="library-unreadable"></a>
## Preset browser: unreadable file

![Preset browser: unreadable file](43-library-unreadable.png)

- **Goal:** Show a file that the scan cannot read, with its file name and error, as a row that the user cannot select.
- **Issue:** #57
- **Spec:** [PRESET_LIBRARY.md](../../docs/specs/PRESET_LIBRARY.md#find-a-preset)
- **Regions:** preset list, unreadable row, error text, scan summary, Refresh
- **States:** read error, row not selectable, selected preset, scan done

The scan cannot read `Night Bloom.equatorpreset`. Its row shows an error icon in place of the type icon, the file name, and the error "Cannot read this file. The file is empty." The row has no heart and no hover or selected state, because the user cannot select it. The footer of the list shows `11 presets · 1 file not read` and **Refresh**.

<a id="library-playlists"></a>
## Preset browser: PLAYLISTS

![Preset browser: PLAYLISTS](44-library-playlists.png)

- **Goal:** Browse the playlists and the ordered presets of the active playlist.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#preset-browser)
- **Regions:** PLAYLISTS tab, search row, playlist rows, expanded playlist, playlist presets, step caption, New Playlist
- **States:** PLAYLISTS selected, playlist expanded, playlist collapsed, empty playlist, current preset highlighted

`PLAYLISTS` is the selected tab. The list shows each playlist with its preset count. `Live Set` is selected and open, and it lists its six presets in order. The current preset, `init MPE`, has the highlight and its heart. `Film Pads`, `Bass Practice`, and the empty `Sketches` are closed. The footer says that `<` and `>` step through `Live Set` and holds **New Playlist**.

<a id="library-edit-playlist"></a>
## Preset browser: EDIT PLAYLIST

![Preset browser: EDIT PLAYLIST](45-library-edit-playlist.png)

- **Goal:** Rename a playlist, change its order, remove presets, and drop presets into it.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#preset-browser)
- **Regions:** EDIT PLAYLIST tab, playlist name field, Delete, ordered rows, grip handles, remove buttons, insertion line, drop zone, Done
- **States:** EDIT PLAYLIST selected, drag insertion, drop target, current preset highlighted

`EDIT PLAYLIST` is the selected tab. The name field holds `Live Set`, and **Delete** removes the playlist. Each row has a grip handle, its position, the type icon, the name, and a remove button. A cyan insertion line between rows 4 and 5 shows where a dragged preset goes. The drop zone under the list says "Drag a preset here to add it". **Done** returns to `PLAYLISTS`.

<a id="factory-readonly"></a>
## Factory preset in 2.0.11

![Factory preset in 2.0.11](46-factory-readonly.png)

- **Goal:** Show why a 2.0.11 factory preset is read-only and offer Save As to open an editable copy.
- **Issue:** #57
- **Specs:** [PRESET_LIBRARY.md](../../docs/specs/PRESET_LIBRARY.md#edit-and-save), [HELP.md](../../docs/specs/HELP.md#understand-why-an-action-is-unavailable)
- **Regions:** preset source banner, banner Save As, top bar SAVE AS, read-only controls, piano
- **States:** factory read-only, Save As available, Save not shown

`Crystal Science Pad` is a 2.0.11 preset in the Equator2 Factory Library. The banner shows its source and version with an information dot, then the reason: "Factory preset. The original stays read-only. Use Save As to open an editable copy in My presets." The banner and the top bar both offer **Save As**. **Save** does not show. The controls use the read-only state, and the piano stays playable. Compare with [the play-only preset](08-preset-library-read-only.png), where **Save As** is not available.

<a id="help-page"></a>
## Help strip: page topic

![Help strip: page topic](47-help-page.png)

- **Goal:** Explain the active page and its main tasks when no control has the pointer or focus.
- **Issue:** #63
- **Spec:** [HELP.md](../../docs/specs/HELP.md#learn-how-the-control-fits)
- **Regions:** Help strip, page topic, Try it line, related pages, status bar, Help toggle
- **States:** strip open, no control in focus, page help

The Help strip is open, and no control has the pointer or focus, so no tooltip and no focus ring show. The strip shows the `SYNTH` page topic. It explains the source rows and the wavetable panel, then gives a way to hear a change: "Try it: hold a note on the Keytracking piano and turn Cut on FILTER 1." The right side names the related pages.

<a id="global-mono"></a>
## GLOBAL PRESET SETTINGS in mono

![GLOBAL PRESET SETTINGS in mono](50-global-mono.png)

- **Goal:** Set the glide time and its sync after you change the voice mode to `Mono Retrigger`.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#global-preset-settings)
- **Regions:** top bar, dimmed EFFECTS page, GLOBAL PRESET SETTINGS, CLOCK, TEMPO, TAP, OCTAVE SWITCH, GLOBAL PRESET ADJUSTMENTS, VOICE MODE, FX MOD, PRESET SLIDE MODE, PORTAMENTO DURATION, TIME SYNC, info panel, KEYTRACKING piano
- **States:** modal open, scrim, Mono Retrigger selected, voice count hidden, portamento available, TIME SYNC off

This is the mono state of the [GLOBAL modal](#effects-global). `VOICE MODE` shows `Mono Retrigger`, so the voice count selector is gone from the third row. `PORTAMENTO DURATION` with its `Time` knob and the `TIME SYNC` switch use the normal state, not the dimmed state. The footer info panel shows `Mono Retrigger` for `VOICE MODE`. `Mono Legato` uses the same layout.

<a id="macros-faders"></a>
## MACROS in the fader layout

![MACROS in the fader layout](51-macros-faders.png)

Select **Rename** to edit the five labels. **Done** returns to the same control layout.

![Macro panel before and after selecting Rename](macro-names.png)

- **Goal:** Play the five macros as vertical faders after you switch the `MACROS` layout.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#first-row)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS reset, Macro 1, Macro 2, Macro 3, Macro X, X/Y pad, Macro Y, fader/dial switch, MOD PANELS, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** fader layout, value above each fader, pad handle and Macro X and Macro Y in step

The fader/dial switch is at the right of the `MACROS` panel. In the fader layout, `Macro 1`, `Macro 2`, `Macro 3`, and `Macro X` are vertical faders, then the X/Y pad, then `Macro Y`. Each fader shows its percent value above the track and its label below. `Macro X` and `Macro Y` show `50 %` because the pad handle is in the center. Click the switch again to go back to the dial layout in [the synth page](#synth).

<a id="mod-panels-standard"></a>
## MOD PANELS with STANDARD selected

![MOD PANELS with STANDARD selected](52-mod-panels-standard.png)

- **Goal:** Edit the five expression curves for a standard MIDI keyboard.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#first-row)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS tab, MOD MATRIX tab, MPE, STANDARD, gear, expand, VELOCITY, PITCHBEND, MOD WHEEL, PRESSURE, NOTE OFF, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** STANDARD selected, neutral curve color, modulation source dot, first curve square active

`STANDARD` is selected in the `MOD PANELS` header. The five curves change to the standard MIDI sources: note-on velocity, global pitch bend, mod wheel (CC 1), poly pressure, and note-off velocity. The curve titles are `VELOCITY`, `PITCHBEND`, `MOD WHEEL`, `PRESSURE`, and `NOTE OFF`. These sources are not the five MPE dimensions, so the curves use primary ink and not the dimension hues. The Equator2 2.0.11 captures do not record the standard curve titles. Before the build, compare these titles with Equator2 and record them in `EDITOR_UI.md`.

<a id="mod-panels-note-settings"></a>
## MOD PANELS note settings

![MOD PANELS note settings](53-mod-panels-note-settings.png)

- **Goal:** Set the MIDI channels and pitch bend ranges that drive the expression curves.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#first-row)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS, gear, NOTE CONFIGURATION, MPE, STANDARD, GLOBAL CHANNEL, NUMBER OF CHANNELS, PER NOTE PITCHBEND RANGE, GLOBAL PITCHBEND RANGE, close, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** gear selected, popover open, MPE tab selected

The gear in the `MOD PANELS` header is selected and opens the `NOTE CONFIGURATION` popover below it. The `MPE` tab shows `GLOBAL CHANNEL` at `1`, `NUMBER OF CHANNELS` at `15`, `PER NOTE PITCHBEND RANGE` at `48`, and `GLOBAL PITCHBEND RANGE` at `2`. The `STANDARD` tab shows the MIDI input channel and `GLOBAL PITCHBEND RANGE`. Click `X` or press Escape to close the popover and return focus to the gear. These settings control MIDI input, and the 2.0.11 schema has no field for them. `EDITOR_UI.md` must say where Solstice stores them before the build.

<a id="mod-panels-expanded"></a>
## Expanded MOD PANELS

![Expanded MOD PANELS](54-mod-panels-expanded.png)

- **Goal:** Edit an expression curve in a larger graph.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#first-row)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MOD PANELS tab, MOD MATRIX tab, MPE, STANDARD, gear, collapse, STRIKE, GLIDE, SLIDE, PRESS, LIFT, load, save, curve squares, info panel, KEYTRACKING piano
- **States:** expanded view, PRESS selected as source, selected node with focus ring, curvature handle

The expand icon changes the `MOD PANELS` area into one panel that covers both rows of the lower workspace. The five curves keep their order, hue, source dot, load and save icons, and four curve squares. Each graph is large enough to place nodes accurately. `PRESS` is the selected source. Its selected node shows the larger thumb and the focus ring, and the curvature handle is on the segment before it. The collapse icon at the right returns to the two-row workspace.

<a id="random-tab"></a>
## RANDOM tab

![RANDOM tab](55-random-tab.png)

- **Goal:** Choose the output polarity of the four random sources and the flip flop, and select a Random source for the destination rings.
- **Issue:** #66, #725
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#first-row), [FIELD_VALUES.md](../../docs/specs/FIELD_VALUES.md#macros-math-and-random)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS, MATH 1-4 tabs, RANDOM tab, RANDOM 1, RANDOM 2, RANDOM 3, RANDOM 4, FLIP FLOP, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** RANDOM selected, RANDOM 1 active source, Bipolar

The `RANDOM` tab is selected in the Math and Random group. The panel shows five sources: `RANDOM 1` to `RANDOM 4` take a new random value for each note, and `FLIP FLOP` changes between low and high for each note. Each source has its source dot and a selector with `Bipolar` and `Unipolar`. All five show the default, `Bipolar`. `RANDOM 1` is the active modulation source. Its dot is filled and its name uses the primary ink. The other four dots are outlines in the secondary ink. This is the planned state of [#725](https://github.com/sabbour/solstice/issues/725). A second click on the filled dot clears the source, and a click on another dot moves the fill to that source. The destination rings then accept a connection drag for the active source.

<a id="keytracking-source"></a>
## KEYTRACKING source

![KEYTRACKING source](55b-keytracking-source.png)

- **Goal:** Select the shown Keytracking curve as the active modulation source.
- **Issue:** #725
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#first-row), [MODULATION_CONNECTIONS.md](../../docs/specs/MODULATION_CONNECTIONS.md#read-the-two-roles)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS, RANDOM tab, AMP ENV, LFO 1, info panel, KEYTRACKING source dot, KEYTRACKING curve squares, KEYTRACKING piano
- **States:** KEYTRACKING active source, curve 1 shown, RANDOM 1 not active

The workspace is the same as the RANDOM tab sheet. The `KEYTRACKING` source dot in the footer is filled, so Keytracking is the active modulation source. The first curve square is filled, so the source is `Keytracking 1:0`. A click on another curve square keeps Keytracking active and changes the source to that curve. A second click on the filled dot clears the source. The `RANDOM 1` dot is an outline, because one source is active at a time. This is the planned state of [#725](https://github.com/sabbour/solstice/issues/725).

<a id="envelope-expanded"></a>
## Expanded envelopes

![Expanded envelopes](56-envelope-expanded.png)

- **Goal:** Compare and edit all five envelopes at once.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#second-row)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, ENVELOPES 1-5, collapse, AMP ENV, ENV 2, ENV 3, ENV 4, ENV 5, mode selector, SYNC, envelope graph, A, D, S, R, Level, info panel, KEYTRACKING piano
- **States:** expanded view, AMP ENV selected as source, ADS-R, SYNC off

The expand icon of the envelope group changes the lower workspace into the `ENVELOPES 1-5` overview. Five columns show `AMP ENV` and `ENV 2` to `ENV 5` side by side. Each column has its source dot, the mode selector at `ADS-R`, `SYNC`, the envelope graph, and the `A`, `D`, `S`, `R`, and `Level` knobs. The collapse icon returns to the tabbed view with one envelope.

<a id="lfo-expanded"></a>
## Expanded LFOs and Multi-mod

![Expanded LFOs and Multi-mod](57-lfo-expanded.png)

- **Goal:** Compare all five LFOs at once, and edit a Multi-mod node graph in the same expanded panel.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#second-row)
- **Regions:** top bar, FILTER 1, FILTER 2, LFOS 1-5 tab, MULTI-MOD 1 tab, MULTI-MOD 2 tab, collapse, LFO 1-5, wave selector, SYNC, TRIGGER, POLARITY, Fade, Freq, Level, Multi-mod mode, RELEASE, node graph, LOOP START, SUSTAIN, LOOP END, info panel, KEYTRACKING piano
- **States:** LFO overview, LFO 1 selected as source, Multi-mod expanded, Loop, selected node with focus ring

The sheet shows the two states of the expanded LFO and Multi-mod panel, one above the other. The expanded panel has the tabs `LFOS 1-5`, `MULTI-MOD 1`, and `MULTI-MOD 2`. In the upper state, `LFOS 1-5` is selected. Five columns show every LFO without its graph: the `Sine` wave selector, `SYNC`, `TRIGGER`, `UNI` and `BI` under `POLARITY`, and `Fade` at `0 ms`, `Freq` at `4.00 Hz`, and `Level` at `100 %`. In the lower state, `MULTI-MOD 1` is selected. The controls are at the left, and the node graph uses the rest of the panel width. The graph shows the stored triangle shape and the `LOOP START`, `SUSTAIN`, and `LOOP END` markers, with the loop region shaded and one node selected. The collapse icon returns to the tabbed view.

<a id="multi-mod-tab"></a>
## MULTI-MOD tab

![MULTI-MOD tab](58-multi-mod-tab.png)

- **Goal:** Edit a Multi-mod source in the normal lower workspace.
- **Issue:** #66
- **Specs:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#second-row), [FIELD_VALUES.md](../../docs/specs/FIELD_VALUES.md#lfos-and-multi-mod)
- **Regions:** top bar, sources 1-3, expanded source, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5 tabs, MULTI-MOD 1 tab, MULTI-MOD 2 tab, expand, Multi-mod mode, SYNC, TRIGGER, RELEASE, POLARITY, Freq, Level, node graph, LOOP START, SUSTAIN, LOOP END, info panel, KEYTRACKING piano
- **States:** MULTI-MOD 1 selected, Loop, TRIGGER on, UNI selected

`MULTI-MOD 1` is selected in the LFO and Multi-mod group. The Multi-mod controls replace the LFO wave selector: the mode selector at `Loop`, which is the default, then `SYNC`, `TRIGGER`, `RELEASE`, and `UNI` and `BI` under `POLARITY`. The `Freq` and `Level` knobs are below. The node graph shows the stored triangle shape and the `LOOP START`, `SUSTAIN`, and `LOOP END` markers. The shape is read-only. The mode menu lists `One-Shot`, `Sustain`, `Loop`, `Manual`, and `Node Step Seq`.

<a id="analyzer"></a>
## Waveform and spectrum analyzer

![Waveform and spectrum analyzer](59-analyzer.png)

- **Goal:** Watch the output waveform and spectrum in the main display while you shape the sound.
- **Issue:** #66
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#top-bar)
- **Regions:** top bar, waveform toggle, sources 1-3, WAVEFORM, SPECTRUM, sources 4-6 mirrored, FILTER 1, FILTER 2, MACROS, MOD PANELS, MATH 1-4, RANDOM, AMP ENV, ENV 2-5, LFO 1-5, MULTI-MOD 1-2, info panel, KEYTRACKING piano
- **States:** waveform toggle on, no source expanded, frequency and level axes

The waveform toggle in the top bar is on, so the center of the `SYNTH` top panel shows the analyzer and not an expanded source. No source row has the accent. The `WAVEFORM` well shows the output trace. The `SPECTRUM` well shows the level from `20 Hz` to `20 kHz` and from `0 dB` to `-72 dB`. Click a source number badge to expand that source in the center again.

<a id="live-source-trace"></a>
## Live trace for each source

![Live trace for each source](85-live-source-trace.png)

- **Goal:** See what each source plays while a note sounds.
- **Issue:** #237
- **Spec:** [SYNTH_ENGINE.md](../../docs/specs/SYNTH_ENGINE.md#show-source-playback)
- **Regions:** top bar, sources 1-3, expanded WAVETABLE, sources 4-6 mirrored, FILTER 1, FILTER 2, lower workspace
- **States:** note playing, Source 1 and Source 2 on, other sources off

A note plays through the Solstice engine. Source 1 plays a sine and Source 2 plays a saw, so the row of Source 1 and the expanded panel show a sine and the row of Source 2 shows a saw. Each trace comes from that source only, before the filters. A source that plays no note, or a powered-off source, keeps its static shape. The `WAVEFORM` analyzer still shows the mix of all sources.

<a id="effect-type-panel"></a>
## Effect type panel

![Effect type panel](86-effect-type-panel.png)

- **Goal:** Choose the effect type of a slot from one panel of tiles.
- **Issue:** #690
- **Spec:** [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#effects)
- **Regions:** top bar, effects header, lanes, `SELECT EFFECT TYPE` panel, slot inspector, lower workspace
- **States:** Bitcrusher slot selected, panel open, `BITCRUSHER` tile current

The `SELECT EFFECT TYPE` panel opens over the lanes. It shows one tile for each of the 16 effect types and a wide `EMPTY` tile in the last row. Each tile shows the icon of the type over its name. The tile of the current type has the accent fill. A click on a tile loads that type into the selected slot and closes the panel. `EMPTY` removes the effect from the slot.

<a id="plugin-shell"></a>
## VST3 plug-in shell

![VST3 plug-in shell](60-plugin-shell.png)

- **Goal:** See the engine status in the plug-in window and retry when the engine fails.
- **Issue:** #262
- **Specs:** [SOLSTICE_VST3.md](../../docs/specs/SOLSTICE_VST3.md#what-the-daw-owns), [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#shell-and-shell-overlays)
- **Regions:** top bar, empty INSTALL slot, status badge, Retry, ENGINE LOADING strip, ENGINE ERROR strip
- **States:** Engine Ready, Engine Loading, Engine Error with Retry

The main canvas shows the `SYNTH` page in the plug-in window. The top bar ends with the `Engine Ready` badge. The plug-in does not show `INSTALL`. Its slot stays empty, so no other top bar item moves. The card over the right source column is part of the sheet, not part of the editor. It shows the right group of the top bar in the two other states. `ENGINE LOADING` shows the `Engine Loading` badge with a dot in the caption color, as the status badge in the code does. Mock 24 shows a spinner for the loading state, which the plug-in does not use. `ENGINE ERROR` shows the `Engine Error` badge and the `Retry` button.

<a id="plugin-midi-settings"></a>
## VST3 plug-in MIDI settings

![VST3 plug-in MIDI settings](61-plugin-midi-settings.png)

- **Goal:** Set the MPE layout and the tuning mode of the plug-in instance. The DAW routes MIDI to the instance.
- **Issue:** #262, #428, #488
- **Specs:** [SOLSTICE_VST3.md](../../docs/specs/SOLSTICE_VST3.md#what-the-daw-owns), [EDITOR_UI.md](../../docs/specs/EDITOR_UI.md#shell-and-shell-overlays)
- **Regions:** top bar, MIDI SETTINGS, MPE, Zone, Member channels, Tuning mode, Reset to Defaults, Done
- **States:** modal open, MPE on, Lower zone, 15 member channels, Standard tuning

`MIDI Settings…` in the plug-in app menu opens this modal over the dimmed editor. It takes the place of the audio and MIDI settings of the application. The DAW selects the audio device, sample rate, buffer size, and MIDI inputs, so the modal has no selector for them. The `MPE` toggle is on, `Zone` is `Lower`, `Member channels` is `15`, and `Tuning mode` is `Standard`, which are the defaults. `Tuning mode` sits on its own line under the MPE layout. `Reset to Defaults` sets these values again. `Done` closes the modal.

<a id="perform-preview"></a>
## SEABOARD tab: PERFORM view

![SEABOARD with the Seaboard and Perform switch](65-perform-seaboard-switch.png)

- **Goal:** Play the instrument and change how it plays from one tab.
- **Issue:** #379
- **Specs:** [PERFORMANCE.md](../../docs/specs/PERFORMANCE.md#high-fidelity-performance-view), [performance-layers.md](../../docs/design/performance-layers.md#connect-perform-to-the-seaboard-tab)
- **Regions:** top bar, Seaboard and Perform switch, MACROS, Key, Scale, Clock, Free beat, SMART CHORDS, ARPEGGIATOR, three-layer ring, AUDIO EFFECTS, piano
- **States:** instrument with the switch, Multi, Single, collapsed, compact strip preview

The recommended navigation pairs two views on the SEABOARD tab. The instrument shows only the switch at the top left, so the surface stays clear. `Perform` opens the PERFORM view, which shows the same switch at the same place.

![PERFORM in Multi](62-perform-multi.png)

For #879, the clock strip shows the desktop tempo, the DAW clock, or the BPM equivalent of a Free beat.

![Perform clock in desktop Sync, plug-in Sync and Free](perform-arp-bpm.png)

All three modules are on. Layer 1 of Basic Triplets is selected, and Audio Effects is in Multi with Reverb Hold on. Each pad shows its row number and family, and each row puts its preset, axes and Hold on one line. The preset names Macro 1 `Swell` and Macro X `Tilt`, so the first fader and the pad X axis show those names. The other macros keep their default labels. The ring shows all three layers: Layer 1 is the outer ring, the selected layer has large primary-ink hits, and a silent layer shows only its track. The SMART CHORDS faders show the added shapes on degrees that no key holds: C reads `Sus4`, E `7th`, F `11th` and G `9th`. Each fader steps from `Off` at the bottom to `11th` at the top.

![PERFORM in Single](63-perform-single.png)

Layer 2 has 12 Hits and Offset 1, so the pattern reads `Basic Triplets*`. A reads `Triad`, so the piano marks 45, 57, 60 and 64. Audio Effects shows one large pad with the `Cutoff` and `Resonance` axes of the selected Filter row. A line joins the row to the pad. Reverb Hold stays on.

![PERFORM with the Arpeggiator collapsed](64-perform-collapsed.png)

The collapsed Arpeggiator keeps its title row with the pattern name and the expand button. Smart Chords and Audio Effects are off. Their bodies are dimmed, and their controls keep their values.

![SEABOARD with a compact performance strip](66-perform-compact-strip.png)

This is the alternative navigation, as a preview only. A strip under the instrument body shows each module power switch with a short state line and `Open PERFORM`. The surface stays clear, but the strip takes the space under the body.

<a id="quarter-tones-on-screen"></a>
## Quarter tones on screen

![PERFORM with the +50 cent row](68-perform-quarter-tones.png)

- **Goal:** Play a note and its +50 cent neighbor together on the piano and on the Seaboard Block.
- **Issue:** #428
- **Specs:** [QUARTER_TONE.md](../../docs/specs/QUARTER_TONE.md#play-quarter-tones-on-screen), [quarter-tone.md](../../docs/design/quarter-tone.md#slice-d-on-screen-notes)
- **Regions:** PERFORM piano, `+50¢` row, Seaboard Block, `+50¢` strip
- **States:** Quarter tones on, an ordinary note and its raised neighbor held, Quarter tones off

**Quarter tones** is on. The PERFORM piano shows a `+50¢` row above its keytracking bar. The `+50¢` label has its own line over the cells, so it covers no target. Each cell starts at the centre of one key and ends at the centre of the next key, so it sits between the two pitches. A3 and A3 +50 cents sound together from two touches. Each note shows its marks on its own row. The keys keep their size, and the modules above move up by the height of the row.

![Seaboard Block with the +50 cent strip](69-seaboard-quarter-tones.png)

The SEABOARD page shows a `+50¢` strip under the body. Its 25 cells start at the keywave centres and move with the octave chevrons. C3 and C3 +50 cents sound together. The body, the keywaves and the glide ribbons keep their places. With **Quarter tones** off, the piano and the page are the same as in [PERFORM in Multi](62-perform-multi.png) and [the Seaboard Block](seaboard-block.png).

## Maqam tuning

![C Rast shows minus 50 cents on the existing E and B targets on both surfaces](70-maqam-tuning.svg)

This diagram shows the label state for **Rast (Upper Rast)** in C. The [Maqam design](../../docs/design/maqam-tuning.md#keep-the-existing-keys) uses the current piano and Seaboard layouts. The signed label belongs to the existing target. There is no extra row or strip.

![Audio and MIDI settings in Maqam](71-audio-midi-maqam.png)

![VST3 plug-in MIDI settings in Maqam](72-plugin-midi-settings-maqam.png)

![Open Maqam profile selector with all six fixed profiles](75-maqam-profile-selector.png)

- **Goal:** Select a Maqam profile and tonic in either native player.
- **Issue:** #488
- **Specs:** [MAQAM_TUNING.md](../../docs/specs/MAQAM_TUNING.md#select-a-tuning-mode)
- **Regions:** Tuning mode, Maqam profile, Tonic, 50-cent approximation
- **States:** Maqam, Rast (Upper Rast), Tonic C

In Maqam, `Maqam profile` and `Tonic` show under `Tuning mode`, and `50-cent approximation` sits at their right. The card grows by one selector row. Tab visits `Tuning mode`, `Maqam profile`, and `Tonic` in that order. In Standard and Quarter-tone keys, the row hides, and the cards are the same as [the desktop settings](#audio-midi-settings) and [the plug-in settings](#plugin-midi-settings).

![PERFORM piano with C Rast labels](73-perform-maqam.png)

![Seaboard Block with C Rast labels](74-seaboard-maqam.png)

- **Goal:** See which existing keys play 50 cents lower.
- **Issue:** #488
- **Specs:** [MAQAM_TUNING.md](../../docs/specs/MAQAM_TUNING.md#play-a-profile)
- **Regions:** tuning label line, piano, Seaboard keywave labels
- **States:** Maqam, Rast (Upper Rast), C, held notes

The profile menu keeps the existing selector and shows six fixed profiles in ID order. The piano shows `−50¢` over each E and B in one caption line above the keys. The keys keep their size and move down by the line height. The line is not a target. Each Seaboard E and B keywave shows `−50¢` at the top of its field, under the gesture marks and clear of the glide ribbons. In Standard, every PERFORM and SEABOARD snapshot stays the same. The [Quarter-tone mocks](#quarter-tones-on-screen) show Quarter-tone keys.

<a id="tuning-button"></a>
## Tuning button

![Seaboard with live tuning in C Rast](87-seaboard-tuning-button.png)

![Perform with live tuning between Scale and Clock](88-perform-tuning-button.png)

- **Goal:** Change the tuning while the instrument stays playable.
- **Issue:** #877
- **Specs:** [Maqam tuning](../../docs/specs/MAQAM_TUNING.md#change-tuning-from-the-playing-view)
- **Regions:** View switch, Tuning button, mode, profile, tonic
- **States:** Maqam with the panel open in both views

The `Tuning` button sits 12 px to the right of `View`. It shows the current mode. Enter opens a 246 × 52 px panel in the space between `Scale` and `Clock` in Perform. Seaboard uses the same position. The top row shows the mode. In Maqam, the approximation appears beside the mode and the second row shows the profile and tonic.

Tab moves through the selectors. Escape closes the panel and returns focus to the button. When Studio Player plays, the button shows `Unavailable`. The focus ring surrounds the reason below the disabled mode selector.
