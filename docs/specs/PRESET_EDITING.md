# Preset Editing

You can open an Equator2 preset or start with `init MPE`, change its sound, and hear the result in Solstice. **Save** writes an Equator2 preset that you can reopen in Solstice or play in Equator2 and patched ROLI Studio Player.

## Background

Preset format 2.0.11 stores presets in `.equatorpreset` files. The line-oriented format looks like XML, but it contains names such as `<MacroDescription:0 .../>` and `<WAVETABlE>`. It also contains sections that the hosts require and that Solstice preserves as bytes. A standard XML round trip does not preserve this format. [Preset format](PRESET_FORMAT.md) defines the grammar and the byte ranges that Solstice can change.

The starting sound comes from a user-created `init MPE` export with 458 `<PARAM>` records. Its SHA-256 identifies the export that defines the baseline. Solstice generates the baseline from the documented format and schema at build time. Thus **New** does not need the export file on your computer.

## Behavior

### Open or start a preset

**Open** reads an Equator2 `.equatorpreset` file and keeps its original bytes, including the UUID. If the `EQUATOR_PRESET` version is not `2.0.11`, Solstice rejects the file for editing. The [preset library](PRESET_LIBRARY.md) lists the presets in the Equator2 folders, plays presets of every version, and defines where **New** and **Save As** write.

**New** starts from the canonical `init MPE` baseline and assigns one unique UUID of 32 lowercase hexadecimal characters. The new file uses the same native preset format 2.0.11 as an imported file.

### Edit the sound

In V1, you can use the built-in Wavetable and Noise types for Source 1 through Source 6. You can shape those sources with Filter 1 and Filter 2, Routing, and FX 1 and FX 2. You can also edit supported fields for Macros, Envelopes, LFOs, Keytracking, and Global settings. V1 does not support Sampler, Granular, or external audio assets.

The schema classifies every preset format 2.0.11 field. The classification determines what happens to a field in the editor:

| Classification | What the editor does |
| --- | --- |
| `editable` | Shows a control that changes the field. |
| `read-only` | Shows the value in an advanced view and preserves it on save. |
| `out-of-scope` | Omits the control and preserves the field on save. |

Each control maps to one native field or a small group of fields that the schema names. During a drag, Solstice updates the view model without repeated full-state reloads. When you commit a change with the pointer or keyboard, Solstice serializes the change and reloads the preset in the plugin. [VST3 auditioning](VST3_HOST.md) describes the live path for macros.

### Change the preset structure

On `EFFECTS`, you can choose a supported type for any of the 12 slots, edit its settings, or select `Empty` to remove the effect. A new type starts with its own defaults. Solstice preserves imported effects that Equator2 2.5.1 does not offer and shows them as read-only.

You can move an effect to a different position in either lane. A drop on an occupied slot swaps the two effects. The settings, power state, and routes to retained settings move with each effect. If a type change removes a routed setting, Solstice shows the affected routes before you apply the change.

In the destination pop-up or `MOD MATRIX`, you can add a route between a supported source and destination or remove an existing route. The new route starts with the native default amount and curve. The matrix, pop-up, and destination ring show the same change. Adding the same source and destination again selects the existing route.

On `SYNTH`, you can change a Wavetable source to Noise or a Noise source to Wavetable. The switch keeps common controls and routing. It preserves existing settings for the inactive type, so you can switch back. Imported Sampler and Granular sources keep their type, content, and settings.

The wavetable browser offers wavetables from the base library and installed Soundpacks. A missing reference stays in the preset until you choose a replacement.

In `KEYTRACKING`, you can add, move, or remove interior points in each of the four curves. The curve uses the same note axis as the piano. The end points keep their pitch positions and can change amount. A point stays between its neighbors during a move. The piano plays notes and leaves the curve intact.

Each completed structural change is one undo step, including a move or a type change that affects routes. A canceled or unchanged gesture leaves the preset, the unsaved marker, and the audition unchanged. If Solstice cannot preserve data it does not own, it leaves the preset unchanged and explains why the edit is unavailable.

### Save or make a copy

If you open and save a preset without changes, the output is byte-identical to the input. This keeps the original whitespace, tag spelling, and order. When you make an edit, Solstice changes only the spans for the edited fields and the metadata that the save operation requires. You can reopen the saved preset without loss of field values.

**Save** keeps the UUID. **Save As** assigns one new, unique UUID in the same form that **New** uses. If you use **Save As** without other edits, the file name and UUID change. The other bytes stay the same.

## Rules

Solstice writes the exact preset format 2.0.11. It uses no private preset format or translation layer. Equator2 2.5.1 and patched Studio Player 1.4.1 must accept every field, tag, value, block, and sequence that Solstice writes.

Solstice can change supported parameters, the [structural blocks](PRESET_FORMAT.md#structural-blocks), and the root metadata `uuid`, `tags`, and `description`. It preserves unknown tags and opaque sections byte for byte without assigning meaning to their contents. An edit does not rewrite the rest of the file. The [edit plan](PRESET_FORMAT.md#editplan) defines which bytes belong to each change.

### Clean-room boundary

The preset format comes from Equator2 UI exports, user-created presets, installed Soundpack manifests, and black-box load and save behavior. To define an edit, an observer exports the preset before and after one controlled UI change. The format specification records the input, the action, and the byte differences. The implementation uses the written specification and exported fixtures. It does not receive the proprietary binary analysis, and the format specification contains no proprietary implementation details.

The repository must contain no proprietary code or data. The baseline uses no redistributed factory preset, sample, wavetable, or effect-chain asset. The binary patch belongs to the separate [onboarding subsystem](ONBOARDING.md).

## Acceptance

The acceptance cases cover file preservation, preset identity, and sound in the supported hosts:

1. Open and save `init MPE.equatorpreset` without edits. Every byte matches the source file.
2. Change one supported value and save. The output differs only in the declared value span.
3. Use **New**, **Save**, and **Save As**. The first and last actions each give the preset one new UUID in the required form. **Save** keeps the UUID.
4. Create a preset from the `init MPE.equatorpreset` baseline. Change Wavetable, Filter, Envelope, Modulation, and FX parameters. The saved preset reopens with the same field values. It loads and plays the expected sound in `Equator2.exe` and patched `ROLI Studio Player.exe`. [VST3 acceptance](VST3_HOST.md#acceptance) covers the same preset in patched `ROLI Studio Player.vst3`.
5. Load and move an effect to the other lane. Undo restores the exact previous bytes. Redo restores the moved effect, its settings, and its routes. Select `Empty` and save. The effect stays absent after reopen.
6. Add and remove a route, switch a source type and choose a wavetable, then add, move, and remove a Keytracking point. Save and reopen. The stored changes and the audition agree.

The [format tests](PRESET_FORMAT.md#validation-tests) use golden fixtures, single-field changes, and randomized valid edits. The [host tests](PRESET_FORMAT.md#host-proof-boundary) cover load, sound, and save-back.

## Delivery

Phase 0 establishes the file contract. Phase 4 uses it to connect the editor controls to preset edits.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 0: Exact-Format and Host Feasibility | [#2](https://github.com/sabbour/solstice/issues/2) | [Exact preset core](../design/phase-0-preset-core.md) | Parses `init MPE` without XML normalization. Defines the schema and the edit boundary for owned fields. Records two deterministic preset fixtures. Generates the canonical preset format 2.0.11 baseline from documented constants and schema data. |
| 4: Preset Control Wiring | [#6](https://github.com/sabbour/solstice/issues/6) | Not written | Maps controls to preset fields and applies the changes to the hosted sound. |
| Effects and structural editing | [#108](https://github.com/sabbour/solstice/issues/108) | [Structural editing](../design/structural-editing.md) | Edits effects, routes, source types, wavetable references, and Keytracking points. |

## Related documents

The format, control inventory, editor, and host documents describe different parts of the same workflow:

- [Preset format](PRESET_FORMAT.md): Grammar, schema fields, edit plans, fixture protocol, and host compatibility.
- [Control matrix](CONTROL_MATRIX.md): Native IDs and initial raw values from the `init MPE` export.
- [Editor UI](EDITOR_UI.md): Control presentation and navigation.
- [VST3 host](VST3_HOST.md): Audio preview and live macro updates.
