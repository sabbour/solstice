# Solstice mock gallery

The PNG is the visual reference. All neutral UI surfaces and inks are normalized to exact `DESIGN.md` tokens with `tools/normalize_mock_palette.py`. The measured native-resolution coverage is 97.2–98.7 percent. The remaining pixels are saturated accents, cover art, and anti-aliasing. Typography is specified as Red Hat Display; the JUCE component gallery defines exact font output, because raster mocks cannot prove font identity.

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
- **States:** default, focus, dragging, disabled, invalid, unsaved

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
- **States:** normal, selected, disabled, empty, modified, dragging

<a id="workflow-controls"></a>
## Workflow controls

![Workflow controls](07-workflow-controls.png)

- **Goal:** Define onboarding and installer workflow components.
- **Issue:** #4
- **Regions:** navigation, preset picker, hash status, patch progress, pack list, preset list, file path, cover crop, package tree, validation, confirmation, install progress
- **States:** normal, focus, selected, disabled, busy, empty, invalid
