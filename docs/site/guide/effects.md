<script setup>
import GuideVideo from '../.vitepress/theme/GuideVideo.vue'
</script>

# Effects

Effects change audio after the voice paths join. A delay adds echoes. A reverb adds a tail like the sound in a room. Each slot receives the output of the slot before it.

In the [tutorial library](/guide/tutorial-library#effects-and-parallel-paths), compare effects with the original sound. Choose a demo by task:

- [Add echoes or reverb](/guide/tutorial-library#delay-and-reverb)
- [Compare Chorus, Flanger and Phaser](/guide/tutorial-library#chorus-flanger-and-phaser)
- [Shape the tone](/guide/tutorial-library#distortion-eq-and-filter)
- [Control the level](/guide/tutorial-library#dynamics-and-level)

## Add a room tail

<GuideVideo clip="effects" title="Compare dry notes with Chorus and Room Reverb" />

1. Select **NEW** and create `init MPE`.
2. Play a short note so you know the starting sound.
3. Select **EFFECTS**.
4. Click **EMPTY** on slot 1 in **FX 1**. With keyboard focus on the slot, Alt+Down opens the same chooser.
5. Select **Room Reverb**.
6. If the slot is off, turn its power on.
7. Raise **Dry / Wet** in the inspector.
8. Play a short note and listen after release.
9. Toggle **EFFECTS BYPASS** to compare both sounds.

With the effect on, you hear a tail after the note. With bypass on, you hear the note without the room tail. If both sounds are the same, check the slot power, the lane input, and the **FX 1** sends in [Routing](/guide/routing).

The chooser opens beside the slot. Near the right edge, it opens on the left. The effect type selector in the inspector opens the grid over the lanes.

<figure class="sol-frame">
  <img src="/images/effects.png" alt="The Solstice EFFECTS page with input rail, two lanes of six slots, and the inspector">
</figure>

## Lane inputs and slot controls

The input rail shows the `FX 1`, `FX 2`, and `DRY` gains. `FX 1` uses slots 1 to 6, and `FX 2` uses slots 7 to 12. A `Dry` send on [Routing](/guide/routing) bypasses both lanes.

Each lane processes active slots from left to right. An `Empty` slot passes audio through, as does a slot with its power off. `EFFECTS BYPASS` bypasses both lanes at once. The inspector shows the selected slot. `Dry / Wet` blends the signal into that slot with its processed output, then passes the blend to the next slot.

## Time, phase, and space

### Delays

<GuideVideo clip="delay" title="Set the gap and number of echoes with Simple Delay" />

A delay stores audio and reads it back later. `Time` sets the gap between the input and the first repeat. Feedback returns part of the delayed signal to the input. Each trip through that loop creates a new repeat. Less feedback gives fewer audible repeats.

`Simple Delay` creates discrete echoes and gives each side its own feedback and wet level. `Model Delay` changes the character of the repeats as well as their timing. A tape model loses high frequencies on its repeats. `Input Gain` sets the level into the effect and `Drive` adds nonlinear color. `Tone` sets the color of the repeats. `Slew` controls how fast a change in delay length takes effect.

Left and right delay lengths set the timing on each side. The length link ties those settings together. Tempo sync uses beat divisions instead of seconds. `Ping Pong` sends successive repeats to alternating sides. `Crossover` controls the feed between sides, while `Width` controls the stereo span. High-pass and low-pass settings remove bass and treble from the effect signal.

### Grain Delay

`Grain Delay` breaks the signal into short pieces and repeats those pieces at different times. `Time` sets the delay, while `Feedback` sends part of the grain output back for more repeats. `Rate` governs the pace of the grains, and `Density` controls how full the grain texture sounds.

`Pitch` shifts the grains together, and `Detune` adds pitch variation. `Tilt` shifts the amplitude contour of the grains. `Spread` distributes the grains, and `Width` controls the stereo span. Separate `Dry` and `Wet` levels balance the original and the grain output.

### Chorus, Flanger and Phaser

`Chorus` mixes the original with short copies whose delay times vary. As the delay time changes, the copies shift slightly in pitch. A `Flanger` uses a shorter variable delay. Its delayed copy mixes with the input to move a series of comb-filter dips through the spectrum. A `Phaser` uses frequency-dependent phase shifts instead of a single delay. The original and shifted signals cancel at selected frequencies as those shifts change.

`Depth` sets the size of the sweep. `Rate` or `Speed` sets how often it repeats. A phase offset separates the timing of the sweeps, and stereo width changes their left-right separation. Feedback strengthens the peaks around the moving dips.

In a flanger, `Position` sets the center of the delay sweep and `Mode` selects its operating response. In a phaser, `Pitch` sets the center of the sweep and `Resonance` emphasizes its response. `Stages` changes the number of phase-shift sections and thus the pattern of dips. `Sync` ties the sweep rate to the beat.

### Reverb

Reverb builds a dense pattern of reflections instead of distinct beats. The first reflections give cues about nearby surfaces. The dense tail gives a sense of space after the note stops. `Size` changes the scale of that space. `Room Reverb` gives the impression of a room. `Big Reverb` suits a longer, more diffuse tail.

`Delay` on `Room Reverb` and `Pre Delay` on `Big Reverb` put a gap between the original sound and the reverb. In a room, soft surfaces absorb more high frequencies than hard ones. `Damping` on `Room Reverb` changes how fast the high frequencies fade.

In `Big Reverb`, early and late gains balance the first reflections against the tail. `Density` controls how tightly the reflections cluster. `Decay` sets how long the tail takes to fade. Damping frequency sets where damping acts, and damping gain sets its strength. Stereo width sets the left-right span of the reflections.

## Dynamics, harmonics, and level

### Compressor

A compressor measures signal level and reduces gain when that level crosses its threshold. With a 4:1 ratio, a steady input 8 dB above threshold gives an output 2 dB above threshold before makeup gain. Attack sets how fast the gain reduction increases. Release sets how fast the gain returns after the signal gets quieter. A slower attack preserves more of the first peak.

Input gain changes how often the compressor crosses its threshold. Output gain changes the level after compression. A dry and wet blend keeps part of the uncompressed input alongside the quieter peaks of the compressed signal.

### Noise Gate

A noise gate reduces gain below its threshold. A high threshold can cut the quiet end of a note. `Attack` controls how fast the gate opens. `Hold` keeps the gate open for a set time before `Release` closes it. `Hysteresis` separates the opening threshold from the closing threshold to prevent rapid switching. `High Pass` and `Low Pass` shape the frequency band that drives the gate detector.

### EQ and Filter

An `EQ` raises or lowers selected frequency bands. Each band has a center frequency, a gain, and a Q value that sets its width. Higher Q gives a narrower band. A `Filter` applies the selected response to the full lane signal, with the type-specific controls described in [Filters](/guide/filters).

### Utility Gain

`Utility Gain` scales the level of the signal. `Pan` shifts the left-right balance and `Width` changes the stereo span. `Output Config` sets how the effect sends the channels to the output. Left and right phase controls change how the channels combine.

### Distortion and Bitcrusher

`Simple Dist` and `Model Dist` alter the waveform through a nonlinear response. As the input level rises, the response changes the peaks and adds harmonics. `Bitcrusher` reduces digital resolution. Fewer amplitude levels give larger quantization steps. A lower sample rate adds alias tones when the audio exceeds half that rate.

`Drive` increases the signal into the nonlinear stage. `Bass`, `Bite`, and `Tone` set the frequency balance of `Simple Dist`, and `Fuzz` sets its fuzz character. `Kind` selects the `Model Dist` response, and `Low Cut` and `High Cut` set its frequency limits. `Input Gain` sets the level before the `Model Dist` processing, while `Drive` governs the amount of distortion. `Level` or output gain sets the level after the effect without adding more drive.

On `Bitcrusher`, `Reduce` controls sample-rate reduction and `Crush` controls amplitude resolution. `Tone` filters the upper frequencies from the crushed sound. `Drive` adds saturation and `Level` scales the result.

## Series, parallel, and feedback paths

In a series of effects, a compressor before a delay controls the level that starts each echo. A compressor after the delay reacts to the original and the echoes together. Distortion before reverb sends a sound with extra harmonics into the reverb. Distortion after reverb also changes the waveform of the tail. Thus the same controls give a different result when the slot order changes.

In `Mixed`, audio from `FX 1` also reaches `FX 2`. In `Parallel`, each lane processes its own input. The two lanes can carry different sounds or different versions of the same sound. A dry path outside the lanes preserves the original attack even when an effect slot has a fully wet mix.

In `Mixed with Feedback` and `Parallel with Feedback`, the feedback amount sets how much `FX 1` output returns to its input. The returning audio passes through the active slots again. A filter removes more of the same band on each trip. Distortion changes the waveform again on each trip. If a frequency gains amplitude on each pass, the loop can ring and build in level.

The preset stores the lane feedback amount outside the inspector.

## Effects that the Solstice engine plays

The Solstice engine also plays Bitcrusher, Simple Distortion, EQ, Chorus, Filter, Compressor, Utility Gain, Phaser, Model Distortion, Flanger, and Noise Gate. It plays both lanes in all four routing configurations. If a preset cannot load, read the reason in the top bar.

## Control access

Select a slot to see its controls. In an editable preset, you can choose a type, change its settings, move the slot, or remove the effect.

In the desktop app or Solstice VST3, open **CONFIGURATION**. Choose **Mixed**, **Parallel**, **Mixed with Feedback** or **Parallel with Feedback**. Save the preset to keep that choice. In a read-only preset, the selector shows the stored route.

Use the chain header to load or save an effect chain. Use the slot inspector to load or save one effect. A single-effect file must match the slot type.

## Examples

### Compare Mixed and Parallel

1. Start with an editable sound that feeds **FX 1** alone.
2. Put a delay on **FX 1** and a reverb on **FX 2**.
3. Set **CONFIGURATION** to **Mixed**. Play a short note. Listen for reverb on the echoes.
4. Select **Parallel**. Play the note again. The delay still sounds, but the reverb has no input.
5. On [ROUTING](/guide/routing), raise the **FX 2** send from the same source. Listen for reverb on the original note.

### Example: Keep the attack, then hear the tail

Start with a preset that has an active delay or reverb. A fresh `init MPE` preset has empty slots.

1. Open an editable preset.
2. On `EFFECTS`, select the delay or reverb slot to see its name and lane.
3. Play four short notes. Leave one beat of silence after the last note.
4. Turn on `EFFECTS BYPASS`. Play the same phrase at the same pace.
5. Turn off `EFFECTS BYPASS`. Turn off the delay or reverb slot. Play the phrase again.
6. If the tail leaves room for the next phrase, turn the slot back on.
7. Save the result with `SAVE AS`.

### Example: Balance an effect lane against the dry signal

<GuideVideo clip="parallel" title="Keep the attack clear with parallel reverb" />

1. Open an editable preset with a dry path and a separate delay or reverb lane.
2. Play a short phrase. Listen to the attack and the tail.
3. On [Routing](/guide/routing), lower the send into the effect lane by about `6 dB`.
4. Leave the dry send and the VCA base values unchanged.
5. Play the same phrase. Listen for less tail at the same dry level.
