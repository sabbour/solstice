# Filters

Filters shape brightness, body, and harmonics after the oscillators generate the raw sound.

<figure class="sol-frame">
  <img src="/images/help-f1.png" alt="Filter 2 Cut control with its tooltip and Info panel help">
</figure>

## Source filters vs `FILTER 1` and `FILTER 2`

Each Wavetable source has a **source filter** inside its center panel. A source filter shapes only that single layer before the sound reaches the `ROUTING` page.

`FILTER 1` and `FILTER 2` sit below the center panel on the `SYNTH` page. These shared filters process every source and ring modulator signal routed to them.

## Filter types

The filter type selector is **Editable** in an editable preset. Selecting a type activates the controls that match that model.

| Type | What it changes | 0.1.0 access |
| --- | --- | --- |
| **`LP12`, `LP24`** | Low-pass filters remove frequencies above `Cut`. A lower cutoff makes the sound darker, and 24 dB per octave cuts more sharply than 12 dB. | **Editable** |
| **`HP12`, `HP24`** | High-pass filters remove low frequencies below `Cut` to thin out bass or rumble. | **Editable** |
| **`BP`** | Band-pass keeps a frequency band around `Cut` and removes lows and highs outside it. | **Editable** |
| **`NOTCH`** | Notch removes a narrow band around `Cut` and leaves frequencies on both sides. | **Editable** |
| **`SV LP`, `SV HP`, `SV BP`** | State-variable models provide low-pass, high-pass, and band-pass responses in 12 dB and 24 dB slopes. | **Editable** |
| **`COMB`** | Mixes a short delay with the input to create evenly spaced peaks and dips for a hollow or pitched ring. | **Editable** |
| **`SATURATION`** | Rounds and limits signal peaks to add warm harmonic grit. | **Editable** |
| **`WAVEFOLDER`** | Folds large peaks back into the waveform to create a bright, buzzy harmonic edge. | **Editable** |

## Main filter controls

- **Power** (**Editable**): Turns the filter on or off.
- **`Cut`** (**Editable**): Sets the cutoff or center frequency from 20 Hz to 15 kHz on standard filters.
- **`Res`** (**Editable**): Boosts frequencies right around `Cut` to create a sharp peak or whistling emphasis.
- **`Drive`** (**Editable**): Raises the input level into the filter to add saturation and grit.
- **`Key`** (**Editable**): Tracks keyboard pitch. Positive values raise `Cut` on higher notes, and negative values lower `Cut` on higher notes.

## `COMB`, `SATURATION`, and `WAVEFOLDER` controls

When you choose `COMB`, the filter shows comb-specific controls:

- **`Delay`** (**Editable**): Shifts the spacing between the comb peaks and dips.
- **`Feedback`** (**Editable**): Strengthens the resonant ringing of the comb peaks.
- **`Mix`** (**Editable**): Blends the delayed signal with the dry input and flips polarity.

When you choose `SATURATION` or `WAVEFOLDER`:

- **`Drive`** (**Editable**): Sets the input level entering the shaper.
- **`Bias`** (**Editable**): Shifts the waveform offset to change the balance of even and odd harmonics.
- **`Level`** (**Editable**): Sets the output loudness of the shaper stage.

## `TONE`, `PRE`, and `POST`

The `TONE` stage adds separate `HPF` and `LPF` cuts around the main filter or waveshaper.

- **`PRE`** (**Editable**): Shapes the signal before it enters the main filter or shaper. Cutting lows in `PRE` keeps heavy bass from distorting the filter.
- **`POST`** (**Editable**): Shapes the signal after the main filter or shaper to tame harsh highs or excess rumble.

## Listen: sweep cutoff and resonance

1. Start from `NEW` and confirm `VST3 Ready` in the top bar.
2. Turn on `FILTER 1` and select `LP24`.
3. Play the same note with `Cut` near the bottom, then move `Cut` higher and play again. Notice the brightness return.
4. Set `Cut` near the middle, raise `Res`, and play the note again to hear the sharp resonant peak.
