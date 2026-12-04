# Solstice Design System

## Visual authority

Solstice uses a native Windows JUCE interface in the GRAB studio control-room grammar. GRAB is a visual reference. Do not copy its source, fonts, art, or proprietary assets.

The interface supports operation, not presentation. Dense synth controls must stay scanable, predictable, keyboard accessible, and stable during rapid editing.

## Tokens

| Role | Value |
| --- | --- |
| Chrome | `#0e0e10` |
| Window | `#131315` |
| Display | `#0c0c0e` |
| Panel | `#1b1b1e` |
| Control well | `#111113` |
| Raised control | `#232327` |
| Active track | `#2c2c31` |
| Primary ink | `#f2f2ef` |
| Secondary ink | `#b8b8b4` |
| Caption | `#8c8c88` |
| Strike | `#f0302f` |
| Glide | `#ff9a1f` |
| Slide | `#a8dc3c` |
| Press | `#27cbdd` |
| Lift | `#7b6dff` |

Typography uses a clear system sans-serif face with the closest available Red Hat Display for headings if distribution terms are satisfied. Use sentence case for prose and uppercase only for compact navigation labels and technical status chips.

## Shape and spacing

- Tile radius: 16 px
- Control radius: 10 px
- Inset radius: 12 px
- Gutter: 12 px
- Tile padding: 16 px horizontal and 12 px vertical
- Control height: 32 px
- Dense row height: 32 px
- Top bar: 52 px
- Status bar: 28 px
- Focus ring: 2 px with a 2 px offset

## Native control rule

Use native JUCE `Component` objects for every interactive control. Use SVG only for fixed icons and static illustration. Sliders, knobs, menus, piano keys, graphs, buttons, fields, crop handles, and file selectors stay native for hit testing, focus, accessibility, automation IDs, and test hooks.

## Primitive controls

The shared primitive library contains:

- Rotary and horizontal/vertical linear controls
- Toggle, checkbox, segmented selector, combo box
- Numeric editor, stepper, text field, tag input, search field
- File selector, path field, icon button, action button
- Status badge, validation message, tooltip
- Section tile, list row, tab button, progress bar
- Reusable curve, envelope, LFO, routing, and spectrum graph bases

Every primitive receives a typed view model and exposes:

- stable schema or automation ID;
- visible label and accessible name;
- value, unit, range, options, and reset behavior;
- preview, commit, cancel, and reset actions;
- hover, focus, active, selected, disabled, read-only, invalid, empty, busy, and compact states.

## Domain composites

Compose primitives into these domain controls:

- `SourceCard`
- `FilterCard`
- `EnvelopeEditor`
- `LfoEditor`
- `ModulationEditor`
- `RoutingMatrix`
- `EffectChain`
- `WavetableSlots`
- `MacroPad`
- `GlobalSettings`
- `PianoKeytracking`
- `PresetList`
- `SoundpackLibrary`
- `InstallTarget`

A composite owns layout and grouping. It does not open files, call a plugin, patch binaries, or install a Soundpack.

## Screen grammar

- `ONBOARDING`: verify EXE and VST3 state, patch as one explicit transaction, confirm preset and Soundpack folders, continue only when ready.
- `SYNTH`: six source cards around a recessed analyzer, filters, modulation, envelopes, LFOs, macros, and piano keytracking.
- `ROUTING`: source-to-filter/FX/dry routing, filter topology, ring modulation, and output gains.
- `EFFECTS`: FX 1, FX 2, dry input, 12 effect slots, and the selected effect inspector.
- `GLOBAL`: tempo, tuning, level, voice mode, FX modulation, slide mode, portamento, and sync.
- `INSTALL`: multi-pack library, pack metadata, cover art, preset selection, package preview, validation, target, collision policy, and Install Selected.

## Motion

Motion remains short and functional. Use it for focus, press feedback, dialog entry, validation appearance, and progress. Do not animate persistent parameter values on the audio thread. Respect the Windows reduced-motion setting.

## Accessibility

- Every control has a keyboard operation and visible focus.
- The five MPE dimensions use names and labels, not color alone.
- Dialog focus returns to the opening control.
- Custom XY, graph, crop, and piano controls provide keyboard equivalents and announced state.
- Status and error text remains readable at narrow widths.

## Impeccable references

- `.impeccable/mocks/00-onboarding.png`
- `.impeccable/mocks/01-synth.png`
- `.impeccable/mocks/02-routing.png`
- `.impeccable/mocks/03-effects-global.png`
- `.impeccable/mocks/04-install-patch.png`
- `.impeccable/mocks/05-control-library.png`
- `.impeccable/mocks/06-structural-controls.png`
- `.impeccable/mocks/07-workflow-controls.png`

The screen mocks define composition. The component sheets define control families and interaction states. Both inherit the tokens in this document.

## Component gallery

A non-production `solstice-component-gallery` target renders production components with deterministic fixtures at normal and narrow widths. It covers native states, focus order, keyboard actions, and pixel snapshots. It links no VST3 host, patch helper, or installer service.
