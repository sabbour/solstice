# Phase 7 design: differential parity

Issue: [#237](https://github.com/sabbour/solstice/issues/237).
Spec: [Solstice synth engine](../specs/SYNTH_ENGINE.md).
Format: [Preset format](../specs/PRESET_FORMAT.md).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

Solstice will have a repeatable comparison with Equator2 for the complete preset campaign. The comparison will show which values, structures, and playing gestures match within measured tolerance. A failing case will name the setting, the sound path, and the metric so a developer can isolate the difference.

## Starting point

`tests/host/DifferentialProof.cpp` on `synth/issue-237-differential` at `3f944b7` runs one generated preset by fixed MIDI. It compares the installed Equator2 VST3 with a fresh Solstice `PresetProcessor` through `PresetProcessorAdapter`. `DifferentialMetrics.h` measures both render pairs, and `DifferentialMetricTests.cpp` tests the comparison without the reference plug-in. The local runner builds as `solstice_tests_host_differential`. The separate Studio Player host proof still checks that compatibility path.

One mismatch in `test-data/equator2-2.0.11/evidence/equator2-differential-pink-release-strike.json` shows why the campaign needs a ledger. The Dry Pink Noise and Strike case gives output RMS of `0.040380893922913` for Equator2 and `0.041134949557517` for Solstice. Both repeat noises are zero for that metric. The difference is `0.000754055634604` against a tolerance of `0.000030517578125`. Solstice repeats exactly, but this metric fails.

## Compare the same case four times

A case `c` freezes the preset SHA-256, reference VST3 SHA-256, and SHA-256 of each resolved asset. It also freezes the ordered MIDI event bytes and absolute frames, sample rate, block size, channel count, render length, and measurement windows. The same case manifest applies to all four renders. The VST3 hash pins the reference for the case. The Solstice build ID pins the native processor for both of its runs. The first campaign profile uses stereo at 48,000 Hz and 512 frames per processing block.

Each repeat starts with a fresh engine instance and the same startup, transport, tempo, and MIDI configuration. The manifest records the pre-roll in frames. MIDI offsets start at render frame zero after the pre-roll. The reference adapter reads back the preset UUID and the relevant values and structures before it sends MIDI. The native adapter checks the compiled values and paths for that case.

A missing asset, rejected state, changed hash, or wrong render length gives an incomplete case, not a metric result. This prevents a stale preset or substituted asset from counting as a match.

### Measure the sound

`F_m` measures one scalar per render for each metric `m`. The harness measures in full-scale sample units. For a stereo frame `i`, `M_i = (L_i + R_i) / 2` and `D_i = (L_i - R_i) / 2`. The table defines the metrics over the `N` frames of the render. Each component of a shape has its own `F_m`.

| Metric | Feature `F_m` |
| --- | --- |
| Output RMS | `sqrt(sum(M_i^2 + D_i^2) / N)` |
| Peak | Maximum of `abs(L_i)` and `abs(R_i)` over all frames |
| Mid RMS and side RMS | `sqrt(sum(M_i^2) / N)` and `sqrt(sum(D_i^2) / N)`, respectively |
| Normalized spectrum | Sum squared DFT magnitudes for both channels in non-overlapping 256-frame windows with a periodic Hann window. Use one-sided power with weight 2 except at DC and Nyquist. Sum power in the seven bands with bin edges `0, 2, 4, 8, 16, 32, 64, 129` (upper edge excluded). Divide each band by the sum of all band powers. |
| Normalized envelope | Compute output RMS in each 256-frame window and divide each window RMS by the maximum window RMS. |
| Onset | Start frame of the first window with normalized envelope at least `0.01`. |
| Gesture response | `(g_high - g_low) / max(g_high, g_low)` for two declared frame ranges. Each `g` is output RMS or the sum of selected normalized spectrum bands in that range. Frequency probes use whole 256-frame windows. The case fixes the readout, ranges, and bands before either engine runs. |

Render lengths are multiples of the processing block size and 256 frames. The harness rejects non-finite samples and a zero normalization denominator in a required feature. Audible probes contain signal by design. A case for an intentional mute uses a declared silence window with peak and RMS at most `1/32768` in each run. It measures shape and onset in an audible control segment or links to a separate audible control case. Thus two missing signals cannot pass an audible test.

### Decide whether the case passes

For the fixed case `c` and scalar metric `m`, let `E1` and `E2` be the two Equator2 renders. Let `S1` and `S2` be the two Solstice renders. Compute the means, repeat noise, and tolerance as follows:

```text
μ_E = (F_m(E1) + F_m(E2)) / 2
μ_S = (F_m(S1) + F_m(S2)) / 2
n_E = |F_m(E1) - F_m(E2)|
n_S = |F_m(S1) - F_m(S2)|
q_m = 1/32768 for scalar and normalized features, 256 frames for onset
T_m = n_E + n_S + q_m
pass ⇔ |μ_E - μ_S| <= T_m
```

For spectrum and envelope, compute `μ`, `n`, and `T` for each normalized component `j`. The shape score is `max_j(|μ_E,j - μ_S,j| / T_j)`. The shape passes at a score of at most `1`. The report gives the first worst component index and its values. This keeps one bad band or envelope window from disappearing in an average.

Every required metric must pass. Solstice must also satisfy `S1 == S2` sample-for-sample in both channels. That equality is a separate requirement even when all feature differences fit the tolerance. Finite tests prove measured equivalence within tolerance for the enumerated cases. Sample identity between engines and the full space of continuous values and interactions are outside that claim.

### Turn a mismatch into two regressions

Each failed metric gets one focused DSP unit test and one controlled host case. The unit test uses generated inputs and isolates the failing stage. The host case holds the preset and MIDI context fixed and changes one field, structure, or gesture. Each regression must show the failure before the fix. The original case stays in the matrix so a local change cannot hide an integration regression. Neither a fitted tolerance nor a change to the probe after the result closes a failure.

## Build the campaign from the schema

The ledger has exactly one row for each of the 458 IDs in [`fields`](../../preset-schema/2.0.11.document.json). The [control matrix](../specs/CONTROL_MATRIX.md) is the generated view for readers. A row names its field ID, owner, context, baseline, required values, case IDs, expected readback or compile result, and evidence status. A validator rejects missing, duplicate, or extra IDs. UI controls enter this ledger by their schema IDs.

Each row has a baseline case. In an active context, a numeric range uses its minimum, one legal interior value, and its maximum. The interior value is the midpoint, snapped to the declared step if one exists. The lower value wins a tie. A range with no legal interior uses both endpoints. An enum or toggle uses every declared value.

A baseline that equals a tested value can share that case. If the schema gives no range or choices, the owner records the observed baseline and obtains controlled evidence before adding test values. The row stays open until the evidence establishes the role of the field. A sound control also needs a legal domain.

The context makes the field active before the single edit. For an expected sound change, the reference edit must move the nominated feature by more than the two reference repeat bounds plus the feature floor. This check compares the baseline and edit means. The two-engine comparison then applies to each value. This prevents two engines that ignore a setting from passing its sound proof. For a state-only field, the row links the case that proves its readback or preservation behavior.

### Exercise structures and interactions

The campaign has four source families and 17 effect slot states: 16 loaded effect families and Empty. The counts come from the schema and [field values](../specs/FIELD_VALUES.md#effects), not the survey of loaded slots. The following case groups add structure and interactions without adding rows to the 458-field ledger.

| Case group | Required coverage |
| --- | --- |
| Sources | Wavetable, Sampler, Noise, and Granular in each of the six slots. Cover each directed type transition, asset selection, default and changed type settings, slot independence, and inactive paths. |
| Routing and filters | Each source send, filter send, output bus, filter type, filter topology, and effect-lane topology. Cover off and bypass, ring modulation, feedback, and direct and filtered paths in the same case. |
| Effects | Cover Empty, Bitcrusher, Simple Dist, EQ, Chorus, Simple Delay, Model Delay, Grain Delay, and Room Reverb. Also cover Big Reverb, Filter, Compressor, Model Dist, Flanger, Phaser, Noise Gate, and Utility Gain. Cover every slot, both lanes, add, replace, remove, move, swap, power, settings, and effect destinations. Type-specific settings outside the base schema get structural case IDs. |
| Modulation and MIDI/MPE | Route add, edit, remove, ordering, and inactive destinations. Cover amp envelope, envelopes, LFOs, Multi-mod, Math, Random, macros, Keytracking, and Strike, Glide, Slide, Press, and Lift. Run all four curve slots per gesture and both Slide modes. Exercise note velocity, note-off velocity, pitch bend, CC 74, channel pressure, reset, and two simultaneous member channels. |
| Interactions | Cover sync with tempo, keytracking with sample region selection, and mute with solo. Pair filter order with nonlinear effects and feedback with slot order. Send simultaneous routes to one destination. Include a six-source preset with both filters, both effect lanes, Dry, and concurrent MPE voices. |

Each family starts with an isolated case to make a difference easy to locate. The interaction matrix then covers pairs selected from the actual signal path and preset dependencies. Each interaction case links the affected rows or structural cases. The manifest lists the exact pairs, value tuples, and MIDI sequences before the final sweep.

## Record facts and keep evidence portable

A family observer uses Binary Ninja on the local reference binary for format facts, such as parameter IDs, enum values, and state layout. The observer records the binary hash and the fact in an observation record. Controlled Equator2 exports and black-box readback establish the public state. Fixed-MIDI renders establish sound. The DSP implementer receives the written behavior and controlled evidence, as defined by the [clean-room boundary](../specs/PRESET_EDITING.md#clean-room-boundary). The implementer writes original C++.

The report stores case IDs, hashes, event bytes and frames, case dimensions, readback results, and scalar measurements. Each metric records both means, both repeat bounds, the floor, difference, tolerance, and result. Shape results add the worst component index and score. The report also records native sample equality and both repeat difference RMS values. Samples stay in memory for analysis and equality checks. Git gets scalar evidence and test inputs authored for Solstice, with no vendor binaries, factory presets, assets, audio captures, or decompiled code.

## Build order

Each slice uses a separate branch and worktree for its PR. The harness and ledger owner defines the case format and field IDs first. Then the source, routing and filter, effect, and modulation agents gather observations and prepare isolated fixtures in parallel. Each agent owns the cases and ledger results for that slice. The coordinator assigns shared processor and compiler changes to one slice at a time to prevent conflicting edits.

```text
A Harness and ledger -> B Sources -> C Routing and filters -> D Effects
                                           |
                                           +----> E Modulation and MPE
D Effects -> E Effect destinations and voice coverage
D and E   -> F Full matrix
```

Submit A first, then B, then C. D and E can start from C together. Land D before E integrates effect destination and effect voice coverage. F starts from the merged family slices. Each PR includes the portable tests and the controlled host cases for its change. The local host runner uses the supported installed Equator2 VST3. CI runs the portable tests with generated audio and no ROLI software.

### Slice A: harness and ledger

Branch `test/issue-237-parity-ledger`. Adopt the differential runner and move its hard-coded inputs into a case manifest. Generate the row inventory from the schema and record the reference hashes, results, and missing prerequisites.

The portable tests exercise missing and duplicate field IDs. They also exercise one failing shape component and native sample drift that still passes the feature metrics.

### Slice B: sources

Branch `synth/issue-237-source-parity`. Prove the four source families in isolation before shared paths can change their output.

The DSP and controlled host tests cover type transitions, fixed-note renders in all six slots, asset resolution, and the per-type field sweeps.

### Slice C: routing and filters

Branch `synth/issue-237-routing-parity`. Prove the source, filter, and output paths on measured sources. Use transparent or empty effects to isolate that graph.

The DSP and controlled host tests cover all sends, filter modes, gain, bypass, feedback, and the filter and routing field sweeps.

### Slice D: effects

Branch `synth/issue-237-effects-parity`. Prove each effect on fixed inputs, then cover rack transitions and both lanes.

The DSP and controlled host tests cover each type and setting, slot order, power, moves, bypass, and feedback.

### Slice E: modulation and MPE

Branch `synth/issue-237-modulation-parity`. Prove the modulation transfer and timing on measured destinations. Add effect destination cases after D lands.

The DSP and controlled host tests cover source and destination pairs, route amounts and curves, all five gestures, voice isolation, and the modulation field sweeps.

### Slice F: full matrix acceptance

Branch `test/issue-237-full-parity`. Run the full manifest from one integrated revision against the pinned reference and assets. Publish the scalar report and ledger results. Acceptance requires 458 distinct resolved rows, passing required structural and interaction cases, and exact Solstice repeats. A missing case, incomplete run, or failed metric leaves the campaign open.

## Not in this phase

The editor layout, UI implementation, and visual parity stay in their existing issues. This phase compares the sound and preset state behind the schema controls.

## Draft follow-up issues

### Measure source parity across six slots

Prove Wavetable, Sampler, Noise, and Granular against Equator2 in each source slot. Cover all directed type transitions, asset selection, and each source field in an active context. Add DSP tests and fixed-MIDI host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on the harness and ledger slice.

### Measure routing and filter parity

Prove source sends, shared filters, output gains, Dry bypass, and lane routing against Equator2. Cover every filter type and topology, including feedback paths. Use empty effect slots to isolate routing. Add DSP tests and controlled host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on source parity.

### Measure parity for all effect types and slots

Prove all 16 loaded effect types, Empty, effect settings, and both lanes against Equator2. Cover slot order, add, replace, remove, move, swap, power, bypass, and feedback. Add DSP tests and controlled host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on routing and filter parity.

### Measure modulation and MPE parity

Prove modulation sources, destinations, amounts, and curves against Equator2. Cover Strike, Glide, Slide, Press, Lift, and simultaneous voices on separate channels. Add DSP tests and controlled host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on routing and filter parity. Effect destination cases also depend on effect parity.
