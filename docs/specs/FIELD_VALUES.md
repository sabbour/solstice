# Preset format 2.0.11 field values

This spec explains what each stored `PARAM` value means and how Equator2 shows it. It covers the 458 schema IDs and describes observed preset format 2.0.11 parameter behavior. The facts guide the schema generator and editor controls in [Phase 4](../design/phase-4-preset-wiring.md).

## Value model

Each `PARAM` stores a decimal value in its own range. Many fields use `0..1` or `-1..1`. An enum stores an index, and an integer stores the number itself. A toggle uses the range `0..1`. A display transform converts the stored value to a label or to a number in units such as Hz. Slider skew changes where a value appears on the slider, not the stored value.

In the tables, `a..b` includes both endpoints and `—` in the Step column means the value is continuous. Enum labels appear in order, starting at index zero. Off/On controls show Off below `0.5` and On from `0.5`.

In the formulas, `v` is the stored value. The symbol `^` raises a number to a power. The function `round(x)` rounds to the nearest integer. The function `clamp(x, a, b)` limits `x` to `a..b`. The function `log10(x)` gives the base-10 logarithm. A Percent display shows `round(100 × v)` with a `%` suffix.

The default column gives the Equator2 parameter default, not the value in the `init MPE` fixture. Each section calls out differences other than rounding. The [control matrix](CONTROL_MATRIX.md) gives the exact stored `init MPE` values.

## Sources

The source tables give the fields that control the sound of each source. The first table covers fields used by all six sources.

| Field ID or pattern | Stored type and range | Step | Default | Display | Confirmed by export |
| --- | --- | --- | --- | --- | --- |
| `Source N Type`, N = 1 to 6 | Enum `0..3` | 1 | 0 | Wavetable, Sampler, Noise, Granular | — |
| `Source 1 Enabled` | Toggle `0..1` | 1 | 1 | Off, On | [mpe-init-source-1](../../test-data/equator2-2.0.11/evidence/mpe-init-source-1/) |
| `Source N Enabled`, N = 2 to 6 | Toggle `0..1` | 1 | 0 | Off, On | — |
| `Source N Mute`, `Source N Solo`, N = 1 to 6 | Toggle `0..1` | 1 | 0 | Off, On | — |
| `Source 1 Level` | Float `0..1` | — | 0.659695 (−6 dB) | Gain in dB | [mpe-init-source-1](../../test-data/equator2-2.0.11/evidence/mpe-init-source-1/) |
| `Source N Level`, N = 2 to 6 | Float `0..1` | — | 0.661516 (−6 dB) | Gain in dB | — |
| `Source N Pan`, N = 1 to 6 | Float `-1..1` | — | 0 | Percent | [mpe-init-source-1](../../test-data/equator2-2.0.11/evidence/mpe-init-source-1/) for Source 1 |
| `Source N Coarse`, N = 1 to 6 | Float `-1..1` | 1/48 | 0 | `clamp(48 × v, -48, 48)` semitones as an integer with no suffix | [mpe-init-source-1](../../test-data/equator2-2.0.11/evidence/mpe-init-source-1/) for Source 1 |
| `Source N Fine`, N = 1 to 6 | Float `-1..1` | — | 0 | `99 × v^3` cents with one decimal and no suffix | [mpe-init-source-1](../../test-data/equator2-2.0.11/evidence/mpe-init-source-1/) for Source 1 |
| `Source N Pitch Keytracking Enabled`, N = 1 to 6 | Toggle `0..1` | — | 1 | Off, On | — |

Source Level and the routing gains use the same gain curve. The curve gives linear gain `g = (10^(-0.6 × (1 - v)) - 10^(-0.6)) / (1 - 10^(-0.6))`, limited to `0..1`. Equator2 interpolates linearly between 128 samples of the curve. The display shows `20 × log10(g)` in dB with one decimal and a minimum of `-100 dB`. At zero gain, it shows `-INF dB`.

The next table covers fields specific to the source types and source modulation paths in the schema.

| Field ID or pattern | Stored type and range | Step | Default | Display |
| --- | --- | --- | --- | --- |
| `Source N Wavetable Position`, `Source N Wavetable Stereo Spread`, N = 1 to 2 | Float `0..1` | — | 0 | Percent |
| `Source N Wavetable Detune`, N = 1 to 2 | Float `0..1` | — | 0.1 | Percent |
| `Source N Wavetable Pulse Width`, N = 1 to 2 | Float `0..1` | — | 0.25 | Percent |
| `Source N Wavetable Symmetry`, N = 1 to 2 | Float `-1..1` | — | 0 | Percent |
| `Source N Wavetable Unison`, N = 1 to 2 | Float `0..1` | — | 0 | `round(9 × v + 1)` as an integer, from 1 to 10 voices |
| `Source N Wavetable Morph`, N = 1 to 2 | Toggle `0..1` | 1 | 1 | Off, On |
| `Source N FM Modulator M`, N and M = 1 to 2 | Enum `0..6` | 1 | 0 | None, Source 1, Source 2, Source 3, Source 4, Source 5, Source 6 |
| `Source N FM Source Amount M`, N and M = 1 to 2 | Float `0..1` | — | 0 | Percent |
| `Source N Ring Mod Source`, N = 1 to 2 | Enum `0..5` | 1 | 0 | Source 1, Source 2, Source 3, Source 4, Source 5, Source 6 |
| `Source N Ring Mod Amount`, N = 1 to 2 | Float `0..1` | — | 0 | Percent |
| `Source 3 Granular BPM Sync Enabled` | Toggle `0..1` | 1 | 0 | Off, On |
| `Source 3 Granular Update Grain Pitch` | Toggle `0..1` | — | 0 | Off, On |
| `Source 3 Granular Position`, `Source 3 Granular Grain Tilt` | Float `0..1` | — | 0 | Percent |
| `Source 3 Granular Sampler Index`, `Source 3 Granular Grain Shape` | Float `0..1` | — | 0.5 | Percent |
| `Source 3 Granular Start Position Random Depth` | Float `0..1` | — | 0.1 | Percent |
| `Source 3 Granular Stereo Width` | Float `0..1` | — | 1 | Percent |
| `Source 3 Granular Rate` | Float `0..1` | — | — | `1 + 99 × v` Hz, from 1 Hz to 100 Hz. With `Source 3 Granular BPM Sync Enabled` on, a beat division from 4 beats to 1/32 beat |
| `Source 3 Granular Grain Size` | Float `0..1` | — | — | `x` and `0.1 + 15.9 × v`, a multiple of the time between grains, from x0.10 to x16.0 |
| `Source 3 Granular Pitch Random Depth` | Float `0..1` | — | 0.0041667 | The knob shows `24 × v` semitones. The grains spread over `12 × log2(1 + v)` semitones to each side of the played pitch |
| `Source 3 Granular Note or Index` | Enum `0..1` | 1 | 0 | Note, Index |
| `Source 3 Granular Scan Rate` | Float `0..1` | — | 0.5 | `4 × v − 2`, from -2.0 to +2.0. At 0, the scan holds Position |
| `Source 3 Granular Grain Direction` | Float `0..1` | — | 0.5 | Reverse to forward ratio `round(100 × (1 − v))` : `round(100 × v)`, from 100:0 to 0:100 |
| `Source N Sampler Start Offset`, N = 4 to 5 | Float `0..1` | — | 0 | Percent |
| `Source N Sampler Normalisation Gain`, N = 4 to 5 | Enum `0..1` | 1 | 0 | `0dB`, `+12dB` |
| `Source 6 Noise Type` | Enum `0..2` | 1 | 1 | White, Pink, Crackle |
| `Source 6 Noise Width` | Float `0..1` | — | 0.5 | Percent |
| `Source 6 Noise Density` | Float `0..1` | — | 1 | Percent |

The Equator2 manual and the Equator2 2.0.11 tooltips give the Granular ranges. Rate goes from 1 Hz to 100 Hz, Size from x0.10 to x16.0, Scan Rate from -2.0 to +2.0, and Direction from 100:0 to 0:100. The Rnd. Pitch knob shows up to 24 semitones to each side of the played pitch. Equator2 2.0.11 renders show a smaller spread: `12 × log2(1 + v)` semitones, which is 12 semitones at the maximum. The Solstice engine plays the Rate, Size, Scan Rate, Direction, Rnd. Pitch, Shape, and Tilt values as Equator2 renders them.

Wavetable Unison is an Equator2 value, and Equator2 shows `1.0` as 10 voices. Studio Player 1.4.1 VST3 divides a loaded Wavetable Unison value by 2.25. It reads `1.0` as `0.444` and `0.5` as `0.222`. Thus Studio Player plays a maximum of 5 unison voices, also for a factory preset that stores `1.0`. Solstice lets you set the full Equator2 range of 1 to 10 voices. The proof for this field comes from Equator2, as [Display and write permission](#display-and-write-permission) describes. The `Unison` tooltip tells you that ROLI Studio Player plays a maximum of 5 unison voices.

In `init MPE`, Source 1 is On. Source 3 uses Granular, Sources 4 and 5 use Sampler, and Source 6 uses Noise. Source 6 uses White noise instead of Pink. Source 1 stores `0.6624744534492493` for Wavetable Position instead of `0`. The levels for Sources 1 to 6 differ from the default. In order, they round to `0.659695`, `0.662713`, `0.658345`, `0.659588`, `0.657564`, and `0.467931`.

## Filters and keytracking

The two shared filters and the six source filters use the same ranges and display transforms. In the table, `<Filter>` stands for `Filter N` with N = 1 to 2 or `Source N Filter` with N = 1 to 6. Keytracking steps by one percentage point.

LP12 takes the output of the second stage in a four-stage feedback filter. At resonance `0.1`, a 523.25 Hz sine has gain `1.239` at 1046.5 Hz cutoff and `0.933` at 523.25 Hz cutoff. The peak moves with the cutoff.

LP24 takes the fourth stage. HP12 and HP24 combine the same stages to remove low frequencies. Far above the cutoff, Equator2 passes HP12 and HP24 at 1.10 for a 10 Hz cutoff, for any Resonance. The pass band falls as the cutoff rises. With `g = tan(π × cutoff / sample rate)`, the engine uses `1.1 / (1 + 1.308 × g)` for HP12 and `1.1 × (1 + 0.668 × g)^−3.73` for HP24. These fits of Equator2 sweeps from 10 Hz to 10.4 kHz stay within 0.3 dB for HP12 and 0.5 dB for HP24. Band-pass gain increases with resonance. The 24 dB state-variable filters use two stages with the same response. For SV LP12, SV BP12 and SV HP12, Equator2 sweeps at seven Resonance values give one damping `1/Q = 2.034 − 1.937 × Resonance` for all three types. Q is 0.49 at Resonance 0, 0.54 at 0.1, 0.94 at 0.5 and 10.3 at 1. The SV BP12 peak gain is `2.049 × Q`. The SV HP12 output is `(1 + g / Q)` times the standard high-pass output, with `g = tan(π × cutoff / sample rate)`. Equator2 passes SV HP12 at 1.0 far above a 10 Hz cutoff, and at 1.065, 1.039 and 1.005 above a 530 Hz cutoff at Resonance 0.1, 0.5 and 1.

SV LP12 subtracts `g²` times the internal high-pass signal from the low-pass signal. The engine limits this multiplier to 4 to prevent clipping at low sample rates. At 48 kHz with zero Resonance, a 15 kHz cutoff gives a gain of 1.87 at 18 kHz. SV LP24 uses two stages without this subtraction.

The 48 kHz Creep Bell test uses the Source 2 sine with one oscillator, no cutoff modulation, and a constant Amp Envelope. LP12 alone changes its level by −5.74 dB. With SV HP12 in series, the change is −5.73 dB. Both values use frames 4800 through 22999 of MIDI note 60.

| Field ID or pattern | Stored type and range | Step | Default | Display | Confirmed by export |
| --- | --- | --- | --- | --- | --- |
| `<Filter> Type` | Enum `0..14` | 1 | 0 | LP12, LP24, BP, NOTCH, HP12, HP24, COMB, SV LP12, SV BP12, SV HP12, SV LP24, SV BP24, SV HP24, SATURATION, WAVEFOLDER | [mpe-filter-1-on](../../test-data/equator2-2.0.11/evidence/mpe-filter-1-on/) for Filter 1 |
| `<Filter> Enabled`, `<Filter> Tone Enabled` | Toggle `0..1` | 1 | 0 | Off, On | [mpe-init-filter-1](../../test-data/equator2-2.0.11/evidence/mpe-init-filter-1/) for Filter 1 |
| `<Filter> Cutoff` | Float `0..1` | — | 55/93 (about 1 kHz) | `20 × 750^v` Hz, from 20 Hz to 15 kHz | [mpe-filter-1-on](../../test-data/equator2-2.0.11/evidence/mpe-filter-1-on/) for Filter 1 |
| `<Filter> Resonance` | Float `0..1` | — | 0.1 | Percent | — |
| `<Filter> Drive`, `<Filter> Waveshaper Bias` | Float `0..1` | — | 0 | Percent | — |
| `<Filter> Waveshaper Level` | Float `0..1` | — | 1 | Percent | — |
| `<Filter> Keytracking` | Float `-1..1` | 0.01 | 0 | Percent | — |
| `<Filter> Comb Feedback`, `<Filter> Comb Mix` | Float `-1..1` | — | 0 | Percent | — |
| `<Filter> Tone HPF` | Float `0..1` | — | 0 | `10 × 1500^v` Hz, from 10 Hz to 15 kHz | — |
| `<Filter> Tone LPF` | Float `0..1` | — | 1 | `10 × 1500^v` Hz, from 10 Hz to 15 kHz | — |
| `<Filter> Tone Post Mode Enabled` | Enum `0..1` | 1 | 0 | `pre`, `post` | — |

Cutoff, Tone HPF, and Tone LPF show integer Hz below 1 kHz and one decimal in kHz from 1 kHz. In `init MPE`, the cutoff differs from the default for all six source filters. In source order, the values round to `0.597337`, `0.599077`, `0.598899`, `0.592401`, `0.600781`, and `0.595143`.

## Envelopes

The envelope table gives the established values for shape, level, and time. Here, `<Envelope>` stands for `Amp Envelope` or `Envelope N` with N = 2 to 5.

For decay and release, the slope changes the progress from the start level to the end level. At slope zero, progress equals the elapsed fraction `t`. At other slopes `s`, progress equals `expm1(10 × s × t) / expm1(10 × s)`. Release starts at the current envelope level.

At 48 kHz, the Creep Bell release slope of `−0.408888936` leaves about 11.4% of the initial amplitude halfway through release. In the same Equator2 sine test, slopes `−0.5` and `+0.5` leave 7.6% and 92.4% at that point.

| Field ID or pattern | Stored type and range | Step | Default | Display | Confirmed by export |
| --- | --- | --- | --- | --- | --- |
| `<Envelope> Repeat Type` | Enum `0..3` | 1 | 0 | ADS-R, ADR, ADADR, ADS-PR | — |
| `<Envelope> Level`, `<Envelope> Pluck Off Level` | Float `0..1` | — | 1 | Percent | — |
| `<Envelope> Sustain` | Float `0..1` | — | 0.95 | Percent | [mpe-init-amp-env](../../test-data/equator2-2.0.11/evidence/mpe-init-amp-env/) for Amp Envelope |
| `<Envelope> Attack Slope`, `<Envelope> Decay Slope`, `<Envelope> Release Slope` | Float `-1..1` | — | 0 | Percent | — |
| `<Envelope> Attack` | Float `0..1` | — | 0 | `0.0001 + 31.9999 × v^2` s, from 0.1 ms to 32 s | [mpe-init-amp-env](../../test-data/equator2-2.0.11/evidence/mpe-init-amp-env/) for Amp Envelope |
| `Amp Envelope Decay` | Float `0..1` | — | 0.3064283728599548 | `0.0001 + 31.9999 × v^2` s, from 0.1 ms to 32 s | [mpe-init-amp-env](../../test-data/equator2-2.0.11/evidence/mpe-init-amp-env/) |
| `Envelope N Decay`, N = 2 to 5 | Float `0..1` | — | 0 | `0.0001 + 31.9999 × v^2` s, from 0.1 ms to 32 s | — |
| `Amp Envelope Release` | Float `0..1` | — | 0.009058605879545212 | `0.005 + 31.995 × v^2` s, from 5 ms to 32 s | [mpe-init-amp-env](../../test-data/equator2-2.0.11/evidence/mpe-init-amp-env/) |
| `Envelope N Release`, N = 2 to 5 | Float `0..1` | — | 0 | `0.005 + 31.995 × v^2` s, from 5 ms to 32 s | — |
| `<Envelope> Pluck Off Width` | Float `0..1` | — | 0.1 | `0.0001 + 1.9999 × v^2` s | — |
| `<Envelope> BPM Sync Enabled` | Toggle `0..1` | 1 | 0 | Off, On | — |

For the time displays in this spec, `t` is the result in seconds. Equator2 shows `round(1000 × t)` in ms for `0 < t < 0.05`. At zero or at `0.05 s` and higher, it shows seconds with two decimals. Attack, Decay, and Release have a slider skew of `0.4`.

The Studio Player VST3 renders confirm the Attack and Decay times. With Slope at 0, the level moves in a straight line for the full stage time. A negative Attack Slope or Decay Slope bends the stage curve below the straight line, and a positive value bends it above the line. The [help facts readback](../../test-data/equator2-2.0.11/evidence/host-vst3-help-facts/) gives the measurements.

An Amp Envelope Attack edit also rewrites the Amp Envelope Decay value. Solstice edits only the Amp Envelope Attack span.

In `init MPE`, the Amp Envelope Level is `0.5517045259475708` instead of `1`. Sustain is `0.95` for all five envelopes. The Release values differ from `0` and round to `0.009059`, `0.009433`, `0.010388`, `0.009261`, and `0.006502` in envelope order. The Decay values differ from the default and round to `0.306428`, `0.306628`, `0.305968`, `0.306093`, and `0.306017` in envelope order.

## LFOs and Multi-mod

LFO and Multi-mod use the same free-running frequency scale. If BPM Sync Enabled is Off for the same LFO or Multi-mod slot, the frequency display uses `40 × v` Hz. The frequency slider skew is `0.5` in both families.

The LFO table gives the fields repeated across the five LFO slots in the schema.

| Field ID or pattern | Stored type and range | Step | Default | Display | Confirmed by export |
| --- | --- | --- | --- | --- | --- |
| `LFO N BPM Sync Enabled`, N = 1 to 5 | Toggle `0..1` | 1 | 0 | Off, On | — |
| `LFO N Trigger`, N = 1 to 5 | Toggle `0..1` | 1 | 1 | Off, On | — |
| `LFO 1 Frequency` | Float `0..1` | — | 0.09999999403953552 | `40 × v` Hz when Sync is Off; a [beat division](#lfo-sync-divisions) when Sync is On | [mpe-init-lfo-1](../../test-data/equator2-2.0.11/evidence/mpe-init-lfo-1/) |
| `LFO N Frequency`, N = 2 to 5 | Float `0..1` | — | 0.5 | `40 × v` Hz when Sync is Off; a [beat division](#lfo-sync-divisions) when Sync is On | — |
| `LFO N Fade`, N = 1 to 5 | Float `0..1` | — | 0 | `0.0001 + 4.9999 × v` s | — |
| `LFO N Level`, N = 1 to 5 | Float `0..1` | — | 1 | Percent | — |
| `LFO N Polarity`, N = 1 to 5 | Enum `0..1` | 1 | 0 | Unipolar, Bipolar | — |
| `LFO N Wave Shape`, N = 1 to 5 | Enum `0..6` | 1 | 3 | Square, Rising Sawtooth, Falling Sawtooth, Sine, Triangle, Random, Random SH | [mpe-init-lfo-1](../../test-data/equator2-2.0.11/evidence/mpe-init-lfo-1/) for LFO 1 |

The Multi-mod table gives the fields repeated across the two Multi-mod slots in the schema.

| Field ID or pattern | Stored type and range | Step | Default | Display |
| --- | --- | --- | --- | --- |
| `Multi-mod N BPM Sync Enabled`, `Multi-mod N Release Enabled`, `Multi-mod N Trigger Enabled`, N = 1 to 2 | Toggle `0..1` | 1 | 0 | Off, On |
| `Multi-mod N Frequency`, N = 1 to 2 | Float `0..1` | — | 0.5 | `40 × v` Hz in free-running mode |
| `Multi-mod N Level`, N = 1 to 2 | Float `0..1` | — | 1 | Percent |
| `Multi-mod N Loop Start Position`, N = 1 to 2 | Float `0..1` | — | 0 | Unitless position |
| `Multi-mod N Sustain Position`, N = 1 to 2 | Float `0..1` | — | 0.5 | Unitless position |
| `Multi-mod N Loop End Position`, N = 1 to 2 | Float `0..1` | — | 1 | Unitless position |
| `Multi-mod N Mode`, N = 1 to 2 | Enum `0..4` | 1 | 2 | One-Shot, Sustain, Loop, Manual, Node Step Seq |
| `Multi-mod N Polarity`, N = 1 to 2 | Enum `0..1` | 1 | 0 | Unipolar, Bipolar |

The free-running frequency display uses two decimals from `0.01 Hz`, three from `0.001 Hz` to less than `0.01 Hz`, and four below `0.001 Hz`. In `init MPE`, all five LFOs use Sine instead of Square. Their frequency values differ from `0.5` and round to `0.100000`, `0.100000`, `0.099929`, `0.100134`, and `0.100155` in slot order.

### LFO sync divisions

With BPM Sync Enabled On, an LFO Frequency `v` selects step `n = floor(34 × (1 − v) + 0.5)`. Steps 0 to 33 set one LFO cycle to these lengths in beats: 1/32, 1/24, 3/64, 1/16, 1/12, 3/32, 1/8, 1/6, 3/16, 1/4, 1/3, 3/8, 1/2, 2/3, 3/4, 1, 4/3, 3/2, 2, 8/3, 3, 4, 16/3, 6, 8, 32/3, 12, 16, 64/3, 24, 32, 128/3, 48 and 64. Each power of two has a straight, a triplet and a dotted length. Step 34 (`v` below about 0.015) holds the phase. Equator2 renders of a Square LFO at 40, 90, 120 and 300 BPM give these lengths. The cycle in seconds is the length in beats × 60 / tempo.

With BPM Sync on, Multi-mod Frequency selects `k = floor(28 × v + 0.5)`. Step 0 holds the phase. Steps 1 through 28 use the first 28 lengths above in reverse order, from 16 beats to 1/32 beat. At Frequency 0.5 the cycle lasts 3/4 beat. A triggered Multi-mod shape routed to Pan gave these lengths at 90 and 120 BPM.

## Macros, Math, and Random

This table gives the stored macro amounts and the controls for the Math, Flip Flop, and Randomise modulators.

| Field ID or pattern | Stored type and range | Step | Default | Display |
| --- | --- | --- | --- | --- |
| `Macro N`, N = 1 to 5 | Float `0..1` | — | 0 | Percent |
| `Math N Mode`, N = 1 to 4 | Enum `0..6` | 1 | 0 | Add, Multiply, Quantise, Max Threshold, Min Threshold, Lag, Rate Of Change |
| `Math N Source M Amount`, N = 1 to 4, M = 1 to 2 | Float `0..1` | — | 0 | Percent |
| `Math N Lag Amount`, N = 1 to 4 | Float `0..1` | — | 0.05 | Percent |
| `Math N Quantise Resolution`, N = 1 to 4 | Float `0..1` | — | 0.25 | `floor(253 × v² + 2)` with the suffix `steps` |
| `Flip Flop 1`, `Randomise N`, N = 1 to 4 | Enum `0..1` | 1 | 0 | Bipolar, Unipolar |

In `init MPE`, all four Math slots store `0` for Quantise Resolution instead of `0.25`. A stored value of `0` gives two steps.

## Routing

The routing fields select the signal path and set the gain of each send. The editor uses the [Source Level curve](#sources) to show mixer gains in dB. The Solstice synth engine uses each stored source send value as a linear gain.

| Field ID or pattern | Stored type and range | Step | Default | Display |
| --- | --- | --- | --- | --- |
| `Filter Routing Type` | Enum `0..3` | 1 | 0 | Serial, Parallel, Summed, Mixed |
| `Effect Routing Type` | Enum `0..3` | 1 | 0 | Mixed, Parallel, Mixed with Feedback, Parallel with Feedback |
| `Effect Routing Feedback` | Float `0..1` | — | 0 | Percent |
| `Input N to Dry Mixer Gain`, N = 1 to 2 | Float `0..1` | — | 0 | Gain in dB |
| `Input N to FX 1 Mixer Gain`, N = 1 to 2 | Float `0..1` | — | 1 | Gain in dB |
| `Input N to FX 2 Mixer Gain`, N = 1 to 2 | Float `0..1` | — | 0 | Gain in dB |
| `Output to Dry Mixer Gain`, `Output to FX N Mixer Gain`, N = 1 to 2 | Float `0..1` | — | 0 | Gain in dB |
| `Ring Mod to Filter N Mixer Gain`, N = 1 to 2 | Float `0..1` | — | 1 | Gain in dB |
| `Ring Mod to Dry Mixer Gain`, `Ring Mod to FX N Mixer Gain`, N = 1 to 2 | Float `0..1` | — | 0 | Gain in dB |
| `Source N to Filter M Mixer Gain`, N = 1 to 6, M = 1 to 2 | Float `0..1` | — | 1 | Gain in dB |
| `Source N to Dry Mixer Gain`, N = 1 to 6 | Float `0..1` | — | 0 | Gain in dB |
| `Source N to FX M Mixer Gain`, N = 1 to 6, M = 1 to 2 | Float `0..1` | — | 0 | Gain in dB |

## Effects

The effect fields select a type for each of the 12 slots and control whether effects apply. The modulation mode selects which notes drive effect modulation.

| Field ID or pattern | Stored type and range | Step | Default | Display |
| --- | --- | --- | --- | --- |
| `Effect N Enabled`, N = 1 to 12 | Toggle `0..1` | 1 | 0 | Off, On |
| `Effect N Type`, N = 1 to 12 | Enum `0..16` | 1 | 0 | Empty, Bitcrusher, Simple Dist, EQ, Chorus, Simple Delay, Model Delay, Grain Delay, Room Reverb, Big Reverb, Filter, Compressor, Model Dist, Flanger, Phaser, Noise Gate, Utility Gain |
| `Effects Bypass` | Toggle `0..1` | 1 | 0 | Off, On |
| `Effect Modulation Mode` | Enum `0..3` | 1 | 0 | Most Recent Note, Lowest Note, Highest Note, Average |

### Observed effect settings

Each effect type has its own settings, and Solstice needs that list before it can show an inspector for the type. The [survey](PRESET_FORMAT.md#survey-results) of real presets gives the candidate settings of each type. It groups them by the active type in each slot. Each setting is a top-level `PARAM` record with an ID of the form `Effect N <name>`, where N is the slot number. For example, a Bitcrusher in the first slot uses `Effect 1 Bitcrusher Drive`.

The table gives the number of loaded slots of each type in the survey. The settings count is the number of distinct setting names of the type across all slots. The ranges are the smallest and largest stored values that the survey found, rounded to four decimal places. A single number means that all observations of that field agree to that precision. These ranges show the values that presets use, not the limits of a control.

| Type index and label | Loaded slots | Settings | Stored names and observed ranges in 2.0.11 |
| --- | ---: | ---: | --- |
| 1 Bitcrusher | 6 | 6 | `Bitcrusher` prefix: `Drive` 0..0.1233, `Reduce` 0, `Crush` 0, `Tone` 1, `Level` 1, `Dry / Wet` 0.1700..1 |
| 2 Simple Dist | 6 | 7 | `Simple Distortion` prefix: `Bass` 0.5..0.9630, `Bite` 0..0.2, `Drive` 0.2..0.3418, `Dry / Wet` 0..0.1435, `Fuzz` 0.1482..0.75, `Level` 0.9262..1, `Tone` 0.9900..1 |
| 3 EQ | 21 | 15 | `EQ` prefix: `Frequency 1` to `5`: 0.1649..0.6315, 0.2659..0.5317, 0.4087..0.5238, 0.6310..0.9524, 0.7698..0.8876. `Gain 1` to `5`: -0.4853..0, -0.3616..0.2347, -0.4173..0, -0.3977..0, -0.3739..0. `Q 1` to `5`: 0.0281..0.2845, 0.1104..0.2602, 0.15..0.2486, 0.2..0.3086, 0.2..0.3043. |
| 4 Chorus | 45 | 4 | `Chorus` prefix: `Depth` 0.255..0.785, `Dry / Wet` 0..0.32, `Speed` 0.033..0.3979, `Stereo Width` 0.2042..1 |
| 5 Simple Delay | 4 | 8 | `Simple Delay` prefix: `Left Feedback` 0.1583..0.7267, `Left Wet` 0..0.4056, `Right Feedback` 0.1505..0.7256, `Right Wet` 0..0.1293. Shared: `Delay BPM Sync Enabled` 1, `Delay Left Length` 0.2463..0.4687, `Delay Right Length` 0.3491..0.5217, `LR Delay Link Enabled` 0. |
| 6 Model Delay | 30 | 16 | `Model Delay` prefix: `Crossover` 0..0.6137, `Drive` 0..0.1231, `Dry / Wet` 0..0.4279, `Feedback` 0.1..0.6284, `HPF Frequency` 0..0.3923, `Input Gain` 0, `LPF Frequency` 0.7052..1, `Model` 0..1, `Ping Pong Enabled` 0..1, `Slew` 0.5..0.5587, `Tone` 0.1463..1, `Width` 0.4517..1. Shared: `Delay BPM Sync Enabled` 0..1, `Delay Left Length` and `Delay Right Length` both 0.2442..0.6458, `LR Delay Link Enabled` 0..1. |
| 7 Grain Delay | 21 | 12 | `Grain Delay` prefix: `Density` 0.1636..0.8902, `Detune` 0, `Dry` 0.5662..1, `Feedback` 0.15..0.4921, `Pitch` 0..1, `Rate` 0.2..0.6285, `Spread` 0.3066..1, `Tilt` 0..0.8218, `Time` 0.2389..0.8185, `Wet` 0..0.8349, `Width` 0.7063..1. Shared: `Delay BPM Sync Enabled` 0..1. |
| 8 Room Reverb | 2 | 4 | `Room Reverb` prefix: `Damping` 0.4083, `Delay` 0.0613, `Dry / Wet` 0.0972, `Size` 0.6881 |
| 9 Big Reverb | 56 | 20 | `Big Reverb` prefix: `Damping Frequency` 0.4370..1, `Damping Gain` 0.3662..1, `Decay` 0.3925..0.9485, `Density` 0.1184..1, `Dry / Wet` 0..0.7933, `Early Gain` 0.1102..1, `Late Gain` 0.3317..1, `Pre Delay` 0.1306..0.5222, `Room Size` 0.2519..1, `Stereo Width` 0.5471..1. Other prefix: `Reverb2` (see next paragraph). |
| 10 Filter | 0 | 0 | See format 2.0.9 candidates. |
| 11 Compressor | 16 | 7 | `Compressor` prefix: `Attack` 0.0576..0.2001, `Dry / Wet` 1, `In Gain` 0.2857..0.4929, `Out Gain` 0.2504..0.3575, `Ratio` 0.1843..0.4260, `Release` 0.5921..0.6957, `Threshold` 0.6724..0.8 |
| 12 Model Dist | 0 | 0 | See format 2.0.9 candidates. |
| 13 Flanger | 6 | 8 | `Flanger` prefix: `Depth` 0.5623..0.6278, `Dry / Wet` 0, `Feedback` 0.65..0.7708, `Mode` 0..1, `Phase` 0, `Position` 0.3..0.5306, `Rate` 0.0940..0.2170, `Stereo Width` 0.4961..1 |
| 14 Phaser | 7 | 10 | `Phaser` prefix: `Depth` 0.5324..0.5857, `Dry / Wet` 0, `Feedback` 0, `Mix` 0.43, `Phase Offset` 0, `Pitch` 0.5487..0.5663, `Rate` 0.0194..0.0873, `Resonance` 0.3..0.6328, `Stages` 2, `Sync` 1 |
| 15 Noise Gate | 0 | 0 | See format 2.0.9 candidates. |
| 16 Utility Gain | 51 | 6 | `Utility` prefix: `Gain` 0.5..0.5529, `Output Config` 0, `Pan` 0, `Phase Shift L` 0, `Phase Shift R` 0, `Width` 0.2463..0.5 |

The survey also found settings that the active type does not explain. The 1,445 empty slots hold four dormant Chorus settings. Some Big Reverb slots use the prefix `Reverb2` instead of `Big Reverb`.

The `Reverb2` observations give `Damping Frequency` 0.5656, `Damping Gain` 0, `Decay` 0.6..0.76, `Density` 0.2898, and `Early Gain` 0.8442. They also give `Late Gain` 1, `Mix` 0.19, `Pre Delay` 0.8331, `Room Size` 0.4126, and `Stereo Width` 0.2791. The [VST3 readback](#vst3-readback-of-effect-settings) shows that the plugin reads only the `Big Reverb` form in a 2.0.11 file. The Phaser `Mix` record of the survey is the same case. Solstice keeps `Reverb2` and `Phaser Mix` records as unknown bytes and does not edit them. When Solstice upgrades a preset in format 2.0.6 through 2.0.10, it also adds the matching `Big Reverb` record for each `Reverb2` record. [Preset editing](PRESET_EDITING.md#save-or-make-a-copy) gives the rule.

No 2.0.11 preset in the survey uses Filter, Model Dist, or Noise Gate. Presets in format 2.0.9 use them, so the table that follows gives their candidate fields from that format. Slice A of the [structural editing design](../design/structural-editing.md#slice-a-fixtures) exports a 2.0.11 fixture of each type with Equator2 2.5.1. If Equator2 does not offer a type, Solstice keeps its records and keeps the type read-only.

| Type | Loaded slots in 2.0.9 | Settings | Stored names and observed ranges in 2.0.9 |
| --- | ---: | ---: | --- |
| 10 Filter | 123 | 13 | `Filter` prefix: `Comb Delay` 0.0275..0.6055, `Comb Feedback` -0.3574..0.9896, `Comb Mix` -0.9091..0.9291, `Cutoff` 0..1, `Drive` 0..0.3003, `Dry / Wet` 0..1, `Resonance` 0..0.7942, `Tone Enabled` 0..1, `Tone HPF` 0..0.6051, `Tone LPF` 0.7471..1, `Type` 0..14, `Waveshaper Bias` 0..0.2376, `Waveshaper Level` 1 |
| 12 Model Dist | 185 | 7 | `Model Distortion` prefix: `Drive` 0..1, `Dry / Wet` 0..1, `High Cut` 0..0.4820, `Input Gain` 0.1988..1, `Kind` 0..21, `Low Cut` 0.2953..1, `Output Gain` 0.2834..1 |
| 15 Noise Gate | 4 | 8 | `Noise Gate` prefix: `Attack` 0.5, `Dry / Wet` 1, `High Pass` 0.5, `Hold` 0.5, `Hysteresis` 0.4909, `Low Pass` 0.5, `Release` 0.5182, `Threshold` 0.4909 |

### VST3 readback of effect settings

A survey range shows only the values that presets use. Solstice needs the range that the plugin permits, so the [VST3 effect readback](../../test-data/equator2-2.0.11/evidence/vst3-effect-readback/README.md) asks the plugin. After a preset load, the plugin state holds every setting of all 16 types in each of the 12 slots. The settings of a type that a slot does not use have their defaults. Thus one load gives the full setting list, the order, and the default of each type. The readback then writes values out of range and reads them back. The plugin clamps each value to the nearest end of its range and stores each stepped value as a whole number. These two results give the permitted range and the step of each setting.

Most settings are continuous in `0..1`. The table gives the other settings.

| Settings | Range | Step |
| --- | --- | --- |
| `EQ Gain 1` to `EQ Gain 5`, `Filter Comb Mix`, `Filter Comb Feedback`, `Utility Pan` | `-1..1` | Continuous |
| `Delay BPM Sync Enabled`, `LR Delay Link Enabled`, `Model Delay Ping Pong Enabled`, `Filter Tone Enabled`, `Filter Tone Post Mode Enabled`, `Flanger Mode`, `Phaser Sync`, `Phaser Feedback`, `Utility Phase Shift L`, `Utility Phase Shift R` | `0..1` | 1 |
| `Model Delay Model`, `EQ Type 1` to `EQ Type 5` | `0..2` | 1 |
| `Phaser Stages`, `Utility Output Config` | `0..3` | 1 |
| `Filter Type` | `0..14` | 1 |
| `Model Distortion Kind` | `0..24` | 1 |

The plugin has 25 distortion kinds. The 2.0.9 survey range `0..21` shows only the kinds that presets use. Each EQ band also has an `EQ Type N` setting with default 0. Equator2 2.5.1 does not write it, so an EQ that Equator2 adds has 15 records and the plugin uses the default type.

The plugin has no `Reverb2` or `Phaser Mix` setting. Neither name is in the setting list. The plugin keeps such a record and its value unchanged, and it does not clamp a value out of range.

The VST3 does not give effect settings as host parameters. Thus the host has no value text for them, and the units come from renders. A render check plays the same note with two values of one setting and compares the output. The checks confirm these mappings from the stored value `v`:

| Setting | Confirmed mapping |
| --- | --- |
| `Utility Gain` | Gain in dB is `-100 + 136 × v^(1/2.254249)`. The value 0.5 gives 0 dB. |
| `EQ Frequency N` | The band centre in Hz is `20 × 750^v`. |
| `EQ Gain N` | The band gain in dB is `24 × v`. |
| `EQ Q N` | The band Q is `0.1 + 9.9 × v`. With the default type, the band is a second-order peaking filter. |
| `Compressor Out Gain` | Gain in dB is `-20 + 70 × v`. The default 0.285714 gives 0 dB. |
| `Compressor Threshold` | A change of `v` by 1 changes the threshold by 60 dB. |
| `Noise Gate Attack` | The attack time is proportional to `0.0001 + 4.9999 × v²`. |

The [fixed-MIDI effect ledger](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md) records the measured effect output. A state readback checks the input values. The render checks the sound.

### Display and write permission

An editable setting needs a default, a permitted range or enum, a step, and display facts. A range from the survey shows only the values that presets use, so it is not the permitted range of a control. The [VST3 readback](#vst3-readback-of-effect-settings) gives the default, the permitted range, and the step.

The display facts come from controlled observations of Equator2: the control labels, units, choice text, and display transform of each effect. For example, the [Bitcrusher inspector](EDITOR_UI.md#effects) shows `Drive`, `Reduce`, `Crush`, `Tone`, `Level`, and `Dry / Wet` in that order. Until those facts exist, a read-only value shows the stored decimal without a unit.

The [field proof](../design/structural-editing.md#prove-each-effect-setting) tests the written values, the clamping, and the audible effect in the VST3. The generator keeps a setting read-only until its current facts match a passing proof. For a permitted write, the VST3 readback must give the same raw value within the existing numeric tolerance.

The plugin changes some values when it loads them. For example, the VST3 rescales Wavetable Unison. Such a field cannot pass the VST3 readback, but its stored value still belongs to Equator2. An Equator2 save-back proof can make it editable. Equator2 loads presets that Solstice wrote with the minimum, the maximum, and one interior value of the field. Equator2 saves each preset again, and every byte except the root `uuid` must stay the same. An Equator2 export at the control maximum must also store the maximum of the facts. A field that uses this proof gives the Studio Player limit in its tooltip. When you edit such a field, the audition reload expects the scaled value that Studio Player keeps, not the written value. For Wavetable Unison, that value is the written value times 4/9. The VST3 field proof records this scale for each written value. The display transform changes only what the control shows, not the stored value.

## Global

The global fields control tuning, voice mode, glide, and the preset output level.

| Field ID | Stored type and range | Step | Default | Display |
| --- | --- | --- | --- | --- |
| `Octave Shift` | Integer `-3..3` | 1 | 0 | Octaves with `+` for positive values and the suffix `Oct` |
| `Transpose` | Integer `-11..11` | 1 | 0 | Semitones, no suffix |
| `Fine Tune` | Integer `-99..99` | 1 | 0 | Cents, no suffix |
| `Voice Mode` | Enum `0..2` | 1 | 0 | Poly, Mono Retrigger, Mono Legato |
| `Portamento Duration` | Float `0..1` | — | 0 | `10 × v^3` s, from 0 s to 10 s |
| `Portamento Sync` | Toggle `0..1` | 1 | 0 | Off, On |
| `Preset Level` | Float `0..1` | — | 0.661516 (0 dB) | Source Level gain multiplied by `10^0.3` before conversion to dB |
| `Modulation Legacy Mode` | Enum `0..1` | 1 | 1 | Off, On |
| `Slide Absolute To Relative Mode Enabled` | Enum `0..1` | 1 | 1 | Absolute, Relative |

In `init MPE`, Modulation Legacy Mode is Off instead of On. The VST3 readback test set the state version to `2.0.01`, `2.0.02`, and `2.0.16`. The first state read back On; the other two read back Off. Their render RMS values were all `0.06989`. The comparison between the `2.0.16` and `2.0.01` states had a difference RMS of `0`. A direct Off and On proof with an active `Amp Envelope:0` to `Filter 1:0` route also stays inaudible. The field remains read-only and has a documented non-audible exclusion.

## Open facts

The family tables cover 440 IDs. This table gives the known values and the open facts for the other 18 IDs. The `<Filter>` and `<Envelope>` patterns have the same meaning as in their family tables.

| Field ID or pattern | Known values | Open fact | Confirmed by export |
| --- | --- | --- | --- |
| `<Filter> Comb Delay` | Continuous `0..1`. Default `0.5`. The display uses ms. | Transform to ms | — |
| `Math N Scale Factor`, N = 1 to 4 | Continuous `0..1`. Default `0.5`. The display uses percent. | Transform to percent | — |
| `Voice Count` | The Equator2 Poly menu lists every integer from `2` to `16`. `init MPE` stores `16.0`. Mono hides the selector. | — | [Equator2 VST3 state and MIDI measurements](https://github.com/sabbour/solstice/issues/714#issuecomment-8250526377) |
| `Ring Mod Enabled` | Equator2 reads this as a legacy name. `init MPE` stores `0`. In one test, the VST3 kept `1.0` and the render difference RMS was `0` with ring modulation sent to Dry. Changing the ring mod amount changed that render. | Accepted values, default, and behavior in other presets or signal paths | [help facts readback](../../test-data/equator2-2.0.11/evidence/host-vst3-help-facts/) |
| `FMEnabled` | Equator2 reads this preset field outside its parameter list. `init MPE` stores `0`. In one test, the VST3 kept `1.0` and the render difference RMS was `0` with Source 2 modulating Source 1 at amount `0.5`. Changing the FM amount changed that render. | Accepted values, default, and behavior in other presets or signal paths | [help facts readback](../../test-data/equator2-2.0.11/evidence/host-vst3-help-facts/) |
| `Pressure Mapping Coef`, `Strike Mapping Coef`, `Pitch Bend Mapping Coef` | Equator2 reads these fields as MPE settings. `init MPE` stores `0`. One test set all three to `1.0` and recorded render difference RMS `0` for a single note. It did not send Pressure, Strike, or Pitch Bend input. | Accepted values, defaults, and behavior with the named gestures | [help facts readback](../../test-data/equator2-2.0.11/evidence/host-vst3-help-facts/) |

Each Granular voice starts its scan at Position. The Amp Envelope route to `Source N:24` adds its weighted curve to Scan Rate. The engine limits the sum to `0..1` before it advances the scan. The scan wraps inside the sample region. Each new grain uses the current position. Grain Direction changes playback inside a grain without a change to scan speed.

At note-off, the voice continues to scan the sample and start grains until the Amp Envelope release ends. This keeps long releases audible after the last grain from the held note ends.

With Update Grain Pitch off, each grain keeps its pitch at launch. In the 48 kHz Granular test, MIDI note 60 starts at frame 0. Channel 2 receives an octave bend at frame 1000. At 16 grains per second, the first sample that differs from the unbent note is at frame 3000.

In Creep Bell, Slide 1 sets the level of a bipolar triangle in LFO 1. Each note starts its own 4 Hz cycle. With Update Grain Pitch off, each new grain takes its pitch from that cycle and its pitch variation from Press 1. Slide 1 also moves Filter 1 Cutoff and the Big Reverb mix. The shared reverb uses the highest Slide 1 curve value across the voices.

Macro 1 raises Source 2 Level from zero and moves Filter 2 Cutoff. Solstice prepares the built-in `sine` wavetable before the note starts. Macro 2 increases Granular Rate and decreases Grain Size. Macro 3 changes the attacks of the Amp Envelope and Envelope 2. Macros 4 and 5 change Chorus Speed and Dry / Wet. The engine applies each amount to the stored value before it converts the result to gain, time, or frequency.

In a 48 kHz Equator2 render, a 327,495-frame region started at Position `0.24`. At Scan Rate `0.25`, the scan reached the start in 1.64 seconds. At `0`, it took 0.82 seconds. A pitch change of one octave and a change of Grain Direction kept the same scan time.

The family tables leave the frequency display open for LFO and Multi-mod with BPM Sync Enabled On.

## Parameters outside the schema

Equator2 defines more parameters than the `init MPE` schema contains. This table lists the additional groups and field patterns.

| Family | Additional parameters |
| --- | --- |
| LFO, Math, and Multi-mod | LFO 6 to 10, Math 5 to 10, and Multi-mod 3 to 4 |
| Sources | Type-specific fields on all six sources, for example `Source 6 Wavetable Position` and `Source 1 Granular Rate` |
| Source voice and phase | `Source N Source Voice Mode` and `Source N Phase Reset` |
| Shepard Tone | `Source N Shepard Tone` with suffixes `Enable`, `Centre Freq`, and `Interval` |
| Source triggers | `Source N Source Trigger` with suffixes `Input`, `Enabled`, `Threshold`, `Direction`, `Hysteresis`, `Hold`, `Strum`, `Strum Smoothing`, and `Strum Scaler` |
| Source parameter slots | `Source N Parameter P` with N = 1 to 6 and P = 1 to 16 |
| Filters | `<Filter> Tone Mode` and `<Filter> Param EQ Freq N`, `<Filter> Param EQ Gain N`, `<Filter> Param EQ Q N`, and `<Filter> Param EQ Type N` |
| Envelopes | `<Envelope> Channel Filter` |
| Multi-mod | `Multi-mod N Position` and `Multi-mod N Channel Filter` |
| Math | `Math N Roc Smoothing` |
| Effects | `Effect N Parameter P` with N = 1 to 12 and P = 1 to 20 |
| Gestures | `Gesture N Lag Up` and `Gesture N Lag Down` across 16 slots |

## Related documents

A field becomes editable in Solstice after the hosted VST3 proves its facts: the plugin keeps the minimum, the maximum, and an interior value, clamps a value past the range, and sounds different at the two ends. These documents define how a field moves from the preset inventory to the editor:

- [Preset format: Field schema](PRESET_FORMAT.md#field-schema): The machine-readable field contract
- [Control matrix](CONTROL_MATRIX.md): The native IDs and exact `init MPE` values
- [Preset editing](PRESET_EDITING.md): The editing workflow and the rules that keep other preset bytes intact
- [Phase 4: Give each editable field evidence](../design/phase-4-preset-wiring.md#give-each-editable-field-evidence): The VST3 field proof and the generator that makes a field editable.
