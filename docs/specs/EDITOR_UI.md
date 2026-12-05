# Editor interface

The Solstice editor separates the controls for shaping a sound from those for routing it. You can move between views to work on sources, effects, or Soundpacks, and open global settings over the current page.

## Background

The slate-gray studio bento layout uses GRAB (`demixme/GRAB`) as its visual reference. Solstice does not copy GRAB code, art, or fonts. [DESIGN.md](../../DESIGN.md#tokens) gives the palette and the five hues that distinguish the MPE gestures.

The 2.0.11 schema and [control matrix](CONTROL_MATRIX.md) identify the fields that the editor presents. Their shared field IDs let the editor use the same type of control for the same kind of value across views.

## Behavior

### Views

`ONBOARDING` is the first-launch view for [setup and patching](ONBOARDING.md). After setup, `SYNTH`, `ROUTING`, `EFFECTS`, and `INSTALL` are editor pages. `GLOBAL` is a modal panel over the current page.

`SYNTH` shows six source cards and the Filter 1 and Filter 2 cards. You can select a source to see its wavetable slots. The modulation and performance controls sit in the bottom workspace.

`ROUTING` lets you direct sources to the filters, FX 1, FX 2, and the dry path. It also shows ring modulation, filter topology, and output gains. `EFFECTS` shows 12 effect slots and the controls for the selected effect.

In `GLOBAL`, you can find clock, tempo, octave, tune, level, and voice mode. The modal also holds FX modulation, slide mode, portamento, and sync.

`INSTALL` shows the pack library and patch status. The library has New, Duplicate, Delete, and Import actions. For the selected pack, you can choose cover art and search for presets. Checkboxes let you select presets, and MPE/Standard selection sets the type. The view also shows a package preview.

If you want to install a batch, select the pack rows and review the cross-pack validation. The view gives you the destination and collision policy controls beside **Install Selected**. [Soundpack installation](SOUNDPACKS.md) describes what happens when you use these actions.

### Shared bottom workspace

The shared bottom workspace must give `SYNTH` and `ROUTING` the same performance and modulation controls. Macros 1–3, X, and Y sit alongside the 5D MPE curves and Mod Matrix. The workspace also holds Math / Random, Amp Env, Env 2–5, LFOs 1–5, and Multi-Mod 1–2. A full-width Keytracking piano strip spans `C-2` to `C8`.

### Control feedback

You can use the keyboard to move between controls and operate them. A focus ring shows which control gets the next action. The editor shows values and units, distinguishes disabled controls from errors, and marks unsaved changes. These cues stay visible in both normal and narrow layouts.

## Rules

Solstice generates V1 controls as native JUCE `Component` objects from `preset-schema/2.0.11.document.json` and `docs/specs/CONTROL_MATRIX.md`. Each field type uses one reusable primitive and a typed view model. Native controls handle hit testing, focus, and accessibility. In controls, SVG draws fixed icons. The [native control rule](../../DESIGN.md#native-control-rule) also permits SVG for static art.

Value primitives include rotary and linear controls, toggles, checkboxes, segmented selectors, combo boxes, numeric editors, and steppers. Other primitives provide text and tag fields, file selectors, and icon and action buttons. Status and validation UI, tabs, list rows, and progress indicators support the editor workflows. The editor also uses curves, routing controls, FX slots, X/Y pads, and piano keytracking.

In `SYNTH`, `SourceCard`, `FilterCard`, and `WavetableSlots` group the sound sources and filters. `EnvelopeEditor`, `LfoEditor`, and `ModulationEditor` group the modulation controls. `MacroPad` and `PianoKeytracking` group the performance controls. `RoutingMatrix`, `EffectChain`, and `GlobalSettings` belong to their respective views. `PresetList`, `SoundpackLibrary`, and `InstallTarget` organize the Soundpack workflow.

The components show data and report input. Services own files, plugin calls, and install jobs, so the editor and gallery can run against fixtures without ROLI software.

## Acceptance

The editor layout and controls must meet these results:

1. In both normal and narrow layouts, keyboard navigation reaches the editor controls and shows visible focus. Closing `GLOBAL` returns focus to the control that opened it.
2. A committed edit marks the editor as unsaved. The editor shows values, disabled states, and errors.
3. The non-production component gallery shows normal, hover, focus, disabled, error, compact, and loading states. Snapshot and interaction tests cover the gallery.

## Delivery

Phase 2 used fixture data for every control. Control edits changed the fixture view state, and pack Import and Duplicate made in-memory fixture copies. This gave users a working interface without loading `ROLI Studio Player.vst3` or writing `.equatorpreset` files.

Phase 2 put the bottom workspace on `SYNTH` and `RoutingMatrix` on `ROUTING`, because each control has one page. This differs from the workspace rule above and from the Routing mock. Issue #48 tracks the decision. The 2.0.11 schema lacked enum labels, units, and ranges, so Phase 2 showed raw values. Phase 4 adds that evidence and applies schema editability to each control.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 2: Unwired Editor UI | [#4](https://github.com/sabbour/solstice/issues/4) | [Reusable JUCE UI and all controls](../design/phase-2-editor-ui.md) | Native controls, views, fixture interactions, and gallery |
| 4: Preset Control Wiring | [#6](https://github.com/sabbour/solstice/issues/6) | Not written | Schema evidence and editability for the controls |

## Related documents

The [mock gallery](../../.impeccable/mocks/README.md) shows the layouts and interaction states. [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure) owns the shell and component boundary. [Preset editing](PRESET_EDITING.md) describes how a control edit changes a preset.
