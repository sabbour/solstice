# Solstice Control Matrix

The control matrix lists the native ID and initial raw value of every `<PARAM>` in the preset format 2.0.11 `init MPE` fixture. The matrix and [`2.0.11.document.json`](../../preset-schema/2.0.11.document.json) are two generated views of the same source. The matrix groups the raw values for readers. The schema describes the fields and document structure for Solstice.

Phase 2 generates one visible or advanced control for each schema-owned field. The modulation matrix, curves, slots, and Keytracking use separate controls in their own panels. [Preset editing](PRESET_EDITING.md) explains how the schema controls which fields you can edit.

**Observed numeric parameters:** 458

The generator keeps confirmed scalar fields editable. Other scalar fields stay read-only.
Equator2 rewrites the Amp Envelope Decay token when Attack changes. Solstice changes only the Attack span.
Studio Player VST3 readback and Equator2 save-back control editability. Slice G checks Studio Player EXE.

## Global

Parameters: 20

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `FMEnabled` | `0` | `read-only` | `observed-decimal` |  |  |  | raw |
| `Pressure Mapping Coef` | `0` | `read-only` | `observed-decimal` |  |  |  | raw |
| `Strike Mapping Coef` | `0` | `read-only` | `observed-decimal` |  |  |  | raw |
| `Pitch Bend Mapping Coef` | `0` | `read-only` | `observed-decimal` |  |  |  | raw |
| `Octave Shift` | `0` | `editable` | `integer` | -3.0 to 3.0 | 1.0 | Oct | raw |
| `Filter Routing Type` | `0.0` | `editable` | `enum` | 0: Serial, 1: Parallel, 2: Summed, 3: Mixed | 1.0 |  | choice |
| `Modulation Legacy Mode` | `0.0` | `read-only` | `enum` | 0: Off, 1: On | 1.0 |  | choice |
| `Preset Level` | `0.6615158319473267` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Slide Absolute To Relative Mode Enabled` | `1.0` | `editable` | `enum` | 0: Absolute, 1: Relative | 1.0 |  | choice |
| `Transpose` | `0.0` | `editable` | `integer` | -11.0 to 11.0 | 1.0 |  | raw |
| `Fine Tune` | `0.0` | `editable` | `integer` | -99.0 to 99.0 | 1.0 |  | raw |
| `Effect Modulation Mode` | `0.0` | `editable` | `enum` | 0: Most Recent Note, 1: Lowest Note, 2: Highest Note, 3: Average | 1.0 |  | choice |
| `Voice Mode` | `0.0` | `editable` | `enum` | 0: Poly, 1: Mono Retrigger, 2: Mono Legato | 1.0 |  | choice |
| `Voice Count` | `16.0` | `editable` | `integer` | 2.0 to 16.0 | 1.0 | Voices | raw |
| `Portamento Duration` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | cubic |
| `Portamento Sync` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Effect Routing Type` | `0.0` | `editable` | `enum` | 0: Mixed, 1: Parallel, 2: Mixed with Feedback, 3: Parallel with Feedback | 1.0 |  | choice |
| `Effect Routing Feedback` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Flip Flop 1` | `0.0` | `editable` | `enum` | 0: Bipolar, 1: Unipolar | 1.0 |  | choice |
| `Effects Bypass` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Macros

Parameters: 9

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Macro 1` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Macro 2` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Macro 3` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Macro 4` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Macro 5` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Randomise 1` | `0.0` | `editable` | `enum` | 0: Bipolar, 1: Unipolar | 1.0 |  | choice |
| `Randomise 2` | `0.0` | `editable` | `enum` | 0: Bipolar, 1: Unipolar | 1.0 |  | choice |
| `Randomise 3` | `0.0` | `editable` | `enum` | 0: Bipolar, 1: Unipolar | 1.0 |  | choice |
| `Randomise 4` | `0.0` | `editable` | `enum` | 0: Bipolar, 1: Unipolar | 1.0 |  | choice |

## Routing

Parameters: 15

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Input 1 to FX 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Input 1 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Input 1 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Input 2 to FX 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Input 2 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Output to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Output to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Output to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Ring Mod to Filter 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Ring Mod to Filter 2 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Ring Mod to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Ring Mod to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Ring Mod to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Ring Mod Enabled` | `0.0` | `read-only` | `observed-decimal` |  |  |  | raw |
| `Input 2 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |

## Amp Envelope

Parameters: 12

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Amp Envelope Repeat Type` | `0.0` | `editable` | `enum` | 0: ADS-R, 1: ADR, 2: ADADR, 3: ADS-PR | 1.0 |  | choice |
| `Amp Envelope Level` | `0.5517045259475708` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Amp Envelope Attack` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Amp Envelope Attack Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Amp Envelope Decay` | `0.3064283728599548` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Amp Envelope Decay Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Amp Envelope Sustain` | `0.95` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Amp Envelope Release` | `0.009058605879545212` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Amp Envelope Release Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Amp Envelope Pluck Off Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Amp Envelope Pluck Off Width` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Amp Envelope BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Source 1

Parameters: 42

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Source 1 Type` | `0.0` | `read-only` | `enum` | 0: Wavetable, 1: Sampler, 2: Noise, 3: Granular | 1.0 |  | choice |
| `Source 1 Enabled` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 1 Level` | `0.6596946120262146` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 1 Pan` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 1 Coarse` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 1/48 |  | clampedLinear |
| `Source 1 Fine` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  |  | cubic |
| `Source 1 Wavetable Pulse Width` | `0.25` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 to Filter 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 1 to Filter 2 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 1 to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 1 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 1 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 1 Wavetable Detune` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 Wavetable Symmetry` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 1 Wavetable Morph` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 1 Wavetable Stereo Spread` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 Wavetable Unison` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  |  | linear |
| `Source 1 Filter Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Source 1 Filter Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 1 Filter Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Source 1 Filter Cutoff` | `0.5973366498947144` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 1 Filter Resonance` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 Filter Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 Filter Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Source 1 Filter Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 1 Filter Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 1 Filter Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 Filter Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 Filter Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 1 Filter Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Source 1 Filter Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 1 Filter Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 1 Mute` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 1 Solo` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 1 Pitch Keytracking Enabled` | `1.0` | `editable` | `boolean` | 0: Off, 1: On |  |  | choice |
| `Source 1 Wavetable Position` | `0.6624744534492493` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 FM Modulator 1` | `0.0` | `editable` | `enum` | 0: None, 1: Source 1, 2: Source 2, 3: Source 3, 4: Source 4, 5: Source 5, 6: Source 6 | 1.0 |  | choice |
| `Source 1 FM Source Amount 1` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 FM Modulator 2` | `0.0` | `editable` | `enum` | 0: None, 1: Source 1, 2: Source 2, 3: Source 3, 4: Source 4, 5: Source 5, 6: Source 6 | 1.0 |  | choice |
| `Source 1 FM Source Amount 2` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 1 Ring Mod Source` | `0.0` | `editable` | `enum` | 0: Source 1, 1: Source 2, 2: Source 3, 3: Source 4, 4: Source 5, 5: Source 6 | 1.0 |  | choice |
| `Source 1 Ring Mod Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |

## Source 2

Parameters: 42

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Source 2 Type` | `0.0` | `read-only` | `enum` | 0: Wavetable, 1: Sampler, 2: Noise, 3: Granular | 1.0 |  | choice |
| `Source 2 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 2 Level` | `0.6627130508422852` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 2 Pan` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 2 Coarse` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 1/48 |  | clampedLinear |
| `Source 2 Fine` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  |  | cubic |
| `Source 2 Wavetable Pulse Width` | `0.25` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 to Filter 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 2 to Filter 2 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 2 to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 2 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 2 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 2 Wavetable Detune` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 Wavetable Symmetry` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 2 Wavetable Morph` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 2 Filter Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 2 Wavetable Stereo Spread` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 Wavetable Unison` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  |  | linear |
| `Source 2 Filter Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Source 2 Filter Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Source 2 Filter Cutoff` | `0.5990766882896423` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 2 Filter Resonance` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 Filter Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 Filter Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Source 2 Filter Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 2 Filter Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 2 Filter Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 Filter Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 Filter Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 2 Filter Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Source 2 Filter Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 2 Filter Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 2 Mute` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 2 Solo` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 2 Pitch Keytracking Enabled` | `1.0` | `editable` | `boolean` | 0: Off, 1: On |  |  | choice |
| `Source 2 Wavetable Position` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 FM Modulator 1` | `0.0` | `editable` | `enum` | 0: None, 1: Source 1, 2: Source 2, 3: Source 3, 4: Source 4, 5: Source 5, 6: Source 6 | 1.0 |  | choice |
| `Source 2 FM Source Amount 1` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 FM Modulator 2` | `0.0` | `editable` | `enum` | 0: None, 1: Source 1, 2: Source 2, 3: Source 3, 4: Source 4, 5: Source 5, 6: Source 6 | 1.0 |  | choice |
| `Source 2 FM Source Amount 2` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 2 Ring Mod Source` | `0.0` | `editable` | `enum` | 0: Source 1, 1: Source 2, 2: Source 3, 3: Source 4, 4: Source 5, 5: Source 6 | 1.0 |  | choice |
| `Source 2 Ring Mod Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |

## Source 3

Parameters: 43

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Source 3 Type` | `3.0` | `read-only` | `enum` | 0: Wavetable, 1: Sampler, 2: Noise, 3: Granular | 1.0 |  | choice |
| `Source 3 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 3 Level` | `0.6583451628684998` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 3 Pan` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 3 Coarse` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 1/48 |  | clampedLinear |
| `Source 3 Fine` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  |  | cubic |
| `Source 3 to Filter 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 3 to Filter 2 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 3 to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 3 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 3 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 3 Filter Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 3 Filter Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Source 3 Filter Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Source 3 Filter Cutoff` | `0.5988991260528564` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 3 Filter Resonance` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Filter Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Filter Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Source 3 Filter Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 3 Filter Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 3 Filter Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Filter Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Filter Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 3 Filter Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Source 3 Filter Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 3 Filter Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 3 Mute` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 3 Solo` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 3 Pitch Keytracking Enabled` | `1.0` | `editable` | `boolean` | 0: Off, 1: On |  |  | choice |
| `Source 3 Granular BPM Sync Enabled` | `0.0` | `read-only` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 3 Granular Rate` | `0.1515151560306549` | `read-only` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `Source 3 Granular Position` | `0.0` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Granular Grain Size` | `0.4968553781509399` | `read-only` | `float` | 0.0 to 1.0 |  | x | linear |
| `Source 3 Granular Grain Tilt` | `0.0` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Granular Grain Shape` | `0.5` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Granular Pitch Random Depth` | `0.00416666641831398` | `read-only` | `float` | 0.0 to 1.0 |  | st | linear |
| `Source 3 Granular Start Position Random Depth` | `0.1000000014901161` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Granular Stereo Width` | `1.0` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Granular Sampler Index` | `0.5` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 3 Granular Note or Index` | `0.0` | `read-only` | `enum` | 0: Note, 1: Index | 1.0 |  | choice |
| `Source 3 Granular Update Grain Pitch` | `0.0` | `read-only` | `boolean` | 0: Off, 1: On |  |  | choice |
| `Source 3 Granular Scan Rate` | `0.5` | `read-only` | `float` | 0.0 to 1.0 |  |  | linear |
| `Source 3 Granular Grain Direction` | `0.5` | `read-only` | `float` | 0.0 to 1.0 |  |  | linear |

## Source 4

Parameters: 31

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Source 4 Type` | `1.0` | `read-only` | `enum` | 0: Wavetable, 1: Sampler, 2: Noise, 3: Granular | 1.0 |  | choice |
| `Source 4 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 4 Level` | `0.6595880389213562` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 4 Pan` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 4 Coarse` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 1/48 |  | clampedLinear |
| `Source 4 Fine` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  |  | cubic |
| `Source 4 Filter Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Source 4 Filter Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 4 Filter Cutoff` | `0.5924005508422852` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 4 Filter Resonance` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 4 Filter Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Source 4 Filter Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 4 Filter Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 4 to Filter 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 4 to Filter 2 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 4 to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 4 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 4 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 4 Sampler Normalisation Gain` | `0.0` | `read-only` | `enum` | 0: 0dB, 1: +12dB | 1.0 |  | choice |
| `Source 4 Filter Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Source 4 Filter Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 4 Filter Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 4 Filter Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 4 Filter Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 4 Filter Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Source 4 Filter Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 4 Filter Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 4 Mute` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 4 Solo` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 4 Pitch Keytracking Enabled` | `1.0` | `editable` | `boolean` | 0: Off, 1: On |  |  | choice |
| `Source 4 Sampler Start Offset` | `0.0` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |

## Source 5

Parameters: 31

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Source 5 Type` | `1.0` | `read-only` | `enum` | 0: Wavetable, 1: Sampler, 2: Noise, 3: Granular | 1.0 |  | choice |
| `Source 5 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 5 Level` | `0.6575639247894287` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 5 Pan` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 5 Coarse` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 1/48 |  | clampedLinear |
| `Source 5 Fine` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  |  | cubic |
| `Source 5 Filter Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Source 5 Filter Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 5 Filter Cutoff` | `0.600781261920929` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 5 Filter Resonance` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 5 Filter Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Source 5 Filter Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 5 Filter Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 5 to Filter 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 5 to Filter 2 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 5 to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 5 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 5 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 5 Sampler Normalisation Gain` | `0.0` | `read-only` | `enum` | 0: 0dB, 1: +12dB | 1.0 |  | choice |
| `Source 5 Filter Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Source 5 Filter Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 5 Filter Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 5 Filter Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 5 Filter Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 5 Filter Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Source 5 Filter Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 5 Filter Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 5 Mute` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 5 Solo` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 5 Pitch Keytracking Enabled` | `1.0` | `editable` | `boolean` | 0: Off, 1: On |  |  | choice |
| `Source 5 Sampler Start Offset` | `0.0` | `read-only` | `float` | 0.0 to 1.0 |  | % | linear |

## Source 6

Parameters: 32

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Source 6 Type` | `2.0` | `read-only` | `enum` | 0: Wavetable, 1: Sampler, 2: Noise, 3: Granular | 1.0 |  | choice |
| `Source 6 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 6 Level` | `0.4679312705993652` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 6 Noise Type` | `0.0` | `editable` | `enum` | 0: White, 1: Pink, 2: Crackle | 1.0 |  | choice |
| `Source 6 Noise Width` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 6 Filter Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Source 6 Filter Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 6 Filter Cutoff` | `0.5951428413391113` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 6 Filter Resonance` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 6 Filter Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Source 6 Filter Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 6 Filter Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 6 to Filter 1 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 6 to Filter 2 Mixer Gain` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 6 to FX 1 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 6 to FX 2 Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 6 to Dry Mixer Gain` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | dB | gainDb |
| `Source 6 Noise Density` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 6 Filter Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Source 6 Filter Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 6 Filter Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 6 Filter Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Source 6 Filter Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 6 Filter Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Source 6 Filter Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 6 Filter Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Source 6 Mute` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 6 Solo` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Source 6 Pan` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Source 6 Coarse` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 1/48 |  | clampedLinear |
| `Source 6 Fine` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  |  | cubic |
| `Source 6 Pitch Keytracking Enabled` | `1.0` | `editable` | `boolean` | 0: Off, 1: On |  |  | choice |

## Filter 1

Parameters: 15

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Filter 1 Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Filter 1 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Filter 1 Cutoff` | `0.591397849462366` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Filter 1 Resonance` | `0.1` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 1 Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Filter 1 Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Filter 1 Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Filter 1 Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Filter 1 Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 1 Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 1 Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 1 Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Filter 1 Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Filter 1 Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Filter 1 Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |

## Filter 2

Parameters: 15

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Filter 2 Type` | `0.0` | `editable` | `enum` | 0: LP12, 1: LP24, 2: BP, 3: NOTCH, 4: HP12, 5: HP24, 6: COMB, 7: SV LP12, 8: SV BP12, 9: SV HP12, 10: SV LP24, 11: SV BP24, 12: SV HP24, 13: SATURATION, 14: WAVEFOLDER | 1.0 |  | choice |
| `Filter 2 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Filter 2 Cutoff` | `0.591397849462366` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Filter 2 Resonance` | `0.1` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 2 Comb Delay` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | ms | raw |
| `Filter 2 Comb Mix` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Filter 2 Comb Feedback` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Filter 2 Keytracking` | `0.0` | `editable` | `float` | -1.0 to 1.0 | 0.01 | % | linear |
| `Filter 2 Drive` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 2 Waveshaper Bias` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 2 Waveshaper Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Filter 2 Tone Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Filter 2 Tone Post Mode Enabled` | `0.0` | `editable` | `enum` | 0: pre, 1: post | 1.0 |  | choice |
| `Filter 2 Tone HPF` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |
| `Filter 2 Tone LPF` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | Hz | exponential |

## Envelope 2

Parameters: 12

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Envelope 2 Repeat Type` | `0.0` | `editable` | `enum` | 0: ADS-R, 1: ADR, 2: ADADR, 3: ADS-PR | 1.0 |  | choice |
| `Envelope 2 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 2 Attack` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 2 Attack Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 2 Decay` | `0.3066279292106628` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 2 Decay Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 2 Sustain` | `0.95` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 2 Release` | `0.009432682767510414` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 2 Release Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 2 Pluck Off Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 2 Pluck Off Width` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 2 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Envelope 3

Parameters: 12

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Envelope 3 Repeat Type` | `0.0` | `editable` | `enum` | 0: ADS-R, 1: ADR, 2: ADADR, 3: ADS-PR | 1.0 |  | choice |
| `Envelope 3 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 3 Attack` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 3 Attack Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 3 Decay` | `0.305968314409256` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 3 Decay Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 3 Sustain` | `0.95` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 3 Release` | `0.01038780808448792` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 3 Release Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 3 Pluck Off Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 3 Pluck Off Width` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 3 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Envelope 4

Parameters: 12

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Envelope 4 Repeat Type` | `0.0` | `editable` | `enum` | 0: ADS-R, 1: ADR, 2: ADADR, 3: ADS-PR | 1.0 |  | choice |
| `Envelope 4 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 4 Attack` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 4 Attack Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 4 Decay` | `0.3060927987098694` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 4 Decay Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 4 Sustain` | `0.95` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 4 Release` | `0.009260543622076511` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 4 Release Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 4 Pluck Off Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 4 Pluck Off Width` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 4 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Envelope 5

Parameters: 12

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Envelope 5 Repeat Type` | `0.0` | `editable` | `enum` | 0: ADS-R, 1: ADR, 2: ADADR, 3: ADS-PR | 1.0 |  | choice |
| `Envelope 5 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 5 Attack` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 5 Attack Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 5 Decay` | `0.3060168027877808` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 5 Decay Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 5 Sustain` | `0.95` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 5 Release` | `0.006501624826341867` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 5 Release Slope` | `0.0` | `editable` | `float` | -1.0 to 1.0 |  | % | linear |
| `Envelope 5 Pluck Off Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Envelope 5 Pluck Off Width` | `0.1000000014901161` | `editable` | `float` | 0.0 to 1.0 |  | s | square |
| `Envelope 5 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## LFO 1

Parameters: 7

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `LFO 1 Polarity` | `0.0` | `editable` | `enum` | 0: Unipolar, 1: Bipolar | 1.0 |  | choice |
| `LFO 1 Wave Shape` | `3.0` | `editable` | `enum` | 0: Square, 1: Rising Sawtooth, 2: Falling Sawtooth, 3: Sine, 4: Triangle, 5: Random, 6: Random SH | 1.0 |  | choice |
| `LFO 1 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `LFO 1 Frequency` | `0.09999999403953552` | `editable` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `LFO 1 Trigger` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `LFO 1 Fade` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | linear |
| `LFO 1 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## LFO 2

Parameters: 7

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `LFO 2 Polarity` | `0.0` | `editable` | `enum` | 0: Unipolar, 1: Bipolar | 1.0 |  | choice |
| `LFO 2 Wave Shape` | `3.0` | `editable` | `enum` | 0: Square, 1: Rising Sawtooth, 2: Falling Sawtooth, 3: Sine, 4: Triangle, 5: Random, 6: Random SH | 1.0 |  | choice |
| `LFO 2 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `LFO 2 Frequency` | `0.09999999403953552` | `editable` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `LFO 2 Trigger` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `LFO 2 Fade` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | linear |
| `LFO 2 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## LFO 3

Parameters: 7

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `LFO 3 Frequency` | `0.09992935508489609` | `editable` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `LFO 3 Wave Shape` | `3.0` | `editable` | `enum` | 0: Square, 1: Rising Sawtooth, 2: Falling Sawtooth, 3: Sine, 4: Triangle, 5: Random, 6: Random SH | 1.0 |  | choice |
| `LFO 3 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `LFO 3 Polarity` | `0.0` | `editable` | `enum` | 0: Unipolar, 1: Bipolar | 1.0 |  | choice |
| `LFO 3 Trigger` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `LFO 3 Fade` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | linear |
| `LFO 3 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## LFO 4

Parameters: 7

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `LFO 4 Frequency` | `0.1001341938972473` | `editable` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `LFO 4 Wave Shape` | `3.0` | `editable` | `enum` | 0: Square, 1: Rising Sawtooth, 2: Falling Sawtooth, 3: Sine, 4: Triangle, 5: Random, 6: Random SH | 1.0 |  | choice |
| `LFO 4 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `LFO 4 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `LFO 4 Polarity` | `0.0` | `editable` | `enum` | 0: Unipolar, 1: Bipolar | 1.0 |  | choice |
| `LFO 4 Trigger` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `LFO 4 Fade` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | linear |

## LFO 5

Parameters: 7

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `LFO 5 Frequency` | `0.100154921412468` | `editable` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `LFO 5 Wave Shape` | `3.0` | `editable` | `enum` | 0: Square, 1: Rising Sawtooth, 2: Falling Sawtooth, 3: Sine, 4: Triangle, 5: Random, 6: Random SH | 1.0 |  | choice |
| `LFO 5 Polarity` | `0.0` | `editable` | `enum` | 0: Unipolar, 1: Bipolar | 1.0 |  | choice |
| `LFO 5 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `LFO 5 Trigger` | `1.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `LFO 5 Fade` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | s | linear |
| `LFO 5 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Math 1

Parameters: 6

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Math 1 Quantise Resolution` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | steps | square |
| `Math 1 Mode` | `0.0` | `editable` | `enum` | 0: Add, 1: Multiply, 2: Quantise, 3: Max Threshold, 4: Min Threshold, 5: Lag, 6: Rate Of Change | 1.0 |  | choice |
| `Math 1 Source 1 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 1 Source 2 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 1 Scale Factor` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 1 Lag Amount` | `0.05000000074505806` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |

## Math 2

Parameters: 6

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Math 2 Quantise Resolution` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | steps | square |
| `Math 2 Mode` | `0.0` | `editable` | `enum` | 0: Add, 1: Multiply, 2: Quantise, 3: Max Threshold, 4: Min Threshold, 5: Lag, 6: Rate Of Change | 1.0 |  | choice |
| `Math 2 Source 1 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 2 Source 2 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 2 Scale Factor` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 2 Lag Amount` | `0.05000000074505806` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |

## Math 3

Parameters: 6

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Math 3 Quantise Resolution` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | steps | square |
| `Math 3 Mode` | `0.0` | `editable` | `enum` | 0: Add, 1: Multiply, 2: Quantise, 3: Max Threshold, 4: Min Threshold, 5: Lag, 6: Rate Of Change | 1.0 |  | choice |
| `Math 3 Source 1 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 3 Source 2 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 3 Scale Factor` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 3 Lag Amount` | `0.05000000074505806` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |

## Math 4

Parameters: 6

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Math 4 Quantise Resolution` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | steps | square |
| `Math 4 Mode` | `0.0` | `editable` | `enum` | 0: Add, 1: Multiply, 2: Quantise, 3: Max Threshold, 4: Min Threshold, 5: Lag, 6: Rate Of Change | 1.0 |  | choice |
| `Math 4 Source 1 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 4 Source 2 Amount` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 4 Scale Factor` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Math 4 Lag Amount` | `0.05000000074505806` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |

## Multi-mod 1

Parameters: 10

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Multi-mod 1 Mode` | `2.0` | `editable` | `enum` | 0: One-Shot, 1: Sustain, 2: Loop, 3: Manual, 4: Node Step Seq | 1.0 |  | choice |
| `Multi-mod 1 Trigger Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Multi-mod 1 Release Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Multi-mod 1 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Multi-mod 1 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Multi-mod 1 Polarity` | `0.0` | `editable` | `enum` | 0: Unipolar, 1: Bipolar | 1.0 |  | choice |
| `Multi-mod 1 Frequency` | `0.4999999701976776` | `editable` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `Multi-mod 1 Loop Start Position` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  |  | raw |
| `Multi-mod 1 Loop End Position` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  |  | raw |
| `Multi-mod 1 Sustain Position` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  |  | raw |

## Multi-mod 2

Parameters: 10

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Multi-mod 2 Mode` | `2.0` | `editable` | `enum` | 0: One-Shot, 1: Sustain, 2: Loop, 3: Manual, 4: Node Step Seq | 1.0 |  | choice |
| `Multi-mod 2 Trigger Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Multi-mod 2 Release Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Multi-mod 2 Level` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  | % | linear |
| `Multi-mod 2 BPM Sync Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |
| `Multi-mod 2 Polarity` | `0.0` | `editable` | `enum` | 0: Unipolar, 1: Bipolar | 1.0 |  | choice |
| `Multi-mod 2 Frequency` | `0.4999999701976776` | `editable` | `float` | 0.0 to 1.0 |  | Hz | linear |
| `Multi-mod 2 Loop Start Position` | `0.0` | `editable` | `float` | 0.0 to 1.0 |  |  | raw |
| `Multi-mod 2 Loop End Position` | `1.0` | `editable` | `float` | 0.0 to 1.0 |  |  | raw |
| `Multi-mod 2 Sustain Position` | `0.5` | `editable` | `float` | 0.0 to 1.0 |  |  | raw |

## Effect 1

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 1 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 1 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 2

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 2 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 2 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 3

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 3 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 3 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 4

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 4 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 4 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 5

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 5 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 5 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 6

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 6 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 6 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 7

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 7 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 7 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 8

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 8 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 8 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 9

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 9 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 9 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 10

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 10 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 10 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 11

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 11 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 11 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Effect 12

Parameters: 2

| Native parameter ID | Initial raw value | Editability | Type | Range or choices | Step | Unit | Display |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `Effect 12 Type` | `0.0` | `read-only` | `enum` | 0: Empty, 1: Bitcrusher, 2: Simple Dist, 3: EQ, 4: Chorus, 5: Simple Delay, 6: Model Delay, 7: Grain Delay, 8: Room Reverb, 9: Big Reverb, 10: Filter, 11: Compressor, 12: Model Dist, 13: Flanger, 14: Phaser, 15: Noise Gate, 16: Utility Gain | 1.0 |  | choice |
| `Effect 12 Enabled` | `0.0` | `editable` | `boolean` | 0: Off, 1: On | 1.0 |  | choice |

## Structural controls

- 5D modulation graph: Strike, Glide, Slide, Press, Lift
- Four keytracking curves
- Source wavetable slots
- Effect chain slots 1-12
- Modulation connections, weights, and curve nodes
- Multi-mod instances 1-2
- Macro descriptions, aliases, and values
- Touch dimension configuration
- Sampler block (read-only in V1)
