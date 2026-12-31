# Phase 1059 design: Pattern routes

Issue: #1059. Specs: [Performance](../specs/PERFORMANCE.md#modulate-a-pattern), [Modulation sources](../specs/MODULATION_SOURCES.md#drive-a-pattern-from-the-input-keys) and [VST3 state](../specs/SOLSTICE_VST3.md#save-and-restore-a-project). Architecture: [Native performance](../ARCHITECTURE.md#native-performance).

## What this phase delivers

A player can hold a chord and change its rhythm with pressure or a repeating shape. Each layer keeps its own settings. One source can move several controls without a second clock or a second sound preset.

## Starting point

Desktop `LiveAudioEngine` and VST3 `SolsticeAudioProcessor` pass a `PerformanceSnapshot` through `PresetProcessorAdapter` to the same synth. In [RuntimePreset.cpp](../../src/synth/RuntimePreset.cpp), `PresetProcessor` sends the sample's input events to `MidiTransformer` before it calls `frame`. The transformer sends its output to `processMidi`. The processor then calls `modulationFrames` for the resulting voices and later calls `advanceModulation`.

Those voice values arrive too late for the hit test. A rest can leave no voice to read. A new hit can also restart a triggered shape before it reaches the accent. The rhythm needs the original input keys and the same source calculations before voice allocation.

## Evaluate the input once

The preset compiler currently prepares lanes on demand for sound connections. On the worker, use `compileLfoLane`, `compileMathLane`, `compileMultiModLane` and the Press curves to prepare available lanes even without an outgoing sound connection. Keep a validity mask separate from the sound graph. This lets a route edit select a lane without a preset reload or a dummy sound connection.

Reuse the compiled incoming connections and their dependency order. Include valid lanes without inputs as independent sources. Reject a dependency on a voice-only value for that pattern source and propagate the unavailable state to its consumers. A bad unused lane must not reject a playable sound. Use the accepted preset, even when a different requested preset cannot play.

Keep key choice in `MidiTransformer`. After the last input event for a sample, use the accepted keys, their strike serials and stored gestures to select the [stream input](../specs/MODULATION_SOURCES.md#drive-a-pattern-from-the-input-keys). Capture pressure before Hold releases a physical key. A final release and a new key at the same sample start a new pass in input order.

Keep fixed source state in `PresetProcessor`. Extract the lane calculations from `modulationFrames` and `advanceModulation` so voice and stream paths share the formulas. Read free playheads before their single advance, including lanes used only for patterns. Keep triggered playheads, MATH history and random state separate from voices per stream. Advance the active source dependencies once per sample, even between steps. This preserves Lag and Rate of Change. The three clocks read the same frame before they select notes.

Skip stream calculations without active routes. A newly active triggered lane starts at its first sample. Carry compatible state through `adoptFrom`. Clear stream history on the last key, including Hold, and clear all playback state on reset or a fresh sound. The audio thread uses fixed storage without locks, parsing or allocation.

## Set the interval before the hit test

In [MidiTransformer.cpp](../../src/synth/MidiTransformer.cpp), `frameImpl` starts the first step and `advance` starts later steps. Both paths first honor the previous deadlines. At a due start, resolve the four values from the base `ArpLayer` and the stream frame. Store the result in `clock.settings` before calculating the duration, ring and hit test. For DAW grid starts, keep the base alignment until that first due sample.

Use `performanceDivision` and `performanceRingLength` for the result. Keep the exact fractional deadline across interval changes. Restart the straight Swing grid on a division change, as for a manual Rate edit. A change to Gate, Hits or Offset alone must not restart the grid. Use the step counter for the ring and advance the note cursor only on a hit.

`beginBlockImpl` and `advance` both release notes for a zero base today. Restrict that shortcut to a manual mute without an active Hits route. Neither a route edit nor an unrelated settings change can cut a gate. Keep the clock active through zero effective Hits and sample again on the next step. A base of zero must also allow the first hit.

[Chord Repeat](phase-1057-chord-repeat.md) owns `hit(stream, layer, emit)`, note choice, strike identity and release of every owner. Call it once after the hit test. Keep one gate deadline for the group. At a 100% gate, release the old group before the new strike. Stop, key removal and reset use the same cleanup as an unmodulated chord.

## Keep routes with the performance

Add four fixed slots per layer to `PerformanceConfig`, separate from the base `ArpLayer` values. Include them in validation, equality and both conversions in `editor/PerformanceSettings.cpp`. The existing `PerformanceConfigBuffer` carries edits at block boundaries. Desktop `LiveAudio` keeps the instance settings across engine changes. VST3 also saves them in the project.

In `PluginState.cpp`, append 12 three-byte slots after the version 8 fields in layer order, then Rate, Gate, Hits and Offset. Store a source ID, signed integer amount and bypass byte. ID 0 means empty. IDs 1–4 select MATH, 5–9 LFO, 10–11 Multi-mod and 12–15 Press in lane order. Keep the 91-byte and 92-byte performance records intact. Validate the exact version length, IDs, amounts and flags before publication. Preserve the requested and accepted sound bytes and their existing fallback behavior.

Use `PerformancePanel` actions through `EditorController` for edits. Extend `PerformanceActivityBuffer` with one packed step and effective settings word per layer. Read the values from the same clock as the step, even at zero Hits. Carry them through `PerformancePlayback` to the ring and control readouts. The display must never send these values back as an edit. Keep the existing note mask for the whole chord.

## Build order

```text
A  Route settings and project state ──> B  Source frames and step timing ──> C  Editing and playback proof
```

### Slice A: Save the routes

Branch `feature/1059-route-state`. Round-trip all layers through the editor conversions and `PluginStateTests`. Cover bypass, removal, invalid records and versions 1 through 8. Compare both opaque preset payloads byte for byte, including unknown data.

### Slice B: Play the routes

Branch `feature/1059-route-clock`. Use `PerformanceTests` and `PerformanceCombinedTests` for all four source families and destinations. Include a lane without a sound destination, Press into MATH, a free clock through silence and a triggered loop through rests. Compare reversed key order, Hold, separate streams, independent layers, same-sample pressure, both Rate lists, Swing and fractional deadlines. Check zero-to-positive Hits, edits during full gates and reset with every chord note active.

The [held-key case](../specs/PERFORMANCE.md#acceptance) routes one two-beat Multi-mod loop to Rate (+1) and Gate (+25 percentage points). Six quarter-beat steps consume 1.5 beats. At phase 0.75 the same source value selects Rate 8 and Gate 75%. At 48 kHz and 120 BPM, the seventh gate lasts 9,000 of the 12,000 samples. Check its release at sample 45,000 and the next start at 48,000. Compare two cycles at block sizes 1, 127, 512 and 1,024, including the adapter split.

### Slice C: Edit and hear the result

Branch `feature/1059-route-controls`. Exercise creation, changes, bypass, removal and unavailable sources in `PerformancePanelTests` and the shared editor. Compare desktop and VST3 event traces, audible releases and ring values with the editor open and closed. Reload the saved project and repeat the phrase. Include the matching visual contract and Changeset with the controls.

## Not in this phase

Sound connections keep their preset endpoints. Pattern routes use the existing source editors and add no DAW parameters. #1057 supplies the chord order and shape.
