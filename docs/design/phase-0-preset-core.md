# Phase 0 design: build foundation and exact preset core

Issue: #2. Product behavior: [PRESET_EDITING.md](../specs/PRESET_EDITING.md). Format: [PRESET_FORMAT.md](../specs/PRESET_FORMAT.md). Host behavior: [VST3_HOST.md](../specs/VST3_HOST.md).

## What this phase delivers

Solstice can read a format 2.0.11 preset, change a supported value, and preserve all other bytes. It can also make a new preset from the canonical baseline. A console probe loads presets into the patched ROLI Studio Player VST3 and renders a fixed MIDI sequence. This work gave the editor a preset core and showed that the plugin can play its output.

## Starting point

The repository had no build system and no `src/`. The preset schema, `preset-schema/2.0.11.document.json`, already listed 458 fields. It marked them all `read-only` because it had no ranges or host evidence. The build had to support work on the preset core, the plugin probe, and onboarding at the same time.

## Building for the plugin

The development machine was ARM64, but `ROLI Studio Player.vst3` shipped its Windows binary under `Contents\x86_64-win`. Solstice and its tools build as x64. On ARM64, x64 emulation lets the host load the plugin in the same process.

The build uses CMake 3.22+, Ninja, MSVC x64, and C++17. `CMakePresets.json` defines configure, build, and test presets for `x64-debug` and `x64-release`. FetchContent pins JUCE 8.0.x to `8.0.10` and doctest to `2.4.11`.

The design put the toolset setup in a PowerShell or `.cmd` entry point. Slice A used `tools/dev.ps1`. It selects `vcvarsarm64_amd64` on ARM64 and `vcvars64` on x64. It runs bundled CMake or CTest in the same shell so those tools receive the toolset environment.

Each module has its own `CMakeLists.txt` so parallel branches can change their targets without editing a shared file. The targets put the dependency boundary into the build:

| Target | Build contract |
| --- | --- |
| `solstice_preset` | Static library. It uses only the C++ standard library. A JUCE include fails to compile because the target has no JUCE include directories. |
| `solstice_win` | Static library that uses Win32. |
| `solstice_setup` | Static library that links `solstice_win`. |
| `solstice_host` | Static library that links JUCE audio modules and `solstice_win`. |
| `solstice_ui` | Static library that links JUCE GUI modules. |
| `Solstice` | JUCE GUI application in `src/app`. It links all modules. |

## Reading and editing preset bytes

An imported preset must keep details that a standard XML writer cannot preserve. Tag names such as `MacroDescription:0` also prevent a standard XML round trip. The pure C++ core in `src/preset` uses a tolerant lexer over byte offsets instead of a DOM. It recognizes XML declarations, tag names with colons and digits, and double-quoted attribute values. A nesting stack tracks balanced blocks. Unknown blocks stay as spans into the source.

`parse(bytes) -> ParseResult` returns an immutable `PresetDocument` that shares the original bytes. The document holds a revision and diagnostics with byte offsets. It stores root attribute value spans, `PARAM` ID and value spans, and the sequence of top-level blocks and their spans. For each `MODMATRIX` connection, it stores `source`, `dest`, and `weight` spans. Each node in the connection has `x`, `y`, and `coef` spans.

The parser validates the structure before an edit. Edits require preset format `2.0.11` and a UUID that matches `^[0-9a-f]{32}$`. `PARAM` IDs must be unique and numeric tokens must match the observed decimal form. The top-level blocks required by the schema must exist and stay balanced.

An edit identifies the bytes it owns instead of reserializing the document. The revision and expected bytes tie a plan to the document it came from:

```text
EditPlan { sourceRevision, edits[{start, end, replacement, fieldId, expectedOriginal}] }
```

The planners own `PARAM` values, `MODMATRIX` weights and node values, and root `uuid`, `tags`, and `description`. The metadata planners reject `"`, `&`, `<`, CR, and LF because the format has no observed escape form for these characters. For the fields it owns, the core plans edits for every parsed value. Issues #4 and #6 govern how the UI uses schema editability. The byte editor does not use it.

`apply(document, plan)` rejects a stale revision, mismatched expected bytes, and overlapping edits before it changes any bytes. It then splices from the highest offset so earlier offsets stay valid. It parses the result once and increases the revision. With an empty plan, the bytes stay the same.

## Making a new preset

An import has original bytes to preserve. New needs a complete document with the right blocks and layout. At build time, `tools/schema/compile_baseline.py` compares the fixture SHA-256 with `sourceEvidence.sha256`. It then writes C++ data to the build tree. A provenance manifest records the fixture hash and the emitted baseline hash.

The generated data includes root defaults, ordered `PARAM` IDs and default tokens, and required opaque block text. It also records CRLF, indentation, and the wrapped root `description` line. `emitCanonical(baseline, uuid)` uses the typed data to write exact preset format 2.0.11 text. The runtime gets the baseline from the build and never reads the fixture.

`newPresetUuid(RandomSource&)` returns 32 lowercase hexadecimal characters and uses `std::random_device` by default. New emits the canonical baseline with a new UUID. Save As plans a replacement of the root `uuid`, while normal Save preserves it.

## Giving the plugin a preset it can play

The parser and emitter can show that the bytes match the format. To show that the plugin accepts those bytes as a preset, the host must read the state back and render MIDI. Phase 0 used the public VST3 API for both. The repository describes the observed state layout and behavior in its own words. ROLI code and proprietary data stay outside the repository.

`src/host` holds the JUCE audio code that the probe and later app builds share. `HostSession` loads the plugin path with `juce::VST3PluginFormat` and prepares the plugin at 48 kHz with 512-sample blocks. It lists parameters, calls `getStateInformation`, and calls `setStateInformation` with processing suspended. It can also render a fixed MIDI sequence offline.

[`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md#vst3-state-contract) records why a raw preset is not enough. `PresetStateAdapter::build(presetDocument, currentState) -> PluginStateBlob` puts the preset in the `Equator2` graph node of the current plugin state. If preset bytes cannot produce a state that follows this contract, the probe work stops at the observed blob layout. The layout is the evidence for the next change.

The console application in `tools/solstice-vst3-probe` exposes the host operations through these flags:

| Flag | Operation |
| --- | --- |
| `--plugin <path>` | Load the plugin at the given path. |
| `--dump-params` | List plugin parameters. |
| `--dump-state <out>` | Write the state readback. |
| `--load-preset <file>` | Load a preset through the adapter. |
| `--render <out.wav>` | Render the fixed MIDI sequence to a WAV file. |
| `--note <on:off:note:channel:velocity>` | Replace the fixed MIDI sequence of the current step with this note. Repeat the flag for overlapping notes. |
| `--tempo <bpm>` | Give the render a stopped host play head at this tempo. |

## Build order

Slice A provided the build for #2 and #3. Once A merged, the preset core, the probe, the Windows setup core, and the onboarding UI were independent work. The final adapter wiring needed the preset core. The helper and app flow needed both parts of onboarding. Each slice used its own worktree and branch from `main`, with a local review, a pull request, and a rebase merge.

```text
A foundation ──┬─> B preset core ───────┐
               ├─> C VST3 probe ────────┴─> C final adapter wiring
               ├─> D win + setup core ──┐
               └─> E onboarding UI ─────┴─> F helper + app flow
```

### Slice A: build foundation (blocks everything)

Slice A added the presets, toolset entry points, and module targets. README and `CONTRIBUTING.md` record the exact build and test commands.

The slice put one doctest executable per module in `tests/<module>` and registered each with CTest. The test registration gives real-host tests the `realhost` label. `SOLSTICE_REAL_HOST=1` enables those tests. By default, CTest skips them.

### Slice B (#2): preset document, span editor, UUIDs, canonical generator

Slice B added the parser, edit plans, span writer, UUID operations, and baseline compiler. The tests cover the three paths through the core:

| Path | Tests |
| --- | --- |
| Parse | Reject an invalid version, invalid UUID, duplicate ID, bad number, or missing block. Match schema field IDs to fixture `PARAM` IDs in the same order. |
| Edit and apply | Preserve bytes on a no-op parse and apply. Change one value span for one `PARAM` edit and for each deterministic random valid `PARAM` mutation. Reject stale, overlapping, and mismatched plans and unsupported metadata characters. |
| Emit and save | Match fixture bytes with `emitCanonical(baseline, fixtureUuid)`. Change only the UUID span for New and only the UUID for Save As. |

### Slice C (#2): VST3 state probe and real-host tests

Slice C added `HostSession`, the probe, and `PresetStateAdapter`. The test design called for two deterministic presets from Slice B: the canonical baseline and a copy with an audible `Preset Level` change. The design also gave the probe a baseline before Slice B merged: the original fixture.

The `realhost` reload test uses the fixture as A and an edited copy with `Preset Level` of `0.2` as B. It loads A, B, and A again into one instance. It reads back the state and renders the same MIDI after each load. The renders are non-silent, B is quieter than A, and the last render matches the level of A within the test tolerance. The load path reports a missing plugin or a bundle with no VST3 instrument. Phase 3 adds the ROLI Studio Player identity check.

## Not in this phase

All schema fields stayed `read-only`. Equator2 UI sessions supply the ranges, editable field evidence, and controlled-mutation observations for later work. Automated compatibility tests cover the VST3 path. Load checks in Equator2 and the Studio Player EXE remain manual acceptance steps in the documentation.
