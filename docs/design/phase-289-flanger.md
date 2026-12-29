# Phase 289 design: native Flanger

Issue: [#289](https://github.com/sabbour/solstice/issues/289).
Spec: [Native effects](../specs/SYNTH_ENGINE.md#native-phaser-model-distortion-and-flanger).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).
Parent: [Three native effects](phase-286-effects.md#slice-c-flanger).

## What this phase delivers

A player can hear the same Flanger sweep in the desktop application and Solstice VST3. A second Flanger keeps its own sweep and tail. This matters for **Sychronized**, the example from the [35 files](phase-286-effects.md#starting-point) that first failed at type 13.

## Starting point

At `c4a391ea`, `EffectType` names Flanger, but `compileEffects` rejects an active slot and `SlotState` lacks the processor. The [frozen manifest](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/equator2-effect-fixtures.jsonl) records this rejection for all 24 Flanger cases.

The local prototype on `4a6bc611` includes uncommitted changes. Its indexed run `flanger-isolated-20261215T213455_584-0800` covers `Flanger/slot-1/Effect 1 Type/13` twice. The paired dry and empty rack audio hashes match. Both latencies are zero. The largest aligned stereo residual is `2.31419e-7` RMS. Peak and side RMS differ by `0.00001832` and `0.00000111` dB.

The runner SHA-256 is `5BCC729DEE1E2B56A17F913E845F248F9D6D449CE072B5490D114ECEBF4A12C4`.
The evidence SHA-256 is `834A03ED0948C7C310695F085DA92D5C3C14277534FACAD844FD3639A61A5E9E`.
The next run, `flanger-isolated-20261215T213552_703-0800`, left 80 WAV files without an index. It supplies no family result. The prototype also groups the Position and feedback products differently from the reference. The equations below preserve the reference order.

## Compile the slot

The worker reads the [active slot](phase-286-effects.md#read-the-active-slot) in `src/synth/RuntimePreset.cpp`. It copies `Effect N Flanger <setting>` into `FlangerConfig` in `EffectSlotConfig`. The seven continuous values use `unit`. Mode uses `toggle`. A fractional Mode or a value outside 0 and 1 gives `UnsupportedEffectSetting` and the one-based slot. A malformed number fails [import](../specs/PRESET_FORMAT.md#stored-numbers).

The table pairs the [2.0.11 defaults](../../src/preset/StructuralDefaults.inc) with the control updates in the local Equator2 2.5.2 AMD64 module. All addresses are hexadecimal offsets from the module base. The reference SHA-256 is `CE44F48D4A9FDE9272E8AF87702786659A3354F55AF9BB3F4F6DF3DAD1233280`.

The local binary analysis database records a 19,181,296-byte image. The pinned module has 19,234,600 bytes. Use the pinned module for these addresses. A parameter name in the database cannot identify the active processor.

| Setting | Absent value | Update RVA | Quantity |
| --- | ---: | --- | --- |
| Rate | 0.4099999964237213 | `226639` | Frequency in Hz |
| Depth | 0.25 | `226681` | Sweep span |
| Position | 0.300000011920929 | `2266B8` | Lower target in seconds |
| Feedback | 0.6499999761581421 | `2266FE` | Return and input gains |
| Stereo Width | 1.0 | `226735` | Share of the opposite moving tap |
| Phase | 0.0 | `22676C` | Right offset in cycles |
| Mode | 0.0 | `2267A3` | Moving tap polarity |
| Dry / Wet | 0.5 | `2267C2` | Output blend |

The internal control order runs from 96 through 103. It differs from the [route evidence](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md). The first six destinations use `Effect N:96` through `Effect N:101`, and Dry / Wet uses `Effect N:103`. The internal Mode update at 102 supplies no route index. A move preserves each suffix and changes the slot number. Existing rules for unsupported routes still apply.

## Prepare the delay and clock

`EffectRack.cpp` prepares one state per enabled Flanger on the control thread. The control updates call `822DA0`. Rate also uses `6AB010`. The following equations use binary32 values at each operation, including the logarithms and powers. A fused multiply-add or a different order can shift a fractional tap after many frames.

```text
fs    = prepared sample rate in Hz
M     = max(2, fs * 0.01)
base  = clamp(fs * (Position * 0.01), 0, M)
span  = M * Depth
k     = log(5 / 0.1) / log(2)
Hz    = pow(pow(2, k), Rate) * pow(2, log(0.1) / log(2))
step  = clamp(Hz / fs, 0, 1)
slew  = min(1, 8 * step)
fb    = sqrt(Feedback)
gain  = sqrt(1 - 0.95 * fb)
hp    = min(1, 251.32742309570312 / fs)
sign  = +1 for Mode 0, -1 for Mode 1
cross = 0.5 - 0.5 * Stereo Width
same  = 1 - cross
mix   = Dry / Wet
```

Rate 0 still advances the clock. Rate 0.5 gives about 0.7071 Hz. No beat division or host tempo enters the calculation. A tempo change leaves the increment and phase intact.

Preparation at `822F80` calls `323B80` for each channel. Each ring holds the smallest power of two `n` at least `1 + floor((M + M) + 4)`. The lower target, sweep span and interpolation samples fit before the next wrap. The rack limit of 384 kHz gives at most 8,192 floats per channel, or 768 KiB for 12 stereo slots.

Preflight this bound before allocation. Keep the existing budget for the other delays. A failed preparation leaves the previous rack active.

## Process one stereo frame

The processor at `8230A0` uses a shared write index `w` and phase `p`. The loop at `823190` advances both before the first read. It advances once per stereo frame, including silence and pre-roll. The right offset does not accumulate in `p`.

```text
w = (w + 1) modulo n
p = fmod(p + step, 1)
leftPhase  = p
rightPhase = fmod(p + Phase, 1)
```

Each channel converts its phase `x` to a piecewise quadratic wave. A sine wave changes the time that the tap spends near the ends. The delay follows the target from zero instead of starting at the lower target.

```text
a = abs(x * 6.2831854820251465)
a = clamp(a - trunc(a * 0.15915493667125702) * 6.2831854820251465,
          0, 6.283185005187988)
q = trunc(a * 0.6366197466850281)
t = [a, 3.1415927410125732 - a, a - 3.1415927410125732, 6.283185005187988 - a][q]
wave = (1 - (t * t) * 0.40528473258018494) * [1, -1, -1, 1][q]
target = (0.5 * (wave + 1)) * span + base
delay = delay + (target - delay) * slew
```

The reads at `8233CE` through `823602` precede both ring writes. Each index wraps modulo `n`, including negative indices. `floor` keeps the fractional part in `[0, 1)` across zero. Each channel reads its own history `H`. The constants `oneThird` and `oneSixth` are the binary32 values of `1/3` and `1/6`.

```text
r = (float(w) - delay) - 2
i = floor(r)
u = r - i
(a, b, c, d) = (H[i-1], H[i], H[i+1], H[i+2])
A = 0.5 * (b - c) + (d - a) * oneSixth
B = 0.5 * (c + a) - b
C = ((c - a * oneThird) - b * 0.5) - d * oneSixth
T = sign * (((A * u + B) * u + C) * u + b)
F = H[w-2]
```

At 48 kHz, the defaults give `n = 1024`, `base = 144`, `span = 120`, and `step ≈ 1.03594448e-5`. The first frame gives `w = 1`, `delay ≈ 0.02187915`, and `r ≈ -1.0218792`. The four indices are 1021, 1022, 1023, and 0. The fixed tap uses 1023.

The output stores at `823672` and `8236F7` combine the moving tap `T` and the fixed tap `F`. Width acts on the moving taps alone. Both outputs use the original slot inputs `L` and `R`.

```text
outL = L * (1 - mix) + ((TR * cross + TL * same) + FL) * (0.5 * mix)
outR = R * (1 - mix) + ((TR * same + TL * cross) + FR) * (0.5 * mix)
```

Each channel returns its signed tap before the width blend. The input gain decreases as feedback increases. The processor limits the sum, shapes it, and removes DC before the stores at `82379D` and `8237C3`. Neither the fixed tap nor the output mix feeds the ring.

```text
v = input * gain + fb * T
x = 0.5 * (abs(v + 2) - abs(v - 2))
y = ((abs(x) * 0.0625 - 0.25) * (x * x) + 1) * x
z = y - dc
dc = dc + hp * z
H[w] = z
```

## Keep the tail in its lane

Reset at `823050` restores zero history, `w`, `p`, both delays and both DC states. It reapplies the settings, including Phase. A valid-frame count can make old ring entries read as silence without a large clear. The callback keeps this state across blocks, MIDI splits and note releases. It performs no allocation, deallocation, parsing, locking or file access.

All eight reads contribute to `effectsIdentity`. An unrelated live edit can retain the rack. A replacement with different effect settings uses the new prepared rack. A coefficient update within one processor does not reset the clock.

The existing [rack order](phase-286-effects.md#keep-the-rack-state-local) applies the output gains first. Slots 1 through 6 process FX 1. In Mixed, FX 1 joins FX 2 before slot 7 and loses its direct return. In Parallel, slots 7 through 12 receive FX 2 alone. Dry joins after the rack. Slot power off and rack bypass pass the input unchanged. Local feedback never selects a rack feedback mode.

## Build order

The implementation follows the [shared effect slices](phase-286-effects.md#build-order). First add the compiler mapping, `SlotState` dispatch and reset together. Then extend the family selectors and validator. Keep the installed audit result separate from the family result.

### Exercise the rack

`SourceProcessorTests.cpp` compares omitted and explicit defaults, distinct settings in two slots, clamped continuous values, invalid Mode, dormant records and failed replacement. `EffectRackTests.cpp` compares the first frame and fractional reads across wrap with the equations. With Position and Depth at zero, Mode 1 cancels the two taps at full width and full mix. A pulse with nonzero Position separates the taps and exposes the inverted feedback on later returns.

Use unequal channel pulses for Width 0, 0.5 and 1. Compare Phase 0, 0.5 and 1 across the cycle boundary. Use a quarter mix to check the blend between the frozen values. Run Rate 0 for at least 12 seconds at 48 kHz to include a full cycle. Compare identical timelines at 90 and 150 BPM and across a tempo change.

At Feedback 1, test both modes at the minimum and maximum targets. Check finite output through release and reset during the tail. Compare a fresh rack with reset and irregular block splits at 44.1, 48 and 96 kHz. Check the maximum storage bound and zero callback allocations. Repeat the [12-slot tests](phase-286-effects.md#tests-in-each-slice), including moves, swaps and a slot 7 mute.

### Capture the missing comparisons

`host_effect_matrix` must regenerate all 556 inputs. `DifferentialProof.cpp` and `tools/differential/parity_run.py` must select exactly the following 24 IDs in manifest order. The prefix is `Flanger/slot-1/Effect 1 `. Each setting follows `Flanger ` and ends with `/` plus its value.

| Suffix or setting | Values in order | Rows |
| --- | --- | ---: |
| `Type/13` | Default slot | 1 |
| Rate, Depth, Position, Feedback, Stereo Width, Phase | `0`, `0.5`, `1` per setting | 18 |
| Mode | `0`, `1` | 2 |
| Dry / Wet | `0`, `0.5`, `1` | 3 |

The manifest SHA-256 is `BBC19E939892CFF2580EB8055C182EC9CDD2E0C80E129DAF3DC904794C5DED06`. Reject changed hashes, UUIDs, overrides, missing rows, duplicates, extras and reordering. The historical `slotEnabled` array marks slot 1 false. `planEffectType` writes `Effect 1 Enabled = 1.0` for this change from Empty. Check the generated record, compiled slot and reference readback instead of replaying that array. Check type 13, all eight values, source, routing and bypass on every repeat.

Use the [shared timeline](differential-parity.md#render-both-engines-the-same-way) for three fresh repeats per engine. The Pink Noise source uses Width 0.5 and feeds FX 1 through the Amp Envelope route. Process all 4,096 pre-roll frames, including MPE setup at frame 512. Use 512-frame blocks at 48 kHz. The four MIDI offsets are 1,024, 24,576, 50,176 and 73,728 after pre-roll. Measure 98,304 frames after pre-roll and latency.

For the 23 wet cases, make a paired reference preset by changing just Dry / Wet to zero. Check the paired input against the empty rack and require matching latency and source readback. In `renderRack`, remove the preset gain, process the entire paired signal from frame zero and restore the gain once. Starting at the trimmed WAV loses 4,096 clock steps. The zero-mix case must reproduce its input and match the empty rack. The end-to-end run uses native synthesis and routing for all 24 cases.

Each of the eight settings needs an [audible control](differential-parity.md#decide-the-case-outcome) that changes just that setting. Compare Phase 0 with 0.5 because 1 wraps by a full cycle. If Width lacks an audible change, repeat Width 0 and 1 with Phase 0.5 and full mix. Keep these additional controls outside the frozen set.

If a row diverges, locate the first different frame in the paired comparison. Capture that frame and its predecessor in one fresh offline run of the failing ID. Record the repeat, project frame, latency, phase, delays, tap indices, fractions, tap values, DC states, inputs and outputs. Compare the first differing quantity with the corresponding RVA before changing a coefficient.

The [trace helper](../../.github/skills/vst3-dsp-trace/SKILL.md) targets the final stereo sum at `87FB2`, not the Flanger stores. Its generic doctest is absent at `c4a391ea`. The isolated selector needs its own capture layout for the Flanger loop at `823190`. At entry to `8230A0`, the state starts at the coefficient object plus `0x28`. Select the project frame from the aligned frame plus pre-roll and measured latency. Use the actual repeat order, including the dry controls. Keep the binary analysis database, debugger logs and audio local.

### Decide the result

Both runs require the [fixed metrics](differential-parity.md#decide-the-case-outcome), complete readback, finite audio and sample-identical native repeats. Preserve the first failed metric and the original strict result. For each isolated wet row, `E` is the largest aligned stereo residual RMS across the three pairs. The strict limit is `E < 1/32768`.

The close check uses the [existing delay limits](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#model-delay-tap-and-input-clock). It changes the isolated residual test alone. Peak and side RMS each have an additional absolute difference limit of 0.5 dB.

```text
referenceRms = 10^(outputRmsDb.equator2 / 20)
closeLimit   = max(1/32768, 0.0316 * referenceRms)
close        = E <= closeLimit and abs(peakDb difference) <= 0.5
               and abs(sideRmsDb difference) <= 0.5
```

A close family match requires all 23 wet rows, transparent zero mix, all 24 end-to-end rows and eight audible controls. A missing input, repeat or anchor blocks proof. A strict failure stays visible even for a close match. Report both totals, hashes, repeat bounds, worst rows and first failures in the effect ledger. Keep each indexed run outside Git. Repeat the Phaser and Model Distortion comparisons on the integrated revision.

The [common audit](../../CONTRIBUTING.md#local-preset-compatibility) currently stops at compilation in `tests/editor/PresetAudit.cpp`. Extend it to compare the original bytes with an unedited save in memory and render through release after asset resolution. Scan the same installed library before and after the change. Report **Sychronized** by path with finite stereo output and audible signal. A later route, asset or render failure remains a file failure.

## Not in this phase

[#272](https://github.com/sabbour/solstice/issues/272) owns rack feedback modes. [#274](https://github.com/sabbour/solstice/issues/274) owns additional live modulation routes.
