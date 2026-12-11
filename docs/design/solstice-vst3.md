# Solstice VST3 design

Issue: [#237](https://github.com/sabbour/solstice/issues/237). Spec: [SOLSTICE_VST3.md](../specs/SOLSTICE_VST3.md). Architecture: [ARCHITECTURE.md](../ARCHITECTURE.md#audio-engines). Visual contract: [mock gallery](../../.impeccable/mocks/README.md).

## What this phase delivers

The user can add Solstice as a VST3 instrument in a DAW and play the same preset through the same original processor as the desktop application. The plug-in restores exact preset bytes and performance controls with project state. It uses local Soundpack assets by ID and keeps the last accepted sound while it prepares a new preset.

The ROLI Studio Player VST3 remains available in the desktop application as the compatibility engine. This phase does not replace that path. The complete source path for the original processor must reach its sound and preset acceptance gates before the plug-in target becomes a release artifact.

## Starting point

`src/synth` owns `RuntimePreset`, source processors, asset decoding, filter processing, and fixed-block render tests. The desktop application still uses the ROLI VST3 path through `HostService`, `HostSession`, and `LiveAudio`. The preset parser keeps exact bytes and exposes typed values without JUCE types.

The planned native processor also needs production asset ownership, effect processing, modulation, MPE state, and a prepared-state handoff. The plug-in design starts from those contracts instead of adding a second DSP implementation.

## Keep one processor

The desktop app and plug-in must compile and process one `PresetProcessor` contract. A processor wrapper in `src/plugin` can translate host events and state, but it cannot duplicate source, route, effect, modulation, or MPE behavior. This rule prevents the two products from drifting after a parameter fix.

The common boundary is:

```text
compile(presetBytes, assetResolver) -> PreparedPreset
publish(requested, ready) -> processor swap at block entry
processBlock(audio, midi, performance, optionalHostTime, frames) -> bounded chunks
reset(resetGeneration)
state() -> requested bytes + accepted bytes + performance + MPE
feedback() -> bounded source and destination values
```

`PreparedPreset` owns the copied runtime values, processor state, and the asset pin that keeps decoded data alive. The control or worker thread prepares it. The audio thread sees a complete, immutable candidate. It adopts the candidate at block entry and acknowledges the swap without allocation, locking, parsing, or destruction.

## Compile state without blocking audio

`setStateInformation` receives untrusted versioned bytes from a DAW. The plug-in first checks the state header, size, preset version, and supported fields. A frame-complete, unsupported-version payload is kept verbatim in the requested field. The editor reports the version and waits for an explicit replacement. A valid first restore compiles on the non-audio restore or prepare path before the first block. A valid live restore starts one bounded worker compile. The previous processor stays active.

`getStateInformation` writes the latest requested preset bytes, the exact accepted preset bytes, and current performance values. A pending preset with missing assets keeps the project choice. The accepted bytes let the next restore recover the sound that the user heard. If the plug-in receives a framed state version it cannot read, `getStateInformation` returns the opaque input blob unchanged until an explicit replacement load. The editor reports corrupt and unsupported state because the DAW API cannot return that error from `setStateInformation`. The accepted runtime revision stays separate from the requested state revision.

The worker can hold at most one stale candidate. A new request cancels the older request revision. The requested and saved fallback bytes stay unchanged until a candidate is accepted. The control thread retires replaced processors only after the audio thread acknowledges the swap. Shutdown stops audio callbacks before it releases assets or processors. Every `AudioProcessor::reset()` clears held voices, event queues, modulation state, and effect tails with the shared reset generation.

## Resolve assets from the same catalog

`src/synth/AssetCatalog` owns scans of the Public Documents factory and Soundpack roots. It indexes exact Wavetable IDs and instrument UUIDs and decodes each active asset once per candidate. The desktop application and plug-in use this module instead of app-owned scan logic.

The catalog returns an owned asset pin with decoded audio and region maps. Asset reachability includes each live modulation route that can make a source audible. A missing reference with no reachable audio path stays in the exact preset bytes and does not block a candidate. A missing reference with any static or modulated path blocks the candidate and gives the slot and ID without exposing an absolute path in state or diagnostics.

The resolver must reject reparse escapes, oversized files, unsupported formats, duplicate ambiguity, and decoded ID mismatches. A retry or Soundpack catalog change rebuilds the index off-thread.

## Translate MIDI once

The plug-in wrapper converts JUCE MIDI to the synth module's value type. The type keeps event type, sample offset, channel, note, velocity, pitch-bend value, CC value, pressure, and reset generation. It does not carry JUCE types into `preset`.

`PresetProcessor` applies MPE and note state inside one voice pool. The wrapper only records event order and block offsets. `processBlock` splits a host block into bounded chunks that the engine owns, then rebases every event offset for its chunk. It can process a 64-frame block directly and a 2,048-frame block across four 512-frame chunks without advancing state for missing frames. This gives the desktop and plug-in paths the same event behavior and lets fixed-MIDI tests call the same processor directly.

## Own plug-in parameters

The wrapper exposes six stable normalized parameters:

| Parameter | Stable ID | State field | Runtime value |
| --- | --- | --- | --- |
| Macro 1 | `solstice.performance.macro1` | `macro1` | 0 to 1 |
| Macro 2 | `solstice.performance.macro2` | `macro2` | 0 to 1 |
| Macro 3 | `solstice.performance.macro3` | `macro3` | 0 to 1 |
| X | `solstice.performance.x` | `x` | 0 to 1 |
| Y | `solstice.performance.y` | `y` | 0 to 1 |
| Master | `solstice.performance.master` | `master` | 0 to 1 |

The wrapper copies each value into the shared performance snapshot. The audio thread reads the latest snapshot at block entry. The state codec stores raw normalized values with a version, so DAW automation identity stays stable when a display label changes.

The processor receives optional host tempo and transport position on every block. It uses valid host timing for sync choices in LFO, delay, and other timed modules. When the host omits timing, the internal clock keeps the last valid tempo and advances its phase from the host sample rate. A new session starts at 120 BPM and phase zero. `getTailLengthSeconds` reports the conservative maximum tail of the active accepted effect states, so a host can finish reverb and delay during an offline bounce.

The plug-in uses manufacturer code `SoLs` and plug-in code `Svs3`. The state header, performance IDs, processor name, channel layout, and MPE version stay part of the compatibility test.

## Build and package one VST3

Add `src/plugin` with `SolsticeAudioProcessor`, the state codec, an asset candidate service, and a small editor. `CMakeLists.txt` adds a `juce_add_plugin` VST3 target for x64 Windows. It links the shared `solstice_synth` library and `solstice_preset`. It does not link `solstice_app`, `solstice_host`, `solstice_setup`, or `solstice_soundpacks`. The target sets `JUCE_VST3_CAN_REPLACE_VST2=0`.

The editor follows `AppShell` page rules and token usage because it is a UI surface. Its creation and layout go to a Claude Opus 5.5 agent. It uses a preset name, Open button, retry action, and status text. The first UI slice can exist only after the processor and state path pass their native tests.

Release packaging stages the complete `.vst3` bundle, checks the x64 binary, and signs the inner binary when signing is active. The package test builds an installer and ZIP for release checks. Public release inclusion stays off until Slice E proves compatibility. Then the workflow publishes the intact bundle in the ZIP, the installer, and their checksums. The existing desktop installer stays unelevated. A separate explicit all-users task starts elevation and installs the same bundle to the system VST3 folder. `START-HERE.txt` in the release ZIP tells the user to copy the intact `Solstice.vst3` bundle to the 64-bit `%CommonProgramFiles%\VST3` folder. The release notes and notices give the JUCE/AGPLv3 binary terms and the matching source location. The package contains no ROLI payload.

## Build order

```text
A processor + assets -> B engine swap -> C VST3 target + state
                                                |
                                                v
                         D editor + test packages
                                                |
                                                v
                         E differential acceptance -> public release
```

### Slice A: processor and asset contract

Branch `synth/asset-resolver`, followed by the source, filter, modulation, and effect slices under [Full synthesis](full-synthesis.md). Each native slice gives the processor one more tested sound rule.

Tests:

- A missing active asset blocks a candidate and names its slot.
- A fixed processor render returns exact samples on repeat at the same rate and block size.
- The full callback allocates no memory.

### Slice B: safe engine handoff

Branch `host/engine-selection`. Add the shared candidate publication, retirement, device generation, MIDI replay, and desktop engine choice. Keep the ROLI VST3 adapter as an independent candidate.

Tests:

- A failed or stale candidate leaves held notes and accepted audio active.
- Engine switches keep one device and preserve the current MPE layout.
- Rapid edits and shutdown do not destroy state on the audio thread.

### Slice C: Solstice VST3 target

Branch `plugin/solstice-vst3`. Add the JUCE processor wrapper, state codec, parameters, local asset compile, and shared processor handoff. Add a plugin-host smoke executable before the product editor.

Tests:

- A host test scans the bundle, prepares it at several rates and block sizes, and renders fixed MIDI.
- State round trips preserve exact preset bytes and performance values.
- Corrupt state and missing assets preserve the previous accepted state.
- A new instance restores and renders the first event before the worker has any startup delay.
- A 64-frame block and a 2,048-frame block keep the same sample offset and processor state as the equivalent 128-frame render.
- A separately built bundle from the same source retains the manufacturer code, plug-in code, and parameter IDs.

### Slice D: plug-in editor and source distribution

Branch `plugin/editor-package`. Add the minimal product editor, help, preset import, asset status, snapshots, installer entry, signing allowlist, ZIP, notices, and source-build instructions.

Tests:

- The editor meets its layout and accessibility contract.
- Packaging lists every binary and source artifact.
- A clean machine can install, scan, save, reopen, and play the bundle through both the manual ZIP path and the elevated system path.

### Slice E: differential acceptance

Branch `host/synthesis-acceptance`. Run the same fixed-MIDI contexts through the desktop processor, Solstice VST3, Equator2, and ROLI Studio Player VST3. Record repeat-run noise, then set feature tolerances from that noise.

Tests:

- One case passes for each source, each shared filter, each effect family, each route family, and each MPE dimension.
- Desktop and VST3 native renders match exactly.
- Missing and unsupported cases block explicitly instead of producing silent or partial audio.

## Not in this phase

The plug-in does not implement host automation for every synth field, project-level preset browsing, sample editing, time stretching, or user VST3 plug-ins. The desktop and plug-in do not claim sample-for-sample identity with Equator2. Compatibility proof uses the documented scalar and shape metrics.
