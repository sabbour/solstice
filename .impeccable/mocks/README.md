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

- **Goal:** Edit sources, filters, modulation, envelopes, LFOs, macros, and keytracking.
- **Issue:** #4
- **Regions:** sources 1-6, analyzer, filters, macros, 5D curves, mod matrix, envelopes, LFOs, keytracking piano
- **States:** default, focus, dragging, disabled, invalid, unsaved, playing

The keytracking piano shows the [MPE gestures](../../docs/specs/MPE_PIANO.md) of each note that sounds. Two keys show Press as a cyan fill from the bottom, Strike as a red bar at the top, Glide as an orange line with a tick, and Slide as a green diamond. A third key shows Lift as a violet up arrow after its release.

<a id="routing"></a>
## Routing workspace

![Routing workspace](02-routing.png)

- **Goal:** Route sources through filters, FX chains, ring modulation, and output buses.
- **Issue:** #4
- **Regions:** source sends, filter topology, ring mod, FX1, FX2, dry, outputs
- **States:** default, selected-route, muted, solo, invalid-route

<a id="effects-global"></a>
## Effects and global settings

![Effects and global settings](03-effects-global.png)

- **Goal:** Edit 12 effect slots and global preset settings.
- **Issue:** #4
- **Regions:** FX inputs, effect slots, effect inspector, global settings popover
- **States:** empty-slot, loaded-slot, bypassed, modified, modal-open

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

- **Goal:** Find and play Equator2 factory presets and My presets, then keep one or return to the preset from before.
- **Issue:** #57
- **Spec:** [PRESET_LIBRARY.md](../../docs/specs/PRESET_LIBRARY.md)
- **Regions:** preset selector, search field, source filter, My presets group, Equator2 Factory group, preset rows with type and version tags, keyboard hint footer
- **States:** browse, playing, play-only, read-only editor, unsaved prompt, Save As, replace confirmation

The library is a search-first panel under the preset selector. The synth page dims behind it. Up and Down play each highlighted preset. Enter keeps it, and Escape returns to the preset from before.

![Read-only editor for a play-only preset](08-preset-library-read-only.png)

A factory preset or a preset with a version other than 2.0.11 plays with read-only controls. A banner under the top bar names the source, the collection, and the version. **Save as** is not available for a version other than 2.0.11.

![Unsaved changes prompt](08-preset-library-unsaved.png)

If the current preset has unsaved changes, Solstice asks before it loads another preset. The prompt offers **Cancel**, **Discard**, and **Save**.

![Save As with replace confirmation](08-preset-library-save-as.png)

**Save As** asks for a name and a type, shows the target path in My presets, and asks before it replaces a file with the same name.
