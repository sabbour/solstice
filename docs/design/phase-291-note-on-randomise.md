# Phase 291 design: Note On Randomise

Issue: [#291](https://github.com/sabbour/solstice/issues/291). Spec: [Note On Randomise](../specs/MODULATION_SOURCES.md#note-on-randomise). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

Successive notes can have different fine pitch and timbre. The same performance repeats after reset. A long note keeps its variation while the player strikes other keys.

## Starting point

The [audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) identifies 172 first errors. Trombone Ensemble Brass route 32 sends `Note On Randomise 1:0` to `Source 3:2`. Triple Suns MPE route 6 sends `Note On Randomise 4:0` to `Source 1:2`. Both control Fine. An [inherited fallback](https://github.com/sabbour/solstice/pull/285) leaves Fine fixed.

The installed Triple Suns also uses lane 4 for `Source 5:4`. A draw inside each route or each `SourceProcessor` breaks the link between pitch and position. Noise and Granular consume random values during playback. Reuse of those generators ties pitch to the number of samples or grains.

## Give one strike four draws

The [shared compiler](phase-290-keytracking.md#shared-route-compilation) maps the exact `Note On Randomise N:0` IDs for N from 1 to 4. It copies `Randomise N` as a polarity, not an amount. The worker rejects other indexes and invalid active polarity values. The [field table](../specs/FIELD_VALUES.md#macros-math-and-random) defines the opposite polarity codes from Multi-mod.

The [note dispatch](phase-290-keytracking.md#shared-note-and-route-evaluation) owns a fixed generator per stream and lane in `PresetProcessor`. Use a fixed nonzero seed derived from the stream and lane indexes. A 32-bit unsigned xorshift with shifts left 13, right 17 and left 5 advances once per accepted strike. Each step XORs the shifted word into the current word. The upper 24 bits divided by `2^24` give an exactly representable draw. Fix the seed table and first draws in the regression.

Advance all four lanes together, even without a route. This keeps a later live connection independent of earlier route edits. Each voice stores the four raw draws, so a polarity edit can remap a held value without another draw. At a settings swap the audio thread copies the four stream words and the held draws. Reset restores the seeds. None of this state belongs in a preset or DAW project.

## Apply Fine and Position

The route curve operates on the [source value](../specs/MODULATION_SOURCES.md#apply-a-connection) before the signed weight. The voice adds the result to Fine in `[-1,1]` before the [cents conversion](../specs/FIELD_VALUES.md#sources). It uses `99 × v³` cents for the limited value `v`. The compiler must retain raw Fine so the voice replaces the base cents contribution instead of adding it twice. The voice limits the sum for Position to `[0,1]` before the wavetable lookup. Neither operation changes the sample region or a sibling voice.

## Build order

```text
Strike sequence → Fine and Position routes → Installed and reference renders
```

Branch `synth/note-on-randomise`. Start with fixed seed vectors for every lane. Compare one route with two routes, reversed route order, an extra source and different block splits. Retrigger one key while another channel holds the same pitch. Check release, channel stops, voice theft, zero velocity, reset and settings transfer. A second processor must not advance the first sequence.

Use the [shared evidence](phase-290-keytracking.md#shared-evidence) for both installed Trombone variants and Triple Suns MPE. Include positive and negative Fine weights, Position, both polarities and the `Output Mixer Gain:2` comparison case. Record pitch in cents, movement across strikes and variation within a held note. Compare repeated Solstice renders exactly. Compare Equator2 ranges and distributions across distinct renders, not the order of its random draws. Repeated fingerprints do not count as independent trials.

## Not in this phase

This generator supplies note modulation. It never replaces the Noise, Granular or effect generators. A separate parser failure in Triple Suns Standard stays visible in the audit.
