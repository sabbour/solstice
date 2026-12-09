# Sources

Each sound starts in the six source rows on the `SYNTH` page. Sources 1 to 3 sit on the left, and Sources 4 to 6 sit on the right.

<figure class="sol-frame">
  <img src="/images/hero-synth.png" alt="The Solstice SYNTH page with six source rows and the center source panel">
</figure>

Click a source number to open its controls in the center panel. Click the selected source number again to open the `WAVEFORM` and `SPECTRUM` analyzer.

## 0.1.0 access labels

Each control in these sound-design chapters uses one of four access labels:

- **Editable:** You can change the value in an editable preset.
- **Read-only:** You can inspect the stored value, and 0.1.0 keeps it fixed.
- **Live:** You can move the control during playback without changing the preset file.
- **Disabled:** The control is inactive in the current mode or in 0.1.0.

Solstice applies each preset edit when you release the control and reloads the sound in ROLI Studio Player. Factory originals stay read-only. If **Save As** offers a copy or an upgrade, the copy allows supported edits, but it does not unlock unsupported controls.

## Source row controls

Each source row creates one sound layer.

| Control | What it changes | 0.1.0 access |
| --- | --- | --- |
| **Power** | Turns the source layer on or off. | **Editable** |
| **`M` (Mute)** | Removes the layer from the audible mix, but keeps it active for cross-modulation. | **Editable** |
| **`S` (Solo)** | Silences all other sources so you hear this layer alone. | **Editable** |
| **Source Type** | Shows Wavetable, Noise, Sampler, or Granular. | **Read-only** |

Sampler and Granular sources show a `READ-ONLY` badge and play their stored sound unchanged.

## Wavetable and `WT Pos`

A wavetable holds a series of single-cycle waveforms. `WT Pos` selects a position in that series. Changing `WT Pos` shifts the tone without playing a different keyboard note.

- **`WT Pos`** (**Editable**): Sweeps through the stored waveforms in the wavetable.
- **`MORPH`** (**Editable**): Blends adjacent waveforms smoothly. With `MORPH` off, the tone steps directly from one cycle to the next.
- **Wavetable selector** (**Read-only**): Changes the displayed name in the menu, but it does not replace the saved or auditioned wavetable in 0.1.0.

## Warp and shape

Shape controls bend the active waveform inside each cycle.

- **`Symmetry`** (**Editable**): Tilts or compresses the waveform within each cycle. This changes the harmonics without moving to another wavetable position.
- **Pulse Width** (**Read-only**): Changes the proportion of each pulse cycle. Neither `Symmetry` nor Pulse Width acts as a second `WT Pos`.

## `Coarse`, `Fine`, and pitch tracking

Pitch controls shift the frequency of one source layer.

- **`Coarse`** (**Editable**): Shifts the source pitch in semitone steps.
- **`Fine`** (**Editable**): Shifts the whole source in cents for subtle detuning or chorus effects.
- **Pitch Keytracking** (**Editable**): Makes the source pitch follow the played keyboard notes. Turn it off for a fixed drone pitch.
- **`Glide` (Pitch Bend)** (**Editable**): Controls whether this source follows pitch bend and MPE `Glide`.

## `Unison`, `Detune`, and `Spread`

Unison stacks multiple oscillator copies inside a single played note.

- **`Unison`** (**Editable**): Sets the number of stacked voices from 1 to 10. Solstice stores 1 to 10 voices in the file, and ROLI Studio Player plays at most 5 voices.
- **`Detune`** (**Editable**): Separates the pitches of the stacked unison copies to create audible beating. Unlike `Fine`, `Detune` spreads copies apart instead of shifting the whole source.
- **`Spread`** (**Editable**): Places the unison copies across the left and right stereo field.

## `FM` and `RING MOD`

Cross-modulation lets one source shape another at audio rate.

- **`FM` selectors and `Amount`** (**Editable**): Each of the two selectors chooses a modulator source. `Amount` sets how deep that modulator shifts the oscillator frequency. Low depth adds brightness, while high depth creates bell-like or harsh tones.
- **`RING MOD` `Amount`** (**Editable**): Multiplies two audio signals to produce metallic tones at the sum and difference of their frequencies. Ring modulation has its own sends on the `ROUTING` page.

## `Level` and `Pan`

- **`Level`** (**Editable**): Sets the output loudness of the source layer before routing.
- **`Pan`** (**Editable**): Moves the source layer left or right in the stereo field. `Spread` and `Width` control how broad the layer sounds.

## Noise

A Noise source adds breath, air, or grit to a preset.

| Control | What it changes | 0.1.0 access |
| --- | --- | --- |
| **`White`** | Produces bright, even high-frequency hiss. | **Editable** |
| **`Pink`** | Reduces high-frequency energy for a softer sound. | **Editable** |
| **`Crackle`** | Produces sparse static bursts and small pops. | **Editable** |
| **`Width`** | Moves the noise signal from mono to wide stereo. | **Editable** |
| **`Density`** | Controls how much noise passes the internal threshold. Lower values make the texture sparser. | **Editable** |

## Listen: shape a wavetable and hear beating

1. Start from `NEW` and confirm `VST3 Ready` in the top bar.
2. Select Source 1 and play the same note after each change to `WT Pos`. Listen to how the harmonic color shifts.
3. Turn on Source 2 at the same pitch and set a small `Fine` offset on Source 2.
4. Play the note again and listen for the slow pulsing beat between the two oscillators.
