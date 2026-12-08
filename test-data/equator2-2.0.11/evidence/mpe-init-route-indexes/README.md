# Route destination indexes

This batch shows which setting each route destination index reaches in Equator2. A route writes its destination as `<module>:<index>`, for example `Effect 3:82`. The index is a number, so the preset alone does not tell which setting the route modulates. Equator2 shows the setting name of each route in its MOD MATRIX. This batch records that name for each index.

## What the batch shows

An effect index is global. Each index names one setting of one effect type, and the same index gives the same name in every slot and for every slot type. The 16 effect types use the indexes 0 to 121. Index 102 has no setting, so Equator2 shows no row for a route to `Effect N:102`.

A route can point to an index of a different effect type. For example, a route to `Effect 1:13` on a Bitcrusher slot shows `Effect 1 - Chorus Depth`. The Bitcrusher has no Chorus Depth setting, so the route has no setting to modulate in that slot. Thus an index is a valid destination for a slot only when the index belongs to the effect type in that slot. `route-indexes.json` lists 121 such pairs of type and index in `effectIndexes`.

Equator2 shows its own names in the MOD MATRIX. Many names differ from the `PARAM` setting. For example, Equator2 shows `Bitcrusher Blend` for `Bitcrusher Dry / Wet` and `Model Delay XFeedback` for `Model Delay Crossover`. Each entry in `effectIndexes` gives the shown name and the `PARAM` setting of the same control.

| Type | Indexes | Shown names in index order |
| --- | --- | --- |
| 1 Bitcrusher | 0 to 5 | Drive, Crush, Reduce, Tone, Blend, Level |
| 2 Simple Dist | 6 to 12 | Distortion Drive, Bass, Tone, Fuzz, Bite, Blend, Level |
| 4 Chorus | 13 to 16 | Depth, Speed, Width, Wet |
| 5 Simple Delay | 17 to 22 | Delay Time Left, Delay Feedback Left, Delay Level Left, then the same three for Right |
| 6 Model Delay | 23 to 32 | LPF Frequency, HPF Frequency, Input Gain, Slew, Feedback, XFeedback, Tone, Width, Mix, Drive |
| 7 Grain Delay | 33 to 43 | Time, Rate, Density, Tilt, Spread, Detune, Pitch, Width, Dry, Wet, Feedback |
| 8 Room Reverb | 44 to 47 | Reverb Delay, Size, Damp, Wet |
| 9 Big Reverb | 48 to 57 | Room Size, Decay, Density, Damping Gain, Damping Freq, Pre Delay, Early Gain, Late Gain, Width, Mix |
| 10 Filter | 58 to 67, 121 | Cutoff, Resonance, Drive, Comb Delay, Comb Mix, Comb Feedback, Waveshaper Bias, Waveshaper Level, Tone HPF, Tone LPF, and Mix at 121 |
| 11 Compressor | 68 to 74 | Attack, Release, Threshold, Ratio, In Gain, Out Gain, Mix |
| 12 Model Dist | 75 to 80 | Model Distortion Drive, Low Cut, High Cut, Input Gain, Output Gain, Mix |
| 3 EQ | 81 to 95 | EQ Freq 1, EQ Gain 1, EQ Q 1, then the same three for bands 2 to 5 |
| 13 Flanger | 96 to 101, 103 | Frequency, Depth, Position, Feedback, Spread, Phase, and Mix at 103 |
| 14 Phaser | 104 to 109 | Pitch, Resonance, Depth, Rate, Phase, Mix |
| 15 Noise Gate | 110 to 117 | Attack, Hold, Release, Threshold, Hysteresis, Mix, Low Pass, High Pass |
| 16 Utility Gain | 118 to 120 | Utility Gain, Pan, Width |

The stepped settings, for example `Filter Type`, `Model Distortion Kind`, and `Phaser Stages`, have no index. The destination menu of a Flanger slot also offers `Flanger Mode`, but no index from 0 to 121 shows that name. This batch does not give the index that Equator2 writes for `Flanger Mode`.

The other modules also use global indexes. The source indexes cover all source types, so a Noise index on a Wavetable source shows its Noise name.

| Destination | Indexes and shown names |
| --- | --- |
| `Amp Envelope`, `Envelope 2` | 0 Attack, 1 Decay, 2 Sustain, 3 Release, 4 Level, 5 Pluck Off Level, 6 Pluck Off Width |
| `LFO 2` | 0 Frequency, 1 Level, 2 Fade |
| `Math 1` | 0 Source 1, 1 Source 2, 2 Scale Factor, 3 Quantise Resolution, 4 Lag Amount |
| `Multi-mod 1` | 0 Frequency, 1 Level |
| `Source 1` | 0 Level, 1 Coarse, 2 Fine, 3 Pan, 4 Wavetable Offset, 5 Wavetable Pulse Width, 6 Wavetable Symmetry, 7 Wavetable Unison, 8 Wavetable Detune, 9 Wavetable Stereo Spread, 10 Wavetable FM Amount 1, 11 Wavetable FM Amount 2, 12 Wavetable Ring Mod Amount, 13 Noise Width, 14 Noise Density, 15 Granular Rate, 16 Granular Position, 17 Granular Grain Width, 18 Granular Grain Tilt, 19 Granular Grain Shape, 20 Granular Frequency Random Depth, 21 Granular Start Position Random Depth, 22 Granular Stereo Width, 23 Granular Sampler Index, 24 Granular Scan Rate, 25 Granular Grain Direction, 26 Sampler Start Offset |
| `Filter 1`, `Source 1 Filter` | 0 Cutoff, 1 Resonance, 2 Drive, 3 Comb Delay, 4 Comb Mix, 5 Comb Feedback, 6 Waveshaper Bias, 7 Waveshaper Level, 8 Tone HPF, 9 Tone LPF |
| `Filter 2` | 0 Cutoff, 1 Resonance |
| `Source 1 Mixer Gain`, `Ring Modulator Mixer Gain` | 0 Filter 1, 1 Filter 2, 2 FX 1, 3 FX 2, 4 Dry. Equator2 shows the modules as `Source 1 Routing` and `Ring Modulator Routing`. |
| `Filter 1 Mixer Gain`, `Output Mixer Gain` | 0 FX 1, 1 FX 2, 2 Dry. Equator2 shows the modules as `Filter 1 Routing` and `Output Routing`. |
| `FX Routing Gain` | 0 Feedback. Equator2 shows the module as `FX Routing`. |

Equator2 shows no row for `Math 1:5`, `Multi-mod 1:2`, and `Source 1:27` to `Source 1:29`. These indexes are not destinations.

The AMOUNT column shows half of the stored `weight` for EQ Gain, Comb Mix, Comb Feedback, Utility Pan, and the source Coarse, Fine, Pan, and Wavetable Symmetry. The `amount` field of each route gives `full` or `half`. The MOD MATRIX names also differ from the preset names for Wavetable Offset at index 4, Granular Grain Width at index 17, and Granular Frequency Random Depth at index 20.

## How the batch was made

A program made the four input presets from repository fixtures. Each input adds `CONNECTION` records from `LFO 1:0` before the three `Output Mixer Gain` routes of its start preset and gives the root a new `uuid`. The program added no other change.

| Input | Start preset | Routes |
| --- | --- | ---: |
| `a-effect-types-1-to-12` | `../mpe-init-effect-defaults/01-types-1-to-12` | Each index of types 1 to 12, on the slot of that type |
| `b-effect-types-13-to-16` | `../mpe-init-effect-defaults/02-types-13-to-16` | Each index of types 13 to 16, on the slot of that type |
| `c-effect-1-all-indexes` | `../mpe-init-effect-defaults/01-types-1-to-12` | `Effect 1:0` to `Effect 1:121` on the Bitcrusher slot |
| `d-other-destinations` | `../../init-mpe` | Envelope, LFO, Math, Multi-mod, source, filter, and mixer indexes |

Each route has its own `weight`, an odd multiple of `0.0001`. Half of one weight is never equal to another weight, so the amount of a row identifies its route. The operator loaded each input in Equator2 2.5.1 and recorded the MOD MATRIX row and amount for each route. The operator also checked the destination menu names for each effect slot and for the other modules.

## Check and planner table

`tools/schema/route_indexes.py --check` reads `route-indexes.json` and the input bytes. The check fails if a hash or a route differs from the bytes. It also fails if a route to an index shows a different name in a different input. Each entry in `effectIndexes` needs a route on a slot of its type and the `PARAM` record of its setting in that input. `tools/repo/checks.ps1` runs the check.

`route_indexes.py --write` writes `src/preset/RouteIndexes.inc` from `effectIndexes`. The structural planner uses this table. `planModMatrixAdd` accepts `Effect N:<index>` only when the index belongs to the type in slot N. `planEffectMove` moves a route only when its index belongs to the type of the moved effect.
