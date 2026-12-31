# Global settings

Global settings apply to the whole preset. `VOICE MODE` determines how many notes sound at once and when their envelopes restart. Tuning, level, and the response to vertical touch also apply across the preset.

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

## Voice allocation and envelope restart

A voice is the signal path that plays one note, with its own source and envelope state. In `Poly`, each new note gets an available voice. A note in its release stage still uses a voice. When all voices are busy, a new note must reuse one and replace its sound. The stored voice count limits active voices. `Unison` instead changes the number of oscillator copies within one voice.

In either editor, select `Poly` and set `Voice Count` from `2 Voices` to `16 Voices`. Save the preset to keep the limit. Mono keeps the count for your return to Poly.

At the limit, the engine replaces the oldest note in release first. If all keys stay down, it replaces the oldest middle note and keeps the outer notes. With two held notes, it replaces the higher one.

Both mono modes use one voice. In `Mono Retrigger`, the previous note fades for 1 ms before the next attack. In `Mono Legato`, an overlapping note changes the pitch but keeps the envelope in its current stage. After a gap, the next note starts a new attack.

`FX MOD` shows which active notes drive modulation of the shared effects. A shared effect processes mixed audio, so it needs one control value for a modulated setting. `Most Recent Note`, `Lowest Note`, and `Highest Note` each use the value of one note. `Average` uses the mean of the values from all active notes.

## Portamento time and tempo

In either mono mode, portamento moves the voice from the previous pitch to the new pitch when you overlap two notes. A short `Time` gives a quick transition. A longer `Time` makes the intermediate pitches audible. With `TIME SYNC` off, `Time` uses seconds. With `TIME SYNC` on, the duration follows the tempo as a beat division. A slower tempo gives the same division more time in seconds.

Portamento changes pitch between notes. Voice mode controls whether the envelope starts again. MPE `Glide` bends the pitch of a held note. MPE `Slide` supplies a separate expression value. A route from Slide to pitch lets that gesture change the pitch.

In both mono modes, the glide starts slowly and accelerates to the selected speed. At zero duration, pitch changes immediately.

## Choose a clock

In the desktop Solstice engine, set `TEMPO` from 30 to 240 BPM or press `TAP` in time with the music. The internal clock starts at 120 BPM.

In Solstice VST3, open `GLOBAL` and choose a `CLOCK` source:

- `EXTERNAL` follows the DAW by default. The tempo field shows `DAW`. Before the first valid tempo, playback uses 120 BPM. If the DAW stops sending tempo, playback keeps the last valid rate.
- `INTERNAL` restores your previous tempo. Set `TEMPO` or use `TAP` to change it.

With **Sync** on, **Perform** and **GLOBAL** share the same tempo. The DAW project saves the clock choice and internal tempo for each instance. The preset stores neither. [DAW grid](/guide/play-and-audition#play-smart-chords-and-arpeggios) still needs a running transport, a current DAW tempo and a beat position.

## Register, level, and vertical touch

`OCTAVE SWITCH` moves the whole part in 12-semitone steps. A shift of one octave up doubles every note frequency. `Coarse` shifts the pitch in semitones, while `Fine` shifts it in cents. Global `Level` scales the whole preset. Source `Level` instead changes the balance between layers.

In `Absolute` slide mode, the position of your finger sets the starting Slide value. A touch near the top starts higher than a touch near the bottom. In `Relative`, each touch starts from the midpoint. Movement from the initial contact position raises or lowers the value. Relative mode gives two notes the same starting Slide value even when you touch them at different heights.

## Control access

`GLOBAL` opens `GLOBAL PRESET SETTINGS`. Escape closes the panel.

- **Editable:** `VOICE MODE`, whole-preset tuning and level, `FX MOD`, and `PRESET SLIDE MODE`.
- **Mono modes:** `PORTAMENTO DURATION` and `TIME SYNC` are available.
- **Poly:** `Voice Count` sets the limit for the preset.
- **Internal clock:** `TEMPO` and `TAP` set the rate. The desktop Studio Player engine disables these controls.

## Examples

### Example: Play a Mono Legato glide lead

A standard MIDI keyboard sends the overlapping notes for this example. The glide comes from portamento, not from an MPE gesture.

1. Select `NEW` and create `init MPE`. Wait for `Solstice Ready`.
2. In `AMP ENV`, set `Attack` near `40 ms`. Set `Sustain` near `80%`.
3. Open `GLOBAL`. Set `VOICE MODE` to `Mono Legato`.
4. Leave `TIME SYNC` off. Set `Time` under `PORTAMENTO DURATION` near `0.12 s`.
5. Hold middle C on a MIDI keyboard. Play the G above it before you release C.
6. Play C and G again with a gap between the notes. Listen for the new attack.
7. Select `Mono Retrigger`. Repeat the overlapping phrase to hear the envelope restart on G.
8. Return to `Mono Legato`. If the glide lags behind fast notes, set `Time` near `0.06 s`.
9. Save the lead with `SAVE AS`.
