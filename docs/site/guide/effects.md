# Effects

Give a lead space without losing its attack. A short phrase with a gap after it tells you more about a delay or reverb than a held note.

<figure class="sol-frame">
  <img src="/images/effects.png" alt="The Solstice EFFECTS page with input rail, two lanes of six slots, and the inspector">
</figure>

## Keep the attack, then hear the tail

Start from a preset that already has an active delay or reverb. A blank `init MPE` preset has no loaded effect to adjust.

1. Open the preset. If it is read-only, make an editable copy with `SAVE AS`.
2. On `EFFECTS`, select the delay or reverb slot to see its name and lane.
3. Play four short notes. Leave one beat of silence after the last note.
4. Turn on `EFFECTS BYPASS`. Play the same phrase at the same pace.
5. Turn off `EFFECTS BYPASS`. Turn off the delay or reverb slot. Play the phrase again.
6. Turn the slot back on if its tail leaves enough room for the next phrase.
7. Save your version with `SAVE AS`.

The bypass comparison shows what both effect lanes add. The slot comparison shows what one effect adds in its current position. If the tail masks the next phrase, leave that slot off or start from a preset with a shorter tail.

On a preset with an independent effect lane, balance the tail against the attack on [Routing](/guide/routing). Start by lowering the send into that lane by about `6 dB`. Keep a dry path for the attack. Do not raise the VCA base values to balance the two paths.

## Follow the effect order

`FX 1` uses slots 1 to 6. `FX 2` uses slots 7 to 12. Each lane processes active slots from left to right.

Distortion before reverb sends a rough note into a clean space. Distortion after reverb also roughens the tail. Compare those sounds in presets that already use those orders.

The input rail shows the stored lane configuration. `Mixed` sends `FX 1` into `FX 2`. `Parallel` keeps the lanes separate. Feedback configurations send the output of `FX 1` back into that lane.

A `Dry` send bypasses the lanes. `Dry / Wet` blends the input of a slot with its processed output. The blend continues to the next active slot.

## Choose a preset by the sound you want

- **Grain or grit:** `Bitcrusher` adds digital steps. `Simple Dist` and `Model Dist` add distortion.
- **Less mud or bite:** `EQ` changes selected bands. `Filter` shapes the whole signal in the effect lane.
- **Width or movement:** `Chorus` thickens the sound. `Flanger` adds a hollow sweep. `Phaser` gives a smoother swirl.
- **Rhythmic repeats:** `Simple Delay` adds echoes. `Model Delay` includes tape and other delay models. `Grain Delay` scatters the repeats.
- **Depth:** `Room Reverb` adds room reflections. `Big Reverb` adds a longer space.
- **Level control:** `Compressor` reduces peaks. `Noise Gate` cuts quiet audio. `Utility Gain` sets level, pan, and width.
- **No processing:** An `Empty` slot passes audio through.

## Time, phase, and space

A delay stores audio and reads it back later. `Time` sets the gap between the input and the first repeat. Feedback returns part of the delayed signal to the input. Each trip through that loop creates a new repeat. Less feedback gives fewer audible repeats.

`Simple Delay` creates discrete echoes. `Model Delay` changes the character of the repeats as well as their timing. A tape model adds changes such as loss of high frequencies. `Grain Delay` breaks the signal into short pieces and repeats the pieces at different times.

Left and right delay lengths set the timing on each side. The length link ties those settings together. Tempo sync uses beat divisions instead of seconds. `Ping Pong` sends successive repeats to alternating sides. Separate wet levels set how much echo each side adds. High-pass and low-pass settings remove bass and treble from the effect signal.

In `Grain Delay`, `Rate` governs the pace of the grains, and `Density` controls how full the grain texture sounds. `Pitch` shifts the grains together, and `Detune` adds pitch variation. `Spread` distributes the grains, and `Width` controls the stereo span. Separate dry and wet levels balance the original and the grain output.

`Chorus` mixes the original with short copies whose delay times vary. As the delay time changes, the copies shift slightly in pitch. A `Flanger` uses a shorter variable delay. Its delayed copy mixes with the input to move a series of comb-filter dips through the spectrum. A `Phaser` uses frequency-dependent phase shifts instead of a single delay. The original and shifted signals cancel at selected frequencies as those shifts change.

`Depth` sets the size of the sweep. `Rate` or `Speed` sets how often it repeats. A phase offset separates the timing of the sweeps. Feedback strengthens the peaks around the moving dips. In a phaser, `Stages` changes the number of phase-shift sections and thus the pattern of dips.

Reverb builds a dense pattern of reflections instead of distinct beats. The first reflections give cues about nearby surfaces. The dense tail gives a sense of space after the note stops. `Size` changes the scale of that space. `Room Reverb` gives the impression of a room. `Big Reverb` suits a longer, more diffuse tail.

Pre-delay puts a gap between the original sound and the reverb. Early and late gains balance the first reflections against the tail. `Density` controls how tightly the reflections cluster. `Decay` sets how long the tail takes to fade. Damping reduces a range of frequencies in the tail, so high frequencies can fade before low frequencies.

## Dynamics, harmonics, and level

A compressor measures signal level and reduces gain when that level crosses its threshold. With a 4:1 ratio, a steady input 8 dB above threshold gives an output 2 dB above threshold before makeup gain. Attack sets how fast the gain reduction increases. Release sets how fast the gain returns after the signal gets quieter. A slower attack preserves more of the first peak.

Input gain changes how often the compressor crosses its threshold. Output gain changes the level after compression. A dry and wet blend keeps part of the uncompressed input alongside the quieter peaks of the compressed signal.

A noise gate reduces gain below its threshold. A high threshold can cut the quiet end of a note. `Attack` controls how fast the gate opens. `Hold` keeps the gate open for a set time before `Release` closes it. `Hysteresis` separates the opening threshold from the closing threshold to prevent rapid switching.

An `EQ` raises or lowers selected frequency bands. Each band has a center frequency, a gain, and a Q value that sets its width. Higher Q gives a narrower band. A `Filter` applies a response such as low-pass to the signal. `Utility Gain` scales level, shifts the left-right balance, or changes the stereo width. Left and right phase controls change how the channels combine.

`Simple Dist` and `Model Dist` alter the waveform through a nonlinear response. As the input level rises, the response changes the peaks and adds harmonics. `Bitcrusher` reduces digital resolution. Fewer amplitude levels give larger quantization steps. A lower sample rate adds alias tones when the audio exceeds half that rate.

`Drive` increases the signal into the nonlinear stage. The distortion model changes the shape of that response. Tone controls set the balance of the resulting harmonics. `Level` or output gain sets the level after the effect, without adding more drive.

## Series, parallel, and feedback paths

Slots in one lane work in series. Every active slot receives the result of the previous active slot. A compressor before a delay controls the level that starts each echo. The same compressor after the delay reacts to the original and the echoes together.

In `Mixed`, audio from `FX 1` also reaches `FX 2`. In `Parallel`, each lane processes its own input. The two lanes can carry different sounds or different versions of the same sound. A dry path outside the lanes preserves the original attack even when an effect slot has a fully wet mix.

In `Mixed with Feedback` and `Parallel with Feedback`, the feedback amount sets how much `FX 1` output returns to its input. The returning audio passes through the active slots again. A filter removes more of the same band on each trip. Distortion changes the waveform again on each trip. If a frequency gains amplitude on each pass, the loop can ring and build in level.

The preset stores the lane feedback amount outside the inspector.

## Know what you can change in 0.1.0

- **Editable:** Loaded slot power and `EFFECTS BYPASS`. Select any slot to inspect it.
- **Read-only:** Lane configuration, slot types, and inspector settings such as delay `Time`, reverb `Size`, and `Dry / Wet`.
- **Disabled:** Slot moves and effect chain load or save.
