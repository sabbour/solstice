# Play and audition

Solstice plays each sound through the ROLI Studio Player VST3 engine. The top bar shows the VST3 status. When you release a control, Solstice applies the edit and reloads the sound.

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

Read [Modulation and expression](/guide/modulation) to see how MPE gestures, expression curves, and `KEYTRACKING` shape each sound. For the rest of the synth engine, see [Sources](/guide/sources), [Filters](/guide/filters), [Routing](/guide/routing), [Effects](/guide/effects), and [Global settings](/guide/global-settings).

## Connect a controller

<figure class="sol-frame">
  <img src="/images/audio-midi-settings.png" alt="Audio and MIDI Settings with the audio device, the test tone, and the MIDI inputs">
</figure>

1. Open the menu and select `Audio and MIDI Settings…`.
2. Select the audio driver, the device, the sample rate, and the buffer size.
3. Play the test tone to check the output.
4. Turn on your MIDI inputs and set the MPE layout.

## Use the macros

The five macros move the sound live. The preset file keeps its bytes. `MASTER` sets the output level of the plugin. The MIDI reset button stops all sounding notes.
