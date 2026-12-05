# Solstice Design and Format Specification

## 1. Purpose

Solstice is a GPL-licensed JUCE 8 Windows desktop application for editing Equator2 presets, auditioning edits through a hosted `ROLI Studio Player.vst3` instance, installing Soundpacks, and patching ROLI Studio Player 1.4.1 binaries.

## 2. First-Launch Onboarding

- On startup, Solstice checks the SHA-256 hashes of `ROLI Studio Player.exe` and `ROLI Studio Player.vst3`, and verifies the user preset and Soundpack directories.
- If either binary is unpatched (or on first run before setup completes), Solstice opens the **Onboarding** screen first so the user can patch both binaries (with `.before-equator2-presets.bak` backups and Administrator confirmation) and confirm folders before entering the synth editor.
- Once both binaries match the patched 1.4.1 hashes, Solstice opens directly to the `SYNTH` workspace on subsequent launches.

## 3. Visual System (GRAB Theme)

- **Reference:** `DESIGN.md` and the GRAB (`demixme/GRAB`) slate-gray studio bento layout. Do not copy GRAB code, art, or fonts.
- **Exact Palette:** `#0e0e10` top/status bars, `#131315` window gutters, `#1b1b1e` bento tiles, `#111113` sunken control wells, `#0c0c0e` recessed graph displays, `#232327` knob faces, `#2c2c31` tracks and active segments, `#f2f2ef` primary ink, `#b8b8b4` secondary labels, `#8c8c88` captions.
- **5D Dimension Hues:** Strike `#f0302f`, Glide `#ff9a1f`, Slide `#a8dc3c`, Press `#27cbdd`, Lift `#7b6dff`.
- **Views:** `ONBOARDING` (first launch), `SYNTH`, `ROUTING`, `EFFECTS`, `GLOBAL` (modal), and `INSTALL` (Soundpacks & patch status).
- **Shared Bottom Workspace (`SYNTH` and `ROUTING`):** Macros (1–3, X, Y), 5D MPE curves / Mod Matrix, Math / Random, Envelopes (Amp Env, Env 2–5), LFOs (1–5, Multi-Mod 1–2), and a full-width `C-2` to `C8` piano Keytracking strip.

## 4. Preset Format and Starting State

- **Canonical Baseline:** New presets use an independently compiled Equator2 2.0.11 baseline derived from the hashed, user-created `init MPE` clean-room fixture (458 `<PARAM>` entries). The fixture is build-time evidence, not a runtime dependency.
- **Preservation:** The reader and writer preserve all unknown XML-like tags (including `<MacroDescription:0 .../>` and `<WAVETABlE>`) and mutate only supported parameters, modulation connections, and metadata (`uuid`, `tags`, `description`).
- **UUIDs:** New and Save As generate one unique 32-character lowercase hexadecimal UUID. Normal Save preserves the existing UUID.
- **V1 Source Scope:** Built-in Wavetable and Noise sources (`Source 1`–`6`) plus Filter 1–2, Routing, FX 1–2, Macros, Envelopes, LFOs, Keytracking, and Global settings. Sampler, Granular, and external audio assets are out of scope for V1. The schema labels every 2.0.11 field as `editable`, `read-only`, or `out-of-scope`; the UI generator ignores out-of-scope controls and shows read-only fields only in advanced views.

## 5. VST3 Auditioning

- Solstice hosts the patched `ROLI Studio Player.vst3` via JUCE `VST3PluginFormat`. It does not implement a second DSP engine.
- Macros (1–3, X, Y) update via live VST3 parameters.
- All other synth controls push updated `.equatorpreset` state on control release.
- Users play notes via MIDI input or the Keytracking piano strip.

### MPE piano

The Keytracking piano is an MPE instrument, like a ROLI Seaboard. A preset in Equator2 reacts to the five ROLI gestures, so the piano must let the user play and see all five:

| Gesture | What the player does | MPE message |
| --- | --- | --- |
| Strike | Starts a note with a speed | Note-on velocity |
| Press | Pushes into the key after the strike | Channel pressure on the note channel |
| Glide | Moves the touch to the left or right | Pitch bend on the note channel |
| Slide | Moves the touch up or down on the key | CC 74 on the note channel |
| Lift | Releases the note with a speed | Note-off velocity |

The piano sends each note on its own MPE member channel, so a gesture changes only its own note. The user plays the gestures with the pointer. The Phase 4 design defines how each pointer movement maps to a gesture.

The piano also shows the gestures. Each sounding note shows its strike, press, glide, slide, and lift in the dimension hues from `DESIGN.md`. The display follows the notes from the on-screen piano and the notes from MPE MIDI input. Thus a user who plays a Seaboard sees the same gestures on the screen.

## 6. Clean-Room Preset Implementation

- **Boundary:** Implement the preset subsystem from Equator2 UI exports, user-created presets, installed Soundpack manifests, and black-box load/save behavior. Do not copy proprietary code or data into the repository. The existing binary patch remains a separate subsystem.
- **Evidence Pipeline:** An observer exports presets before and after one controlled UI change. The specification records the input, action, and byte-level output. The implementation receives the specification and fixture files, not the proprietary binary analysis.
- **Required Compatibility:** Solstice reads and writes the exact Equator2 `.equatorpreset` 2.0.11 format. It does not define a Solstice preset format and does not translate to another format. Every generated field, tag, value, block, and ordering requirement must match what Equator2 2.0.11 accepts.
- **Format Dialect:** Treat `.equatorpreset` as a tolerant line-oriented tag document, not standard XML. The observed version `2.0.11` document contains numeric `<PARAM>` records, nested modulation curves and connections, wavetable and effect slot blocks, five nonstandard `<MacroDescription:N>` records, and opaque sections that Equator2 2.0.11 consumers require.
- **Independent Schema:** `docs/specs/PRESET_FORMAT.md` and `preset-schema/2.0.11.document.json` define the exact document grammar, lexical rules, block order, escaping, supported parameter IDs, types, defaults, ranges, display transforms, module dependencies, and owning text spans. The schema is generated from observations and stored separately from parser code.
- **Two Document Paths:** Imported presets use span-based editing against the original bytes. Newly generated presets use an independently written canonical emitter from the typed schema and emit the exact Equator2 2.0.11 format. Unknown imported spans remain byte-for-byte unchanged on both paths.
- **Patch Plan:** Parsing returns an immutable document with source offsets and a typed model. A control change creates an edit plan containing `(start, end, replacement)` tuples. Solstice applies plans from the highest offset to the lowest and then validates the complete result.
- **Version Behavior:** Reject unsupported `EQUATOR_PRESET` versions for editing. Preserve version `2.0.11` opaque blocks but never infer their meaning.
- **Compatibility:** A generated file must load in Equator2, patched `ROLI Studio Player.exe`, and patched `ROLI Studio Player.vst3` as an Equator2 preset and reproduce the expected sound state. Do not redistribute a factory preset, sample, wavetable, or effect-chain asset as the source for that baseline.
- **Proof:** A no-op open/save must be byte-identical. A supported single-value edit must change only its declared value span. Normal Save retains the UUID. New and Save As generate one new 32-character lowercase UUID. Golden fixtures, one-field mutations, randomized valid edits, and black-box host loads form the clean-room test set.

## 7. Soundpack Installation

- **Soundpack Workspace:** The `INSTALL` view contains a persistent workspace library. Users can create, duplicate, rename, import, remove, save, and select multiple Soundpack definitions.
- **Pack Ownership:** Each Soundpack stores its own name, ID, version, description, MPE/Standard presets, destination, collision policy, validation result, and install status. Editing one pack never changes another pack.
- **Pack Persistence:** Store Soundpack definitions in the Solstice application-data directory as JSON. Add and import actions copy preset payloads into a per-pack workspace.
- **Active Pack:** Select one library row to edit its details, presets, validation, and package preview. Invalid or unsaved drafts remain in the workspace and do not block editing other packs.
- **Batch Selection:** Pack rows include checkboxes. `Install Selected` first validates every selected pack, shows one grouped confirmation, and then processes each pack independently.
- **Target Layout:** `%PUBLIC%\Documents\ROLI\Soundpacks\<Pack Name>\` contains `<Pack Name>.manifest` plus `Equator2\Presets\MPE\` and `Standard\` preset folders.
- **Preset Selection:** The pack editor shows a searchable list of Solstice-owned presets and an Add From File action. Checkboxes select files; each row shows MPE or Standard type. A cover-art preview, Select Image, and Crop action belong to the pack details tile.
- **Validation:** Confirm valid XML-like preset syntax, unique 32-hex UUIDs inside and across selected packs, non-colliding pack IDs, names, targets, matching manifest UUIDs, and relative preset paths. Create an immutable snapshot after grouped confirmation and validate that exact snapshot again before filesystem changes.
- **Atomic Swap and Rollback:** Resolve each target under the approved Public Documents Soundpacks root and reject traversal, junctions, reparse points, or symlink-like paths. Stage each complete pack on the destination volume. Before replacement, ask for approval and write an install journal, then move the old pack to a timestamped backup. Move the stage into place and restore the backup on failure. A failed item does not roll back another successful pack. At next launch, recover or roll back journaled operations left incomplete by process termination.

## 8. Acceptance Criteria

1. Unpatched installations enter Onboarding first; patched installations enter `SYNTH` directly.
2. A preset created from `init MPE.equatorpreset` with modified Wavetable, Filter, Envelope, Modulation, and FX parameters loads and plays in `ROLI Studio Player.vst3`, `ROLI Studio Player.exe`, and `Equator2.exe`.
3. Installed Soundpacks appear in ROLI Studio Player with matching preset names and UUIDs.
4. Collision replacement preserves a restorable backup and leaves no partial pack on failure.
5. `Patch-RoliStudioPlayer.ps1` rejects unknown hashes and refuses to overwrite mismatched backups.

## 9. Implementation Phase Specification

### Phase 0: Exact-Format and Host Feasibility

- Parse `init MPE.equatorpreset` without XML normalization.
- Record every V1 parameter, value type, default, range or enum, display transform, and dependency.
- Define the owned preset fields and the byte-preserving edit boundary.
- Add editable/read-only/out-of-scope classification, type, range or enum, display transform, dependencies, writer, and host evidence to every field.
- Build a production-shared VST3 probe. Prove the exact preset-to-state adapter, same-instance reload, macro IDs, state readback, and deterministic fixed-MIDI output before Phase 1.
- Record two deterministic preset fixtures and Soundpack fixtures. Add `docs/specs/SOUNDPACK_FORMAT.md` with manifest grammar, cover-art, MPE/Standard, and host-discovery behavior.
- Generate the canonical 2.0.11 baseline from documented constants and schema data. Do not embed fixture bytes in runtime output.

### Phase 1: First-Launch Onboarding

- Check EXE and VST3 original/patched hashes without changing either file.
- Show each missing, original, patched, unsupported, or busy state beside the actual target path.
- Preflight both target hashes and backup paths before modifying either binary.
- The Solstice `setup` module performs the patch directly in C++ after the user selects **Patch EXE + VST3 (Admin)**. `Patch-RoliStudioPlayer.ps1` remains a manual fallback and reference implementation but is not launched by the app. The C++ implementation maps PE RVAs, checks bytes and hashes, creates backups, writes both files atomically, journals the pair, restores both originals on failure, and recovers interrupted work after restart.
- Treat EXE and VST3 as one C++ patch transaction. Restore both from verified original backups if either patch fails.
- Recheck both binary hashes and backups before enabling **Continue to Synth Editor**.
- Create or validate `%PUBLIC%\Documents\ROLI\Soundpacks` and the resolved user Equator2 preset folder.
- Never show the synth editor while a required target is unsupported or unpatched.

### Phase 2: Unwired Editor UI

- Generate all V1 controls as native JUCE `Component` objects from the 2.0.11 schema and `docs/specs/CONTROL_MATRIX.md`. Use one reusable primitive per field type and typed view models. Back every control with fixture data only.
- Provide rotary and linear controls, toggles, checkboxes, segmented selectors, combo boxes, numeric editors, steppers, text and tag fields, file selectors, icon/action buttons, status and validation UI, tabs, list rows, progress, curves, routing, FX slots, X/Y pads, and piano keytracking. Use SVG only for fixed icons.
- Compose those primitives into `SourceCard`, `FilterCard`, `EnvelopeEditor`, `LfoEditor`, `ModulationEditor`, `RoutingMatrix`, `EffectChain`, `WavetableSlots`, `MacroPad`, `GlobalSettings`, `PianoKeytracking`, `PresetList`, `SoundpackLibrary`, and `InstallTarget`. Components own presentation and input only. Services own files, plugin calls, and install jobs.
- Add a non-production component gallery with normal, hover, focus, disabled, error, compact, and loading states plus snapshot and interaction tests.
- `SYNTH`: six source cards, filter cards, macro controls, envelopes, LFOs, math, multi-mod, 5D curves, and piano Keytracking.
- `ROUTING`: source-to-filter, FX 1, FX 2, dry, ring mod, filter topology, and output gains.
- `EFFECTS`: 12 effect slots and selected-effect controls.
- `GLOBAL`: clock, tempo, octave, tune, level, voice mode, FX modulation, slide mode, portamento, and sync.
- `INSTALL`: pack library navigation, New, Duplicate, Delete, Import, cover-art selection, searchable preset checkboxes, MPE/Standard selection, package preview, cross-pack validation, batch selection, destination, collision policy, and Install Selected action.
- Add keyboard access, focus rings, values and units, disabled controls, unsaved state, error state, and normal/narrow layouts.
- Do not instantiate `ROLI Studio Player.vst3` and do not write `.equatorpreset` files during this phase. Pack Import and Duplicate use in-memory fixture copies only.
- In this phase, a control changes only the fixture view state. Phase 4 applies the schema editability to each control.
- The 2.0.11 schema has no enum labels, units, or ranges. Controls show raw values until Phase 4 adds this evidence to the schema.

### Phase 3: VST3 Host

- Locate the patched plugin or allow the user to select it through a native file dialog.
- Instantiate it with JUCE `VST3PluginFormat` and connect audio plus MIDI devices.
- Discover VST3 parameter IDs for Macros 1-3, X, Y, and level, but do not connect UI callbacks yet.
- Define and prove the conversion from `.equatorpreset` to accepted VST3 state using two deterministic fixtures.
- Load each fixture into the same plugin instance with processing suspended, then read it back without restarting the instance.
- Render fixed MIDI offline with fixed sample rate and block size. Verify distinct expected output and explicit unsupported-host errors. Do not use the UI piano in this phase.

### Phase 4: Preset Control Wiring

- A control maps to exactly one native field or a small declared group of fields.
- On pointer or keyboard commit, serialize the changed state and reload it into the plugin.
- Continuous drag updates the Solstice view model without repeated full-state reloads.
- A no-op Open/Save is byte-identical and preserves whitespace, node spelling, and order.
- Any edit changes only declared owned spans plus required metadata.
- New assigns one 32-hex UUID. Normal Save retains it. Save As generates a new UUID.
- A saved preset can be reopened with no semantic field loss.
- Connect the Keytracking piano to the plugin as an MPE instrument. It sends and shows the five gestures as [MPE piano](#mpe-piano) describes. Update the Synth mock to show the gesture display.

### Phase 5: Soundpack Creation and Installation

- Add MPE and Standard preset files to a persistent pack workspace and derive manifest `<Preset>` entries from each copied file name and UUID.
- Import copies files into the workspace. Duplicate generates a new pack ID and every preset UUID, then updates manifest references. Delete removes only workspace data.
- Create an immutable snapshot from selected packs. Revalidate pack IDs, names, preset UUIDs, target paths, relative paths, and readability across the batch before filesystem changes.
- Stage each package on the same volume as its target Soundpack folder.
- If a pack exists, require replacement approval and create a timestamped backup.
- Move staged content atomically, remove the stage after success, and restore the backup after failure.
- Keep Studio Player patch badges read-only on this screen because patching belongs to onboarding.

## 10. Architecture decisions

Each long-lived decision lives in the document that owns it:

- Native C++ patch helper; PowerShell stays a manual fallback: [`ARCHITECTURE.md`](../ARCHITECTURE.md#patch-implementation-boundary).
- Exact Equator2 2.0.11 format, lossless import, canonical generation: [`PRESET_FORMAT.md`](PRESET_FORMAT.md).
- Host the patched ROLI Studio Player VST3 for sound: [section 5](#5-vst3-auditioning).
- Native JUCE controls; SVG only for icons and static art: [`ARCHITECTURE.md`](../ARCHITECTURE.md#reusable-ui-component-structure).
- Persistent multi-Soundpack workspace with per-pack install state: [section 7](#7-soundpack-installation).
- Changesets is the application version source: [`VERSIONING.md`](../VERSIONING.md).

When a decision changes, edit the owning document. Feature issues link to it and do not copy it.
