# Source type and wavetable choice

This batch shows a wavetable choice on Source 1 and each switch of Source 1 among Wavetable, Sampler, Noise, and Granular.

## What the exports show

`w01` loads `Digi Wow` from the FACTORY list of the minibrowser. Equator2 changes only the `id` and `name` of `SLOT0` in `WAVETABlE`, from `Digital` to `Digi Wow`. The other five slots and all `PARAM` records stay the same.

`s01` switches Source 1 from Wavetable to Noise:

- `Source 1 Type` changes from `0.0` to `2.0`.
- Equator2 removes the 13 Wavetable settings of Source 1: `Wavetable Position`, `Morph`, `Pulse Width`, `Symmetry`, `Unison`, `Detune`, `Stereo Spread`, `FM Modulator 1`, `FM Source Amount 1`, `FM Modulator 2`, `FM Source Amount 2`, `Ring Mod Source`, and `Ring Mod Amount`. Each of these IDs starts with `Source 1`.
- It adds `Source 1 Noise Type` `1.0`, `Source 1 Noise Density` `1.0`, and `Source 1 Noise Width` `0.5` at the end of the root.
- `SLOT0` in `WAVETABlE` keeps `Digi Wow`.

`s02` switches Source 1 back to Wavetable. Equator2 removes the three Noise settings and adds the 13 Wavetable settings at the end of the root with their native defaults. `Source 1 Wavetable Position` comes back as `0.0`, not as the `0.6624744534492493` that the source had before `s01`. The wavetable reference stays `Digi Wow`.

Thus Equator2 does not keep the settings of the inactive source type. A switch and a switch back reset the settings of the first type to their defaults.

## Sampler and Granular transitions

The `t` chain starts from `s02` and visits each ordered pair of the four types once on Source 1: Wavetable, Sampler, Noise, Granular, Wavetable, Granular, Sampler, Granular, Noise, Sampler, Wavetable.

`t01` switches Wavetable to Sampler. `Source 1 Type` changes from `0.0` to `1.0`. Equator2 removes the 13 Wavetable settings and adds `Source 1 Sampler Start Offset` `0.0` and `Source 1 Sampler Normalisation Gain` `0.0` at the end of the root.

`t02` switches Sampler to Noise. `Source 1 Type` changes to `2.0`. Equator2 removes the two Sampler settings and adds the three Noise settings with the same defaults as in `s01`.

`t03` switches Noise to Granular. `Source 1 Type` changes to `3.0`. Equator2 removes the three Noise settings and adds 14 Granular settings in this order: `BPM Sync Enabled` `0.0`, `Rate` `0.1515151560306549`, `Position` `0.0`, `Grain Size` `0.4968553781509399`, `Grain Tilt` `0.0`, `Grain Shape` `0.5`, `Pitch Random Depth` `0.00416666641831398`, `Start Position Random Depth` `0.1000000014901161`, `Stereo Width` `1.0`, `Sampler Index` `0.5`, `Note or Index` `0.0`, `Update Grain Pitch` `0.0`, `Scan Rate` `0.5`, and `Grain Direction` `0.5`. Each ID starts with `Source 1 Granular`.

Each later step of the chain gives bytes that are identical to an earlier export. Granular to Wavetable gives `s02`, Wavetable to Granular and Sampler to Granular give `t03`, Granular to Sampler and Noise to Sampler give `t01`, Granular to Noise gives `t02`, and Sampler to Wavetable gives `s02`. Thus the result of a switch depends only on the target type. `structural.json` lists all 10 pairs with the files that they share.

No step changes `WAVETABlE`, `SAMPLER`, or the root `uuid`. Source 1 keeps `Digi Wow` in `SLOT0`, and `MODULE0` keeps its stored instrument.

## How the batch was made

The chain starts from `../mpe-init-effect-moves/m13-route-remove-lfo1-bitcrusher-drive.equatorpreset`. The operator used Equator2 2.5.1 through UI Automation and pointer input. For the `t` chain, the operator loaded `s02` into the standalone Equator2 2.5.1 through its saved state, used UI Automation to select each engine type, and clicked SAVE to replace one user preset after each step. `structural.json` lists each pair with its gesture and edit kind. `tools/schema/structural_fixtures.py` computes the other facts from the bytes.
