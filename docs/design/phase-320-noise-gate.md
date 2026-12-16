# Phase 320 design: Noise Gate

Issue: [#320](https://github.com/sabbour/solstice/issues/320), part of [#273](https://github.com/sabbour/solstice/issues/273).
Spec: [Native Noise Gate](../specs/SYNTH_ENGINE.md#native-noise-gate).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

A player can load a preset that cuts noise between notes in the desktop application or Solstice VST3. The gate listens to a selected frequency band but changes the gain of the full stereo signal. This distinction lets a bass note open the gate for a sound that also contains high frequencies.

## Starting point

`src/synth/EffectRack.h` names `EffectType::NoiseGate` as 15. In `RuntimePreset.cpp`, `compileEffects` rejects that type in an active slot. `SlotState` in `EffectRack.cpp` has no gate. The [effect ledger](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md) records 25 native rejections, not audio mismatches. The compiler and the processor must change together to prevent a silent bypass.

### Read the active settings

The [slot grammar](../specs/PRESET_FORMAT.md#structural-blocks) puts the type, power, and settings in separate `PARAM` records. `Effect N Type` and `Effect N Enabled` select the processor for slot `N` from 1 to 12. Empty slots, disabled slots, and a bypassed rack pass the input unchanged. Dormant gate settings never select a processor.

The full ID is `Effect N Noise Gate <setting>`. The [2.0.11 exports](../../test-data/equator2-2.0.11/evidence/mpe-init-effect-defaults/README.md) and [readback](../../test-data/equator2-2.0.11/evidence/vst3-effect-readback/readback.json) give these defaults and continuous ranges of 0 to 1. The [route index](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) belongs to `Effect N:`. Index 115 displays `Mix` but addresses `Dry / Wet`.

| Setting | Default | Index | Quantity |
| --- | ---: | ---: | --- |
| Attack | 0.04500000178813934 | 110 | Gain rise time parameter |
| Hold | 0 | 111 | Counter time parameter |
| Release | 0.3149999976158142 | 112 | Gain and detector decay time parameter |
| Threshold | 0.5 | 113 | Opening level |
| Hysteresis | 0 | 114 | Difference from the opening level |
| Dry / Wet | 0.5 | 115 | Wet fraction |
| Low Pass | 1 | 116 | Upper detector cutoff |
| High Pass | 0 | 117 | Lower detector cutoff |

The worker uses the existing unit reader for each setting in `EffectSlotConfig`. It clamps finite values to the unit interval. A missing setting uses the resolved format default. The [older survey values](../specs/FIELD_VALUES.md#observed-effect-settings) describe individual presets, not defaults. Zero is an explicit value. A malformed number fails [import](../specs/PRESET_FORMAT.md#stored-numbers) instead of selecting a default.

These reads contribute to `effectsIdentity`. An unrelated live edit can retain the rack. A changed rack starts with prepared state, and a failed candidate leaves the active rack intact. A move changes the destination slot and preserves the index. The [route rules](../specs/SYNTH_ENGINE.md#route-and-modulate-sound) still govern unsupported connections.

## Follow the detector and gain

The signal path comes from a static CDB inspection of the local AMD64 Equator2 2.5.2 image. Its SHA-256 is `CE44F48D4A9FDE9272E8AF87702786659A3354F55AF9BB3F4F6DF3DAD1233280`. The following module offsets identify the observations for that build.

| RVA | Observation |
| --- | --- |
| `0x210E7B`, `0x213258`, `0x212F98` | The type switch subtracts one. Entry 14 reads indexes 117 through 110 for the same slot. |
| `0x213054`, `0x6AB4F0`, `0x6AB010` | Three time conversions, two level scales, a mix fraction, and two logarithmic frequency conversions feed the gate. |
| `0x825730` | Preparation gives the sample count, level ratios, filter coefficients, and gain coefficients. |
| `0x22E6BA`, `0x8255A0` | The stereo loop filters the detector input and applies one envelope to the original samples. |
| `0x825970` | Reset clears the gain, detector peak, and four filter histories. The visible clear stops before the counter. |

### Prepare the controls

Let `v` be a stored value and `F` the sample rate in Hz. Attack, Hold, and Release use the same nominal curve in seconds, `t(v) = 0.0001 + 4.9999 × v²`. The endpoints are 0.0001 and 5. The reference uses an approximate power function inside that range. The [Attack observation](../specs/FIELD_VALUES.md#vst3-readback-of-effect-settings) supports the shape. The implementation must measure the timing error at interior values, especially near a Hold rounding boundary.

The opening level is `O = 10^((60 × Threshold − 60) / 20)`. The lower level is `C = O × 10^((12 × Hysteresis − 12) / 20)`. Both comparisons use linear amplitude. Increasing Hysteresis narrows the gap.

Each cutoff uses `f(v) = 20 × 1000^v` Hz and `k(f) = 1 − exp(−2π × f / F)`. Let `L` and `H` be the coefficients for Low Pass and High Pass. Both filters run at the endpoints. Each setting controls its own stage even when the cutoffs cross.

The attack coefficient `A` and release coefficient `R` use `1 − exp(−2π / max(1, F × t(v)))`. Thus `t` is not the time to reach full gain. The hold count `N` is `F × t(Hold)` rounded to the nearest integer, with ties to even.

### Process one stereo frame

Each slot owns two filter values per channel, one peak `p`, one gain `g`, and one signed count `n`. Both channels use the same updated gain. The following order matters at threshold crossings.

1. For each original sample `x`, update the low-pass value `u ← u + L × (x − u)`.
2. Form `d = u − b` from the previous high-pass stage history `b`. Update `b ← b + H × d`.
3. Take the larger absolute value of `(1 − H) × d` across the two channels as `s`.
4. Update `p ← max(s, (1 − R) × p)`. Keep `s` for the opening comparison.
5. Form `j = n − 1`. If `s > O` or both `p > C` and `j > 0`, set `n = N`. Otherwise, set `n = j − 1`.
6. If `n ≥ 0`, update `g ← g + A × (1 − g)`. Otherwise, update `g ← (1 − R) × g`.
7. For each channel, return `(1 − m) × x + (m × x) × g`, where `m` is Dry / Wet.

The first comparison uses the current filtered peak, not the decaying peak. Equality does not trigger either comparison. A new opening during release starts from the current gain. The two decrements on a frame without a refresh give `floor(N / 2)` more attack frames after the last refresh. For example, at 48 kHz, Hold zero gives `N = 5` and two more frames. A timer that subtracts one per frame gives the wrong result.

## Keep the state local

The control thread prepares the coefficients and fixed storage before the audio thread adopts the candidate. Solstice starts with zero histories, peak, and gain, and an expired count. Reset restores that state without allocation. An expired count can stay at `−1` to prevent signed overflow during long silence. The reference counter after a reset during Hold still needs an audio comparison.

`EffectRack::processBlock` runs slots 1 to 6 on FX 1 and slots 7 to 12 on FX 2. The output VCAs precede the lanes. Mixed adds FX 1 to FX 2 before slot 7 and clears the direct FX 1 return. Parallel keeps both returns. Dry joins after the rack, before Preset Level and the live master gain. The two feedback modes retain their existing compile error.

The gate advances once per stereo frame across block splits, MIDI events, and note releases. It belongs to the slot, not a voice. The callback uses the rack's finite sample rules and prepared storage. It never allocates, frees, locks, parses, accesses files, or calls the reference plug-in.

## Prove the sound

The [frozen manifest](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/equator2-effect-fixtures.jsonl) contains `Noise Gate/slot-1/Effect 1 Type/15` and three cases per setting at 0, 0.5, and 1. The eight settings follow the table order. All 25 use Pink Noise, Mixed routing, FX 1, and no case overrides. The zero-mix case proves transparency. The other 24 cases request wet processing.

The historical `slotEnabled` array marks slot 1 off and slot 6 on in all 25 rows. The recipe selects type 15 in slot 1. `host_effect_matrix` checks categories and preset hashes but does not check that array. Keep the frozen inputs intact. Compare `Effect 1 Enabled`, type, all eight settings, source, routing, and bypass between the rebuilt document and host readback. A disabled or different target blocks the proof.

At `c4a391ea`, the trace helper requests `compare Equator2 and Solstice effects`. `tests/host/DifferentialProof.cpp` has no such doctest. Extend the isolated Compressor comparison with an exact Noise Gate selection and a matching report validator. Reject missing, extra, duplicate, or reordered IDs and changed hashes. A single filtered case isolates a fault. It cannot replace the family run.

Use the same stereo timeline at 48 kHz with 512-frame blocks and 4,096 frames of pre-roll. The two notes start at frames 1,024 and 50,176 and end at 24,576 and 73,728. Their velocities are 48 and 112. Compare 98,304 frames after pre-roll and latency compensation.

For the isolated proof, render the empty rack twice from fresh state. Require identical dry repeats and matching source readback and latency for each target. Use `renderRack` to remove the preset gain before the detector and restore it after the rack. Process the pre-roll too. Compare two fresh target renders with the two native rack renders. Require sample-identical native repeats and a transparent zero-mix control.

Report the [strict metrics](differential-parity.md#decide-the-case-outcome) and the isolated residual limit separately from the [close check](../../tools/differential/delay_close.py). The strict residual limit is `1/32768` plus the two measured repeat gaps. Use the close formula, not the delay-specific file reader. For each audible row:

- `E` is the larger aligned stereo residual RMS across the two repeat pairs.
- `B = 10^(outputRmsDb.equator2 / 20)` is the reference RMS.
- A close result requires `E ≤ max(1/32768, 0.0316 × B)`. Absolute peak and side RMS differences must each stay within 0.5 dB.

Reject a silence disagreement, missing evidence, nonfinite measurements, or different native repeats. If both engines are silent, record `silence-pass` separately. Silence gives no field credit. Keep each strict failure and its first failed metric visible even when the close check passes. The family needs 25 close results, no blocked rows, and an audible change for all eight fields.

Run the [end-to-end comparison](differential-parity.md#render-both-engines-the-same-way) with the native source and routing, three fresh repeats per engine, and the campaign anchors. Report its metrics separately. A source mismatch cannot change the isolated limit. Each field needs an `audible-pass` against a control that changes that field alone. If the frozen context masks a change, add an active pair without replacing the frozen row.

For Threshold and Hysteresis, compare rising and falling levels on both sides of each boundary. For Attack, Hold, and Release, measure the gain rise, last refresh, first decay frame, and retrigger. Include a sustained input and gaps long enough to expose the maximum Hold.

For each cutoff, use a low tone and a high tone. Show that a trigger passes both tones. Check the half mix against the dry and wet outputs. Each change must move the native response in the same direction as the reference.

The [ledger](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md) records the revision, runner, reference and manifest hashes, case IDs, repeat gaps, measured errors, bounds, and outcomes. Keep aligned WAV pairs, debugger logs, and the report in a fresh local run folder outside Git. The static observations establish the signal path. The 25 comparisons, eight audible changes, interior timing, and reset comparison remain open.

## Build order

The implementation branch `synth/issue-320-noise-gate` starts with the recipe and state checks. The processor needs the eight resolved settings. The audio comparison needs a working native slot.

1. Extend `host_effect_matrix` and the compiler tests. Check the 25 hashes, active power, explicit and omitted defaults, malformed numbers, dormant settings, and byte preservation.
2. Add the gate to the compiler, rack, and reset path together. Test pulses on either channel, opposite polarities, boundary equality, crossed cutoffs, and retriggers in `tests/synth/EffectRackTests.cpp`.
3. Compare irregular block splits with one continuous timeline at 44.1, 48, and 96 kHz. Compare reset during attack, hold, and release with a fresh rack. Check finite output and zero callback allocations.
4. Exercise all 12 positions, two independent gates, power, bypass, moves, swaps, and a separate Dry signal. Put a mute in slot 7 to distinguish Mixed from Parallel.
5. Run the synth and preset suites and `host_effect_matrix`. Start the host proof with the default and zero-mix control. Run the full family and active pairs. Record the scalar results and add a Changeset.

## Not in this phase

[#272](https://github.com/sabbour/solstice/issues/272) owns rack feedback. [#274](https://github.com/sabbour/solstice/issues/274) owns new live modulation pairs. The existing preset grammar and editor controls stay unchanged.
