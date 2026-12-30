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

## Connect a controller

<figure class="sol-frame">
  <img src="/images/audio-midi-settings.png" alt="Audio and MIDI Settings with the audio device, the test tone, and the MIDI inputs">
</figure>

1. Open the menu and select `Audio and MIDI Settings…`.
2. Select the audio driver, the device, the sample rate, and the buffer size.
3. Play the test tone to check the output.
4. Turn on your MIDI inputs and set the MPE layout.

## Play with Maqam tuning

On the **SEABOARD** tab, click **Tuning** beside the **Seaboard** and **Perform** switch. Set **Tuning mode** to **Maqam**. Select a **Maqam profile** and **Tonic**. Press Escape to close the controls.

You can keep playing in either view. New notes use the new tuning. Held notes keep their pitch. The desktop app saves your choices in **Audio and MIDI Settings**. Solstice VST3 shows them in **MIDI Settings** and saves them in the project.

Solstice offers Rast (Upper Rast), Bayati (Nahawand), Hijaz (Rast), Suznak, Bayati (Rast), and Nairuz in a 50-cent approximation. The piano labels show the tuned keys.

Select **Quarter-tone keys** to play the quarter-tone layout on screen. Select **Standard** to return to standard keyboard tuning.

## Play Smart Chords and arpeggios

Open **PERFORM**. In **Smart Chords**, choose a scale and set the chord shape on each degree fader. **Off** plays the held key unchanged. **5th**, **Triad**, **Sus4**, **6th**, **7th**, **9th**, and **11th** add notes from the scale. **Auto Invert** changes Triad voicings. The other shapes keep their root-position voicings.

Use the **Arpeggiator** to play held notes as a pattern. Set the rate, gate, and order for the layer that you want to hear.

With **Arp start** set to **Key press**, the pattern starts with the first key press. In the VST3, select **DAW grid** to start on the next grid step at or after that key press. Turn **Sync** on and start the DAW transport to use the grid. Free mode, stopped transport, and standalone playback use key-press timing.

## Use the macros

The five macros move the sound live. The preset file keeps its bytes. **PERFORM** and the preset browser show the macro names stored in the preset. `MASTER` sets the output level. The MIDI reset button stops all sounding notes.
