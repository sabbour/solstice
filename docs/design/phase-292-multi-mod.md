# Phase 292 design: Multi-mod

Issue: [#292](https://github.com/sabbour/solstice/issues/292). Spec: [Multi-mod](../specs/MODULATION_SOURCES.md#multi-mod). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

Two independent shapes can sweep a filter and change the sends of a held note. A second strike can start its own shape or join a free loop. A tempo change keeps the current position.

## Starting point

The [audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) identifies 95 first errors. The installed Hold the Note `2.0.9` has two triggered, tempo-synced loops. Lane 1 has 17 points and lane 2 has 12. Both have curved segments and repeated X positions. A 16-point route buffer loses part of the first shape.

Route 3 connects `Multi-mod 1:0` to itself with zero weight and two route points. Route 22 sends lane 2 to `Filter 1:0`. Routes 26, 28 and 29 send lane 1 to `Filter 1 Mixer Gain:0`, `:1` and `:2`. A single shared oscillator or an inherited base value cannot produce both movements.

## Compile the two lanes

The [worker](phase-290-keytracking.md#shared-route-compilation) reads `PresetDocument::multiModCurves()` by instance number. The top-level `MM_INSTANCE1` and `MM_INSTANCE2` contain the shapes. `multiModReferences()` supplies the `MULTI_MOD` UUID and modified flag. The [baseline](../../test-data/equator2-2.0.11/init-mpe.equatorpreset) uses the same UUID twice. A UUID identifies neither a clock nor a voice. Keep the references intact and use the embedded nodes.

`preset/Upgrade.cpp` adds triangle blocks for missing `2.0.6` shapes. Compare those defaults with an older save-back before activating such a lane. A missing required shape in a current document is an error. The worker copies [the ten lane fields](../specs/FIELD_VALUES.md#lfos-and-multi-mod) and checks the active mode, switches, polarity, level, frequency and marker ranges. A loop requires `0 ≤ start < end ≤ 1`.

Each lane has a separate bounded shape. The installed Factory Library and Soundpack scan found shapes up to 68 points. The runtime keeps 128 points in fixed storage and rejects excess points instead of truncating them.

The worker requires at least two finite points in `[0,1]` with nondecreasing X. A missing coefficient gives zero. A coefficient in `[-1,1]` bends the following segment. The [shared evaluator](https://github.com/sabbour/solstice/pull/307) takes the first Y at an exact X and leaves from the last Y. This avoids division by a zero-width interval.

As a source, `Multi-mod N:0` names the output. As a destination, index 0 names Frequency and index 1 names Level. Check each instance against [index evidence](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md). Validate a zero-weight connection but omit its dependency. A nonzero cycle needs a measured feedback rule. Block that live graph instead of traversing it recursively.

## Advance time once

`PresetProcessor` prepares the lane data and fixed playback state before the first callback. The [audio thread](phase-290-keytracking.md#shared-note-and-route-evaluation) processes note events before it reads the position. It evaluates inputs to Frequency and Level first. Hold the Note includes Macro and Press inputs to Frequency. A per-note rate belongs to a voice clock. A free clock cannot take a per-note rate without a measured selection rule.

Each triggered voice owns its phase, sustain and release state. A free loop has one phase per processor lane. Each route reads the same sample value before the clock advances.

For free rate the phase increment is `40 × v / sampleRate`. For a duration of `d` beats it is `tempoBpm / (60 × d × sampleRate)`. `PerformanceSnapshot` supplies tempo at block entry and defaults to 120 BPM. A nonpositive or nonfinite tempo uses the last valid tempo.

One-Shot stops at 1. Sustain stops at its marker until release. A loop plays its first pass from zero and preserves overshoot modulo the loop length. With Release on, Note-off starts the voice tail at Loop End. A free loop continues behind the tail.

A live rate or level edit preserves phase. A changed mode starts from its new initial state. Reset clears phases, tail flags and step indexes. The project stores the shape and settings, not the playhead.

Manual reads `Multi-mod N Position`, which sits [outside the baseline schema](../specs/FIELD_VALUES.md#parameters-outside-the-schema). Node Step Seq uses a per-stream node index and a per-voice held value. Controlled exports must establish the Manual default, step event and wrap, and the division table for Sync. Measure each division at two tempos. An unproven active mapping returns a named diagnostic instead of a guessed duration or position.

## Build order

```text
Shape and mode exports → Clocks and gates → Cutoff and mixer writes → Installed comparison
```

Branch `synth/multi-mod`. Generate two different shapes with 12 and 17 points. Test the capacity boundary, one excess point, equal and decreasing X, positive and negative bends, invalid loops and duplicate instances. Include the zero self-route and a nonzero cycle.

Use a triangle at 2 Hz and 48 kHz. The first peak occurs at frame 12,000 and the full pass takes 24,000 frames. Compare all five modes, both polarities, zero rate, zero level, release before Sustain and release inside a loop. A staggered chord distinguishes a shared phase from separate clocks. Split a block at a wrap and change tempo mid-cycle.

Use the [shared evidence](phase-290-keytracking.md#shared-evidence) for Hold the Note. Isolate each lane and then play both. Record cutoff, three send gains, peak and step times, and the release tail. A second case routes each lane to `Output Mixer Gain:2` beside the Amp Envelope. A fallback on incoming Frequency must remain visible in the result.

## Not in this phase

Shape library management and graph editing stay in the editor. The engine reads the embedded shape without a file lookup on the audio thread.

## Standalone Multi-mod file foundation (#720)

The [editor spec](../specs/EDITOR_UI.md#second-row) tracks load and save actions in [#720](https://github.com/sabbour/solstice/issues/720). The [static reference record](https://github.com/sabbour/solstice/issues/720#issuecomment-8174472682) identifies a standalone `.equatormultimod` file. It has a `MULTI_MOD_PRESET` root, `uuid` and `version` attributes, ten lane `PARAM` records, and a `CURVE_STATE` child. The Save As path copies `snapMode`, `drawMode`, and `gridSize` when present. The library load path passes the records and curve to separate routines for the destination lane. The [standalone format](../specs/PRESET_FORMAT.md#standalone-multi-mod-presets) owns the detailed contract.

`src/preset/MultiModPreset.cpp` parses the standalone format without JUCE or file access. The API returns owned source bytes, known attributes and ordered lane records. It keeps unknown XML bytes and returns no emitted value on invalid input. A separate decoder reads the ten settings from the two known layouts. The focused `solstice_tests_preset` cases use synthetic text.

The local Factory Library contains 12 standalone files at `2.0.7`, 17 at `2.0.9`, one at `2.0.10`, and one at `2.0.11`. Both lanes of the [init preset](../../test-data/equator2-2.0.11/init-mpe.equatorpreset) match the `2.0.10` file by UUID, ordered coordinates, coefficients, and all ten numeric values. Frequency is `0.4999999701976776` in all three records. The decoder keeps that value instead of rounding it to the schema default of `0.5`.

Across 1,835 factory instrument presets, two lanes with `modified="0"` match a standalone UUID. Both refer to `2.0.7` files. Lane 1 matches all ten settings but has 68 points instead of 66. Lane 2 matches the four coordinate pairs but differs in bend and Sustain Position. The comparison uses zero for absent coefficients. A UUID and a clear modified flag cannot replace the embedded lane data.

The [lane transfer](https://github.com/sabbour/solstice/issues/720#issuecomment-8252397403) confirmed all ten settings and the ordered curve. The shared editor captures the lane and document revision before it opens the file chooser. Save As gives the new file its own UUID. Load validates the whole file and applies one edit plan to the selected lane. This keeps the two editors in sync and prevents a failed load from changing part of a lane.
