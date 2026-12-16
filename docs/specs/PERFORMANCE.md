# Performance layers

You can hold one key to play a chord, turn the chord into a timed pattern and change the sound as it plays. The desktop application and Solstice VST3 play the same performance. Neither the editor refresh rate nor the audio buffer size changes the timing.

## Background

The [MPE piano](MPE_PIANO.md) and MIDI instruments supply notes and gestures. A preset tells the [synth engine](SYNTH_ENGINE.md) how to turn each note into sound. Smart Chords and the Arpeggiator change which notes reach that sound. Macros change the response of the preset. Effects process the resulting stereo mix.

For example, a pressure change belongs to the finger that holds a chord. The mix setting of a shared Chorus stays the same as you add keys.

## Behavior

### Play a chord

Smart Chords and the Arpeggiator start off. With both off, notes and gestures play unchanged. With Smart Chords on, each key plays a major or minor triad. A major triad adds four and seven semitones to the key. A minor triad adds three and seven. Solstice omits pitches above MIDI note 127.

Each tone takes the strike velocity and channel of its key. Glide, Slide and Press affect the tones on that channel together. A second finger on another MPE member channel keeps its own expression, even at the same pitch. The piano still shows the keys that you hold.

When you release a key, its tones take the release velocity for Lift. Two chords on the same input and channel can share a tone. That tone sounds once and ends with the last key that holds it. A new strike on the same key replaces the previous strike.

### Play a pattern

The Arpeggiator plays one tone per step in ascending or descending pitch order. With Smart Chords on, it uses the chord tones instead of the original keys. For example, ascending C major plays C, E, G, then C again. Each step uses the strike velocity and current gestures of its key.

Each [note stream](MODULATION_SOURCES.md#start-and-release-a-note) starts on the first held key. The first step sounds at that sample. Other keys join the pattern at the next step. A release stops the current tone at the release sample unless another key still holds that tone. When you release the last key, the pattern stops. The next key starts a new pattern.

The rate selects eighth or sixteenth notes. The gate sets the part of each step that sounds, from 1% to 100%. At 100%, the old note ends before the next strike at the same sample. A gate that ends before key release uses zero Lift. The envelope and effects can still produce a tail.

The desktop application uses 120 BPM. Solstice VST3 follows the DAW tempo and uses 120 BPM without a valid tempo. A tempo change keeps the elapsed fraction of the step. A change to rate, gate or direction starts at the next step. A change to either switch or the active chord type releases the old notes. The held keys start again at the next audio block.

All Notes Off releases the affected notes and removes their keys from the pattern. All Sound Off stops those voices immediately. Reset clears all keys, patterns, voices and effect tails. These actions also cancel future strikes from the affected keys.

### Shape the sound with macros

The [macro dials, faders and X/Y pad](EDITOR_UI.md#lower-workspace) control five values from 0 to 1. X and Y control Macro 4 and Macro 5. A drag or [DAW automation](SOLSTICE_VST3.md#automate-performance-controls) changes the same value at the next audio block. The editor follows the current value. Master controls the final level separately.

One macro can reach several destinations. Each [connection](MODULATION_CONNECTIONS.md#apply-the-curve-and-amount) shapes the value with its curve and applies its signed amount. A positive amount raises the destination from its base. A negative amount lowers it. The destination combines the offsets before it limits the result to its range.

Each voice combines the macro with its own gestures and note values. A shared destination receives the macro once for the whole instrument. The destination knob keeps its base mark and shows the movement span and current native value. A held note responds without another strike.

### Change an effect

The [EFFECTS inspector](EDITOR_UI.md#effects) controls the same slots that you hear. For example, you can change Chorus Speed or Dry / Wet during a held chord. A live change keeps the sweep position and the sound of earlier notes. Cancel restores the previous base. A committed edit changes the preset. A macro movement leaves the base intact.

Slots 1 through 6 process FX 1. Slots 7 through 12 process FX 2. In Mixed, FX 1 feeds FX 2. In Parallel, both lanes reach the mix independently. Dry bypasses both lanes. Empty and powered-off slots pass both channels unchanged. The [engine rules](SYNTH_ENGINE.md#process-voices-and-effects) define rack bypass, gain and tails.

### Compare a performance

The native players work without ROLI Studio Player. On the desktop, you can select the [patched Studio Player VST3](VST3_HOST.md) for comparison or to hear a preset that the native player rejects. Solstice keeps the last accepted sound until the selected engine is ready. It never switches engines on its own.

The reference receives the same preset and performance inputs for a comparison. Its controls follow the [host rules](VST3_HOST.md#play-and-hear-changes). Native note tools are unavailable during reference playback. A comparison can replay the same written notes through both instruments to isolate the sound from the note pattern.

## Rules

The note tools belong to the instrument instance. They survive a preset change, but the old keys and pattern end. A DAW project restores the settings with no held notes. Older projects start with both tools off, so their notes play as recorded.

Playing notes, changing the note tools and moving a macro leave the preset and its unsaved marker unchanged. Route and effect edits use the [preset edit rules](PRESET_EDITING.md). A save without edits preserves every byte, including unknown data.

An invalid setting or unsupported edit identifies the affected control, route or slot. The accepted sound stays active. If the instrument cannot track another key, it refuses that key and reports the limit. Every key that it accepts must still stop.

## Acceptance

1. At 48 kHz and 120 BPM, ascending eighth notes on a major triad start 12,000 samples apart. Key 60 gives notes 60, 64 and 67. A 50% gate ends each note after 6,000 samples. Both native players give the same result across block boundaries.
2. Two member channels play the same key at different velocities. Pressure and release on one channel leave the other chord unchanged. A shared tone on one channel lasts until its last key ends.
3. A tempo change halfway through a step preserves its position. Reset during a step leaves no later strike or tail. With both tools off, the original event sequence and native audio match direct playback.
4. A macro moves a voice setting and a shared effect during a chord. The effect value stays the same with one or three voices. Opposing offsets of +0.4 and −0.3 on a base of 0.8 give 0.9.
5. A live effect change preserves the tail in both lane modes. A rejected slot change preserves the sound. Cancel restores the base and an unedited save returns the original bytes.
6. A restored project repeats the pattern from the first new key with the saved settings. Closing the editor leaves DAW notes and automation active.
7. Native playback works without the reference. A comparison distinguishes the notes sent, the values read back and the sound measured. An unavailable reference gives a reason instead of a match.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Native performance | [#237](https://github.com/sabbour/solstice/issues/237) | [Performance layers](../design/performance-layers.md) | Shared note timing, live macro routes, stereo effects and comparison fixtures. |

## Related documents

[Solstice VST3](SOLSTICE_VST3.md) owns project state and the DAW controls. [Modulation connections](MODULATION_CONNECTIONS.md) defines supported pairs and their ranges. [Preset format](PRESET_FORMAT.md) defines the stored connections and the reference state.
