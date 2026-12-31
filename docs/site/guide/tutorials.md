<script setup>
import LessonPlayer from '../.vitepress/theme/LessonPlayer.vue'
</script>

# Sound design tutorials

[Browse the tutorial library](/guide/tutorial-library) for videos and audio comparisons.

Build two brass sounds from the same pair of sawtooth waves. Try a triangle wave for bass. Then turn a soft pad into a sound for fast patterns.

Select **Play** in any lesson. Switch between the two sounds while the phrase plays. The notes and playback position stay the same.

## Start a patch

1. In the Solstice engine, select **NEW** > **Blank preset** (`init MPE`) > **Create**.
2. On **SYNTH**, leave Source 1 on. Turn off the other sources and filters.
3. Click the waveform name in Source 1. Choose **Single Cycle** > **Sine**.
4. Play a note. Switch to **Sawtooth**. Play the same note again. The saw has a brighter buzz.
5. On [ROUTING](/guide/routing), check the path from each source you use through **Filter 1** to **FX 1**.

For each new layer, turn on the source. Choose its waveform under **Single Cycle**. Click the source number to see **Coarse**, **Fine**, **Level** and **Pan**. Leave **Unison** at **1**. Hold Ctrl as you drag for small changes.

For the envelope settings, select **ADS-R** with **SYNC** off. **A** sets attack, **D** decay, **S** sustain and **R** release. Use the nearest values on the knobs.

To connect a control, right-click the destination knob. Select **Choose source**, then the source name. Select **ADD NEW CONNECTION**. In [MOD MATRIX](/guide/modulation), set **AMOUNT** on that row.

After each lesson, select [SAVE AS](/guide/find-and-save-presets#save-a-preset). Use the patch name in the heading. The last two patches build on saved copies of the pad.

## Sunburst Brass

<LessonPlayer clip="sunburst" before="One saw" after="Sunburst Brass" />

1. Start with the single saw. Set Source 1 **Level** to **−9.5 dB**.
2. Add **Sawtooth** on Source 2 at **−10 dB**. Set its **Fine** to **+7 cents**.
3. Pan Source 1 **18% left** and Source 2 **18% right**. Hold G, B and D together.
4. Turn on **FILTER 1**. Select **LP24**. Lower **Cut** to **4.3 kHz**.
5. In **ENV 2**, set **A** to minimum, **D** to **1.62 s** and **S** to **0%**.
6. Connect **Envelope 2** to **Cut** at **+12%**.
7. In **AMP ENV**, set **A** to **2 ms**, **D** to **1.41 s**, **S** to **90%** and **R** to **176 ms**.

Play short chords, then hold one. The bright edge fades while most of the volume stays. Set the route amount to zero to hear the difference. Restore **+12%** before you save.

## Glass Arcade Bass

<LessonPlayer clip="glass" before="Triangle" after="Glass Arcade Bass" />

<figure class="sol-frame">
  <img src="/images/glass-fm.webp" loading="lazy" alt="Three waveforms in Glass Arcade Bass. Source 2 uses Source 3 for FM.">
  <figcaption>Source 3 changes the pitch of Source 2. Listen for the short buzz at the start of the note.</figcaption>
</figure>

1. Start a blank patch. Choose **Triangle** for Source 1 at **−14.6 dB**. Play a low B.
2. Add **Sine** on Source 2 at **−7.1 dB**. Leave both pitches at zero.
3. Add **Sine** on Source 3. Set **Coarse** to **+12** and **Level** to minimum.
4. Open Source 2. In the first **FM** selector, choose **Source 3**. Set **Amount 1** to **29%**.
5. In **ENV 2**, set **A** to minimum, **D** to **720 ms** and **S** to **0%**.
6. Connect **Envelope 2** to Source 3 **Level** at **+52%**.
7. Turn on **FILTER 1**. Select **LP24**. Set **Cut** to **740 Hz**. Connect **Envelope 2** to **Cut** at **+36%**.
8. In **AMP ENV**, set **A** to minimum, **D** to **1.41 s**, **S** to **52%** and **R** to **70 ms**.
9. On [EFFECTS](/guide/effects), click **EMPTY** in **FX 1**. Choose **Chorus**. Set **Dry / Wet** to **0.10** (10%).

Repeat the low B. Compare **Amount 1** at **0%** and **29%**. Listen for the extra edge at the start of each note. The level of the third sine falls as the note settles.

## Amber Brass

<LessonPlayer clip="amber" before="One saw" after="Amber Brass" />

1. Start a blank patch with **Sawtooth** on Sources 1 and 2. Set their levels to **−10.8 dB** and **−13.6 dB**.
2. Pan the first **11% left** and the second **11% right**.
3. Set Source 2 **Fine** to **+3.6 cents**. Hold a note. The pulses come more slowly than in Sunburst Brass.
4. Turn on **FILTER 1**. Choose **LP24**. Set **Cut** to **870 Hz**.
5. In **ENV 2**, set **A** to **97 ms**, **D** to **2.08 s** and **S** to **16%**.
6. Connect **Envelope 2** to **Cut** at about **+26%**.
7. In **AMP ENV**, set **A** to **37 ms**, **D** to **2.33 s**, **S** to **81%** and **R** to **406 ms**.

Play a short chord and then a long one. Listen for the softer start and the rise in brightness just after the keys go down.

## Violet Horizon

<LessonPlayer clip="violet" before="Slow attack" after="With pressure" />

1. Start a blank patch with one **Sawtooth** at **−13 dB**. Turn on **FILTER 1**. Choose **LP24**.
2. Lower **Cut** to **440 Hz**. Listen for the buzz to fade.
3. Add a second **Sawtooth** at **−13.9 dB**. Set its **Fine** to **+4 cents**.
4. Pan the first **18% left** and the second **18% right**.
5. In **AMP ENV**, set **A** to **190 ms**, **D** to **3.48 s**, **S** to **82%** and **R** to **2.70 s**.
6. Connect **Press 1** to **Filter 1** > **Cutoff** at **+42%**.
7. Connect **Press 1** to Source 1 **Level** at **+24%**. Add the same route to Source 2 **Level** at **+22%**.
8. Connect **Slide 1** to **Filter 1** > **Cutoff** at **+11%**.

### Play with expression

<figure class="sol-frame">
  <img src="/images/hero-synth.png" loading="lazy" alt="Violet Horizon playing a chord. The output trace shows the combined saw waves above the lit keys.">
  <figcaption>Hold a chord. Watch the output trace as you increase pressure on one note.</figcaption>
</figure>

1. On an [MPE controller](/guide/play-and-audition), hold a low C and a higher G.
2. Move the finger on G sideways. **Glide** bends G while C stays in tune.
3. Return to the center of G. Press harder without moving your finger. G gets louder and brighter.
4. Ease the pressure. Slide up the key. The filter opens again.
5. On the on-screen piano, drag across one key for **Glide** or up the key for **Slide**.

For a steady pulse instead of a gesture, connect **LFO 1** to **Cut** at **+30%**. Choose **Sine** and **UNI**. Turn **SYNC** off. Compare **Freq** at **1 Hz** and **5 Hz**. Return the LFO route to zero before you save the pad.

## Violet Horizon Wide

<LessonPlayer clip="wide" before="Violet Horizon" after="Wide" />

1. Load **Violet Horizon**. Set the two saw levels to **−16.4 dB** and **−17.2 dB**.
2. Pan them **42% left** and **42% right**. Add **Sine** on Source 3 at **−22.9 dB** with **Coarse** at **+12**.
3. Set **Cut** to **295 Hz**. Raise the **Slide 1** route to **+25%**.
4. In **AMP ENV**, set **A** to **131 ms**, **S** to **85%** and **R** to **3.08 s**.
5. In **FX 1**, add **Chorus**, **Simple Delay** and **Room Reverb** in that order.
6. Set Chorus **Dry / Wet** to **0.24**. Set delay **Feedback** and **Wet** to **0.12** on both sides.
7. Set Room Reverb **Dry / Wet** to **0.37** (37%). Play a chord and release it.

Toggle **EFFECTS BYPASS**. The wide pair of saws remains audible without effects. Turn bypass off to hear the room around the chord.

## Ember Cascade

<LessonPlayer clip="ember" before="Wide" after="Ember Cascade" />

<figure class="sol-frame">
  <img src="/images/ember.webp" loading="lazy" alt="Ember Cascade with a fast attack, a lower sustain level and notes lit on the piano.">
  <figcaption>The steep rise in AMP ENV gives each note a clear start.</figcaption>
</figure>

1. Load **Violet Horizon Wide**. Keep all three layers. Raise Source 3 **Level** to **−18 dB**.
2. In **AMP ENV**, shorten **A** to **5 ms**. Lower **S** to **51%**. Shorten **R** to **1.36 s**.
3. Raise **FILTER 1** > **Cut** to **630 Hz**.
4. In **Simple Delay**, set both sides to **0.21** feedback and **0.24** wet.
5. Lower Room Reverb **Dry / Wet** to **0.27** (27%).

Play several short notes. Listen for a clear start on each one above the echoes. Save **Ember Cascade**. Try [the same progression as chords and as a pattern](/guide/perform#play-a-progression).

## Hear the difference between Rate and Gate

Start with [six short hits and a long seventh](/guide/perform#play-six-short-hits-and-a-long-seventh). **Rate** sets the time until the next hit. **Gate** sets how much of that time the note sounds.

1. In **Perform**, select **Layer 1**. Turn on **Routes** in the Arpeggiator header.
2. Check that **Multi-mod 1** controls **Rate** at **+1** and **Gate** at **+25**.
3. Hold one key. On the seventh hit, watch **Now** change to **8** and **75%**.
4. Bypass **Gate**. The seventh step still lasts an eighth note, but the sound stops halfway through it.
5. Restore **Gate**. Turn on **Smart Chords** and choose a triad. Turn off **Routes** and select **Chord Repeat**.
6. Hold the root. Listen for all three notes to lengthen together on hit seven.

## Turn a recording into a playable part

Record four seconds of one instrument. Leave a gap after the last note. In PRISM, [choose a note model](/guide/prism#choose-a-note-model). Mark the phrase and select **Separate stems**. Select the stem with your instrument to start note detection. Compare **Play stem** with **NOTES** before you start the search.

For a layered arrangement, give each part its own pass. Start with a steady bass line. Save the candidate as `Bass`. Repeat with a chord part and a lead. Load the three presets on separate Solstice VST3 tracks. Play each part with the MIDI from the same passage you recorded.

If the lead covers the next note, [shorten its release](/guide/prism#separate-the-note-from-the-echo). If the notes overlap only when the effects are on, lower the delay or reverb mix instead.

## More tutorials

- [Try five Smart Chord gestures with Dreamy](/guide/perform#play-a-melody-inside-a-dreamy-chord)
- [Pulse a chord at 128 BPM with Chord Repeat](/guide/perform#pulse-a-chord-at-128-bpm)
- [Compare three maqam profiles](/guide/perform#compare-three-maqam-profiles)
- [Match a lead with PRISM and shorten its release](/guide/prism#match-a-lead-and-shorten-its-release)
