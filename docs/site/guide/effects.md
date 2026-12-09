# Effects

The `EFFECTS` page holds two lanes of six effect slots. Lane 1 (`FX 1`) uses slots 1 to 6, and Lane 2 (`FX 2`) uses slots 7 to 12.

<figure class="sol-frame">
  <img src="/images/effects.png" alt="The Solstice EFFECTS page with input rail, two lanes of six slots, and the inspector">
</figure>

## How lanes and order work

Audio travels through the active slots in each lane from left to right. Slot order changes the sound because each module processes the output of the previous slot. Placing distortion before reverb dirties the signal entering the space, while placing distortion after reverb distorts the reverb tail itself.

The input rail on the left shows the stored lane routing configuration:

- **`Mixed`**: Feeds the output of `FX 1` into `FX 2`.
- **`Parallel`**: Keeps `FX 1` and `FX 2` separate until their outputs combine.
- **Feedback configurations**: Feed the output of `FX 1` back into `FX 1` for deeper repeats or resonance.

A `Dry` path from `ROUTING` bypasses both effect lanes completely. An effect's own `Dry / Wet` knob blends the unprocessed input of that single slot with its processed output.

## 0.1.0 access on the `EFFECTS` page

In an editable preset, you can select slots, turn loaded effects on or off, and toggle `EFFECTS BYPASS`. Lane configuration, slot types, and inspector parameters are **Read-only** in 0.1.0. Moving slots and loading or saving effect chains are unavailable in 0.1.0.

| Action | 0.1.0 access |
| --- | --- |
| **Select slot (1–12)** | **Editable** (inspects slot parameters) |
| **Toggle loaded effect power** | **Editable** |
| **`EFFECTS BYPASS`** | **Editable** |
| **Lane routing configuration** | **Read-only** |
| **Slot effect type and inspector knobs** | **Read-only** |

## Preset effect reference

Use this reference to understand the effect modules stored inside existing presets.

| Effect type | What it changes and what to listen for |
| --- | --- |
| **Bitcrusher** | `Crush` lowers bit depth for grainy steps, `Reduce` lowers sample rate for digital artifacts, and `Tone` tames brightness. `Drive`, `Level`, and `Dry / Wet` set grit, output, and blend. |
| **Simple Dist** | Adds saturation and harmonics. `Bass`, `Bite`, `Fuzz`, and `Tone` shape the character of the distortion. |
| **Model Dist** | Switches between analog distortion models, with low and high cuts to trim rumble or fizz. |
| **EQ** | Boosts or cuts frequency bands. `Frequency` picks the center, `Gain` sets the boost or cut, and higher `Q` narrows the band. |
| **Filter** | Shapes tone after the signal enters the effect lane, unlike the per-voice filters on `SYNTH`. |
| **Chorus** | Uses short, moving delays to thicken the sound into an ensemble texture. |
| **Flanger** | Uses a very short moving delay for a sweeping comb effect. Higher feedback sharpens the sweep. |
| **Phaser** | Sweeps groups of peaks and dips for a smooth swirl. `Rate` sets speed and `Stages` sets the notch count. |
| **Simple Delay** | Adds left and right echoes. `Time` sets spacing and `Feedback` controls how long repeats continue. |
| **Model Delay** | Offers digital, BBD, and tape echo characters. `Ping Pong` alternates repeats between left and right. |
| **Grain Delay** | Splits echoes into small grains. Pitch and spread turn repeats into a scattered cloud. |
| **Room Reverb** | Adds tight early reflections for a room feel. `Size` sets room scale and `Damping` softens high frequencies in the tail. |
| **Big Reverb** | Builds a wide, long space. `Pre Delay` separates the dry attack from the reverb, and early and late levels balance reflections against the tail. |
| **Compressor** | Reduces peaks above a threshold. `Ratio` sets strength, while `Attack` and `Release` control gain speed. |
| **Noise Gate** | Mutes quiet audio below a threshold. `Attack`, `Hold`, and `Release` shape how the gate opens and closes. |
| **Utility Gain** | Adjusts level, pan, and stereo width without adding time or tone coloration. |
| **Empty** | Leaves the slot inactive so audio passes through unchanged. |

## Listen: compare an effect in context

1. Open an editable copy of a preset that already contains a loaded effect and confirm `VST3 Ready`.
2. Play a short phrase and listen to the space, movement, or grit around the notes.
3. Click the power toggle on the loaded effect slot to turn it off, then play the same phrase again at a similar loudness.
