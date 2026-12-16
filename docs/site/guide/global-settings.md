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

Both mono modes use one voice. In `Mono Retrigger`, a new note restarts the envelope attack, even when the previous key stays down. In `Mono Legato`, an overlapping note changes the pitch but keeps the envelope in its current stage. After a gap, the next note starts a new attack. This distinction controls articulation even when portamento is at zero.

`FX MOD` shows which active notes drive modulation of the shared effects. A shared effect processes mixed audio, so it needs one control value for a modulated setting. `Most Recent Note`, `Lowest Note`, and `Highest Note` each use the value of one note. `Average` uses the mean of the values from all active notes.

## Portamento time and tempo

In either mono mode, portamento moves the voice from the previous pitch to the new pitch when you overlap two notes. A short `Time` gives a quick transition. A longer `Time` makes the intermediate pitches audible. With `TIME SYNC` off, `Time` uses seconds. With `TIME SYNC` on, the duration follows the tempo as a beat division. A slower tempo gives the same division more time in seconds.

Portamento changes pitch between notes. Voice mode controls whether the envelope starts again. MPE `Glide` bends the pitch of a held note. MPE `Slide` supplies a separate expression value. A route from Slide to pitch lets that gesture change the pitch.

`CLOCK` shows the choice between external and internal timing. `TEMPO` sets the internal rate, and `TAP` derives that rate from the interval between taps. The 0.1.0 preset format has no fields for clock or tempo.

## Register, level, and vertical touch

`OCTAVE SWITCH` moves the whole part in 12-semitone steps. A shift of one octave up doubles every note frequency. `Coarse` shifts the pitch in semitones, while `Fine` shifts it in cents. Global `Level` scales the whole preset. Source `Level` instead changes the balance between layers.

In `Absolute` slide mode, the position of your finger sets the starting Slide value. A touch near the top starts higher than a touch near the bottom. In `Relative`, each touch starts from the midpoint. Movement from the initial contact position raises or lowers the value. Relative mode gives two notes the same starting Slide value even when you touch them at different heights.

## Control access in 0.1.0

`GLOBAL` opens `GLOBAL PRESET SETTINGS`. Escape closes the panel.

- **Editable:** `VOICE MODE`, whole-preset tuning and level, and `PRESET SLIDE MODE`. In a mono mode, `PORTAMENTO DURATION` and `TIME SYNC` are also editable.
- **Read-only:** Polyphonic voice count and `FX MOD`, which shows which active notes drive shared effect modulation.
- **Disabled:** `CLOCK`, `TEMPO`, and `TAP`. In `Poly`, portamento controls are also disabled.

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
