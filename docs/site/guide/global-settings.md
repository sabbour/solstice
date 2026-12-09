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

### Voice allocation and envelope restart

A voice is the signal path that plays one note, with its own source and envelope state. In `Poly`, each new note gets an available voice. A note in its release stage still uses a voice. When all voices are busy, a new note must reuse one and replace its sound. The stored voice count limits active voices. `Unison` instead changes the number of oscillator copies within one voice.

Both mono modes use one voice. In `Mono Retrigger`, a new note restarts the envelope attack, even when the previous key stays down. In `Mono Legato`, an overlapping note changes the pitch but keeps the envelope in its current stage. After a gap, the next note starts a new attack. This distinction controls articulation even when portamento is at zero.

`FX MOD` shows which active notes drive modulation of the shared effects. A shared effect processes mixed audio, so it needs one control value from all the active voices. `Most Recent Note`, `Lowest Note`, and `Highest Note` each use the value of one note. `Average` uses the mean of the values from all active notes.

### Portamento time and tempo

In either mono mode, portamento moves the voice from the previous pitch to the new pitch when you overlap two notes. A short `Time` gives a quick transition. A longer `Time` makes the intermediate pitches audible. With `TIME SYNC` off, `Time` uses seconds. With `TIME SYNC` on, the duration follows the tempo as a beat division. A slower tempo gives the same division more time in seconds.

Portamento changes pitch between notes. MPE `Glide` changes pitch within a note. MPE `Slide` controls expression on a separate axis and moves pitch only when a preset routes it there.

### Register, level, and vertical touch

Use `OCTAVE SWITCH` to move the whole part in 12-semitone steps. Use `Coarse` for semitones and `Fine` for cents. A shift of one octave up doubles every note frequency. Use global `Level` to match the preset to the track. Use source `Level` to balance layers inside the preset.

In `Absolute` slide mode, the position of your finger sets the starting Slide value. A touch near the top starts higher than a touch near the bottom. In `Relative`, each touch starts from the midpoint. Movement from the initial contact position raises or lowers the value. Relative mode gives two notes the same starting Slide value even when you touch them at different heights.

## Know what you can change in 0.1.0

- **Editable:** `VOICE MODE`, whole-preset tuning and level, and `PRESET SLIDE MODE`. In a mono mode, `PORTAMENTO DURATION` and `TIME SYNC` are also editable.
- **Read-only:** Polyphonic voice count and `FX MOD`, which shows which active notes drive shared effect modulation.
- **Disabled:** `CLOCK`, `TEMPO`, and `TAP`. In `Poly`, portamento controls are also disabled.
