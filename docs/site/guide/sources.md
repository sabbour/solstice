# Sources

A wide pad and a sharp bell start with different source settings. Stack slightly detuned copies for width, or use one source to change the frequency of another for a metallic tone.

<figure class="sol-frame">
  <img src="/images/hero-synth.png" alt="The Solstice SYNTH page with six source rows and the center source panel">
</figure>

Click a source number on `SYNTH` to open its controls. Click the same number again to see `WAVEFORM` and `SPECTRUM`.

## Build a thick, detuned pad

Start with one source so you hear what each extra copy adds:

1. Select `NEW` and create `init MPE`. Wait for `VST3 Ready`.
2. Open Source 1. Play a chord at the stored `WT Pos`, then compare it with `WT Pos` near `50%`.
3. Keep the position with more upper harmonics. Leave `MORPH` on to blend adjacent waveforms.
4. Set `Unison` to `5`. Set `Detune` near `12%`. Set `Spread` near `65%`.
5. In `AMP ENV`, set `Attack` near `500 ms`. Set `Sustain` near `80%`. Set `Release` near `900 ms`.
6. Play a chord and hold it for two seconds. Release the keys and listen for the fade.
7. Save the pad with `SAVE AS`.

`Fine` shifts the whole source. `Detune` separates the pitches of the unison copies, which creates a slow pulse as they drift apart. `Spread` places those copies across the stereo field. If the chord sounds out of tune, lower `Detune` before you lower `Spread`.

Solstice stores `Unison` settings from 1 to 10. ROLI Studio Player scales the setting and plays at most five copies. The displayed count does not match the playback count. Compare `5` with `10` by ear and choose the width that fits the track.

## Build a metallic FM bell

`FM` adds harmonics even if you mute the source that does the modulation. The pitch of that source sets the spacing between the new harmonics.

1. Create a fresh `init MPE` preset.
2. Turn on Source 2. Set its `Coarse` to `+19` semitones. Click `M` on Source 2.
3. Open Source 1. Set its first `FM` selector to `Source 2`. Set the paired `Amount` near `15%`.
4. In `AMP ENV`, set `Attack` near `5 ms`. Set `Decay` near `750 ms`. Set `Sustain` to `0%`.
5. Set `Release` near `400 ms`. Play a note above middle C.
6. Compare `FM` `Amount` at `0%` and `15%`. Listen for the metallic edge as the note fades.
7. If the tone sounds harsh, turn on `FILTER 1` on `SYNTH`. Select `LP12`. Set `Cut` near `3 kHz`.
8. Save the bell with `SAVE AS`.

Keep Source 2 powered on. `M` removes its direct sound from the mix, while Power removes the modulator as well. High `FM` depth adds more upper harmonics. Lower the depth if the note loses its pitch. Lower `Cut` if the pitch is clear but the top end is sharp.

## Change one layer at a time

- `WT Pos` moves through stored waveforms. `Symmetry` bends the shape of each cycle at the current position.
- `Coarse` shifts notes by semitones. Pitch Keytracking makes the pitch follow the keyboard. The source `Glide` control concerns pitch bend, not automatic portamento.
- `Level` sets the loudness of one source. `Pan` moves that source left or right. `S` isolates the source so you hear it without the other layers.
- `RING MOD` multiplies two signals for a metallic sound. Its output has a separate row on [Routing](/guide/routing).
- For breath or grit, start from a preset with a Noise source. `White` sounds bright. `Pink` sounds softer. `Crackle` adds pops. `Width` spreads the texture. `Density` controls how much noise passes.

## Know what you can change in 0.1.0

- **Editable:** The source power, mute, solo, pitch, shape, unison, mix, FM, ring modulation, and noise controls described here.
- **Read-only:** Source type, wavetable choice, Pulse Width, and the sample or grain settings. Start from a preset with the source type or wavetable you want.
- **Live:** Controls such as macros affect playback and leave the preset file unchanged.
- **Disabled:** A dimmed control is inactive in the current mode or release.

If a factory preset has the sound you want, make an editable copy with [`SAVE AS`](/guide/find-and-save-presets). The copy keeps the same read-only controls.

For more listening exercises, see [Ableton Learning Synths](https://learningsynths.ableton.com/) and the [u-he Diva user guide](https://u-he.com/downloads/manuals/plugins/diva/Diva-user-guide.pdf).
