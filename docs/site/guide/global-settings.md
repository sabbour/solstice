# Global settings

Keep chords full in `Poly`, or make a lead slide from one note to the next in `Mono Legato`. `VOICE MODE` controls how the whole preset responds to your hands.

Select `GLOBAL` in the top bar to open `GLOBAL PRESET SETTINGS`. Press Escape to close it.

<div class="sol-compare">
  <figure class="sol-frame">
    <span class="sol-state">Poly</span>
    <img src="/images/global-poly.png" alt="The GLOBAL PRESET SETTINGS panel in Poly voice mode">
    <figcaption>Poly plays chords. Portamento controls are inactive.</figcaption>
  </figure>
  <figure class="sol-frame">
    <span class="sol-state">Mono</span>
    <img src="/images/global-mono.png" alt="The GLOBAL PRESET SETTINGS panel in Mono voice mode with portamento controls">
    <figcaption>Mono plays one note at a time. Portamento controls are active.</figcaption>
  </figure>
</div>

## Play a Mono Legato glide lead

Use a fresh `init MPE` preset for a clear comparison between an overlapping phrase and a detached phrase:

1. Select `NEW` and create `init MPE`. Wait for `VST3 Ready`.
2. In `AMP ENV`, set `Attack` near `40 ms`. Set `Sustain` near `80%`.
3. Open `GLOBAL`. Set `VOICE MODE` to `Mono Legato`.
4. Leave `TIME SYNC` off. Set `Time` under `PORTAMENTO DURATION` near `0.12 s`.
5. Hold middle C on a MIDI keyboard. Play the G above it before you release C.
6. Play C and G again with a gap between the notes. Listen for the new attack.
7. Select `Mono Retrigger`. Repeat the overlapping phrase to hear the envelope restart on G.
8. Return to `Mono Legato`. Save the lead with `SAVE AS`.

In `Mono Legato`, overlap the notes to hear the pitch glide without a fresh attack. A gap ends the legato phrase. If the slide lags behind fast notes, set `Time` near `0.06 s`.

Portamento connects two played pitches. MPE `Glide` bends the pitch of a held note as your finger moves left or right. A standard MIDI keyboard is enough for the portamento recipe.

## Fit the whole preset to the part

- **Chords:** Select `Poly`. The stored voice count limits simultaneous notes. This limit is separate from `Unison`, which stacks copies within one note.
- **Register:** Use `OCTAVE SWITCH` to move the whole part by an octave. Use `Coarse` for semitones and `Fine` for cents.
- **Loudness:** Use global `Level` to match the preset to the track. Use source `Level` to balance layers inside the preset.
- **Vertical touch:** Set `PRESET SLIDE MODE` to `Absolute` if finger position must set the starting value. Select `Relative` to start from the midpoint and respond to movement.

## Know what you can change in 0.1.0

- **Editable:** `VOICE MODE`, whole-preset tuning and level, and `PRESET SLIDE MODE`. In a mono mode, `PORTAMENTO DURATION` and `TIME SYNC` are also editable.
- **Read-only:** Polyphonic voice count and `FX MOD`, which shows which active notes drive shared effect modulation.
- **Disabled:** `CLOCK`, `TEMPO`, and `TAP`. In `Poly`, portamento controls are also disabled.
