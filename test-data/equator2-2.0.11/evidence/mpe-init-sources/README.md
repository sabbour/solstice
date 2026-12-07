# Source type and wavetable choice

This batch shows a wavetable choice on Source 1 and a switch of Source 1 from Wavetable to Noise and back.

## What the exports show

`w01` loads `Digi Wow` from the FACTORY list of the minibrowser. Equator2 changes only the `id` and `name` of `SLOT0` in `WAVETABlE`, from `Digital` to `Digi Wow`. The other five slots and all `PARAM` records stay the same.

`s01` switches Source 1 from Wavetable to Noise:

- `Source 1 Type` changes from `0.0` to `2.0`.
- Equator2 removes the 13 Wavetable settings of Source 1: `Wavetable Position`, `Morph`, `Pulse Width`, `Symmetry`, `Unison`, `Detune`, `Stereo Spread`, `FM Modulator 1`, `FM Source Amount 1`, `FM Modulator 2`, `FM Source Amount 2`, `Ring Mod Source`, and `Ring Mod Amount`. Each of these IDs starts with `Source 1`.
- It adds `Source 1 Noise Type` `1.0`, `Source 1 Noise Density` `1.0`, and `Source 1 Noise Width` `0.5` at the end of the root.
- `SLOT0` in `WAVETABlE` keeps `Digi Wow`.

`s02` switches Source 1 back to Wavetable. Equator2 removes the three Noise settings and adds the 13 Wavetable settings at the end of the root with their native defaults. `Source 1 Wavetable Position` comes back as `0.0`, not as the `0.6624744534492493` that the source had before `s01`. The wavetable reference stays `Digi Wow`.

Thus Equator2 does not keep the settings of the inactive source type. A switch and a switch back reset the settings of the first type to their defaults.

## How the batch was made

The chain starts from `../mpe-init-effect-moves/m13-route-remove-lfo1-bitcrusher-drive.equatorpreset`. The operator used Equator2 2.5.1 through UI Automation and pointer input. `structural.json` lists each pair with its gesture and edit kind. `tools/schema/structural_fixtures.py` computes the other facts from the bytes.
