# Filters

A filter changes the balance of frequencies in a signal. The response graph shows which frequencies pass and which lose level. A delay or a nonlinear shaper occupies the same filter slot, but changes the signal in a different way.

<figure class="sol-frame">
  <img src="/images/filters-panel.png" alt="The FILTER 1 and FILTER 2 panels on the SYNTH page">
</figure>

## Source and shared filters

A source filter changes one layer before its sends. `FILTER 1` and `FILTER 2` change the signal that reaches them through [Routing](/guide/routing). Power enables the stage, and the type selector determines which response and controls it uses. A path that bypasses the filter keeps its original spectrum.

## Cutoff, slope, and resonance

`Cut` sets the cutoff or center frequency of the selected response. A low-pass filter (`LP`) reduces frequencies higher than the cutoff. A high-pass filter (`HP`) reduces frequencies lower than the cutoff. A band-pass filter (`BP`) keeps a band around its center frequency. A `NOTCH` filter removes a band around its center frequency.

An octave is a doubling or halving of frequency. The numbers in `LP12`, `LP24`, `HP12`, and `HP24` give the slope in decibels per octave far into the stopband. For each octave farther into that band, a 12 dB slope reduces amplitude to about one quarter of its previous value. A 24 dB slope reduces it to about one sixteenth. Near cutoff, the response bends into that slope instead of starting at full steepness.

`Res` changes the strength and width of the response near cutoff. Quality factor, or Q, describes how narrow a resonance is relative to its center frequency. For a band-pass response, Q equals the center frequency divided by the bandwidth between the two half-power points. Higher Q gives a narrower band. In a low-pass or high-pass response, higher Q gives more emphasis near cutoff and longer ringing after a short input.

`Key` links cutoff to note pitch. Positive values raise the cutoff as you play higher notes. As a result, more of the harmonics of a high note pass through a low-pass filter. Negative values reverse that direction. At zero, the filter uses the same base cutoff across the keyboard.

## State-variable filters

A state-variable filter uses two linked integrators in a feedback circuit. Each integrator accumulates its input over time. The two stored values are the filter states. The circuit gives low-pass, band-pass, and high-pass outputs from different points in the same structure.

The `SV LP`, `SV BP`, and `SV HP` families name those responses. The 12 and 24 variants select different roll-off slopes. A cutoff sweep moves the response, while `Res` controls damping and sets its emphasis. At the same cutoff, two filter designs can differ in gain and phase near the cutoff.

## Comb delay and feedback

`COMB` combines a signal with a short delayed copy. Some frequencies line up in phase and reinforce each other. Others arrive out of phase and cancel. The resulting peaks and dips resemble the teeth of a comb.

`Delay` sets the spacing. A 5 ms delay creates a peak pattern that repeats every 200 Hz (one divided by the delay in seconds). A longer delay puts the peaks closer together. `Feedback` sends part of the delayed signal back into the delay. A larger feedback magnitude makes the peaks narrower and the ringing longer. Changing the feedback sign moves the resonances between the two sets of frequencies.

`Mix` controls the contribution of the delayed path to the direct path. At `0%`, it gives the two paths equal weight. Inverting the delayed contribution swaps reinforcement and cancellation in the simple two-path case.

## Saturation, wavefolding, and tone

`SATURATION` compresses waveform peaks as they approach a limit. `WAVEFOLDER` bends peaks back toward the center after they cross a threshold. Both change the shape of each cycle and add harmonics. A wavefolder can create extra bends within one cycle as the input crosses more fold points.

`Drive` increases the input level and makes the nonlinear stage change more of the waveform. `Bias` offsets the signal so its positive and negative halves meet the shaper at different levels. A symmetric shaper driven by a centered sine wave produces odd harmonics. An offset breaks that symmetry and introduces even harmonics. `Level` sets the output after shaping, separate from `Drive`.

`TONE` switches its pair of filters on or off. `HPF` sets the cutoff of the high-pass filter, and `LPF` sets the cutoff of the low-pass filter. In `PRE`, they change which frequencies drive the shaper. In `POST`, they change the balance of the original and new harmonics after shaping.

## Control access in 0.1.0

Filter power, type, and the controls for the selected type are **Editable**. The tone controls are also **Editable**. Controls for inactive types are **Disabled**.

## Examples

### Example: Make a snappy plucked bass

This bass fades even if you hold the key. The filter sets the color. The amp envelope sets the length of the pluck.

1. Select `NEW` and create `init MPE`. Wait for `Solstice Ready`.
2. On `SYNTH`, turn on `FILTER 1`. Select `LP24`.
3. Set `Cut` near `450 Hz`. Set `Res` near `35%`.
4. In `AMP ENV`, set `Attack` near `5 ms`. Set `Decay` near `350 ms`. Set `Sustain` to `0%`.
5. Set `Release` near `80 ms`.
6. Hold a low note until it fades. Then play the same note in short taps.
7. If the pluck sounds dull, raise `Cut` toward `700 Hz`. If it whistles, reduce `Res` toward `20%`.
8. Save the bass with `SAVE AS`.

### Example: Add a bright attack to a bass

1. Open a bass preset with an envelope route to `Filter 1 Cut`. If it is read-only, make a copy with `SAVE AS`.
2. Set a low base `Cut` on `FILTER 1`. This leaves room for the envelope to raise the cutoff.
3. In [Modulation and expression](/guide/modulation), increase the existing envelope route to `Cut`.
4. Play a note. Listen for the filter to open at the attack and close as the envelope decays.
5. If the full note sounds too bright, reduce the base `Cut`. If the attack alone sounds harsh, reduce the route amount.
