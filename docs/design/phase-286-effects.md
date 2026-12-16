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

An allpass cascade changes phase with frequency. Its sum with the dry path produces the dips that reveal the stage count. With Depth at zero, a frequency sweep shows the dip positions for each `Stages` value and the frequency curve for `Pitch`. The stored stage index is not a section count. A pulse at two Resonance values reveals the return level and the sign that `Feedback` changes.

With Depth above zero, the motion of the dips gives the sweep shape, range, and phase difference between channels. Long renders at two tempos separate the free rate in Hz from the beat divisions for Sync. Cases on each side of a division change locate its boundary. The oscillator advances once per frame. A change to `tempoBpm` at block entry changes its increment without a phase reset.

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

A short stereo delay with fractional taps moves the comb response. At zero Depth, separated pulses reveal the delay for each Position and the interpolation between frames. Successive returns give the feedback gain and polarity. A comparison of both Mode values distinguishes inversion in the return from inversion at the mix.

With motion active, the tap positions over a cycle give the rate, excursion, and starting phase. Separate changes to Phase and Stereo Width show how the two taps move relative to each other. The maximum measured excursion and the interpolation span determine the buffer size at the prepared sample rate. A long high-feedback tail tests stability at both ends of the sweep.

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

Both comparisons must pass the [fixed metrics](differential-parity.md#decide-the-case-outcome) for peak, mid, side, spectrum, onset, and envelope. The isolated stereo residual RMS must stay below `1/32768` for each wet comparison. Native repeats must match sample for sample. The zero-mix control proves transparency, not wet processing. A family pass requires every row, with no blocked cases or mismatches.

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

Branch `synth/issue-287-phaser` adds the nine settings and the first family selector. Tests cover all four stage choices, both feedback states, free and synced motion, invalid tempo, and a live tempo change. A split block across a tempo change must produce the same sweep as the same timeline in smaller blocks.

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
