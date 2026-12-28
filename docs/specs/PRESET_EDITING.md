# Preset Editing

You can open an Equator2 preset or start with `init MPE`, change its sound, and hear the result in Solstice. **Save** writes an Equator2 preset that you can reopen in Solstice or play in Equator2 and patched ROLI Studio Player.

## Background

Preset format 2.0.11 stores presets in `.equatorpreset` files. The line-oriented format looks like XML, but it contains names such as `<MacroDescription:0 .../>` and `<WAVETABlE>`. It also contains sections that the hosts require and that Solstice preserves as bytes. A standard XML round trip does not preserve this format. [Preset format](PRESET_FORMAT.md) defines the grammar and the byte ranges that Solstice can change.

The starting sound comes from a user-created `init MPE` export with 458 `<PARAM>` records. Its SHA-256 identifies the export that defines the baseline. Solstice generates the baseline from the documented format and schema at build time. Thus **New** does not need the export file on your computer.

## Behavior

### Open or start a preset

**Open** reads an Equator2 `.equatorpreset` file and keeps its original bytes, including the UUID. The [preset library](PRESET_LIBRARY.md#edit-and-save) defines which older presets support an upgrade. Other playable files open with read-only controls.

The Solstice installer registers the `.equatorpreset` file type, so you can also open a preset from File Explorer. When you double-click a file, Windows starts Solstice with the file path, and Solstice opens the file in the same way as **Open**. If Solstice is already running, the new start sends the path to the open window and then stops. Thus one window owns the preset, and the unsaved dialog protects your edits before the new file replaces them. If the editor is not visible yet, for example while ROLI Setup shows, the file opens when the editor shows. Solstice only reads the file. A factory preset stays unchanged until you select **Save**. If the file cannot open, Solstice shows the reason and keeps the open preset.

**New** starts from the canonical `init MPE` baseline and assigns one unique UUID of 32 lowercase hexadecimal characters. The new file uses the same native preset format 2.0.11 as an imported file.

The export selects the factory `Digital` wavetable for Source 1 and the factory `Harmonic Back and Forth` wavetable for Source 2. These files come with the Equator2 Factory Library, so a computer without ROLI content cannot play the export. Solstice therefore sets both slots to the built-in `sine` wavetable, the same wavetable that the other four slots of the export use. The wavetable menu shows it as `Sine`. This is the only difference from the export. The first launch and **New** then play on any computer, and Equator2 and Studio Player play the saved file too. Solstice does not include ROLI wavetables or samples.

### Edit the sound

You can use Wavetable, Sampler, Noise, and Granular for Source 1 through Source 6. You can shape those sources with Filter 1 and Filter 2, Routing, and FX 1 and FX 2. You can also edit Macros, Envelopes, LFOs, MPE Expression, Keytracking, and Global settings. External sample and Wavetable assets stay on the local computer.

The schema classifies every preset format 2.0.11 field. The classification determines what happens to a field in the editor:

| Classification | What the editor does |
| --- | --- |
| `editable` | Shows a control that changes the field. |
| `read-only` | Shows the value in an advanced view and preserves it on save. |
| `out-of-scope` | Omits the control and preserves the field on save. |

Each control maps to one native field or a small group of fields that the schema names. During a drag, Solstice updates the view model without repeated full-state reloads. When you commit a change with the pointer or keyboard, Solstice serializes the change and reloads the preset in the plugin. [VST3 auditioning](VST3_HOST.md) describes the live path for macros.

On `ROUTING`, select one of the four Filter Configuration tiles to write `Filter Routing Type`. The five Ring Mod controls write the sends to Filter 1, Filter 2, FX 1, FX 2, and Dry. Each edit changes only its `PARAM` value and keeps the other preset bytes.

The Solstice engine plays the preset in the app without the ROLI plugin. With this engine, each value edit changes the sound that plays while you move the control. Solstice compiles the edited document off the audio thread and gives the new settings to the running engine. Held notes continue and do not start again, so you hear the change on the note that you hold. The drag does not store the value. A release stores the value as one undo step, and a canceled drag puts the stored value back into the sound. Sample sets and wavetables load once and stay in memory, so a source or asset change does not wait for a new scan of the sound library. The ROLI Studio Player engine keeps its reload when you release the control, because the plugin accepts only a full state.

The Solstice engine does not yet play every field of the format. When it plays the preset, the editor disables each control whose field the engine does not read, for example Portamento Duration. Help on a disabled control gives the reason and tells you to select the ROLI Studio Player engine to hear the setting. The compiler reads an LFO, Multi-mod, or Math lane only when a route uses it. The editor keeps the settings of these lanes active without a route, because a new route makes them audible, and adding or removing a route does not change which controls are active. A test of the editor checks each control of the shown preset: an active control must have a field that the Solstice compiler reads, and each other control must be disabled with that reason. When you select the ROLI Studio Player engine, all controls are active again, because the plugin reads every field.

Most Equator2 factory presets use an older format. Solstice opens a preset in format 2.0.6 through 2.0.10 as its 2.0.11 form. The editor edits that form, and the Solstice engine plays it, so each selected preset changes the sound. If the engine cannot compile a selected preset, for example because it has a modulation route that the engine does not play, the status shows `Solstice Error` and the reason. The previous sound continues until you select a preset that the engine can play or select the ROLI Studio Player engine.

### Change the preset structure

The values of a preset are only part of its sound. The structure of the preset decides which effects it has and which modulation routes connect its controls. It also decides which type each source uses and which wavetable each source plays. Solstice lets you change this structure as well as the values. The audition plays each change when you release the control.

On `EFFECTS`, each of the 12 slots can hold one effect. Choose a type for a slot to load that effect with its own default settings. Then edit its settings in the inspector. Choose `Empty` to remove the effect. An imported preset can use an effect that Equator2 2.5.1 does not offer. Solstice keeps that effect in the file and shows it as read-only.

You can drag an effect to another slot in either lane. A drop on an empty slot moves the effect. A drop on a loaded slot swaps the two effects. Each effect takes its settings, its power state, and the routes to its settings with it. A type change can remove a setting that a route uses. Solstice shows the affected routes before you apply the change. It [keeps those routes](MODULATION_CONNECTIONS.md#decide-what-plays) without sending them to a different setting.

A route makes a modulation source move a destination control, for example LFO 1 moving the filter cutoff. In the destination pop-up or `MOD MATRIX`, you can add a route between a supported source and destination. You can also remove a route. A new route starts with the native default amount and curve. The matrix, the pop-up, and the ring on the destination knob show the same change. No surveyed preset repeats a source and destination pair, so an add of an existing pair selects the existing route. A right-click on an envelope, LFO, Multi-mod, or Math tab opens all routes from that source. There you can choose a new destination for a route, change its amount, move a node of its transfer function, add a route to a chosen destination, and remove a route. An amount change or a node move is one undo step. A saved preset opens with the same routes, amounts, and nodes.

The [MPE gesture modal](EDITOR_UI.md#connect-an-mpe-gesture) edits these same routes. A new connection follows native destination order. A removal preserves the order and bytes of all other connections. A duplicate add or a delete for an absent row cannot change the preset or reload the sound.

A [curve edit](EDITOR_UI.md#edit-a-transfer-curve) changes the selected point or its outgoing bend. A point deletion keeps at least two points. Removing an entire route with more than two nodes stays blocked. An edit that can discard unknown data leaves the document unchanged.

The [matrix](EDITOR_UI.md#inspect-routes-in-mod-matrix) writes a new route when you activate `ADD NEW CONNECTION` with both endpoints selected. Typing in search, switching views, choosing a draft endpoint, opening the card and copying a curve leave the preset and undo history unchanged.

An amount drag writes one weight token on release. A curve gesture changes only the owned point or coefficient spans. Reset replaces the selected route's curve with two points at `(0,0)` and `(1,1)` and zero bends. It keeps the endpoints of the connection and its weight. If that replacement would remove unknown data, Reset stays disabled. An unchanged reset or canceled preview creates no revision or reload.

After a filter or group change, the editor checks the original pair before each write. A stale request refreshes the view without changing the row now under the pointer. Undo restores the exact previous bytes, including signed zero, absent coefficients and line endings. Save and reopen keep the route order from the document, independent of the order on screen.

On `SYNTH`, you can switch a source among Wavetable, Sampler, Noise, and Granular. The switch keeps the common controls and routing. It resets the type-specific controls to the native defaults and keeps the source's stored asset references. Solstice shows each setting that resets before the user applies the change. The editor keeps the native field classifications across all four source types, while the host prepares the new sound on its worker.

The wavetable browser lists the wavetables of the base library and of your installed Soundpacks. A preset can refer to a wavetable that is not on your computer. Solstice keeps that reference until you choose a replacement.

The Sampler and Granular content browser lists local sample sets. A preset keeps an unresolved sample reference without replacement. Solstice marks that reference as unavailable and keeps the previous accepted sound until the user selects an available asset.

A Keytracking curve changes a value across the range of notes. In `KEYTRACKING`, you can add, move, or remove interior points on each of the four curves. The curve uses the same note axis as the piano. The two end points keep their pitch positions, but you can change their amount. A point stays between its neighbors while you move it. A key press on the piano plays a note, and the curve stays the same.

An MPE Expression curve changes a dimension across its native range. Solstice lets the user select and move points on Strike, Glide, Slide, Press, and Lift. The user can add an interior point or remove an existing interior point. The first and last points stay in place because the host uses the first Slide coordinate to select the curve domain. Slide uses the preset's absolute or relative mode. Solstice keeps the original point order and writes only the owned node spans. After each point edit, the VST3 reload reads back every point of the curve. A Slide curve that does not agree with the Slide mode reads back with the values that Equator2 converts on load. A read-only preset shows the curves, and its notice tells the user why the preset is read-only.

Each completed structural change is one undo step. This includes a move and a type change that removes routes. A canceled gesture or a gesture with no change leaves the preset, the unsaved marker, and the audition as they were. Some edits cannot keep the data that Solstice does not understand. For such an edit, Solstice leaves the preset as it is and tells you why the edit is not available.

### Save or make a copy

If you open and save a preset without changes, the output is byte-identical to the input. This keeps the original whitespace, tag spelling, and order. When you make an edit, Solstice changes only the spans for the edited fields and the metadata that the save operation requires. You can reopen the saved preset without loss of field values.

**Save** keeps the UUID. A new copy from **Save As** gets one new UUID in the same form that **New** uses. If you copy a `2.0.11` preset without other edits, the file name and UUID change. The other bytes stay the same.

A supported older preset opens as a `2.0.11` copy in memory. The [import rules](PRESET_FORMAT.md#native-import-compatibility) define the conversion. Conversion alone does not mark the preset unsaved. If you make no edit, **Save** keeps the older file intact. After an edit, **Save** writes the `2.0.11` copy to the same file and keeps the UUID. If another app changed the file, **Save** stops. **Save As** writes a `2.0.11` copy with a new UUID and leaves the source unchanged.

Many presets in formats 2.0.6 through 2.0.8 store the Big Reverb settings with the older `Reverb2` names, for example `Effect 12 Reverb2 Mix`. Equator2 plays these settings, but format 2.0.11 reads only the `Big Reverb` names. Without a change, the upgraded form plays the Big Reverb defaults, so a preset with `Reverb2 Mix` 0 plays the default Dry / Wet 0.4 and gets reverb that Equator2 does not play. Thus the upgrade adds a `Big Reverb` record with the same value text for each `Reverb2` record. `Mix` becomes `Dry / Wet`. `Room Size`, `Decay`, `Density`, `Damping Gain`, `Damping Frequency`, `Pre Delay`, `Early Gain`, `Late Gain`, and `Stereo Width` keep their names. If the preset already has the `Big Reverb` record, the upgrade keeps that record and adds nothing. The `Reverb2` records stay in the file with their bytes unchanged, so the editor, the Solstice engine, and Equator2 all read the same `Big Reverb` values after a save.

## Rules

Solstice writes the exact preset format 2.0.11. The editor uses this format for every editable document. Equator2 2.5.1 and patched Studio Player 1.4.1 must accept every field, tag, value, block, and sequence that Solstice writes.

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
7. Switch each of the six sources among Wavetable, Sampler, Noise, and Granular. Save and reopen. The source type, asset reference, default settings, and available routes agree with Equator2.
8. Edit each MPE Expression curve. Save and reopen. The point order, point values, Slide mode, VST3 readback, and audible MPE response agree.
9. Save and reopen after a gesture route edit. The signed amount, curve and order of unaffected rows survive. A canceled choice, duplicate add, unsupported destination or repeated delete starts no reload. Undo to the opened state and a no-edit save return the original bytes, including unknown records.
10. Filter the matrix, reset a known curve and save. Only its curve spans change. Undo returns the original bytes. Repeat with an unknown child inside the curve and with a stale row after deletion. Neither action changes bytes, creates an undo step or reloads the sound.

The [format tests](PRESET_FORMAT.md#validation-tests) use golden fixtures, single-field changes, and randomized valid edits. The [host tests](PRESET_FORMAT.md#host-proof-boundary) cover load, sound, and save-back.

## Delivery

Phase 0 establishes the file contract. Phase 4 uses it to connect the editor controls to preset edits.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 0: Exact-Format and Host Feasibility | [#2](https://github.com/sabbour/solstice/issues/2) | [Exact preset core](../design/phase-0-preset-core.md) | Parses `init MPE` without XML normalization. Defines the schema and the edit boundary for owned fields. Records two deterministic preset fixtures. Generates the canonical preset format 2.0.11 baseline from documented constants and schema data. |
| 4: Preset Control Wiring | [#6](https://github.com/sabbour/solstice/issues/6) | Not written | Maps controls to preset fields and applies the changes to the hosted sound. |
| Effects and structural editing | [#108](https://github.com/sabbour/solstice/issues/108) | [Structural editing](../design/structural-editing.md) | Edits effects, routes, source types, wavetable references, and Keytracking points. |
| Older preset editing | [#194](https://github.com/sabbour/solstice/issues/194) | [Older preset editing](../design/older-preset-editing.md) | Upgrades a supported older preset to an editable `2.0.11` copy. |
| Complete synthesis | [#237](https://github.com/sabbour/solstice/issues/237) | [Full synthesis and feedback](../design/full-synthesis.md) | Adds all source types, MPE curve editing, sound feedback, and an independent engine. |

## Related documents

The format, control inventory, editor, and host documents describe different parts of the same workflow:

- [Preset format](PRESET_FORMAT.md): Grammar, schema fields, edit plans, fixture protocol, and host compatibility.
- [Control matrix](CONTROL_MATRIX.md): Native IDs and initial raw values from the `init MPE` export.
- [Editor UI](EDITOR_UI.md): Control presentation and navigation.
- [VST3 host](VST3_HOST.md): Audio preview and live macro updates.
- [Solstice synth engine](SYNTH_ENGINE.md): Independent synthesis and differential sound proof.
