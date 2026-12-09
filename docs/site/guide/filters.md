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
