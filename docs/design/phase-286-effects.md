# Native effect compatibility: Phaser, Model Distortion, and Flanger

Part of [#286](https://github.com/sabbour/solstice/issues/286).
Spec: [Native effects](../specs/SYNTH_ENGINE.md#native-phaser-model-distortion-and-flanger).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

A player can open a preset with a moving Phaser, a driven Model Distortion, or a stereo Flanger in the native engine. The desktop application and Solstice VST3 use the same rack. A preset that uses two copies of one effect keeps the sound and position of each copy.

## Starting point

The [installed library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) groups files by the first error. The counts include factory templates. A file can expose another error after the first fix, so these counts do not predict the number of new passes.

| Issue | First rejection | Files | Installed regression |
| --- | --- | ---: | --- |
| [#287](https://github.com/sabbour/solstice/issues/287) | Phaser, type 14 | 321 | Big Trance Stack |
| [#288](https://github.com/sabbour/solstice/issues/288) | Model Distortion, type 12 | 269 | Hybrid Bass |
| [#289](https://github.com/sabbour/solstice/issues/289) | Flanger, type 13 | 35 | Sychronized |

The [type exports](../../test-data/equator2-2.0.11/evidence/mpe-init-effect-types/README.md) already cover all three families. `EffectType` in `src/synth/EffectRack.h` names them. But `compileEffects` in `src/synth/RuntimePreset.cpp` rejects each enabled type, and `SlotState` in `EffectRack.cpp` lacks its processor. A change to the compiler alone risks a silent bypass.

## Read the active slot

The [preset format](../specs/PRESET_FORMAT.md#structural-blocks) separates slot metadata from sound settings. `Effect N Type` and `Effect N Enabled` select the active processor for slot `N` from 1 to 12. A dormant setting cannot select an effect. The compiler skips empty and disabled slots. `Effects Bypass` skips the rack.

For an active slot, the full ID is `Effect N <family> <setting>`. The table groups the settings by their exact family prefix. The [exports](../../test-data/equator2-2.0.11/evidence/mpe-init-effect-defaults/README.md) give defaults and the [readback](../../test-data/equator2-2.0.11/evidence/vst3-effect-readback/readback.json) gives legal ranges. The table rounds defaults for display. The compiler uses the full exported precision for an absent 2.0.11 setting.

| Family | Setting | Stored range | Default | `Effect N:` index |
| --- | --- | --- | ---: | ---: |
| Phaser | Pitch | 0 to 1 | 0.56632334 | 104 |
| Phaser | Resonance | 0 to 1 | 0.3 | 105 |
| Phaser | Depth | 0 to 1 | 0.52083331 | 106 |
| Phaser | Rate | 0 to 1 | 0.36 | 107 |
| Phaser | Phase Offset | 0 to 1 | 0 | 108 |
| Phaser | Dry / Wet | 0 to 1 | 0.5 | 109 |
| Phaser | Sync | Toggle | 1 | — |
| Phaser | Feedback | Toggle | 0 | — |
| Phaser | Stages | Integer 0 to 3 | 2 | — |
| Model Distortion | Drive | 0 to 1 | 0.2 | 75 |
| Model Distortion | Kind | Integer 0 to 24 | 2 | — |
| Model Distortion | Low Cut | 0 to 1 | 1 | 76 |
| Model Distortion | High Cut | 0 to 1 | 0 | 77 |
| Model Distortion | Input Gain | 0 to 1 | 0.3 | 78 |
| Model Distortion | Output Gain | 0 to 1 | 0.9 | 79 |
| Model Distortion | Dry / Wet | 0 to 1 | 1 | 80 |
| Flanger | Rate | 0 to 1 | 0.41 | 96 |
| Flanger | Depth | 0 to 1 | 0.25 | 97 |
| Flanger | Position | 0 to 1 | 0.3 | 98 |
| Flanger | Feedback | 0 to 1 | 0.65 | 99 |
| Flanger | Stereo Width | 0 to 1 | 1 | 100 |
| Flanger | Phase | 0 to 1 | 0 | 101 |
| Flanger | Mode | Toggle | 0 | — |
| Flanger | Dry / Wet | 0 to 1 | 0.5 | 103 |

The compiler clamps finite continuous values to the unit interval. A toggle accepts 0 or 1. A fractional selector or an invalid choice gives `UnsupportedEffectSetting` with the one-based slot number. An invalid numeric token must fail validation instead of selecting a default. A rejected candidate leaves the accepted processor intact.

The [route indexes](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) identify destinations, not live modulation support. A dash means that the evidence gives no index. In particular, index 102 does not select `Flanger Mode`. A move changes the destination slot and keeps the index. An inactive destination cannot write into a different effect. Existing [route rules](../specs/SYNTH_ENGINE.md#route-and-modulate-sound) still govern unsupported connections.

For older formats, [#283](https://github.com/sabbour/solstice/issues/283) owns aliases and defaults for the original version. A current field takes priority over an alias. The rack consumes resolved values without rewriting the document. In particular, the compiler cannot infer an alias from a `Phaser Mix` record in 2.0.11.

## Fit each processor to the reference

The stored numbers give control positions. They do not give a frequency scale, a gain law, or the order of the filters. Each family starts with a dry control and one active case. A controlled change to one setting isolates its effect on the stereo signal. The implementation PR records the measured curves, units, stage order, and limits beside the scalar results in the [effect ledger](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md).

For each family, the dry path carries the slot input beside the wet processor. Comparisons at zero, half, and full `Dry / Wet` distinguish a linear blend from an additive return or a gain correction. A second intermediate value tests the resulting rule. A dry control must match the empty rack before it supplies the input for a wet comparison.

### Phaser

The Binary Ninja and CDB findings for Equator2 2.5.2 correct the sweep model in [#306](https://github.com/sabbour/solstice/pull/306). A stationary sweep needs `Depth` 0.5, not zero. The Phaser advances the sweep and updates targets every 64 frames. At 48 kHz the coefficient ramp takes 63 samples. A split inside that interval must preserve the ramp position and the sweep clock.

The local candidate `cdd8c08c` adds the nine compiler mappings, slot state, reset and family selectors. Its triangular sweep uses a center of `20 × 1000^Pitch` Hz and a signed range of `48 × Depth − 24` octaves. The right sweep adds `Phase Offset` in cycles. Each channel applies the feedback sign to the input and return before soft clipping. The signal then passes through 4, 6, 8 or 12 allpass sections. The return removes a low-pass component.

The candidate feeds the left input to both wet paths. Each dry channel keeps its own input for the linear blend. In the first frozen mix sweep, the largest absolute difference between reference channels was `0.11852` at zero mix. At full wet with zero offset, it fell below `4 × 10⁻¹⁷`. Separate left-only and right-only pulses at full wet and half mix test this distinction.

### Model Distortion

The candidate at `4a6bc611` processes all seven settings. Its isolated comparison found a conflict with [zero-mix transparency](../specs/SYNTH_ENGINE.md#native-phaser-model-distortion-and-flanger). At zero mix, the native and Equator2 outputs differed by just `5.15e-9` RMS. But each differed from the empty rack by `0.029386` RMS. Both ran the dry signal through the oversampling filters. At exactly zero, Solstice must return the untouched slot input before rate conversion.

#### One pass through the slot

For a positive mix, two half-band polyphase IIR stages raise the stereo rate to four times the host rate. The slot saves that dry signal before gain. Both gain controls use `g(v) = 2 × (1.5835 × v)³` for a stored position `v`. The input gain precedes the selected response. The output gain follows both filters.

After the response, a shared 10 Hz DC estimate updates first from the left sample, then from the right. Kind 24 holds the resulting pair. Two 24 dB/octave ladder filters follow, with resonance `0.15` and drive `1.2`. `Low Cut` controls the low-pass filter first, then `High Cut` controls the high-pass filter. Both use `20 + 21980 × v⁴` Hz. The default cutoffs are 22 kHz and 20 Hz, respectively.

With mix `m`, the slot combines `(1 − m) × dry + m × outputGain × filtered` before one return to the host rate. The slot prepares storage for 512 host frames (2,048 internal frames) per channel. Each slot owns its resampler, filter histories, ramps, DC estimate, and response state. Drive starts at zero and both gains start at unity. Their initial ramps must continue across MIDI splits instead of restarting at each split.

#### Select the response

The following table maps the stored integer directly to the response in `4a6bc611`. Here `d` is Drive and `x` is the sample after input gain. `G(t)` means `10^t`, equivalent to `2^(t × log₂(10))`. Direct use of `2^t` made Kinds 9, 10, 14, 17, and 18 too quiet. Those five responses need no extra level correction.

| Kind | Response and scale |
| --- | --- |
| 0 | Soft clip at gain `1 + 39d²`. |
| 1, 3, 4 | Two-polarity diode, biased inverted diode, and single diode, respectively. The gain is `1 + 4d²`, except `1 + 3d²` for 3. |
| 2, 5 | Two asymmetric sigmoid tables at gain `1 + 4d²`. Kind 5 uses its own coefficients and a table scale of 32. |
| 6 | Stereo tube with feedback and the prepared state below. |
| 7, 8 | Soft knees at gain `1 + 19d³`. Scale by 20.1, apply knees at ±19 for 7 or −1 and 19 for 8, then divide by 20.1. |
| 9, 10 | Use `G((1 + 59d)/20)`. Kind 9 compresses outside −15 and 2 at 16 times the level, then divides by 16. Kind 10 uses `z/(1 + abs(z))` for the scaled sample `z`. |
| 11, 12 | Cubic gain `(1 + 5.812921 × k × d²)³`. Kind 11 soft clips with `k = 0.4`. Kind 12 folds the excess with `k = 0.5` and normalizes by the clipped gain before the final clip. |
| 13, 15, 16 | Hard clip at gain `1 + 19d³` for 13 and 16, or `1 + 9d³` for 15. Kind 16 removes the negative half. |
| 14 | Apply `G((1 + 59d²)/60)`, limit to ±1.5, then subtract `4/27` of the cube. |
| 17, 18 | Gain `g = G((1 + 11d)/12)` sets width `w = (1 − g/30)²`. Kind 17 clips to `[−w, 1]`. Kind 18 blends the bipolar clip and its absolute value with weights `w` and `1 − w`. |
| 19, 20 | For `z = x × (1 + k × d²) + 1e-8`, use `z² × sin(2/z)` at `k = 1.5` or `z × (1 + sin(2/z))/2` at `k = 3`, respectively. Use the zero limit at `z = 0`. |
| 21, 22 | With `k = 2.5`, mix 80% of `z` with 20% of `z × sin(phase)`. Phase is `20z` for 21 and `40z³` for 22. |
| 23 | Quantize to `floor(x × q)/q` with `q = 2^(2 + 16 × (1 − d)^2.5)`. |
| 24 | Advance one stereo clock by `0.01 + 0.99 × (1 − d)³` per internal frame. On wrap, capture both samples after DC removal. |

For Kinds 1 through 5, preparation builds 2,049 points from −32 to 32 at intervals of `1/32`. The processor interpolates adjacent points linearly and clamps at the endpoints. The table belongs to the selected Kind, not to the whole rack.

#### Prepare Kind 6

The tube needs a steady bias before the first note. A cold start produces a large pulse. During preparation, build the tube table and coefficients at `F = 4 × sampleRate`. Start both input low-pass states, output low-pass states, and servos at zero. Add `1e-8` to each state once. Run the tube alone on silent stereo input for `N = roundToNearestEven(F)` frames in single precision.

The warm-up starts at zero Drive and adds `1/(N − 1)` before each frame. The input pole sees the sample times `0.46415886 + 1.69027579 × d`. Both channels interpolate the tube table at `100 × (inputPole − previousLeftServo)` before either servo updates. Each channel then updates its own servo and output pole. The tube returns the table value minus the output pole.

Discard the warm-up output and subtract `1e-8` once from each state. Save the six values for reset. At 48 kHz, a numerical replay of 192,000 frames gives about `−1e-8`, `−5.004855`, and `143.19896` per channel for input, servo, and output. These values check the calculation at that rate. Reset copies the saved state and clears the outer histories. Neither warm-up nor reset sends audio through the outer gain, resampler, ladder filters, or mix.

#### Model Distortion proof

The isolated candidate used two renders per engine. All 44 cases passed the close check (42 metric and two silence results). Of these, 39 passed the strict residual check. Kinds 5, 6, 20, and 24 and `Input Gain` 1 exceeded it. Kind 24 had the largest residual, `0.000379763542718`, against a 30 dB limit of `0.00116230123782`. A better result must not fail a test that expects exactly 39 strict passes.

For type 12, the **empty rack** supplies the paired dry input in the [family comparison](#prove-the-sound-of-each-family). A zero-mix Equator2 render already passed through the resampler. A second pass added about 3.42 frames of delay. For each repeat, divide the empty-rack output by the compiled preset gain before FX 1. Restore that gain once after the lane sum. Preserve pre-roll and latency alignment without a fitted shift or level adjustment.

Both runs use the exact ordered `Model Dist` manifest and three fresh renders per engine per row. Each engine processes 4,096 pre-roll frames before the MIDI timeline. Each comparison measures 98,304 aligned stereo frames. The end-to-end run starts from the preset, native Pink Noise, and native routing. The runner checks hashes, readback, repeat counts, and exact native repeats before it scores a row.

The 44 rows have three distinct tests:

- **41 audible wet rows.** Both comparisons must pass the fixed feature metrics. For each isolated pair, the close limit for stereo residual RMS is `max(1/32768, 0.0316 × reference RMS)`. Absolute peak and side RMS errors must each stay within 0.5 dB. The report also retains the strict residual result against `1/32768`. The close limit replaces the strict residual requirement for this family, without exceptions by case ID.
- **Two full-wet silence rows.** At `Input Gain` 0 or `Output Gain` 0, every render must have a peak at most `1/32768`. Silence alone cannot prove a gain control.
- **One zero-mix row.** Compare the isolated slot input and output bit for bit before the final gain. Compare the full native render with a native empty rack on both channels, sample for sample. Record the Equator2 zero-mix difference separately. This row tests transparency instead of wet parity.

All seven settings need an audible control pair with the same change direction as the reference. Compare partial and full mixes with two output gains to isolate the wet gain. The report must keep the original zero-mix row and all strict results visible. A missing repeat, blocked row, wrong direction, or failed required comparison keeps [#288](https://github.com/sabbour/solstice/issues/288) open.

The end-to-end run keeps each fixed metric and its strict result. It can report a close pass when at most two metrics fail and every failure is one of these measured native-source differences: a `sideToMidDb` difference up to 3 dB, a `softLevelDb` difference up to 1.5 dB, or an `onsetFrame` difference up to 2,048 frames. A close pass records each failed metric and cannot replace the exact zero-mix proof, finite audio, exact native repeats, or audible control direction. The 30 dB isolated residual limit and the end-to-end close limits are separate gates.

### Flanger

The [Flanger design](phase-289-flanger.md) gives the transfer equations and the tests for type 13. Position sets the lower target of the moving tap. Phase offsets the right sweep, but Stereo Width mixes the moving returns after the taps. Invert changes both the moving return and its feedback.

## Keep the rack state local

The worker copies each active group into `EffectSlotConfig` through the existing parameter readers. These reads contribute to `effectsIdentity`. An unrelated live edit can then retain the previous rack, but a changed effect cannot inherit stale settings. The control thread prepares one state per enabled slot before the candidate reaches the audio thread.

Phaser owns the oscillator, the two channel histories for the largest proven cascade, and the feedback values. Model Distortion owns its filter and nonlinear histories. Flanger owns the oscillator, stereo ring, tap positions, and feedback values. Preparation checks the storage bound for all active slots before allocation. A storage failure rejects the candidate before the swap.

`EffectRack::processBlock` processes slots 1 to 6 on FX 1, then slots 7 to 12 on FX 2. In Mixed, it adds FX 1 to FX 2 before slot 7 and clears the direct FX 1 return. Otherwise, Parallel keeps both returns. The output gains still precede the lanes, and Dry joins after the rack. Local effect feedback never selects a rack feedback mode.

The callback uses the prepared state across blocks and MIDI splits. It does not allocate, free memory, lock, parse, or access files. Reset restores the initial phase and clears all histories and feedback. For the ring, reset invalidates old frames and returns the write position to zero. The next read treats unwritten frames as silence.

## Prove the sound of each family

The [frozen manifest](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/equator2-effect-fixtures.jsonl) defines the exact case IDs, presets, and MIDI. `host_effect_matrix` rebuilds all 556 recipes from `tests/host/EffectDifferentialCases.h`. Each new family must compile and render its rows without a change to any frozen input hash. The `Model Dist` label differs from its stored setting prefix.

| Manifest family | Type case | Continuous settings at 0, 0.5, 1 | Discrete cases | Total | Wet comparisons | Zero-mix control |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `Phaser` | 1 | 18 | 8 | 27 | 26 | 1 |
| `Model Dist` | 1 | 18 | 25 | 44 | 43 | 1 |
| `Flanger` | 1 | 21 | 2 | 24 | 23 | 1 |

The shared runner needs exact family selectors in `tests/host/DifferentialProof.cpp` and matching validation in `tools/differential/parity_run.py`. A partial filter helps locate a mismatch. It cannot stand in for a family run. The validator must reject missing, duplicate, extra, or reordered IDs and altered presets. The 42-case campaign keeps its own manifest.

Each case follows the [differential protocol](differential-parity.md#render-both-engines-the-same-way) at 48 kHz with 512-frame blocks. Each engine renders the Pink Noise case three times from fresh state. The proof checks the reference identity, source, routing, slot power, type, tested value, context overrides, latency, and dry input identity. For example, the Phaser Feedback cases require Resonance at 0.6. A readback error or a missing repeat blocks the case.

The isolated comparison feeds the paired Equator2 dry signal to the native rack. Both processors start at the same frame and process the same pre-roll. Otherwise, the first measured frame can fall at a different sweep phase. The end-to-end comparison uses the native source and routing.

Both comparisons must pass the [fixed metrics](differential-parity.md#decide-the-case-outcome) for peak, mid, side, spectrum, onset, and envelope. The strict isolated stereo residual RMS must stay below `1/32768` for each wet comparison. [Flanger](phase-289-flanger.md#decide-the-result) uses a close limit for acceptance and retains the strict result. Native repeats must match sample for sample. The zero-mix control proves transparency, not wet processing. A family pass requires every row, with no blocked cases or mismatches under the applicable limits.

Each setting also needs an `audible-pass` against a control that differs in that setting. If a frozen context masks a change, an additional active case must expose it. The original row stays in the results. A blocked case, a mismatch, or a silent control pair cannot prove the setting. A failure gets a focused rack test and a host regression with the original limits.

The ledger records the revision, runner and reference hashes, manifest hash, case IDs, outcomes, repeat bounds, and first failed metric. The aligned WAV pairs, MP3 files, and report stay in a fresh local run folder outside Git. The repository receives scalar evidence and original test inputs.

## Check the installed files

The [common audit](https://github.com/sabbour/solstice/pull/284) checks compilation and asset resolution. These issues also require audio. The audit must render the accepted native processor with fixed MIDI through note release. Both channels must contain finite samples, and each named preset needs audible output. The audit compares the unedited save bytes with the original in memory, without a write to the installed file.

The comparison uses the same library and templates before and after each family change. Each file keeps its path and first error in the local report. A new route, asset, or upgrade error stays visible against that file. The family result and the file result stay separate, so a good isolated effect cannot hide a failed preset.

## Build order

Each implementation PR uses a fresh branch and worktree. The three families touch the same compiler, slot dispatch, and proof selector. The PRs land in this order to keep those changes together for each family:

```text
Specification -> A Phaser -> B Model Distortion -> C Flanger
Common audit with native rendering -> installed checks for A, B, and C
```

Each slice adds the compiler mapping, processor, reset, portable tests, exact family proof, and a Changeset. The common audit supplies the installed check once for all three slices. DSP work can start before the audit supports rendering.

### Slice A: Phaser

At `c4a391ea`, `main` still rejects active type 14. The local run `phaser-isolated-20261215T193730_173-0800` used two repeats from a modified `5a32be7c` checkout. All 27 IDs, UUIDs and preset hashes match the frozen rows. The runner used an earlier `DifferentialProof.cpp` than `cdd8c08c`. These results describe the candidate, not the final build.

All 27 rows meet the close limits. The 26 strict passes include 25 wet rows and one zero-mix control. At `Resonance` 1, the worst residual was `0.000088207306641`. It exceeded both the original `1/32768` limit and the candidate limit of `0.00004883404509` with the reference repeat gap. The fixed close limit was about `0.0038751`. The old report used `0.003877902403311` from its 30 dB rule.

The candidate gives that case a special limit and requires exactly 26 strict passes. That assertion rejects an improvement to 27. The isolated run lacks results for the full native path, audible control changes and the installed preset.

#### Phaser acceptance

For the 26 isolated wet Phaser rows, the close limit replaces the [shared residual requirement](#prove-the-sound-of-each-family). The [product limit](../specs/SYNTH_ENGINE.md#native-phaser-model-distortion-and-flanger) scales with signal level because high resonance increases the return level. The report keeps the original strict result and the repeat gaps beside the close result so that changes in accuracy stay visible.

```text
R = maximum stereo RMS of the aligned Equator2 minus Solstice samples over the three pairs
A = 10^(outputRmsDb.equator2 / 20)
strict residual: R < 1/32768
candidate diagnostic: R <= 1/32768 + Equator2 repeat gap + Solstice repeat gap
close residual:  R <= max(1/32768, 0.0316 × A)
```

Each repeat gap is the larger stereo RMS difference between run 1 and runs 2 and 3 of that engine. A nonzero native gap fails determinism. The close limit uses neither a repeat multiplier nor a case override. Both comparisons also require absolute `peakDb` and `sideRmsDb` differences of at most 0.5 dB each. The fixed metrics cover output level, gesture response and the envelope through release. Missing or nonfinite measurements block the result.

Each wet row needs three fresh Equator2 renders of the same preset with just `Dry / Wet` at zero. Each full dry input must match the empty-rack control before the isolated rack processes it. The zero-mix row must match the empty rack directly. The native slot must also pass distinct left and right samples unchanged before the final preset gain.

Both runs use the frozen MIDI after 4,096 frames of shared pre-roll. Each comparison covers 98,304 frames after pre-roll and the reported latency. Three repeats give 162 case WAV files per comparison plus the separate anchor files. The isolated run also needs 78 paired dry files and three empty-rack files. The end-to-end run starts from the native Pink Noise source. It tests routing, the rack and final gain without a reference audio input.

#### Finish the implementation

After this specification lands, start a fresh branch and worktree from current `origin/main`. Port the Phaser changes from `cdd8c08c` without its earlier specification commit or its pass claims. The implementation has three slices:

**Compiler and rack.** The mappings and processor belong in `src/synth/RuntimePreset.cpp`, `EffectRack.h` and `EffectRack.cpp`. `tests/synth/SourceProcessorTests.cpp` and `EffectRackTests.cpp` extend the [shared tests](#tests-in-each-slice). They cover both feedback states, all stage counts, invalid tempo, free rates at two tempos and both sides of a sync division. Different block splits across the same tempo change must give identical samples on both channels.

**Family proof.** `tests/host/DifferentialCampaign.h` and `DifferentialProof.cpp` select the exact rows. The isolated path needs three repeats instead of two. The candidate validator checks the ID list and count. `tools/differential/parity_run.py` and `test_parity_report.py` must also reject changed inputs, missing repeats, mismatched dry hashes and incomplete results.

Run `run isolated Phaser transfer campaign` without a filter. Run `python tools\differential\parity_run.py --filter Phaser` for the end-to-end comparison. Record one active `audible-pass` pair per setting, its metric and the direction of change. For `Phase Offset`, compare 0 with 0.5 because 1 wraps to 0.

**Installed sound.** The common audit currently stops after compilation and asset resolution. The shared render and byte checks belong in `tests/editor/PresetAudit.cpp`, `tools/preset_audit.py` and `tools/test_preset_audit.py`. The run of `python tools\preset_audit.py` on the same library must show the [installed result](#check-the-installed-files) for **Big Trance Stack**. This preset needs finite, audible output and a byte-identical unedited save. A later error remains a failure.

Use `Part of #287` until all three slices pass on one clean revision. Include a Changeset with the processor. Record both complete 27-row results and all nine control pairs in the effect ledger. Run the portable synth and preset tests, `host_effect_matrix` and the [repository checks](../../CONTRIBUTING.md#required-checks).

Review the diff before submission. For dependent PRs, use `gh stack` in the [build order](#build-order). Use `Closes #287` for the verified result. Merge by rebase after review.

### Slice B: Model Distortion

Use the type 12 changes from `4a6bc611` after the Phaser slice. Keep the following steps together in the Model Distortion implementation PR:

1. Map the seven settings in `src/synth/RuntimePreset.cpp` and `EffectRack.h`. In `tests/synth/SourceProcessorTests.cpp`, compare absent and explicit defaults. Reject negative, fractional, and out-of-range Kind values with the slot number.
2. Complete the slot in `src/synth/EffectRack.cpp`. In `tests/synth/EffectRackTests.cpp`, check each Kind with asymmetric inputs, both cutoff sweeps, and low and high Drive. Compare zero mix with bypass. Test reset after audio for Kinds 6 and 24. Split the first block as well as a later block.
3. Complete both runs in `tests/host/DifferentialCampaign.h` and `DifferentialProof.cpp`. Validate the exact rows and repeats in `tools/differential/parity_run.py`. Record the [proof](#model-distortion-proof) in the effect ledger with the integrated revision and a Changeset for playback.

To close #288, the implementation must also pass the [lane and reset tests](#tests-in-each-slice) and the [installed checks](#check-the-installed-files). Run `tools/preset_audit.py` with `tests/editor/PresetAudit.cpp` on the same library. Report the remaining first errors from the original 269 files. **Hybrid Bass** must compile, resolve its assets, render audible finite stereo through release, and preserve every byte on an unedited save.

### Slice C: Flanger

Branch `synth/issue-289-flanger` adds the eight settings and the bounded stereo delay. Tests cover fractional taps at wraparound, both invert states, stereo motion, and a reset during a feedback tail. The integrated run repeats all three family comparisons.

### Tests in each slice

`tests/synth/EffectRackTests.cpp` uses generated pulses and a musical note with a release tail. The tests compare fresh and reset racks, irregular block splits, and two independent copies. They check finite output at extreme values and no callback allocations. The compiler tests compare omitted and explicit defaults, invalid choices, dormant records, and byte preservation.

Lane tests use all 12 positions, power off, rack bypass, and an independent Dry signal. A mute in slot 7 cuts the FX 1 return in Mixed but leaves it audible in Parallel. A move across lanes and a swap with a different processor test order, settings, and power together. These tests run with the synth and preset suites and `host_effect_matrix` without installed ROLI software.

## Not in this phase

[Effect parity](https://github.com/sabbour/solstice/issues/273) owns the other families and rack-wide proof. [Routing parity](https://github.com/sabbour/solstice/issues/272) owns the two unsupported rack feedback modes. [Modulation parity](https://github.com/sabbour/solstice/issues/274) owns new live source and destination pairs. This phase changes neither the editor layout nor the preset grammar.
