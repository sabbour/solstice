# Effects

Effects process the audio after the voice paths join. A time effect adds delayed sound, a dynamics effect changes gain as the level changes, and a distortion effect changes the waveform itself. The order matters because each slot receives the sound that the previous slot leaves.

<figure class="sol-frame">
  <img src="/images/effects.png" alt="The Solstice EFFECTS page with input rail, two lanes of six slots, and the inspector">
</figure>

## Lane inputs and slot controls

The input rail shows the `FX 1`, `FX 2`, and `DRY` gains. `FX 1` uses slots 1 to 6, and `FX 2` uses slots 7 to 12. A `Dry` send on [Routing](/guide/routing) bypasses both lanes.

Each lane processes active slots from left to right. An `Empty` slot passes audio through, as does a slot with its power off. `EFFECTS BYPASS` bypasses both lanes at once. The inspector shows the selected slot. `Dry / Wet` blends the signal into that slot with its processed output, then passes the blend to the next slot.

## Time, phase, and space

A delay stores audio and reads it back later. `Time` sets the gap between the input and the first repeat. Feedback returns part of the delayed signal to the input. Each trip through that loop creates a new repeat. Less feedback gives fewer audible repeats.

`Simple Delay` creates discrete echoes and gives each side its own feedback and wet level. `Model Delay` changes the character of the repeats as well as their timing. A tape model loses high frequencies on its repeats. `Input Gain` sets the level into the effect and `Drive` adds nonlinear color. `Tone` sets the color of the repeats. `Slew` controls how fast a change in delay length takes effect.

Left and right delay lengths set the timing on each side. The length link ties those settings together. Tempo sync uses beat divisions instead of seconds. `Ping Pong` sends successive repeats to alternating sides. `Crossover` controls the feed between sides, while `Width` controls the stereo span. High-pass and low-pass settings remove bass and treble from the effect signal.

`Grain Delay` breaks the signal into short pieces and repeats those pieces at different times. `Time` sets the delay, while `Feedback` sends part of the grain output back for more repeats. `Rate` governs the pace of the grains, and `Density` controls how full the grain texture sounds.

`Pitch` shifts the grains together, and `Detune` adds pitch variation. `Tilt` shifts the amplitude contour of the grains. `Spread` distributes the grains, and `Width` controls the stereo span. Separate `Dry` and `Wet` levels balance the original and the grain output.

`Chorus` mixes the original with short copies whose delay times vary. As the delay time changes, the copies shift slightly in pitch. A `Flanger` uses a shorter variable delay. Its delayed copy mixes with the input to move a series of comb-filter dips through the spectrum. A `Phaser` uses frequency-dependent phase shifts instead of a single delay. The original and shifted signals cancel at selected frequencies as those shifts change.

`Depth` sets the size of the sweep. `Rate` or `Speed` sets how often it repeats. A phase offset separates the timing of the sweeps, and stereo width changes their left-right separation. Feedback strengthens the peaks around the moving dips.

In a flanger, `Position` sets the center of the delay sweep and `Mode` selects its operating response. In a phaser, `Pitch` sets the center of the sweep and `Resonance` emphasizes its response. `Stages` changes the number of phase-shift sections and thus the pattern of dips. `Sync` ties the sweep rate to the beat.

Reverb builds a dense pattern of reflections instead of distinct beats. The first reflections give cues about nearby surfaces. The dense tail gives a sense of space after the note stops. `Size` changes the scale of that space. `Room Reverb` gives the impression of a room. `Big Reverb` suits a longer, more diffuse tail.

`Delay` on `Room Reverb` and `Pre Delay` on `Big Reverb` put a gap between the original sound and the reverb. In a room, soft surfaces absorb more high frequencies than hard ones. `Damping` on `Room Reverb` changes how fast the high frequencies fade.

In `Big Reverb`, early and late gains balance the first reflections against the tail. `Density` controls how tightly the reflections cluster. `Decay` sets how long the tail takes to fade. Damping frequency sets where damping acts, and damping gain sets its strength. Stereo width sets the left-right span of the reflections.

## Dynamics, harmonics, and level

A compressor measures signal level and reduces gain when that level crosses its threshold. With a 4:1 ratio, a steady input 8 dB above threshold gives an output 2 dB above threshold before makeup gain. Attack sets how fast the gain reduction increases. Release sets how fast the gain returns after the signal gets quieter. A slower attack preserves more of the first peak.

Input gain changes how often the compressor crosses its threshold. Output gain changes the level after compression. A dry and wet blend keeps part of the uncompressed input alongside the quieter peaks of the compressed signal.

A noise gate reduces gain below its threshold. A high threshold can cut the quiet end of a note. `Attack` controls how fast the gate opens. `Hold` keeps the gate open for a set time before `Release` closes it. `Hysteresis` separates the opening threshold from the closing threshold to prevent rapid switching. `High Pass` and `Low Pass` shape the frequency band that drives the gate detector.

An `EQ` raises or lowers selected frequency bands. Each band has a center frequency, a gain, and a Q value that sets its width. Higher Q gives a narrower band. A `Filter` applies the selected response to the full lane signal, with the type-specific controls described in [Filters](/guide/filters).

`Utility Gain` scales the level of the signal. `Pan` shifts the left-right balance and `Width` changes the stereo span. `Output Config` sets how the effect sends the channels to the output. Left and right phase controls change how the channels combine.

`Simple Dist` and `Model Dist` alter the waveform through a nonlinear response. As the input level rises, the response changes the peaks and adds harmonics. `Bitcrusher` reduces digital resolution. Fewer amplitude levels give larger quantization steps. A lower sample rate adds alias tones when the audio exceeds half that rate.

`Drive` increases the signal into the nonlinear stage. `Bass`, `Bite`, and `Tone` set the frequency balance of `Simple Dist`, and `Fuzz` sets its fuzz character. `Kind` selects the `Model Dist` response, and `Low Cut` and `High Cut` set its frequency limits. `Input Gain` sets the level before the `Model Dist` processing, while `Drive` governs the amount of distortion. `Level` or output gain sets the level after the effect without adding more drive.

On `Bitcrusher`, `Reduce` controls sample-rate reduction and `Crush` controls amplitude resolution. `Tone` filters the upper frequencies from the crushed sound. `Drive` adds saturation and `Level` scales the result.

## Series, parallel, and feedback paths

In a series of effects, a compressor before a delay controls the level that starts each echo. A compressor after the delay reacts to the original and the echoes together. Distortion before reverb sends a sound with extra harmonics into the reverb. Distortion after reverb also changes the waveform of the tail. Thus the same controls give a different result when the slot order changes.

In `Mixed`, audio from `FX 1` also reaches `FX 2`. In `Parallel`, each lane processes its own input. The two lanes can carry different sounds or different versions of the same sound. A dry path outside the lanes preserves the original attack even when an effect slot has a fully wet mix.

In `Mixed with Feedback` and `Parallel with Feedback`, the feedback amount sets how much `FX 1` output returns to its input. The returning audio passes through the active slots again. A filter removes more of the same band on each trip. Distortion changes the waveform again on each trip. If a frequency gains amplitude on each pass, the loop can ring and build in level.

The preset stores the lane feedback amount outside the inspector.

## Effects that the Solstice engine plays

The Solstice engine plays Bitcrusher, Simple Distortion, EQ, Chorus, Room Reverb, Big Reverb, Filter, Compressor, Utility Gain, Simple Delay, Model Delay, and Grain Delay. It plays an older Reverb2 slot as Big Reverb. It plays both lanes in `Mixed` and `Parallel`.

The engine does not play Phaser, Model Distortion, Flanger, or Noise Gate yet. It also does not play `Mixed with Feedback` or `Parallel with Feedback`. If an active slot or the lane configuration needs one of these, the status shows `Solstice Error` and names the reason. Select `Select VST3` to hear the preset through ROLI Studio Player.

## Control access in 0.1.0

- **Editable:** Loaded slot power and `EFFECTS BYPASS`. Select any slot to inspect it.
- **Read-only:** Lane configuration, slot types, and inspector settings such as delay `Time`, reverb `Size`, and `Dry / Wet`.
- **Disabled:** Slot moves and effect chain load or save.

## Examples

### Example: Keep the attack, then hear the tail

Start with a preset that has an active delay or reverb. A fresh `init MPE` preset has empty slots.

1. Open the preset. If it is read-only, make an editable copy with `SAVE AS`.
2. On `EFFECTS`, select the delay or reverb slot to see its name and lane.
3. Play four short notes. Leave one beat of silence after the last note.
4. Turn on `EFFECTS BYPASS`. Play the same phrase at the same pace.
5. Turn off `EFFECTS BYPASS`. Turn off the delay or reverb slot. Play the phrase again.
6. If the tail leaves room for the next phrase, turn the slot back on.
7. Save the result with `SAVE AS`.

### Example: Balance an effect lane against the dry signal

1. Open an editable preset with a dry path and a separate delay or reverb lane.
2. Play a short phrase. Listen to the attack and the tail.
3. On [Routing](/guide/routing), lower the send into the effect lane by about `6 dB`.
4. Leave the dry send and the VCA base values unchanged.
5. Play the same phrase. Listen for less tail at the same dry level.
