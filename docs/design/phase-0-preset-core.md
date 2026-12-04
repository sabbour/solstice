# Phase 0 design: build foundation and exact preset core

Issue: #2. Product behavior: [`SPEC.md` Phase 0](../specs/SPEC.md#phase-0-exact-format-and-host-feasibility). Format: [`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md).

## Facts that drive the design

- The repository has no build system and no `src/` yet.
- The `preset-schema/2.0.11.document.json` file lists 458 fields. All fields are `read-only`. No field has a range or host evidence.
- `ROLI Studio Player.vst3` ships only `Contents\x86_64-win`. The development machine is ARM64.
- Solstice and its tools build as **x64** to load the plugin through x64 emulation on ARM64.

## Slice A: build foundation (blocks everything)

- Use CMake 3.22+, Ninja, MSVC x64, and C++17.
- Add `x64-debug` and `x64-release` configure, build, and test presets to `CMakePresets.json`.
- Use `tools/dev.ps1` or `.cmd` to load the x64 toolset.
- Use `vcvarsarm64_amd64` on ARM64 and `vcvars64` on x64.
- Run the bundled CMake and CTest in the same process.
- Pin JUCE 8.0.x to one exact FetchContent tag. Pin doctest to 2.4.11.

Give each module one `CMakeLists.txt` so parallel branches change only their module:

- Target `solstice_preset` is static and uses only the standard library.
- Target `solstice_preset` has no JUCE include directories. A JUCE include fails to compile.
- Target `solstice_win` is static and uses Win32.
- Target `solstice_setup` is static and links `solstice_win`.
- Target `solstice_host` is static and links the JUCE audio modules and `solstice_win`.
- Target `solstice_ui` is static and links the JUCE GUI modules.
- Target `Solstice` is a JUCE GUI application in `src/app`. It links all modules.

Add tests:

- Put one doctest executable per module under `tests/<module>`.
- Register each executable with CTest.
- Give real-host tests the CTest label `realhost`.
- CTest skips a real-host test unless `SOLSTICE_REAL_HOST=1`.
- Add the exact build and test commands to README and CONTRIBUTING.

## Slice B (#2): preset document, span editor, UUIDs, canonical generator

Keep pure C++ in `src/preset`.

- The `parse(bytes) -> ParseResult` function returns an immutable `PresetDocument` and shares the original bytes.
- The `PresetDocument` contains the revision.
- The `PresetDocument` contains root attributes and their value spans.
- The `PresetDocument` contains `PARAM` records with ID and value spans.
- The `PresetDocument` contains a top-level block sequence with spans.
- The `PresetDocument` contains `MODMATRIX` connections. Each connection has `source`, `dest`, and `weight` spans.
- Each `MODMATRIX` node has `x`, `y`, and `coef` spans.
- The `PresetDocument` contains diagnostics with byte offsets.
- Use a tolerant lexer over byte offsets.
- The lexer recognizes XML declarations and tags with names that contain `:` and digits, such as `MacroDescription:0`.
- The lexer recognizes double-quoted attribute values.
- The lexer uses a nesting stack for blocks and preserves unknown blocks as spans.
- The preset module uses no DOM and does no reserialization.

Validate these facts:

- The version is `2.0.11` for edits.
- The UUID matches `^[0-9a-f]{32}$`.
- All `PARAM` IDs are unique.
- Numeric tokens match the observed decimal form.
- The schema-required top-level blocks exist and remain balanced.

Use `EditPlan { sourceRevision, edits[{start, end, replacement, fieldId, expectedOriginal}] }`.

The planners own these fields:

- `PARAM` values
- `MODMATRIX` weights and node values
- Root `uuid`
- Root `tags`
- Root `description`

Metadata planners reject `"`, `&`, `<`, CR, and LF because Solstice has no observed escape form.
The core planner works for every parsed field.
The schema editability controls UI fields in later issues #4 and #6.
The byte editor does not use schema editability.

`apply(document, plan)` performs these steps in order:

1. Reject a stale revision.
2. Reject mismatched expected bytes.
3. Reject an overlap.
4. Splice from the highest offset.
5. Parse the result again.
6. Increase the revision.

Use this UUID behavior:

- The `newPresetUuid(RandomSource&)` function returns 32 lowercase hexadecimal characters.
- The default random source is `std::random_device`.
- Save preserves the UUID.
- Save As plans a root `uuid` replacement.
- New emits the canonical baseline with a new UUID.

`tools/schema/compile_baseline.py` creates the canonical baseline at build time:

1. Check the fixture SHA-256 against `sourceEvidence.sha256`.
2. Write generated C++ data to the build tree.
3. Write root defaults, ordered `PARAM` IDs, and default tokens.
4. Write the required opaque block text and layout facts.
5. Include CRLF, indentation, and the wrapped root `description` line in the layout facts.
6. Write a provenance manifest with the fixture hash and the emitted baseline hash.

The runtime never reads the fixture.
`emitCanonical(baseline, uuid)` writes the exact 2.0.11 text from the typed data.

Add these tests:

- A no-op parse and apply produces byte-identical output.
- One `PARAM` edit changes only the value span.
- The core rejects stale, overlap, and mismatch cases.
- The parser rejects an invalid version, UUID, duplicate ID, bad number, or missing block.
- A metadata planner rejects an unsupported character.
- The `emitCanonical(baseline, fixtureUuid)` output equals the fixture bytes.
- New output differs from the fixture only in the UUID span.
- Save As changes only the UUID.
- Each deterministic random valid `PARAM` mutation changes exactly one span.
- Schema field IDs equal fixture `PARAM` IDs in the same order.

## Slice C (#2): VST3 state probe and real-host tests

Put the JUCE audio code in `src/host`.
Put the console application in `tools/solstice-vst3-probe`.

`HostSession` performs these actions:

- Load the plugin path with `juce::VST3PluginFormat`.
- Prepare the plugin at 48 kHz and 512 samples.
- List the parameters.
- Call `getStateInformation`.
- Call `setStateInformation` while processing is suspended.
- Render a fixed MIDI sequence offline.

The probe CLI uses these flags:

- Use `--plugin <path>`.
- Use `--dump-params`.
- Use `--dump-state <out>`.
- Use `--load-preset <file>`.
- Use `--render <out.wav>`.

Use Binary Ninja on the ROLI binaries to discover the state contract.
Prove the contract through the public VST3 API:

- Read the state again.
- Render audio.
- Record the observed state contract, macro parameter IDs, and level parameter ID.
- Add the records to a new "VST3 state contract" section in `docs/specs/PRESET_FORMAT.md`.

The repository contains only the observed state layout and behavior in original words.
The repository never contains ROLI code, decompiled code, or proprietary data.

`PresetStateAdapter::build(presetBytes) -> PluginStateBlob` follows the observed contract.
The adapter receives bytes from a parsed `PresetDocument` after Slice B lands.

Add real-host tests with the CTest label `realhost`:

- Create two deterministic presets. Use the canonical baseline and a baseline with an audible `Preset Level` change.
- Create the presets from Slice B. If Slice B is not merged, create them from the fixture.
- Load both presets into the same instance.
- Read the state again.
- Render the same MIDI.
- Assert non-silent and distinct output.
- Return an explicit error for a missing or unsupported plugin.

If the preset bytes cannot produce the state contract, stop. Report the observed blob layout as evidence. Do not guess.

## Parallel plan and dependencies

```text
A foundation ──┬─> B preset core ───────┐
               ├─> C vst3 probe ─────────┴─> C final adapter wiring (after B)
               ├─> D win + setup core ──┐
               └─> E onboarding UI ─────┴─> F helper + app flow
```

Run each slice in its own worktree and branch from `main` after A merges.
End each slice with a local code review, then a pull request, then a rebase merge.

## Out of scope

- Equator2 UI sessions collect editable schema fields and controlled-mutation observations.
- These slices keep all fields `read-only` and do not invent ranges.
- Equator2 and Studio Player EXE load checks are manual acceptance steps in documentation.
- Only the VST3 path is automated.
