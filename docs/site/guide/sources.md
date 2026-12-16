# Sources

A source makes the signal at the start of a voice. A wavetable repeats a stored cycle, a sampler or granular source reads a recording, and a noise source produces an irregular signal. The source sets the frequencies that later stages receive.

<figure class="sol-frame">
  <img src="/images/hero-synth.png" alt="The Solstice SYNTH page with six source rows and the center source panel">
</figure>

## Source playback, pitch, and level

A source number on `SYNTH` opens the controls for that source. The same number returns the center panel to `WAVEFORM` and `SPECTRUM`. The source type identifies the playback method, while the content name identifies the waveform, recording, or noise color.

Power starts or stops the source. `M` mutes its direct sound. `S` isolates its direct sound while FM and ring modulation connections stay active. `Level` scales its signal before the mix. `Pan` sets its position between the left and right outputs.

Pitch Keytracking makes the source follow the keyboard. With Pitch Keytracking off, the source keeps the same base pitch across keys. `Coarse` shifts the pitch by semitones. `Fine` shifts it by cents, with 100 cents per semitone. The `Pitch Bend or Glide` icon represents a per-source switch, separate from the automatic portamento setting in [Global settings](/guide/global-settings).

The source `FILTER` shapes this layer before it reaches the shared paths. Its controls work like the controls on [Filters](/guide/filters).

## Wavetable scanning and cycle shape

A wavetable stores a series of single-cycle waveforms called frames. The oscillator reads one cycle repeatedly at the note frequency. A sine wave contains just that frequency, called the fundamental. A more complex cycle adds harmonics at whole-number multiples of the fundamental. `WT Pos` moves between frames and changes that harmonic balance without changing the pitch. A modulation route to `WT Pos` scans the table as a note plays.

With `MORPH` on, the oscillator interpolates between adjacent frames. A position halfway between two frames gives each frame equal weight. With `MORPH` off, the oscillator switches between frames instead of using intermediate shapes. `Symmetry` warps the phase within each cycle at the current position. The warp stretches one part of the cycle and compresses another. This changes the harmonics without changing the cycle rate.

For a Pulse waveform, the shape control shows `Width`. Pulse width sets the fraction of a cycle that stays high. A 50% pulse has only odd harmonics. Other widths introduce even harmonics and change which harmonics cancel. `WAVEFORM` shows the shape in time. `SPECTRUM` shows the frequency components of that shape.

## Unison, phase, and beating

`Unison` sets the number of oscillator copies for each played note. `Fine` shifts the whole group, but `Detune` separates the frequencies within it. Phase describes the position of a copy within its cycle. Copies at different frequencies drift in and out of phase. Aligned peaks reinforce each other, and opposite values of equal size cancel.

For two sine waves at 220 Hz and 221 Hz, the level pulses once per second. The beat rate equals the frequency difference. More copies create several beat rates at once. `Spread` distributes the copies across the stereo field. It changes their stereo positions without changing their pitches.

The `Unison` control stores settings from 1 to 10. The playback engine scales this value and plays at most five copies. The displayed count describes the stored setting.

## Frequency modulation and ring modulation

In `FM`, a modulator changes the instantaneous frequency of a carrier. The carrier is the source that you hear. Each of the two `FM` selectors picks a modulator or `None`. Its paired `Amount` sets the modulation depth for that input. In sine-wave FM, the carrier develops sidebands spaced at integer multiples of the modulator frequency. A 440 Hz carrier and a 110 Hz modulator give first sidebands at 330 Hz and 550 Hz.

The modulation index is peak frequency deviation divided by the modulator frequency. A larger index spreads energy across more sidebands. The `Amount` knob sets depth, not a measured index. With a simple ratio such as 4:1, the sidebands fit a harmonic series with the modulator frequency as its fundamental. A ratio far from small whole numbers spreads strong components away from a simple harmonic series. The ear then hears a more metallic tone with a less distinct pitch.

A complex modulator adds more frequency components than a single sine wave. `M` removes the modulator from the direct mix but leaves it available to change the carrier. Power stops the modulator altogether.

`RING MOD` multiplies two audio signals instead of changing a frequency. For pure sines at 440 Hz and 330 Hz, the product contains 770 Hz and 110 Hz. Those are the sum and the absolute difference. The pure product contains neither original frequency. With complex waves, each pair of frequency components contributes its own sum and difference. The source selectors choose the signals, and each `Amount` controls its contribution to the ring modulation path.

The ring modulator has a separate output row on [Routing](/guide/routing). Direct sends from either source can put the original tones back in the mix.

## Samples, grains, and noise

A Sampler reads a recording. `Start Offset` skips part of the recording at note-on. `Normalisation Gain` selects 0 dB or a 12 dB boost for the sample. A Granular source plays many short pieces of a recording, called grains.

`Position` selects where grains start in the recording. Scan rate moves that position while a note plays. Random start depth scatters the start points around that position. `Rate` sets how often a new grain starts. Grain size sets the length of a grain relative to the time between starts. Longer grains overlap more at the same rate.

Grain shape sets the amplitude contour of each grain. Smooth edges reduce clicks at grain boundaries. Grain tilt shifts the peak earlier or later within that contour. Stereo width changes the spread of the grains.

Pitch random depth varies the pitch of each new grain. Grain pitch update controls whether an active grain follows pitch bend or keeps the bend that it had at its start. Grain direction sets the balance of forward and reverse grains. `SYNC` ties the grain rate to the beat.

In a recording with several samples, `Note or Index` determines how the source selects one. In Note mode, the played note selects the sample. In Index mode, the sampler index selects one sample for the entire keyboard.

The noise type sets the character of the signal. `White` has equal average power per hertz and sounds bright. `Pink` has equal average power per octave and sounds softer. `Crackle` adds short pops. `Width` spreads the texture across the stereo field. `Density` controls how much noise passes.

## Control access in 0.1.0

- **Editable:** Source power, mute, solo, pitch, wavetable position, morph, symmetry, unison, mix, FM, ring modulation, and noise controls.
- **Read-only:** Source type, wavetable choice, Pulse Width, and the sample or grain settings. Start from a preset with the source type or wavetable you want.
- **Live:** Controls such as macros affect playback and leave the preset file unchanged.
- **Disabled:** The `Pitch Bend or Glide` switch and dimmed controls for inactive modes.

If a factory preset has the sound you want, make an editable copy with [`SAVE AS`](/guide/find-and-save-presets). The copy keeps the same read-only controls.

## Examples

### Example: Build a thick, detuned pad

1. Select `NEW` and create `init MPE`. Wait for `Solstice Ready`.
2. Open Source 1. Play a chord at the stored `WT Pos`. Then compare it with `WT Pos` near `50%`.
3. Keep the position with more upper harmonics. Leave `MORPH` on to blend adjacent frames.
4. Set `Unison` to `5`. Set `Detune` near `12%`. Set `Spread` near `65%`.
5. In `AMP ENV`, set `Attack` near `500 ms`. Set `Sustain` near `80%`. Set `Release` near `900 ms`.
6. Play a chord and hold it for two seconds. Release the keys and listen for the fade.
7. If the chord sounds out of tune, reduce `Detune`. Compare `Unison` at `5` and `10` by ear.
8. Save the pad with `SAVE AS`.

### Example: Build a metallic FM bell

1. Create a fresh `init MPE` preset. Wait for `Solstice Ready`.
2. Turn on Source 2. Set its `Coarse` to `+19` semitones. Click `M` on Source 2.
3. Open Source 1. Set its first `FM` selector to `Source 2`. Set the paired `Amount` near `15%`.
4. In `AMP ENV`, set `Attack` near `5 ms`. Set `Decay` near `750 ms`. Set `Sustain` to `0%`.
5. Set `Release` near `400 ms`. Play a note higher than middle C.
6. Compare the `FM` `Amount` at `0%` and `15%`. Listen for the metallic edge as the note fades.
7. If the tone sounds harsh, turn on `FILTER 1` on `SYNTH`. Select `LP12`. Set `Cut` near `3 kHz`.
8. Save the bell with `SAVE AS`.

The 19-semitone shift puts the modulator near three times the carrier frequency. A bright carrier starts with its own harmonics, so more than one set of sidebands enters the mix.
