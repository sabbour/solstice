# Play and audition

Solstice plays each sound with its own synth engine. The top bar shows the engine status: `Solstice Loading`, `Solstice Ready`, or `Solstice Error`. While you drag a control, you hear the change on the notes that you hold. When you release the control, Solstice stores the value as one undo step.

## Change presets

When you select a preset, the status shows `Solstice Loading` while the engine prepares the new sound. The current sound continues, and Solstice holds new notes until the new preset is ready. Then the engine swaps the sound in one step.

If the engine cannot play the preset, the status shows `Solstice Error` and the reason, for example an effect that the engine does not play yet. The previous sound continues. Select `Select VST3` to play the preset through the patched ROLI Studio Player VST3. With that engine, Solstice reloads the sound when you release a control.

## Play the on-screen piano

<figure class="sol-frame">
  <img src="/images/lower-workspace.png" alt="The lower workspace showing the keytracking piano and the five MPE modulation panels">
</figure>

The keytracking piano in the lower workspace sends MPE notes on separate MIDI channels. Click and drag on a key to send velocity, pitch bend, and vertical slide. Each key shows the 5D MPE gestures of its sounding note:

<div class="sol-dims">
  <span class="sol-dim strike">Strike</span>
  <span class="sol-dim glide">Glide</span>
  <span class="sol-dim slide">Slide</span>
  <span class="sol-dim press">Press</span>
  <span class="sol-dim lift">Lift</span>
</div>

- **Strike:** a bar at the top of the key. Its width shows the velocity.
- **Glide:** a line from the key center to the bent pitch.
- **Slide:** a diamond at its height on the key.
- **Press:** a fill from the bottom of the key.
- **Lift:** an up arrow for 200 ms after release.

The preset browser shows the same piano. Play it with the same gestures to hear each preset while you browse.

Read [Modulation and expression](/guide/modulation) to see how MPE gestures, expression curves, and `KEYTRACKING` shape each sound. For the rest of the synth engine, see [Sources](/guide/sources), [Filters](/guide/filters), [Routing](/guide/routing), [Effects](/guide/effects), and [Global settings](/guide/global-settings).

<figure class="sol-frame">
  <img src="/images/seaboard-playing.webp" loading="lazy" alt="The Seaboard shows several active notes with pressure, slide and pitch markers.">
  <figcaption>In Seaboard, each touch has its own marker. Move one finger while the others stay still.</figcaption>
</figure>

## Connect a controller

<figure class="sol-frame">
  <img src="/images/audio-midi-settings.png" alt="Audio and MIDI Settings with the audio device, the test tone, and the MIDI inputs">
</figure>

MIDI sends notes and gestures from a controller to Solstice. It does not carry sound from the controller.

1. Connect the controller to Windows.
2. Open the app menu.
3. Select **Audio and MIDI Settings…**.
4. Under **MIDI INPUTS**, turn on the input that names your controller.
5. If the controller sends MPE, match the MPE zone and member channels to the controller.
6. Close the settings and play one note on the controller.

The piano shows the note that Solstice receives. If the controller sends standard MIDI, turn **MPE** off. If the mouse plays the piano but the controller shows no note, check the input and MPE settings. If both inputs are silent, [test the audio output](/guide/get-started#if-you-hear-nothing).

## Set MIDI channels and pitch bend

In Solstice VST3, route the controller to the track in your DAW. Open **MIDI Settings…** to select the MPE layout for that instance.

In either editor, select the gear in the expression section of the lower workspace. In **NOTE CONFIGURATION**, match the mode and bend ranges to your controller:

- **STANDARD:** Set **MIDI CHANNEL** to **All** or one channel from 1 to 16. Set **PITCHBEND RANGE** in semitones. Each channel bends independently.
- **MPE:** Set **GLOBAL CHANNEL** to **1** for the lower zone or **16** for the upper zone. Set **NUMBER OF CHANNELS** to 1 through 15 member channels. Set **PER NOTE PITCHBEND RANGE** for each finger and **GLOBAL PITCHBEND RANGE** for the zone.

Both MPE zones accept notes on channels 1 and 16. For example, global channel 1 with two members accepts notes on 1, 2, 3 and 16. A bend on channel 1 affects 1, 2 and 3. A bend on channel 2 affects channel 2 alone.

Each range offers 0 through 12 semitones and whole octaves from 24 through 96 semitones. The desktop app saves these settings with its MIDI layout. The DAW project saves them per instance. They stay in effect across preset changes. With Studio Player selected, the panel is read-only.

## Play with Maqam tuning

On the **SEABOARD** tab, click **Tuning** beside the **Seaboard** and **Perform** switch. Set **Tuning mode** to **Maqam**. Select a **Maqam profile** and **Tonic**. Press Escape to close the controls.

You can keep playing in either view. New notes use the new tuning. Held notes keep their pitch. The desktop app saves your choices in **Audio and MIDI Settings**. Solstice VST3 shows them in **MIDI Settings** and saves them in the project.

Solstice offers Rast (Upper Rast), Bayati (Nahawand), Hijaz (Rast), Suznak, Bayati (Rast), and Nairuz in a 50-cent approximation. The piano labels show the tuned keys.

Select **Quarter-tone keys** to play the quarter-tone layout on screen. Select **Standard** to return to standard keyboard tuning.

## Play Smart Chords and arpeggios

Open **SEABOARD** and select **Perform**. Start with [the chord and pattern exercises](/guide/perform).

With **Arp start** set to **Key press**, the pattern starts with the first key press. In the VST3, select **DAW grid** to start on the next grid step at or after that key press. Turn **Sync** on and start the DAW transport to use the grid. Free mode, stopped transport, and standalone playback use key-press timing.

## Use the macros

The five macros move connected controls as you play. Macro moves affect playback and leave the preset file unchanged. **Perform** and the preset browser show the macro names from the preset. [Connect a macro to a filter](/guide/modulation#connect-macro-1-to-filter-cutoff) to hear how a macro works.
