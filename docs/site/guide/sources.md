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

### Pitch and level

Power starts or stops the source. `M` mutes its direct sound. `S` isolates its direct sound while FM and ring modulation connections stay active. `Level` scales its signal before the mix. `Pan` sets its position between the left and right outputs.

Pitch Keytracking makes the source follow the keyboard. With Pitch Keytracking off, the source keeps the same base pitch across keys. `Coarse` shifts the pitch by semitones. `Fine` shifts it by cents, with 100 cents per semitone. The source `Glide` control governs response to pitch bend. [Global settings](/guide/global-settings) controls automatic portamento between notes.

### Wavetable scanning and cycle shape

A wavetable stores a series of single-cycle waveforms called frames. The oscillator reads one cycle repeatedly at the note frequency. The shape of that cycle sets the balance of the fundamental and its harmonics. `WT Pos` selects a position across the frames, not a point within one cycle. A modulation route to `WT Pos` scans the table as a note plays.

With `MORPH` on, the oscillator interpolates between adjacent frames. A position halfway between two frames gives each frame equal weight. With `MORPH` off, the oscillator switches between frames instead of using intermediate shapes. `Symmetry` warps the phase within each cycle at the current position. The warp stretches one part of the cycle and compresses another. This changes the harmonics without changing the cycle rate.

For a Pulse waveform, the shape control shows `Width`. Pulse width sets the fraction of a cycle that stays high. A 50% pulse has only odd harmonics. Other widths introduce even harmonics and change which harmonics cancel. `WAVEFORM` shows the shape in time. `SPECTRUM` shows the frequency components of that shape.

### Unison, phase, and beating

Unison runs several oscillator copies for each played note. `Detune` separates their frequencies. Phase describes the position of a copy within its cycle. Copies at different frequencies drift in and out of phase. Aligned peaks reinforce each other, and opposite peaks cancel.

For two sine waves at 220 Hz and 221 Hz, the level pulses once per second. The beat rate equals the frequency difference. More copies create several beat rates at once. `Spread` distributes the copies across the stereo field. It changes their stereo positions without changing their pitches.

### Frequency modulation and ring modulation

In `FM`, a modulator changes the instantaneous frequency of a carrier. The carrier is the source that you hear. Each `FM` selector picks a modulator. Its paired `Amount` sets the depth of its effect on the carrier. In sine-wave FM, the carrier develops sidebands spaced at integer multiples of the modulator frequency. A 440 Hz carrier and a 110 Hz modulator give first sidebands at 330 Hz and 550 Hz.

The modulation index divides peak frequency deviation by the modulator frequency. A larger index shifts energy to sidebands farther from the carrier. If both frequencies share a low whole-number ratio, the sidebands align with a common harmonic series. If the frequencies lack that ratio, the sidebands can give a bell-like tone with a less clear pitch. A complex modulator adds more frequency components than a single sine wave.

`RING MOD` multiplies two audio signals instead of changing a frequency. For pure sines at 440 Hz and 330 Hz, the product contains 770 Hz and 110 Hz. Those are the sum and the absolute difference. The pure product contains neither original frequency. With complex waves, each pair of frequency components contributes its own sum and difference. The source selectors choose the signals, and each `Amount` controls its contribution to the ring modulation path.

The ring modulator has a separate output row on [Routing](/guide/routing). Direct sends from either source can put the original tones back in the mix.

### Samples, grains, and noise

A Sampler reads a recording. `Start Offset` skips part of the recording at note-on. `Normalisation Gain` selects 0 dB or a 12 dB boost for the sample. A Granular source plays many short pieces of a recording, called grains.

`Position` selects where grains start in the recording. Scan rate moves that position while a note plays. Random start depth scatters the start points around that position. `Rate` sets how often a new grain starts. Grain size sets the length of a grain relative to the time between starts. Longer grains overlap more at the same rate.

Grain shape sets the amplitude contour of each grain. Smooth edges reduce clicks at grain boundaries. Grain tilt shifts the peak earlier or later within that contour. Stereo width changes the spread of the grains.

Pitch random depth varies the pitch of each new grain. Grain pitch update controls whether an active grain follows pitch changes. `SYNC` ties the grain rate to the beat.

For breath or grit, start from a preset with a Noise source. `White` has equal average power per hertz and sounds bright. `Pink` has equal average power per octave and sounds softer. `Crackle` adds short pops. `Width` spreads the texture across the stereo field. `Density` controls how much noise passes.

## Know what you can change in 0.1.0

- **Editable:** The source power, mute, solo, pitch, shape, unison, mix, FM, ring modulation, and noise controls described here.
- **Read-only:** Source type, wavetable choice, Pulse Width, and the sample or grain settings. Start from a preset with the source type or wavetable you want.
- **Live:** Controls such as macros affect playback and leave the preset file unchanged.
- **Disabled:** A dimmed control is inactive in the current mode or release.

If a factory preset has the sound you want, make an editable copy with [`SAVE AS`](/guide/find-and-save-presets). The copy keeps the same read-only controls.

For more listening exercises, see [Filters](/guide/filters) and [Routing](/guide/routing).
