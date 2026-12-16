# Phase 323 design: Utility Gain in both effect lanes

Issue: [#323](https://github.com/sabbour/solstice/issues/323), part of [#273](https://github.com/sabbour/solstice/issues/273).
Spec: [Process voices and effects](../specs/SYNTH_ENGINE.md#process-voices-and-effects).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

You can open a preset with Utility Pan away from center in the desktop application and Solstice VST3. The same stereo balance follows the effect when you move it between lanes.

## Starting point

At `c4a391ea`, `compileEffects` in `src/synth/RuntimePreset.cpp` already compiles type 16. It combines Gain with a fixed center factor and builds a stereo matrix for Width, Output Config and both polarity switches. `SlotState` in `src/synth/EffectRack.cpp` applies that matrix to both original input samples. The missing setting is Pan. The compiler rejects `abs(Pan) >= 1e-7` in an active slot and treats smaller values as center.

The [rack measurements](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#rack-transfer-follow-up) establish the center response and reject a sine and cosine fit. The frozen Pan cases cover the ends and center. Those three positions cannot distinguish curves that agree at these points.

## Read the active slot

The [slot records](../specs/PRESET_FORMAT.md#structural-blocks) use `Effect N Type` and `Effect N Enabled` for slots 1 through 12. An enabled type 16 reads `Effect N Utility <setting>`. These are the [exported defaults](../../test-data/equator2-2.0.11/evidence/mpe-init-effect-defaults/structural.json), [readback ranges](../../test-data/equator2-2.0.11/evidence/vst3-effect-readback/readback.json) and [destination indexes](../../src/preset/RouteIndexes.inc).

| Setting | Stored range | Default | `Effect N:` index | Frozen values |
| --- | --- | ---: | ---: | --- |
| Gain | 0 to 1 | 0.4999999701976776 | 118 | 0, 0.5, 1 |
| Pan | −1 to 1 | 0 | 119 | −1, 0, 1 |
| Width | 0 to 1 | 0.5 | 120 | 0, 0.5, 1 |
| Phase Shift L | 0 or 1 | 0 | None | 0, 1 |
| Phase Shift R | 0 or 1 | 0 | None | 0, 1 |
| Output Config | Integer 0 to 3 | 0 | None | 0, 1, 2, 3 |

The worker clamps finite continuous values to these ranges. A missing field uses its default. An explicit zero stays zero. Invalid numeric tokens fail [import](../specs/PRESET_FORMAT.md#stored-numbers). A fractional or unknown discrete choice gives `UnsupportedEffectSetting` with the full field ID and one-based slot. A failed candidate leaves the last sound active.

The compiler reads all six values through the existing parameter readers so that `effectsIdentity` includes Pan. Empty slots, disabled slots and rack bypass ignore dormant settings. Compilation never writes a default or a clamped value into the file. An unedited save preserves every byte, including unknown records.

## Process one stereo frame

The reference is the AMD64 Equator2 2.5.2 module with the [fixture hash](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/equator2-effect-fixtures.jsonl). Static analysis of its type 16 dispatch gives these image-relative addresses. They identify the observations independently of editor labels.

| Reference RVA | Observation |
| --- | --- |
| `0x210E82`, `0x213188` | Type 16 selects indexes 118, 119 and 120. The targets are linear gain, angle in radians and twice Width. |
| `0x1E0B30`, `0x8FA30`, `0xF9EC00` | The dB range is −100 to +36 with a skew of `2.254249334335327`. |
| `0x23CDD0`, `0x244920`, `0x23EE20`, `0x23F270` | Gain precedes Width. Stereo Pan uses complementary angles and a fourth-degree polynomial on separate channels. |
| `0x2269AC`, `0x2295B0`, `0x242830`, `0x23E0C0` | The output matrix follows Pan. A common `√2` factor precedes independent polarity changes. |
| `0x250100`, `0x1F90A0`, `0x236C9C`, `0x1EBBB0`, `0x2338B0` | The processor prepares linear ramps and resets each current value to its target. |

Let `g`, `p` and `w` denote the three continuous settings. The [Gain curve](../specs/FIELD_VALUES.md) gives the level before the stereo stages. For a positive `g`, the reference evaluates the power through the logarithm and exponential. At zero, it uses the lower dB limit.

```text
d = -100 + 136 × g^(1 / 2.254249334335327)
G = 0 if d <= -100, otherwise 10^(0.05 × d)
L = G × inputL                         R = G × inputR
a = (1 + 2w) / 2                       b = (1 - 2w) / 2
U = a × L + b × R                      V = b × L + a × R
t = ((p + 1) / 2) × (π / 2)
C(x) = 1 - x² × (0.510187924 - 0.0425156616 × x²)
A = U × C(t)                           B = V × C(π / 2 - t)
```

Output Config selects `(A,B)`, `(A,A)`, `(B,B)` or `(B,A)` for 0 through 3. Multiply each selected sample by `√2`. Negate each output whose Phase Shift is 1. Read both inputs before either write. Use separate binary32 operations in this order for sample comparisons. Do not apply the old center factor again.

These calculated gains include `√2` at 0 dB, normal width and stereo output. Negative Pan mirrors the curve. The small negative endpoint comes from float arithmetic. A hard mute on that channel changes the reference samples.

| Pan | Left | Right |
| ---: | ---: | ---: |
| 0 | 0.99202526 | 0.99202526 |
| 0.25 | 0.77465224 | 1.1711024 |
| 0.5 | 0.5286352 | 1.3043768 |
| 0.75 | 0.26577044 | 1.3864862 |
| 1 | −0.00000016858739 | 1.4142135 |

The center calculation gives `0.335190`, `0.992025` and `2.61651` at Gain `0.4`, `0.5` and `0.6`. These agree with the rack measurements. At maximum Gain, the center factor gives about `62.59257`. Keep `finiteSample` for nonfinite results and float overflow. A limiter at unity distorts that signal.

## Keep the state in its slot

Store the linear level in `EffectSlotConfig::utilityGain`. This retains the existing zero-gain test for silent lanes. Replace the combined coefficients with the angle, side multiplier, output selection and two signs. Each prepared Utility slot owns its current values and targets. A fresh load or reset selects the targets immediately and clears pending steps. There is no delay, tail or note-triggered reset.

For a live edit, start from the current gain, angle, side multiplier and four output matrix entries. The rack uses its prepared rate, with a 48 kHz fallback outside 1 to 384,000 Hz or for a nonfinite rate. Each changed target takes `floor(double(float(0.01)) × double(float(sampleRate)))` frames. At 48 kHz this gives 479 frames.

Each step adds `(target - start) / frames` before the sample. The last step uses the exact target. A zero count selects the target immediately. Polarity changes without a ramp. An unchanged target keeps its remaining steps across blocks and MIDI splits.

The existing live handoff retains the rack for an unchanged `effectsIdentity`. For changed settings, copy the prior Utility state at block entry for matching active slots. A replacement, move to a different slot or new preset starts at the new targets. The callback uses fixed storage without allocation, locks, file access or parsing.

The output VCAs precede the lanes. FX 1 uses slots 1 through 6 in order. In Mixed, its result joins FX 2 before slot 7 and has no direct return. Parallel keeps the two returns separate. FX 2 uses slots 7 through 12. Dry joins after the rack, before Preset Level and the live master gain.

A gain of zero in slot 7 cuts both wet paths in Mixed but leaves FX 1 in Parallel. A hard Pan position does not mute a lane. Keep the existing asset checks for every source that can still reach an output.

## Build order and tests

Branch `synth/issue-323-utility-gain` starts with the compiler and rack, then adds the family proof. The implementation PR includes a Changeset and links the scalar results to #323.

1. In `SourceProcessorTests.cpp`, replace the rejection of slot 4 Pan `0.5` with a stereo render. Check the default level of 1 before Pan and `0.9920253` after Pan. Keep rejection and bypass tests with an invalid discrete choice. Compare missing and explicit defaults, clamped extremes, malformed values, silent-lane asset checks and byte-identical saves.
2. In `EffectRackTests.cpp`, use left and right impulses, equal and opposite channels, and unequal stereo input. Cover the table in both directions and all four output choices with all four polarity pairs. With input `(1,0)`, Width 1, Pan `0.5`, Gain `0.5`, Config 1 and right inversion, expect approximately `(0.792953,-0.792953)`. This distinguishes Pan before selection from Pan after selection.
3. Compare one block with irregular splits across a live change and reset during a ramp. Check 44.1, 48 and 96 kHz, two independent slots, silence, high finite peaks and zero callback allocations.
4. Exercise every position, both lanes, bypass, power, add, replace, remove, move and swap. A swap with a nonlinear slot exposes an order error. A move preserves power, settings and destination indexes under the new slot number.

## Prove all 18 cases

The frozen family has one `Effect 1 Type/16` row and the 17 values in the settings table. Its ID prefix is `Utility Gain/slot-1/Effect 1 `. All 18 rows have empty overrides. `host_effect_matrix` must rebuild all 556 original hashes and check that each Utility row compiles and renders. A dedicated selector in `DifferentialProof.cpp` and validator in `tools/differential/parity_run.py` must reject missing, extra, duplicate or reordered family IDs.

The 12 `Rack/slot-N/Effect N Enabled/1` controls show that `slotEnabled` and `slotCategories` use different orders. For slots 1 through 12, the one-based positions in `slotEnabled` are `6,1,5,2,4,9,3,10,11,12,7,8`. The sixth entry is true for all 18 Utility rows. `buildEffectPreset` calls `planEffectType`, which sets `Effect 1 Enabled` to 1. Check that named parameter, the compiled slot and reference readback against the active recipe. If power, type, setting, routing, source or paired input latency differs, block the row.

Use the [fixed MIDI protocol](differential-parity.md#render-both-engines-the-same-way) with three fresh renders per engine. The Pink Noise source uses Width `0.5`, FX 1 and Mixed routing. Keep the 48 kHz rate, 512-frame blocks, 4,096-frame pre-roll and 98,304 aligned frames. Feed the paired empty-rack reference into the native rack for the isolated comparison. Compare the full native source path separately. An upstream error must stay visible.

Report the following results separately. A missing repeat, nonfinite sample, changed input or invalid readback cannot pass. Native repeats must be bit-identical. One-sided silence fails. Gain zero must give silence in both engines.

| Result | Rule for each comparison |
| --- | --- |
| Exact | All aligned stereo samples match bit for bit across engines in every pair. |
| Strict | All [fixed metrics](differential-parity.md#decide-the-case-outcome) pass. The largest isolated stereo residual RMS is below `1/32768`. |
| Close | Each pair has residual RMS at most `max(1/32768, 0.0316 × reference RMS)`. Absolute peak and side RMS differences stay within `0.5 dB` each. |

The [close rule](../../tools/differential/delay_close.py) uses the original allowance without a repeat adjustment. Take the RMS of both interleaved channels over the full aligned interval for the residual and reference level. Use the same level floors as the fixed metrics for zero side energy. Report silence separately at a peak of at most `1/32768`. Bypass and disabled slots must pass the input unchanged.

Acceptance requires 18 passes in each comparison: exact or close for audible rows and a silence pass for Gain zero. Keep strict failures and their first failed metrics visible. Each setting also needs an `audible-pass` against a one-field control. For swaps and inversion, compare signed channel samples as well as levels. If a context hides a change, add a separate asymmetric control without replacing the frozen row. Include Pan at `±0.25`, `±0.5` and `±0.75` and the combined order test.

The [effect ledger](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md) records the revision, runner, reference and manifest hashes, repeat results, errors, control directions and counts. Keep audio and traces local. [#272](https://github.com/sabbour/solstice/issues/272) owns both feedback routing modes. [#274](https://github.com/sabbour/solstice/issues/274) owns new live modulation routes. Their existing diagnostics stay in place.
