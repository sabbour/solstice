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

The wet path has input gain, a nonlinear response for the selected Kind and Drive, frequency limits, and output gain. A quiet tone separates input gain from saturation. A level sweep of both polarities exposes asymmetry and clipping for each Kind. The comparison measures harmonics and alias energy at high drive. One generic clipping curve cannot stand in for 25 choices.

A pair of tones across each cutoff reveals whether the filter acts before or after distortion. A filter before distortion changes the harmonics that the stage creates. A filter after distortion attenuates the harmonics themselves. The tests measure both cutoff directions from the exported defaults, `Low Cut` at 1 and `High Cut` at 0. A partial mix with two output gains locates the gain relative to the blend.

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

Branch `synth/issue-288-model-distortion` adds the seven settings and all 25 kinds. Tests compare low and high drive, both cutoff sweeps, asymmetric input, and output gain at a partial mix. A fractional Kind and Kind 25 must fail compilation.

### Slice C: Flanger

Branch `synth/issue-289-flanger` adds the eight settings and the bounded stereo delay. Tests cover fractional taps at wraparound, both invert states, stereo motion, and a reset during a feedback tail. The integrated run repeats all three family comparisons.

### Tests in each slice

`tests/synth/EffectRackTests.cpp` uses generated pulses and a musical note with a release tail. The tests compare fresh and reset racks, irregular block splits, and two independent copies. They check finite output at extreme values and no callback allocations. The compiler tests compare omitted and explicit defaults, invalid choices, dormant records, and byte preservation.

Lane tests use all 12 positions, power off, rack bypass, and an independent Dry signal. A mute in slot 7 cuts the FX 1 return in Mixed but leaves it audible in Parallel. A move across lanes and a swap with a different processor test order, settings, and power together. These tests run with the synth and preset suites and `host_effect_matrix` without installed ROLI software.

## Not in this phase

[Effect parity](https://github.com/sabbour/solstice/issues/273) owns the other families and rack-wide proof. [Routing parity](https://github.com/sabbour/solstice/issues/272) owns the two unsupported rack feedback modes. [Modulation parity](https://github.com/sabbour/solstice/issues/274) owns new live source and destination pairs. This phase changes neither the editor layout nor the preset grammar.
