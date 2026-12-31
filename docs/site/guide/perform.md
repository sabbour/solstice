<script setup>
import LessonPlayer from '../.vitepress/theme/LessonPlayer.vue'
</script>

# Perform

**Perform** changes how you play a sound. **Smart Chords** can turn one note into a chord. The **Arpeggiator** plays the notes in a pattern. Macros and Audio Effects change the sound while you play.

## Play three notes with one key

1. Load a preset that plays a steady note.
2. Select **SEABOARD**.
3. Select **Perform** beside **Seaboard**.
4. Turn on **Smart Chords**.
5. Set the key to C and the scale to **Major**.
6. Set the **C** fader to **Triad**.
7. Set **Strum** to the center so the three notes start together.
8. Hold a C on the piano.

You hear C, E, and G. The piano marks the three notes that sound. If you hear one note, check the module power and the chord shape on the **C** fader. **Off** plays just the key you hold.

For a wider sound, set the **C** fader to **5+12**. You hear C, G and the G one octave higher. Return to **Triad** for the next exercise.

## Play a melody inside a Dreamy chord

Dreamy layers **Rhodes - Sustain** and **VP330 - Strings** through Big Reverb. Install both instruments for playback. Use an MPE controller to change one chord while another finger holds a second chord.

1. In the desktop app or Solstice VST3, select **NEW** > **TEMPLATES** > **Dreamy** > **Create**.
2. Open **SEABOARD** > **Perform**. Dreamy selects C Major triads and turns on all five switches below the degree faders.
3. Hold C. Listen for C, E and G.
4. Try each gesture in the table. Return to the original chord between gestures.
5. Hold another key on a different MPE member channel. Change the pressure on C alone.

| Gesture | What to try | What you hear |
| --- | --- | --- |
| **Press** | Increase pressure, then ease it. | B joins the triad, then drops out. |
| **Glide** | Move left, then right of center. | Small movements give vibrato. Larger movements replace G with F or A. |
| **Slide** | Move up, then down. | E rises one octave, then returns. |
| **Strike** | Play C softly, then firmly. | The chord rolls from low to high. A harder strike shortens the roll. |
| **Lift** | Release C quickly. | The melody rings longer than after a slow release. |

Turn off any switch to remove that response. The switches start off in older projects. A key outside the scale or a degree set to **Off** plays a single note. The DAW project saves the switches with the sound. A preset file saves the sound alone.

## Play the chord as a pattern

<figure class="sol-frame">
  <img src="/images/perform-pulse.webp" loading="lazy" alt="Smart Chords and the arpeggiator playing the Basic Triplets pattern on Layer 1.">
  <figcaption>The dot on the ring marks the current step. The piano shows the note that sounds.</figcaption>
</figure>

1. Keep **Smart Chords** on.
2. Turn on the **Arpeggiator**.
3. Select **Basic Triplets**.
4. Select **Layer 1**.
5. Set the order to **Up**.
6. Hold C again.

You hear C, E, and G in order. The ring marks the current step. **Hits** sets how many steps play a note. **Rate** sets the time between steps. **Gate** sets how long each note lasts within its step.

If the pattern is silent, check that **Layer 1** has more than zero hits. If the pattern continues after you release C, turn off Arpeggiator **Hold**. A short sound tail can still come from the envelope or an effect.

## Play a progression

[Find all performance and tuning comparisons in the tutorial library](/guide/tutorial-library#performance-and-tuning).

<LessonPlayer clip="arp" before="Triads" after="Triplets" />

Listen to C and F with Smart Chords. Switch to **Triplets** to hear the same notes one at a time.

<figure class="sol-frame">
  <img src="/images/perform-chord.webp" loading="lazy" alt="Smart Chords with three keys lit on the piano.">
  <figcaption>Hold one key. The piano shows all three notes of the triad.</figcaption>
</figure>

1. Load [Violet Horizon Wide](/guide/tutorials#violet-horizon-wide). Open **SEABOARD** > **Perform**.
2. Turn off **Smart Chords** and the **Arpeggiator**. Play C, A, F, G and C, one key at a time.
3. Turn on **Smart Chords**. Select **C Major**. Set **Strum** to the center.
4. Set the C, A, F and G faders to **Triad**. Play the same keys again.
5. Listen for C major, A minor, F major, G major and C major.
6. Load [Ember Cascade](/guide/tutorials#ember-cascade). Keep **Smart Chords** on.
7. Turn on the **Arpeggiator**. Select **Basic Triplets**. Set **Layer 1** to **Up**.
8. Hold each key for two seconds. The notes of each chord now sound in sequence.

## Pulse a chord at 128 BPM

<LessonPlayer clip="pulse" before="Held chord" after="Five pulses" />

Use **Chord Repeat** on one layer to strike the whole chord on each hit. The other layers keep their own note order.

1. In your DAW, set the tempo to **128 BPM** and the meter to **4/4**.
2. Create a track with Solstice VST3. Load [Glass Arcade Bass](/guide/tutorials#glass-arcade-bass). In [GLOBAL](/guide/global-settings#choose-a-clock), select **EXTERNAL** and **Poly**. Set **Voice Count** to at least **3 Voices**. Press Escape.
3. Open **SEABOARD** > **Perform**. Turn off **Smart Chords**. Turn on the **Arpeggiator**. Turn off **Hold**.
4. Set **Arp start** to **Key press**. Turn **Sync** on. Set **Swing** to **0%**.
5. On **Layer 1**, select **Chord Repeat**. Set **Hits** to **16** and **Offset** to **0**.
6. Set **Rate** to **8** and the feel to **Dotted**. This gives a dotted eighth note (1/8).
7. Set **Gate** to **67%** and **Octave** to **1**.
8. Set **Hits** to **0** on Layers 2 and 3.
9. On the downbeat, play D, F and A together on the same track. Hold the chord for five pulses.
10. Just after pulse five ends, release all three notes. Start again on the next downbeat.

Count sixteenth notes from **1** to **16**. The pulses start on **1, 4, 7, 10 and 13**. If you hear a sixth pulse on **16**, end the notes sooner.

Set **Octave** to **2**. Each hit now alternates between the original chord and the chord an octave higher. A rest preserves the next octave.

For a one-finger version, turn on **Smart Chords**. Choose C Major and set the D fader to **Triad**. Center **Strum** and turn off **Strike** for a full first hit. Hold D. Each hit includes the tones that have started by that step. Changes from **Press**, **Slide** and **Glide** enter on the next hit.

To return to ordinary keyboard input, turn off **Smart Chords** and the **Arpeggiator**. Loading another preset keeps the current performance settings.

## Compare three maqam profiles

<LessonPlayer clip="tuning" before="Standard" after="Rast" />

Listen to the third note on the way up and the way down. In Rast, E sounds a quarter tone lower.

<figure class="sol-frame">
  <img src="/images/perform-maqam.webp" loading="lazy" alt="Perform with Maqam tuning, pitch offsets and active notes on the piano.">
  <figcaption>Look for the pitch offsets above the keys before you play the scale.</figcaption>
</figure>

1. In the Solstice engine, turn off **Smart Chords** and the **Arpeggiator**. Choose a steady sound.
2. On **SEABOARD**, open **Tuning**. Choose **Standard**. Play C, D, E and F as separate notes.
3. Set **Tuning mode** to **Maqam**. Set **Tonic** to **C**.
4. Under **Maqam profile**, choose **Rast (Upper Rast)**. Play C, D, E and F again. E sounds 50 cents lower.
5. Release the keys. Select **Bayati (Nahawand)**. Play C, D, E♭ and F. This time D sounds 50 cents lower.
6. Release the keys. Select **Hijaz (Rast)**. Play C, D♭, E and F. Listen for the wide step from D♭ to E.
7. Return to **Standard**. Play each group again.

Solstice uses a [50-cent approximation](/guide/play-and-audition#play-with-maqam-tuning). A change affects new notes. A held key keeps its pitch until you release it.

## Shape the sound while you play

Move a macro fader or the X/Y pad while you hold a note. A macro changes the controls connected to it. If you hear no change, try the [Macro 1 to cutoff exercise](/guide/modulation#connect-macro-1-to-filter-cutoff).

Turn on **Audio Effects** and drag a pad to hear its effect. Release the pad to hear the base sound again. If the row has **Hold** on, switch it off to release the effect.

The Audio Effects pads are separate from the preset effects on the [Effects](/guide/effects) page.
