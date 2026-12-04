# Phase 0 design: build foundation and exact preset core

Issue: #2. Product behavior: [`SPEC.md` Phase 0](../specs/SPEC.md#phase-0-exact-format-and-host-feasibility). Format: [`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md).

## Facts that drive the design

- The repository has no build system and no `src/` yet.
- `preset-schema/2.0.11.document.json` lists 458 fields. All are `read-only`. No field has a range or host evidence.
- `ROLI Studio Player.vst3` ships only `Contents\x86_64-win`. The dev machine is ARM64. Solstice and its tools build as **x64** so they can load the plugin (x64 emulation on ARM64).

## Slice A: build foundation (blocks everything)

- CMake 3.22+, Ninja, MSVC x64, C++17. `CMakePresets.json` with `x64-debug` and `x64-release` configure/build/test presets. `tools/dev.ps1` (or `.cmd`) loads the x64 toolset (`vcvarsarm64_amd64` on ARM64, `vcvars64` on x64) and runs the bundled CMake/CTest in the same process.
- FetchContent pinned to exact tags: JUCE 8.0.x (one exact tag), doctest 2.4.11.
- One `CMakeLists.txt` per module so parallel branches touch only their module:
  - `solstice_preset` static, standard library only (no JUCE include dirs, so a JUCE include fails to compile).
  - `solstice_win` static, Win32 only.
  - `solstice_setup` static, links `solstice_win`.
  - `solstice_host` static, links JUCE audio modules and `solstice_win`.
  - `solstice_ui` static, links JUCE GUI modules.
  - `Solstice` JUCE GUI app in `src/app`, links all.
- Tests: one doctest executable per module under `tests/<module>`, registered with CTest. Real-host tests carry CTest label `realhost` and skip unless `SOLSTICE_REAL_HOST=1`.
- README and CONTRIBUTING get the exact build and test commands.

## Slice B (#2): preset document, span editor, UUIDs, canonical generator

Pure C++ in `src/preset`.

- `parse(bytes) -> ParseResult` returns an immutable `PresetDocument`: shared original bytes, revision, root attributes with value spans, `PARAM` records (id, value span), top-level block sequence with spans, `MODMATRIX` connections (source, dest, weight span, nodes with x/y/coef spans), diagnostics with byte offsets.
- Tolerant lexer over byte offsets: XML declaration, tags with names that can contain `:` and digits (`MacroDescription:0`), double-quoted attribute values, nesting stack for blocks, unknown blocks kept as spans. No DOM and no reserialization.
- Validation: version must be `2.0.11` for editing, UUID `^[0-9a-f]{32}$`, unique `PARAM` ids, numeric tokens match the observed decimal form, required top-level blocks from the schema are present and balanced.
- `EditPlan { sourceRevision, edits[{start, end, replacement, fieldId, expectedOriginal}] }`. Planners: `PARAM` value, `MODMATRIX` weight/node value, root `uuid`, `tags`, `description`. Metadata planners reject `"`, `&`, `<`, CR, and LF (escaping is not observed yet). The core planner works for any parsed field. Schema editability gates UI controls later (#4/#6), not the byte editor.
- `apply(document, plan)` rejects stale revision, mismatched expected bytes, and overlap. It splices from the highest offset, reparses once, and increments the revision.
- UUID: `newPresetUuid(RandomSource&)` yields 32 lowercase hex. Default source is `std::random_device`. Operations: Save keeps the UUID; Save As plans a root `uuid` replacement; New emits the baseline with a new UUID.
- Canonical baseline: `tools/schema/compile_baseline.py` runs at build time. It checks the fixture SHA-256 against `sourceEvidence.sha256`, then writes generated C++ data into the build tree: root defaults, ordered `PARAM` ids and default tokens, required opaque block text, and layout facts (CRLF, indentation, the wrapped root `description` line). It also writes a provenance manifest with the fixture hash and the emitted baseline hash. The runtime never reads the fixture.
- `emitCanonical(baseline, uuid)` writes the exact 2.0.11 text from that typed data.
- Tests: no-op parse/apply is byte-identical; one `PARAM` edit changes only its value span; stale/overlap/mismatch rejections; invalid version, UUID, duplicate id, bad number, missing block; metadata character rejection; `emitCanonical(baseline, fixtureUuid)` equals the fixture bytes; New output differs from the fixture only in the UUID span; Save As changes only the UUID; deterministic randomized valid `PARAM` mutations each change exactly one span; schema field ids equal the fixture `PARAM` ids in order.

## Slice C (#2): VST3 state probe and real-host tests

`src/host` (JUCE audio) plus `tools/solstice-vst3-probe` console app.

- `HostSession`: load plugin from a path with `juce::VST3PluginFormat`, prepare at 48 kHz / 512 samples, list parameters, `getStateInformation`, `setStateInformation` with processing suspended, offline render of a fixed MIDI sequence.
- Probe CLI: `--plugin <path>`, `--dump-params`, `--dump-state <out>`, `--load-preset <file>`, `--render <out.wav>`.
- Black-box discovery only: observe state blobs and parameter lists through the public VST3/JUCE API. No disassembly of ROLI code for the preset path. Record the observed state contract, macro parameter IDs, and level parameter ID in `docs/specs/PRESET_FORMAT.md` (new "VST3 state contract" section).
- `PresetStateAdapter::build(presetBytes) -> PluginStateBlob` follows the observed contract. It takes bytes from a parsed `PresetDocument` once Slice B lands.
- Real-host tests (label `realhost`): two deterministic presets (baseline and baseline with `Preset Level` changed so the difference is audible, both made in the test from Slice B or from the fixture if B is not merged yet), load both into the same instance, read state back, render the same MIDI, and assert non-silent and distinct output. Explicit error for missing or unsupported plugin.
- If the state contract cannot be built from preset bytes, stop and report the observed blob layout as evidence. Do not guess.

## Parallel plan and dependencies

```text
A foundation ──┬─> B preset core ───────┐
               ├─> C vst3 probe ─────────┴─> C final adapter wiring (after B)
               ├─> D win + setup core ──┐
               └─> E onboarding UI ─────┴─> F helper + app flow
```

Each slice runs in its own worktree and branch from `main` after A merges. Each slice ends with a local code review, then a PR, then a rebase merge.

## Out of scope

- Editable schema fields and controlled-mutation observations need Equator2 UI sessions. These slices keep all fields `read-only` and do not invent ranges.
- Equator2 and Studio Player EXE load checks are manual acceptance steps recorded in docs. Only the VST3 path is automated.
