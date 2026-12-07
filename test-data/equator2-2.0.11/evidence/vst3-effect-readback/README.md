# VST3 effect readback

This batch records how the ROLI Studio Player VST3 stores and plays each effect setting. `readback.json` holds the results. `tools/vst3-probe/effect_readback.py` makes the probe presets, runs `solstice-vst3-probe`, and writes the file. The probe hosts the plugin in its own process with no window.

The probe presets come from the two exports of [mpe-init-effect-defaults](../mpe-init-effect-defaults/README.md) and from `init MPE`. Each probe preset changes `PARAM` value tokens and the root `uuid`. Some probe presets also add `PARAM` records after the last record. After each load, the probe writes the plugin state, and the script reads the loaded preset from that state. The plugin writes its own format version `2.0.16` into the state. The checks compare only effect settings.

## Setting list and defaults

After a load, the plugin state holds every setting of all 16 types in each of the 12 slots. A setting that the preset does not hold gets its default. The `init MPE` load thus gives 141 settings for each slot, in the same order and with the same defaults in all 12 slots. Each slot also has `Effect N Type`, `Effect N Enabled`, and the 20 records `Effect N Parameter 1` to `Effect N Parameter 20`. `settings` in `readback.json` gives each setting with its type, default, range, and step. The `equator2Writes` value tells if Equator2 2.5.1 writes the setting when it adds the type.

For each setting that both have, the plugin default is the Equator2 native default as a 32-bit float. The plugin order is the Equator2 file order, with three exceptions:

| Type | Plugin settings | Equator2 records | Difference |
| --- | ---: | ---: | --- |
| EQ | 20 | 15 | The plugin also has `EQ Type 1` to `EQ Type 5` after the `Q` of each band. Equator2 does not write them. |
| Model Delay | 12 | 16 | Equator2 first writes the four Simple Delay settings `Delay Left Length`, `Delay Right Length`, `Delay BPM Sync Enabled`, and `LR Delay Link Enabled`. |
| Grain Delay | 11 | 12 | Equator2 first writes the Simple Delay setting `Delay BPM Sync Enabled`. |

The plugin list has each of these delay settings once, in the Simple Delay type. A slot has one record of each, so Model Delay and Grain Delay use the same records as Simple Delay. In `settings`, a `sharedWithType` value marks such a record.

## Ranges and steps

The script writes -1000 and 1000 to every setting of the types in the two exports. The plugin clamps each value to the nearest end of the range. Then the script writes each end and reads back the same value. The `rangeEnds` record gives the number of these writes and the failed writes. A write of 0.4 gives the step. A continuous setting reads back 0.4, and a stepped setting reads back 0.

Most settings are continuous in `0..1`. These settings are different:

| Settings | Range | Step |
| --- | --- | --- |
| `EQ Gain 1` to `EQ Gain 5`, `Filter Comb Mix`, `Filter Comb Feedback`, `Utility Pan` | `-1..1` | Continuous |
| `Delay BPM Sync Enabled`, `LR Delay Link Enabled`, `Model Delay Ping Pong Enabled`, `Filter Tone Enabled`, `Filter Tone Post Mode Enabled`, `Flanger Mode`, `Phaser Sync`, `Phaser Feedback`, `Utility Phase Shift L`, `Utility Phase Shift R` | `0..1` | 1 |
| `Model Delay Model`, `EQ Type 1` to `EQ Type 5` | `0..2` | 1 |
| `Phaser Stages`, `Utility Output Config` | `0..3` | 1 |
| `Filter Type` | `0..14` | 1 |
| `Model Distortion Kind` | `0..24` | 1 |

## Spot checks

These writes cover one setting of each value form. Each read value is the same as the written value.

| Setting | Written | Read |
| --- | ---: | ---: |
| `Effect 4 Chorus Depth` | 0.25 | 0.25 |
| `Effect 6 Model Delay LPF Frequency` | 0.5 | 0.5 |
| `Effect 11 Compressor Attack` | 0.5 | 0.5 |
| `Effect 11 Compressor Ratio` | 0.5 | 0.5 |
| `Effect 9 Big Reverb Damping Frequency` | 0.5 | 0.5 |
| `Effect 12 Model Distortion Low Cut` | 0.5 | 0.5 |
| `Effect 7 Grain Delay Time` | 0.5 | 0.5 |
| `Effect 11 Compressor Threshold` | 0.5 | 0.5 |
| `Effect 3 EQ Gain 1` | -0.5 | -0.5 |
| `Effect 3 EQ Q 1` | 0.5 | 0.5 |
| `Effect 12 Model Distortion Kind` | 5.0 | 5.0 |
| `Effect 4 Utility Gain` | 0.25 | 0.25 |
| `Effect 1 Flanger Rate` | 0.5 | 0.5 |
| `Effect 3 Noise Gate Attack` | 0.5 | 0.5 |
| `Effect 2 Phaser Stages` | 3.0 | 3.0 |

## Records that the plugin does not define

The survey found `Reverb2` records in Big Reverb slots and a `Phaser Mix` record in Phaser slots. The plugin list has none of these names. The plugin keeps such a record with its value unchanged, and it does not clamp a value out of range:

| Record | Written | Read |
| --- | ---: | ---: |
| `Effect 9 Reverb2 Decay` | 5.0 | 5.0 |
| `Effect 9 Reverb2 Mix` | -3.0 | -3.0 |
| `Effect 2 Phaser Mix` | 5.0 | 5.0 |

## Value text

The VST3 has 2152 host parameters. None of them is an effect setting. Thus the host gives no value text for effect settings, and the units come from renders.

## Render checks

A render plays the note C4 for 1 second. Each check keeps one effect slot on, changes one setting, and compares the output with a reference render. A boost of 24 dB or more can clip, so the Utility Gain 1.0 check and the EQ gain 1.0 checks also turn on slot 1 as a Utility Gain at 0.25. Their reference renders use the same slot 1. Level values use the time from 0.3 to 0.95 seconds. These mappings from the stored value `v` agree with the renders:

| Setting | Mapping | Check |
| --- | --- | --- |
| `Utility Gain` | Gain in dB is `-100 + 136 × v^(1/2.254249)`. | Values 0.1, 0.25, 0.4, 0.6, and 0.65 against 0.5. Each level change is in 0.1 dB of the mapping. The value 0 gives silence. The value 1.0 gives +36 dB after slot 1 cuts the note by 26.5 dB, so the output does not clip. |
| `EQ Frequency N`, `EQ Gain N`, `EQ Q N` | The band is a second-order peaking filter. Its centre in Hz is `20 × 750^v`, its gain in dB is `24 × v`, and its Q is `0.1 + 9.9 × v`. | Band centres on partials 1, 2, and 3 of the note, and at the ends 20 Hz and 15 kHz. Gains -1, -0.5, -0.25, 0.25, 0.5, and 1. Q values 0, 0.2, 0.5, and 1. The change of each of the first six partials is in 0.1 dB of the filter. |
| `Compressor Out Gain` | Gain in dB is `-20 + 70 × v`. | Values 0 and 0.428571 against the default 0.285714, with threshold 1.0 and ratio 0. |
| `Compressor Threshold` | A change of `v` by 1 changes the threshold by 60 dB. | Values 0, 0.333333, and 0.5 with ratio 1.0. The level changes are 19.6 dB and 9.8 dB, which is 49/50 of the threshold change. The value 1.0 does not compress the note. |
| `Noise Gate Attack` | The attack time is proportional to `0.0001 + 4.9999 × v²`. | Values 0, 0.1, 0.2, and 0.3 against 0.5. The time to 1 dB below the held level follows the mapping in 3 ms. |

`renders` in `readback.json` gives each measured and expected value.

A render after a load can use settings and audio of the earlier load. Thus each probe process loads one case. Before each render, the probe pumps messages for 2 seconds, so the plugin applies the loaded settings. The script runs four probe processes at a time. If a probe stops in a load and gives no output for 10 minutes, the script starts it again.

## How to run

Build the probe and run the script from the repository root:

```powershell
./tools/dev.ps1 build -Preset x64-release
python tools/vst3-probe/effect_readback.py
```

The script needs the ROLI Studio Player VST3 at its default install path. It writes the probe presets, states, and renders to `build/effect-readback`. The script returns 1 if a check fails.
