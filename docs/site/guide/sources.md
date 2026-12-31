<script setup>
import GuideVideo from '../.vitepress/theme/GuideVideo.vue'
</script>

# Sources

A source makes the signal at the start of a voice. A wavetable repeats a stored cycle, a sampler or granular source reads a recording, and a noise source produces an irregular signal. The source sets the frequencies that later stages receive.

<figure class="sol-frame">
  <img src="/images/hero-synth.png" alt="The Solstice SYNTH page with six source rows and the center source panel">
</figure>

## Source playback, pitch, and level

[Compare the wavetable and sampler videos in the tutorial library](/guide/tutorial-library#sources-and-routing).

A source number on `SYNTH` opens the controls for that source. The same number returns the center panel to `WAVEFORM` and `SPECTRUM`. The source type identifies the playback method, while the content name identifies the waveform, recording, or noise color.

Before you play, each row and expanded graph shows the selected sound. Wavetable shows one cycle. Sampler and Granular show the sample. Noise shows a short signal from the generator. Power off dims the preview. If Solstice cannot read a new sound, the graph clears.

While a note plays through the Solstice engine, each active graph shows its own signal before the filters. A sine in Source 1 and a saw in Source 2 show different shapes. The graph follows the most recent note. After the note ends, the preview returns. The `WAVEFORM` analyzer shows the mix after the effects.

Power starts or stops the source. `M` mutes its direct sound. `S` isolates its direct sound while FM and ring modulation connections stay active. `Level` scales its signal before the mix. `Pan` sets its position between the left and right outputs.

Pitch Keytracking makes the source follow the keyboard. With Pitch Keytracking off, the source keeps the same base pitch across keys. `Coarse` shifts the pitch by semitones. `Fine` shifts it by cents, with 100 cents per semitone. The `Pitch Bend or Glide` icon is a per-source switch. When it is on, pitch bend and glide change the pitch of the source. It is separate from the automatic portamento setting in [Global settings](/guide/global-settings).

The source `FILTER` shapes this layer before it reaches the shared paths. Its controls work like the controls on [Filters](/guide/filters).

## Choose a wavetable or sample set

Click the content name in a source row to open the content browser. The same browser opens for Wavetable, Sampler, and Granular sources. It lists the wavetables or sample sets of the Equator2 Factory Library, of your installed Soundpacks, and of your user folder.

- Use `SOUNDPACKS`, `FACTORY`, and `USER` to show one origin. With no filter on, the browser shows all items. On `SOUNDPACKS`, click a Soundpack name to show only that pack.
- Click a category in the left column to show only that category. Click it again to show all categories. `Single Cycle` has the basic shapes `Pulse`, `Sawtooth`, `Sine`, `Square`, and `Triangle`. `Equator1` has the 44 Equator 1 digital cycles.
- Type in the search field to find an item by name, category, or Soundpack.
- Click an item to load it. The source plays the new item at once, and the browser stays open, so you can compare items. Use the Up and Down keys to step through the list. Press Enter or Escape, or click outside the browser, to close it.
- Use `<` and `>` in the source row to step through the list without the browser.
- Click the refresh button after you install new content.

To add your own content, drop WAV, AIFF, or FLAC files on `DROP WAVETABLES HERE` or `DROP SAMPLES HERE`. A wavetable file must have 2048 samples or less, or whole cycles of 2048 samples. Solstice saves the converted files in `Documents\ROLI\Equator2\Samples` and loads the first new item into the source. The folder button at the bottom opens the folder of the current item.

When you save the preset, it keeps your choice in the Equator2 format, so Equator2 opens the same wavetable or sample set.

## Wavetable scanning and cycle shape

<GuideVideo clip="wavetable" title="Sweep through a wavetable and add width with Unison" />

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

Ring Mod takes both signals after source level and before pan. To hear the difference, move **Pan** on one source, then lower its **Level**. The level changes the ring sound. Pan moves the direct sound. The ring modulator has a separate output row on [Routing](/guide/routing).

## Samples, grains, and noise

<GuideVideo clip="sampler" title="Change the attack of a guitar sample" />

A Sampler reads a recording. The expanded Sampler shows the recording across the panel, with the instrument name at the lower right and a line at `Start Offset`. `Start Offset` skips part of the recording at note-on. `+12DB BOOST` raises the sample level by 12 dB when it is on.

With **Pitch Keytracking** on, the Sampler uses the transposed key to select a sample. With it off, the keyboard plays the same middle C pitch across the keys.

A Granular source plays many short pieces of a recording, called grains. The expanded Granular source has the same layout as in Equator2. The recording is at the top. A light band on it shows the grain window, the part of the recording where new grains start. Under the recording are three columns of controls.

`Position` selects where grains start in the recording. `Rnd. Pos.` scatters the start points to each side of that position, so the grain window gets wider. `Scan Rate` moves the position while a note plays, from `-2.00` (backward at double speed) through `0.00` (no movement) to `+2.00` (forward at double speed). `Rate` sets how often a new grain starts, from `1.00 Hz` to `100.00 Hz`. With `SYNC` on, `Rate` shows a beat division from `4 beats` to `1/32 beats`. `Size` sets the length of a grain as a multiple of the time between starts, from `x0.10` to `x16.00`. At 10 Hz and `x8.00`, each grain is 800 ms long, so eight grains overlap.

`Shape` and `Tilt` set the volume contour of each grain. The small graph between them shows the contour. `Shape` goes from an almost flat top at 0% through straight sides at 50% to a narrow spike at 100%. `Tilt` moves the peak from the start of the grain at 0% to the end of the grain at 100%. `Stereo Width` changes the spread of the grains.

`Rnd. Pitch` varies the pitch of each new grain. As in Equator2, the knob shows up to 24 semitones, and at the maximum the grains spread over 12 semitones to each side of the played note. With `UPDATE PITCH` on, an active grain follows pitch bend. With it off, each grain keeps the bend that it had at its start. `Direction` sets the ratio of reverse grains to forward grains, from `100:0` (all reverse) to `0:100` (all forward).

In a recording with several samples, `MODE` selects how the source picks one. With `NOTE`, the played note selects the full-velocity sample layer, even on a soft strike. With `INDEX`, `Sample Index` picks one sample for the entire keyboard. Random starts use the remaining sample range. A pitch change alters playback speed and keeps the reverse start in place.

The noise type sets the character of the signal. `White` has equal average power per hertz and sounds bright. `Pink` has equal average power per octave and sounds softer. `Crackle` adds short pops. `Width` spreads the texture across the stereo field. `Density` controls how much noise passes.

## Control access

- **Editable:** Source power, mute, solo, pitch, wavetable position, morph, symmetry, unison, mix, FM, ring modulation, noise, Sampler, and Granular controls.
- **Editable in an editable preset:** Source type, and the wavetable or sample set in the content browser.
- **Read-only:** Pulse Width.
- **Live:** Controls such as macros affect playback and leave the preset file unchanged.
- **Disabled:** Dimmed controls for inactive modes. In a read-only preset, the `Pitch Bend or Glide` switch is also disabled.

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
