# Filters

Use a low-pass filter to leave room for vocals or turn a bright source into a bass. Start with `Cut`. Use `Res` to give the new edge a sharper focus.

<figure class="sol-frame">
  <img src="/images/filters-panel.png" alt="The FILTER 1 and FILTER 2 panels on the SYNTH page">
</figure>

## Make a snappy plucked bass

This bass fades even if you hold the key. The filter sets the color. The amp envelope sets the length of the pluck.

1. Select `NEW` and create `init MPE`. Wait for `VST3 Ready`.
2. On `SYNTH`, turn on `FILTER 1`. Select `LP24`.
3. Set `Cut` near `450 Hz`. Set `Res` near `35%`.
4. In `AMP ENV`, set `Attack` near `5 ms`. Set `Decay` near `350 ms`. Set `Sustain` to `0%`.
5. Set `Release` near `80 ms`.
6. Hold a low note until it fades. Then play the same note in short taps.
7. If the pluck sounds dull, raise `Cut` toward `700 Hz`. If it whistles, reduce `Res` toward `20%`.
8. Save the bass with `SAVE AS`.

`Res` boosts a narrow band near `Cut`. If `Cut` stays high, that peak adds edge rather than body. The note can sound thin beside the peak. Lower `Cut` first, then add enough `Res` to hear the shape without losing the low note.

For a brighter attack that darkens as it fades, start from a preset with an envelope route to `Filter 1 Cut`. Raise its existing amount in [Modulation and expression](/guide/modulation). Keep `Cut` low so the envelope has room to open the filter.

## Decide which layers to filter

A source filter in the Wavetable panel changes that layer alone. `FILTER 1` and `FILTER 2` change every layer with a send to those filters. If a cutoff sweep makes no difference, check the filter power and the source sends on [Routing](/guide/routing).

Use the filter type to solve a specific problem:

- **Darken a lead or pad:** Use `LP12` for a softer roll-off or `LP24` for a sharper one.
- **Clear room for the bass:** Use `HP12` or `HP24` to reduce low frequencies.
- **Narrow a sound or remove one band:** Use `BP` to keep the band around `Cut`. Use `NOTCH` to remove it.
- **Try a state-variable response:** Compare `SV LP`, `SV HP`, or `SV BP` with a standard filter at the same `Cut`.
- **Add a hollow ring:** Select `COMB`. Move `Delay` to change the color. Raise `Feedback` for more ringing. Change `Mix` to blend or invert the delayed signal.
- **Add grit:** Select `SATURATION` or `WAVEFOLDER`. Raise `Drive` for more harmonics. Move `Bias` to change their balance. Match the loudness with `Level`.

Filter power, type, and the controls for the selected type are **Editable**. Controls for other types are inactive. `Key` tracks note pitch. If high notes sound dull, raise `Key` so that higher notes open the filter more.

`TONE` has separate `HPF` and `LPF` controls. Use `PRE` to cut bass before it drives a shaper. Use `POST` to take the edge off the harmonics the shaper adds. These settings are **Editable**.

## Cutoff, slope, and resonance

`Cut` sets the cutoff or center frequency of the selected response. A low-pass filter reduces frequencies above cutoff. A high-pass filter reduces frequencies below cutoff. A band-pass filter keeps a band around its center frequency. A notch filter removes a band around its center frequency.

An octave is a doubling or halving of frequency. The numbers in `LP12`, `LP24`, `HP12`, and `HP24` give the slope in decibels per octave far into the stopband. For each octave farther into that band, a 12 dB slope reduces amplitude to about one quarter of its previous value. A 24 dB slope reduces it to about one sixteenth. Near cutoff, the response bends into that slope instead of starting at full steepness.

`Res` changes the strength and width of the response near cutoff. Quality factor, or Q, describes how narrow a resonance is relative to its center frequency. For a band-pass response, Q equals the center frequency divided by the bandwidth between the two half-power points. Higher Q gives a narrower band. In a low-pass or high-pass response, higher Q gives more emphasis near cutoff and longer ringing after a short input.

`Key` links cutoff to note pitch. Positive values raise the cutoff as you play higher notes. Negative values reverse that direction. At zero, the filter uses the same base cutoff across the keyboard.

## State-variable filters

A state-variable filter uses two linked integrators in a feedback circuit. Each integrator accumulates its input over time. The two stored values are the filter states. The circuit gives low-pass, band-pass, and high-pass outputs from different points in the same structure.

The `SV LP`, `SV BP`, and `SV HP` families name those responses. The 12 and 24 variants select different roll-off slopes. This topology separates cutoff from damping, so a cutoff sweep moves the response while the resonance control sets its emphasis. At the same cutoff, two filter designs can still differ in gain and phase near the cutoff.

## Comb delay and feedback

`COMB` combines a signal with a short delayed copy. Some frequencies line up in phase and reinforce each other. Others arrive out of phase and cancel. The resulting peaks and dips resemble the teeth of a comb.

`Delay` sets the spacing. A 5 ms delay creates a peak pattern that repeats every 200 Hz (one divided by the delay in seconds). A longer delay puts the peaks closer together. `Feedback` sends part of the delayed signal back into the delay. A larger feedback magnitude makes the peaks narrower and the ringing longer. Changing the feedback sign moves the resonances between the two sets of frequencies.

`Mix` controls the contribution of the delayed path to the direct path. At `0%`, it gives the two paths equal weight. Inverting the delayed contribution swaps reinforcement and cancellation in the simple two-path case.

## Saturation, wavefolding, and tone

`SATURATION` compresses waveform peaks as they approach a limit. `WAVEFOLDER` bends peaks back toward the center after they cross a threshold. Both change the shape of each cycle and add harmonics. A wavefolder can create extra bends within one cycle as the input crosses more fold points.

`Drive` increases the signal into the shaper. `Bias` offsets the signal so its positive and negative halves meet the shaper at different levels. Symmetric shaping of a centered sine wave produces odd harmonics. An offset breaks that symmetry and introduces even harmonics. `Level` sets the output after shaping, separate from `Drive`.

`TONE` switches its pair of filters on or off. `HPF` reduces low frequencies, and `LPF` reduces high frequencies. In `PRE`, they change which frequencies drive the shaper. In `POST`, they change the balance of the original and new harmonics after shaping.
