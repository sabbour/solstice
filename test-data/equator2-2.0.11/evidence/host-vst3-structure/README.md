# VST3 readback of structures

This batch shows what the Studio Player VST3 keeps when it loads a preset with an unusual structure. Each case changes one structure in a copy of an existing fixture. `source.path` in `readback.json` names that fixture. The case `w01` is the unchanged wavetable fixture, and the other wavetable cases are compared with it. The probe loads the case and reads back the `EQUATOR_PRESET` tree from the plugin state. `readback.json` gives the source fixture with its SHA-256, the edit, the input records, and the records that the host gives back.

All cases except `b3-flag-off-unipolar` load in one plugin instance after `init MPE`. `b3-flag-off-unipolar` loads in a second instance after `init MPE`. Each case has a new root `uuid`, and each readback has that `uuid`. The readback root has `version="2.0.16"`.

## Wavetable reference

The cases start from `../mpe-init-sources/w01-source1-wavetable-choice.equatorpreset`, in which `SLOT0` refers to Digi Wow. Source 1 is the only source that plays.

| Case | Input `SLOT0` | Readback `SLOT0` | Render RMS |
| --- | --- | --- | ---: |
| `w01` | Digi Wow `id`, `name="Digi Wow"` | Same | 0.581246 |
| `b1-no-name` | Digi Wow `id`, no `name` | Digi Wow `id`, `name=""` | 0.581246 |
| `b1-wrong-name` | Digi Wow `id`, `name="Wrong Name"` | Same as input | 0.581246 |
| `b1-unknown-id` | `0123456789abcdef0123456789abcdef`, `name="Digi Wow"` | Same as input | 0 |
| `b1-sine` | `id="sine"`, `name=""` | Same as input | 0.783171 |

The host keeps `id` and `name` as the file gives them. It does not correct a name from the `id`, and it does not replace an unknown `id`. A missing `name` comes back as an empty `name`. The `id` selects the sound: a wrong or missing `name` gives the same render as the correct name. An unknown `id` makes the source silent. It does not fall back to the built-in sine.

## Keytracking points

The case `b2-keytracking` starts from `../mpe-init-keytracking/k02-move-point.equatorpreset`. `KEYTRACKING1` has five points in this order: `(0, 0)`, `(0.8, 0.3)`, `(0.4977, 0.7288)`, `(0.6, 1.4)`, and `(1, 1)`. Thus two points are out of pitch order, and one `amount` is above 1.

The readback gives the same five points in the same order with the same tokens. The host does not sort the points by pitch and does not clamp `amount` to `0..1`.

## Slide curves of a 2.0.11 file

The cases start from `init MPE`. In this preset, `Slide Absolute To Relative Mode Enabled` is `1.0`, and `SLIDE0` to `SLIDE3` each have the points `(-1, -1)`, `(0, 0)`, and `(1, 1)`.

| Case | Input | Readback |
| --- | --- | --- |
| `b3-flag-off` | Flag `0.0`. All four curves keep the init points. | Flag `0.0`. All four curves are `(0, 0)`, `(0.5, 0.5)`, `(1, 1)`. |
| `b3-flag-on-unipolar` | Flag `1.0`. `SLIDE0` is `(0, 0)`, `(0.5, 0.5)`, `(1, 1)`. The other curves keep the init points. | Flag `1.0`. All four curves are `(-1, -1)`, `(0, 0)`, `(1, 1)`. |
| `b3-flag-off-unipolar` | Flag `0.0`. `SLIDE0` is `(0, 0)`, `(0.5, 0.5)`, `(1, 1)`. The other curves keep the init points. | Flag `0.0`. All four curves are `(0, 0)`, `(0.5, 0.5)`, `(1, 1)`. |

The host changes a Slide curve on load when the curve does not agree with the flag. A curve agrees with flag `1.0` when its first `x` is `-1`, and with flag `0.0` when its first `x` is `0`. For flag `0.0` and a curve that starts at `-1`, each `x` and `y` becomes `(v + 1) / 2`. For flag `1.0` and a curve that starts at `0`, each `x` and `y` becomes `2v - 1`. A curve that agrees with the flag keeps its points.

## Route order

The cases start from `init MPE`. The two tie cases add a route from `LFO 1:0` to `Amp Envelope:4` with `weight="0.5"`. This destination already has the route from `Strike 1:0`.

| Case | Input order | Readback order |
| --- | --- | --- |
| `b4-tie-strike-first` | `Strike 1:0`, then `LFO 1:0`, then the other init routes | Same as input |
| `b4-tie-lfo-first` | `LFO 1:0`, then `Strike 1:0`, then the other init routes | Same as input |
| `b4-out-of-order` | `Amp Envelope:0` to `Output Mixer Gain:0` first, then the other init routes | Same as input |

The VST3 readback keeps the `CONNECTION` order of the file. It does not sort the routes by destination, and it keeps both orders of two routes to the same destination.

## How the batch was made

`solstice-vst3-probe` from the `x64-release` build ran each case with `--load-preset` and `--dump-state`. The wavetable cases also used `--render`. The render plays middle C at velocity 100 on MIDI channel 1 for one second and lasts two seconds at 48,000 Hz with 512-sample blocks. The batch keeps no state dumps and no audio.
