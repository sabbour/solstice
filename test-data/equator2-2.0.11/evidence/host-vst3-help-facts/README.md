# VST3 readback of the help facts

This batch gives the Studio Player VST3 evidence for the help text of issue #63. Each case is a copy of `init MPE` with the changes in `readback.json`. The probe loads the case, reads back the `EQUATOR_PRESET` tree from the plugin state, and renders one note. `readback.json` gives the edits, the read-back values of the legacy fields, the render RMS, the render comparisons, and the envelope measurements.

The Studio Player VST3 shows no synth setting as a host parameter. Thus the host cannot give the value text of a setting. The cases measure the sound instead.

## Legacy fields

| Case pair | Change | Difference RMS |
| --- | --- | ---: |
| `fm-base` and `fm-enabled-1` | `FMEnabled` from `0` to `1.0`, with Source 2 as the FM source of Source 1 | 0 |
| `fm-base` and `fm-amount-0` | `Source 1 FM Source Amount 1` from `0.5` to `0.0` (reference) | 0.094703 |
| `rm-base` and `rm-enabled-1` | `Ring Mod Enabled` from `0.0` to `1.0`, with ring mod sent to Dry | 0 |
| `rm-base` and `rm-amount-0` | `Source 1 Ring Mod Amount` from `1.0` to `0.0` (reference) | 0.027596 |
| `init2` and `mapping-coef-1` | `Pressure Mapping Coef`, `Strike Mapping Coef`, and `Pitch Bend Mapping Coef` from `0` to `1.0` | 0 |
| `init2` and `legacy-1` | `Modulation Legacy Mode` from `0.0` to `1.0` | 0 |

`init2` is `init MPE` with a new root `uuid`. In each changed case, the readback keeps the changed value. In the FM case, changing `FMEnabled` from `0` to `1.0` did not change the render with Source 2 selected as the Source 1 FM source and its amount at `0.5`. Changing that amount to `0.0` did change the render. In the ring mod case, changing `Ring Mod Enabled` from `0.0` to `1.0` did not change the render with ring modulation sent to Dry. Changing the ring mod amount to `0.0` did change the render. Setting the three mapping coefficients to `1.0` did not change this single-note render. This test did not send Pressure, Strike, or Pitch Bend input.

## Modulation Legacy Mode on load

The parser of Solstice accepts only preset format 2.0.11. Thus these three cases load a plugin state, not a preset file. `state-2.0.16` is the plugin state after a load of `init MPE`, without a change. `state-2.0.01` and `state-2.0.02` are the same state with the root `version` changed to `2.0.01` and `2.0.02`.

| Case | Root `version` in the state | Readback `Modulation Legacy Mode` |
| --- | --- | --- |
| `state-2.0.16` | `2.0.16` | `0.0` |
| `state-2.0.01` | `2.0.01` | `1.0` |
| `state-2.0.02` | `2.0.02` | `0.0` |

The tested state with version `2.0.01` read back Modulation Legacy Mode as On. The tested states with versions `2.0.02` and `2.0.16` read it back as Off. Each state rendered RMS `0.06989`. The recorded comparison between `state-2.0.16` and `state-2.0.01` has a difference RMS of `0`.

## Mixer inputs

In these cases, Source 1 goes to one filter only. The other filter send of Source 1 is `0.0`. The `in-` cases use the `init MPE` Filter Routing Type, Serial. The `par-` cases use Parallel.

| Case | Source 1 goes to | Input set to `0.0` | Render RMS |
| --- | --- | --- | ---: |
| `in-f1-only` | Filter 1 | none | 0.06989 |
| `in-f1-only-input1-off` | Filter 1 | `Input 1 to FX 1 Mixer Gain` | 0 |
| `in-f1-only-input2-off` | Filter 1 | `Input 2 to FX 1 Mixer Gain` | 0.06989 |
| `par-f1-only-input1-off` | Filter 1 | `Input 1 to FX 1 Mixer Gain` | 0 |
| `par-f1-only-input2-off` | Filter 1 | `Input 2 to FX 1 Mixer Gain` | 0.06989 |
| `par-f2-only` | Filter 2 | none | 0.105665 |
| `par-f2-only-input2-off` | Filter 2 | `Input 2 to FX 1 Mixer Gain` | 0 |
| `par-f2-only-input1-off` | Filter 2 | `Input 1 to FX 1 Mixer Gain` | 0.06989 |

A sound that goes through Filter 1 stops when `Input 1 to FX 1` is `0.0`. A sound that goes through Filter 2 stops when `Input 2 to FX 1` is `0.0`. Thus Input 1 is the output of Filter 1, and Input 2 is the output of Filter 2.

## Envelope times and slopes

The attack cases set Amp Envelope Decay to `0.0` and Sustain to `1.0`. The decay cases set Sustain to `0.0`. The release cases set Decay to `0.0`, Sustain to `1.0`, and Release to `0.15`. The stage time is `0.0001 + 31.9999 × v^2` s for Attack and Decay, and `0.005 + 31.995 × v^2` s for Release.

| Case | Stage time | Measured |
| --- | ---: | --- |
| `att-0.1` | 0.32 s | 98 % of the level at 0.316 s |
| `att-0.15` | 0.72 s | 98 % of the level at 0.703 s |
| `dec-0.1` | 0.32 s | below 1 % at 0.335 s |
| `dec-0.12` | 0.461 s | below 1 % at 0.472 s |
| `rel-0.15-slope0.0` | 0.725 s | below 1 % at 0.735 s after note off |

The slope cases use a stage time of about 0.72 s. The table gives the level at 25 %, 50 %, and 75 % of the stage time.

| Stage | Slope `-1.0` | Slope `0.0` | Slope `1.0` |
| --- | --- | --- | --- |
| Attack | 0.00, 0.01, 0.09 | 0.26, 0.51, 0.75 | 0.93, 0.99, 1.00 |
| Decay | 0.11, 0.01, 0.00 | 0.78, 0.53, 0.28 | 1.00, 0.99, 0.93 |
| Release | 0.10, 0.01, 0.00 | 0.77, 0.52, 0.27 | 1.00, 0.99, 0.93 |

At slope `0.0`, the level moves in a straight line. A negative slope bends the curve below the line: the attack starts slowly, and the decay and release drop fast at the start. A positive slope bends the curve above the line: the attack rises fast, and the decay and release hold the level until the end of the stage.

## How the batch was made

`solstice-vst3-probe` from the `x64-release` build ran each case with `--load-preset`, `--dump-state`, and `--render`. The state cases used `--set-state-file` and `--pump-ms 8000` or `--pump-ms 15000`. The cases ran in five plugin instances. The render plays middle C at velocity 100 on MIDI channel 1 for one second and lasts two seconds at 48,000 Hz with 512-sample blocks. The envelope is the maximum sample level of both channels in a 30 ms window. The batch keeps no state dumps and no audio.
