# Effect type defaults

This batch gives the native defaults of all 16 effect types in two saves. Each save starts from `init MPE` and puts one type in each slot. The type number is the same as the slot number in `01` and is the slot number plus 12 in `02`. The operator touched no knob, so each added value is a native default.

| Export | Slots | Types |
| --- | --- | --- |
| `01-types-1-to-12` | 1 to 12 | Bitcrusher, Simple Dist, EQ, Chorus, Simple Delay, Model Delay, Grain Delay, Room Reverb, Big Reverb, Filter, Compressor, Model Dist |
| `02-types-13-to-16` | 1 to 4 | Flanger, Phaser, Noise Gate, Utility Gain |

## What the exports show

Each slot with a type gets `Effect N Type` with the type number, `Effect N Enabled` `1.0`, and `categoryId` with the type number and `modified="1"` on its slot tag. `EFFECT_CHAIN` gets `modified="1"`. The slots without a type keep `categoryId="0" modified="0"`.

Equator2 adds the settings as new `PARAM` records after the last record of the root. The records of one slot stay together, and the slots follow in ascending order. The table gives the records of each type in the order that Equator2 writes them. Each ID starts with `Effect N`.

| Number | Type | Records | Setting IDs and native defaults in file order |
| ---: | --- | ---: | --- |
| 1 | Bitcrusher | 6 | `Bitcrusher Drive` 0.0, `Crush` 0.0, `Reduce` 0.0, `Tone` 1.0, `Dry / Wet` 1.0, `Level` 1.0 |
| 2 | Simple Dist | 7 | `Simple Distortion Drive` 0.2, `Bass` 0.5, `Tone` 1.0, `Fuzz` 0.75, `Bite` 0.2, `Dry / Wet` 1.0, `Level` 0.4 |
| 3 | EQ | 15 | `EQ Frequency 1` 0.1667, `EQ Gain 1` 0.0, `EQ Q 1` 0.2, then the same three for bands 2 to 5. The band frequencies are 0.1667, 0.3333, 0.5, 0.6667, and 0.8333. |
| 4 | Chorus | 4 | `Chorus Depth` 0.3, `Speed` 0.3, `Stereo Width` 0.5, `Dry / Wet` 0.25 |
| 5 | Simple Delay | 8 | `Delay Left Length` 0.25, `Simple Delay Left Feedback` 0.1, `Simple Delay Left Wet` 0.6, `Delay Right Length` 0.25, `Simple Delay Right Feedback` 0.1, `Simple Delay Right Wet` 0.6, `Delay BPM Sync Enabled` 0.0, `LR Delay Link Enabled` 1.0 |
| 6 | Model Delay | 16 | `Delay Left Length` 0.25, `Delay Right Length` 0.25, `Delay BPM Sync Enabled` 0.0, `LR Delay Link Enabled` 1.0, `Model Delay Model` 0.0, `Ping Pong Enabled` 0.0, `LPF Frequency` 1.0, `HPF Frequency` 0.0, `Input Gain` 0.0, `Drive` 0.0, `Slew` 0.5, `Feedback` 0.1, `Crossover` 0.0, `Tone` 1.0, `Width` 1.0, `Dry / Wet` 0.5 |
| 7 | Grain Delay | 12 | `Delay BPM Sync Enabled` 0.0, `Grain Delay Time` 0.1158, `Rate` 0.2, `Density` 0.6, `Tilt` 0.5, `Spread` 0.5, `Detune` 0.0, `Pitch` 1.0, `Width` 0.4, `Dry` 1.0, `Wet` 0.4, `Feedback` 0.15 |
| 8 | Room Reverb | 4 | `Room Reverb Delay` 0.15, `Size` 0.1, `Damping` 0.7, `Dry / Wet` 0.25 |
| 9 | Big Reverb | 10 | `Big Reverb Room Size` 0.5, `Decay` 0.7, `Density` 0.14, `Damping Gain` 0.8, `Damping Frequency` 0.78, `Pre Delay` 0.33, `Early Gain` 0.75, `Late Gain` 0.75, `Stereo Width` 0.6, `Dry / Wet` 0.4 |
| 10 | Filter | 14 | `Filter Type` 7.0, `Cutoff` 1.0, `Resonance` 0.0, `Drive` 0.0, `Comb Delay` 0.5, `Comb Mix` 0.0, `Comb Feedback` 0.0, `Waveshaper Bias` 0.0, `Waveshaper Level` 1.0, `Tone Enabled` 0.0, `Tone Post Mode Enabled` 0.0, `Tone HPF` 0.0, `Tone LPF` 1.0, `Dry / Wet` 1.0 |
| 11 | Compressor | 7 | `Compressor Attack` 0.2001, `Release` 0.6957, `Ratio` 0.2169, `Threshold` 0.8, `Out Gain` 0.2857, `In Gain` 0.2857, `Dry / Wet` 1.0 |
| 12 | Model Dist | 7 | `Model Distortion Drive` 0.2, `Kind` 2.0, `Low Cut` 1.0, `High Cut` 0.0, `Input Gain` 0.3, `Output Gain` 0.9, `Dry / Wet` 1.0 |
| 13 | Flanger | 8 | `Flanger Rate` 0.41, `Depth` 0.25, `Position` 0.3, `Feedback` 0.65, `Stereo Width` 1.0, `Phase` 0.0, `Mode` 0.0, `Dry / Wet` 0.5 |
| 14 | Phaser | 9 | `Phaser Pitch` 0.5663, `Resonance` 0.3, `Depth` 0.5208, `Rate` 0.36, `Phase Offset` 0.0, `Dry / Wet` 0.5, `Sync` 1.0, `Feedback` 0.0, `Stages` 2.0 |
| 15 | Noise Gate | 8 | `Noise Gate Attack` 0.045, `Hold` 0.0, `Release` 0.315, `Threshold` 0.5, `Hysteresis` 0.0, `Dry / Wet` 0.5, `Low Pass` 1.0, `High Pass` 0.0 |
| 16 | Utility Gain | 6 | `Utility Gain` 0.5, `Pan` 0.0, `Width` 0.5, `Phase Shift L` 0.0, `Phase Shift R` 0.0, `Output Config` 0.0 |

The table rounds the defaults to four places. `structural.json` gives the exact tokens in `nativeDefaults`.

The three delay types share setting IDs without a type prefix. Simple Delay and Model Delay both write `Delay Left Length`, `Delay Right Length`, `Delay BPM Sync Enabled`, and `LR Delay Link Enabled`. Grain Delay writes `Delay BPM Sync Enabled` as its first record. Each slot writes its own copy with its own slot number. Equator2 writes no `EQ Type N` record. The EQ type gives each band only `Frequency`, `Gain`, and `Q`.

## How the batch was made

The operator loaded the user preset `init MPE` in Equator2 2.5.1. Its bytes match `../../init-mpe.equatorpreset`, which is the before export of both pairs. For each slot, the operator clicked the body of the empty card through pointer input and clicked the type tile in `SELECT EFFECT TYPE`. Then the operator used Save As and moved the export out of the My presets folder.

`structural.json` lists each pair with its gesture and edit kind. `tools/schema/structural_fixtures.py` computes the other facts from the bytes.
