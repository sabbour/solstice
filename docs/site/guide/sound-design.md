# Sound design listening lab

Hold one note. Does it start bright and turn dark, pulse while you hold it, or leave a sound after release? Each part of the note gives you a place to start an edit.

[Browse videos and patch exercises in the tutorial library](/guide/tutorial-library).

## Set up one clear note

Use the Solstice engine. Select **NEW** > **Blank preset** (`init MPE`) > **Create**. On **SYNTH**, leave Source 1 on with **Sine** selected. Turn off Sources 2 through 6. Click **1** to open Source 1. Set **Unison** to **1**, **Detune** to **0%** and **Spread** to **0%**. Leave **Coarse** and **Fine** at zero.

Keep the initial routing. Source 1 feeds Filter 1, which feeds **FX 1**. The amp envelope opens that path as you play. Leave the filters off and the effect slots empty. If the note is silent, [trace the path to the output](/guide/routing#trace-a-silent-sound).

Play the A below middle C for four seconds. Release it and wait for silence. Use the same key and touch for each comparison. In `init MPE`, **Strike 1** changes the amp envelope level, so a harder strike changes the volume. Change one control between notes. For fine adjustments, [hold Ctrl as you drag](/guide/edit-sounds#knob-gestures).

Use [SAVE AS](/guide/find-and-save-presets#save-a-preset) to keep this starting sound as `Lab sine`. To start again, [load that copy](/guide/find-and-save-presets#load-a-preset) from **User**.

## Hear the shape of one cycle

Click the **Sine** name. In [Single Cycle](/guide/sources#choose-a-wavetable-or-sample-set), choose **Sawtooth**. Close the browser. Click the selected source number again to see **SPECTRUM**.

Compare **Sawtooth** with **Sine**. Both play the same A. The sine has one main peak at 220 Hz. The sawtooth adds peaks at 440 Hz, 660 Hz and higher multiples of 220 Hz. Those extra frequencies give the note its buzz.

Try **WT Pos** at each end of its range on **Sawtooth**. The buzz stays the same. A single cycle gives the oscillator one shape to repeat. For a change in tone, choose a [wavetable with different frames](/guide/sources#wavetable-scanning-and-cycle-shape). Compare the two ends again.

## Hear phase as a pulse

Return to `Lab sine`. Raise **Detune** to **15%**. The note stays steady because a single oscillator has no second pitch to beat against. Leave **Detune** there. Change **Unison** from **1** to **5** and hold the A again.

Listen for a rise and fall in level. Each copy moves through its cycle at a slightly different speed. Phase tells you where each copy is in that cycle. When their peaks line up, they add. When a peak meets a trough, the two partly cancel. This change in alignment repeats throughout the note.

Lower **Detune** toward zero. The pulses slow as the pitches get closer. At zero the copies keep the same phase relationship. Raise **Detune** back to **15%**.

On headphones, compare **Spread** at **0%** and **80%**. At zero the copies meet in the center. At **80%** they occupy different positions between your ears. If the sound stays in the center, check for a mono output. For faster pulses, change [Detune rather than Spread](/guide/sources#unison-phase-and-beating).

## Use a second oscillator without hearing it directly

The pulse came from adding two or more pitches together. With [frequency modulation (FM)](/guide/sources#frequency-modulation-and-ring-modulation), the second oscillator changes the first one.

Load `Lab sine`. Turn on Source 2 with **Sine** selected. Set its **Coarse** to **+12**. Play the A. The second tone sits one octave above the first. Click **M** on Source 2. The higher tone disappears from the mix.

Open Source 1. Under **FM**, select **Source 2** in the first selector. Leave the second selector at **None**. Compare **Amount 1** at **0%** and **5%**. At zero you hear the plain sine. At **5%** the note has a brighter, hollow edge. Source 1 is the carrier you hear. Source 2 is the modulator that changes it.

Keep **Amount 1** at **5%**. Change **Coarse** on Source 2 from **+12** to **+13**. Listen for a metallic ring. At **+12**, the modulator runs at twice the carrier frequency. The extra frequencies, or sidebands, fall on odd multiples of the A. One semitone higher, they miss those multiples.

Turn off the power on Source 2. The plain sine returns. **M** removes the direct tone, but power stops the oscillator itself. Turn Source 2 back on. If **Amount 1** has no effect, check the first selector on the carrier. Choose **Source 2** on Source 1, not the other way around.

## Play a recording once or hold one moment

Use a recording with a sharp start and a sustained sound, such as a guitar pluck. A single note that lasts two seconds works well. Load `Lab sine`. Change the Source 1 type to **Sampler**. Accept the reset of the type settings. Click the content name to [choose a sample set or import a recording](/guide/sources#choose-a-wavetable-or-sample-set).

### Skip the attack

Leave **+12dB boost** off. Play a fresh note with **Start Offset** at **0%**. Try **25%** on the next note. Listen for the pick against the string. The second note starts a quarter of the way through the recording, after the pick sound. The rest of the string sound still changes as the recording plays.

If both notes start softly, look at the waveform. Find the first large peak. Compare start points just before and just after that peak. Play a new note each time because the sampler reads the offset at note-on.

### Repeat the body of the note

Change Source 1 to **Granular**. Choose the same recording. A grain is a short piece of that recording. Set up a regular stream of forward grains:

| Control | Starting position |
| --- | --- |
| **MODE**, **Direction** | **NOTE**, **0:100** |
| **Position**, **Scan Rate** | **25%**, **0.00** |
| **Rnd. Pos.**, **Rnd. Pitch** | **0%**, **0 st** |
| **SYNC**, **Rate** | Off, **10 Hz** |
| **Size** | **x0.50** |
| **Shape**, **Tilt** | **50%**, **50%** |

Hold the A. Listen for ten short pulses each second. At **10 Hz**, a new grain starts every 100 ms. At **x0.50**, each grain lasts 50 ms. That leaves 50 ms of silence before the next one.

Raise **Size** to **x4.00**. Each grain now lasts 400 ms. Four grains overlap once the stream fills. The gaps disappear, but each grain still starts at the same place in the recording. If the sound is faint, move **Position** to a louder part of the waveform.

Keep **Size** at **x4.00**. Double **Rate** to **20 Hz**. The interval drops to 50 ms, so each grain now lasts 200 ms. The overlap stays at four grains. Use **Rate** to change how often the sound renews, and **Size** to change the overlap.

Return **Rate** to **10 Hz**. Compare **Scan Rate** at **0.00** and **+0.50**. At zero the string sustains one color. At **+0.50** each new grain starts farther into the decay. The start point travels forward at half speed. If the motion is hard to hear, start near the pick sound. See [Samples, grains, and noise](/guide/sources#samples-grains-and-noise) for ways to scatter those start points.

## Find the path that hides a filter

Load `Lab sine`. Turn on **FILTER 1** on **SYNTH**. Choose **LP24**. Set **Res** to **10%** and **Key** to zero. Compare **Cut** near **3 kHz** and **450 Hz** on the same A. Both settings pass the 220 Hz sine. There is little treble to remove.

Leave **Cut** at **450 Hz**. Change Source 1 to **Sawtooth**. Repeat the cutoff comparison. At **3 kHz** you hear the buzz again. At **450 Hz** most of the upper harmonics lose level. The [low-pass slope](/guide/filters#cutoff-slope-and-resonance) acts on the same frequencies in both experiments. The difference comes from the sound that enters the filter.

### Let the buzz past the filter

Return **Cut** to **450 Hz**. In **ROUTING**, leave the Source 1 **Filter 1** send at **0 dB**. Leave **OUTPUTS (VCAS)** at their initial settings. Raise the Source 1 **FX 1** send from minimum to about **−6 dB**.

The buzz returns even though the filter stays closed to most of it. Two paths now meet at **FX 1**. One passes through Filter 1. The other carries the original sawtooth straight to the lane.

Lower the Source 1 **Filter 1** send to minimum. Try the same cutoff sweep. The remaining sound ignores **Cut** because it takes the direct path. Restore the **Filter 1** send to **0 dB**. Then lower the Source 1 **FX 1** send to minimum. Sweep **Cut** again to hear the filter alone.

On a layered preset, follow [each send from its own row](/guide/routing#source-filter-and-effect-sends). A **Dry** send from a source skips the shared filters. A **Dry** send from a filter keeps the filter sound. Both skip the effects.

## Give the attack and the sustain different colors

Keep the filtered sawtooth. Set **Cut** near **450 Hz**. In **AMP ENV**, choose **ADS-R** with **SYNC** off. Set **A** to about **5 ms**, **D** to **0.50 s**, **S** to **100%** and **R** to **0.10 s**.

Hold the A. The level stays up because the sustain level equals the peak. Lower **S** to **30%**. The level now falls during the first half second. Leave **S** there and increase **D** to **2 s**. The note takes longer to reach the same quiet level. [Decay sets a time and sustain sets a level](/guide/modulation#envelope-stages-and-curves).

Return **S** to **100%**. Compare **R** at **0.10 s** and **1 s**. Listen after you lift the key. The voice now fades for longer. Return **R** to **0.10 s** so you can hear where each note ends.

### Make the brightness fall while the level stays up

Select **ENV 2**. Choose **ADS-R** with **SYNC** off. Set **A** near **5 ms**, **D** to **0.50 s**, **S** to **0%** and **Level** to **100%**. Play the note. The new envelope has a shape, but it still needs a destination.

Right-click **Cut** on **FILTER 1**. Select **Choose source** and choose **Envelope 2**. Select **ADD NEW CONNECTION**. Close the pop-up. In **MOD MATRIX**, find the route to **Filter 1** > **Cutoff**. Compare its **AMOUNT** at zero and **+30%**.

At **+30%** the note starts bright. The buzz fades to a dark, steady tone as **ENV 2** falls to zero. The amp envelope still holds its full level. If the entire note fades away, restore **S** on **AMP ENV** to **100%**. Put the zero sustain on **ENV 2**.

### Repeat the sweep

Set the **Envelope 2** route amount to zero. Select **LFO 1**. Choose **Sine** and **UNI**. Turn **SYNC** off and **TRIGGER** on. Set **Fade** to minimum, **Level** to **100%** and **Freq** to **1 Hz**.

Use the same [cutoff pop-up](/guide/modulation#connect-from-the-knob-instead) to add **LFO 1**. Set its route amount to **+30%**. Hold the key for four seconds. Listen for four cycles of brightness. Raise **Freq** to **2 Hz**. The sweep repeats twice as fast over the same range.

Change the LFO shape to **Square**. The sound switches between dark and bright instead of passing smoothly between them. If each note ends before the first sweep, hold one key instead of playing a phrase. With [TRIGGER](/guide/modulation#lfo-speed-phase-and-sample-and-hold) on, each new note starts the cycle again.

### Put the sweep under your hand

Set the **LFO 1** route amount to zero. Turn **Macro 1** to minimum. [Connect Macro 1 to filter cutoff](/guide/modulation#connect-macro-1-to-filter-cutoff) at **+30%**. Hold the A and raise the macro halfway. Stop there. The brightness stays where you leave it.

Restore the **LFO 1** amount to **+15%**. The two routes now add together. The LFO switches between two tones, and the macro moves both tones up or down. If the two tones merge at the top, lower **Cut**. A control at its upper limit has no room for another positive change.

## Hear why effect order matters

Load `Lab sine`. Choose **Sawtooth** for Source 1. In **AMP ENV**, set **R** near **0.05 s**. Play short notes with two seconds of silence between them. A short release leaves room to hear the effect tail.

On **EFFECTS**, turn **EFFECTS BYPASS** off. In **FX 1**, select **EMPTY** in slot 2. Choose **Room Reverb**. Turn the slot on and set **Dry / Wet** halfway. Play a note. Listen for the room after release. If the note stops at once, [follow the sends into FX 1](/guide/effects#add-a-room-tail).

### Put a gate before the room

Add **Noise Gate** in slot 1. Turn it on. Set **Dry / Wet** fully wet, **Hold** to minimum and **Release** near minimum. Start with **Threshold** at minimum. Raise it in small steps between notes until the gate blocks the note. Lower it until each note passes clearly.

The gate now hears the short note. After the gate closes, the room still rings because the note already entered the reverb.

### Put the same gate after the room

Drag the **Noise Gate** card onto **Room Reverb**. The two slots exchange places and keep their settings. Play the same short note. The gate now hears the note and the room together. As the tail falls below the closing level, the gate cuts it short.

If the attack disappears too, lower **Threshold** until the attack passes. If the whole tail still passes, raise **Threshold** a little. Swap the cards again at that same setting. Listen for the point where the room stops.

### Separate level from tone

Leave the gate last. Lower the Source 1 **Level** by about **6 dB**. The gate now receives a weaker signal. It closes sooner or blocks the note. Restore **Level**. Lower **MASTER** in the top bar instead. The note gets quieter, but the gate still receives the original signal.

Use **MASTER** to match the loudness of two versions before you choose one. Use [gain before the effect](/guide/routing#set-the-gain-before-each-branch) to change how it responds.

## Apply the same comparisons to a PRISM match

In [Compare the match](/guide/prism#compare-the-match), alternate **Play Reference** with **Play Candidate**. Listen to the same held note on each pass. Suppose the attack matches, but the candidate pulses too fast. Two different controls in this lab produced a pulse. Which one do you change?

Play **Root**, then **+Oct**. With the same detune in cents, an octave doubles the frequency difference between oscillator copies. Their beats get twice as fast. An LFO at a fixed frequency keeps the same pace on both keys.

For a single clip, use [Load Candidate](/guide/prism#edit-the-candidate) to open the candidate as a draft. If the pulse doubled in speed, reduce **Detune** on the audible wavetable source. If the pace stayed the same, look for an LFO route to **Cutoff** or **Level**. Set its amount to zero for one note. If the pulse stops, restore the amount and lower **Freq** on that LFO.

Play the phrase again. Use **Undo** to hear the previous setting. Keep the version that sounds closer to the reference. Select **Save As** to keep the edited draft under a new name.
