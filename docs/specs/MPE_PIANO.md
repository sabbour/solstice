# MPE piano

The Keytracking piano lets you play and see the five ROLI gestures as you audition a preset. You can play the piano with the pointer and see the same gesture feedback when you play an MPE MIDI instrument.

## Background

An Equator2 preset can respond to all five gestures on an MPE instrument such as a ROLI Seaboard. The Keytracking piano sends the same kinds of MIDI messages to the [hosted plugin](VST3_HOST.md).

## Behavior

### Play a note

From the first touch to release, each gesture sends a different MIDI message:

| Gesture | What the player does | MPE message |
| --- | --- | --- |
| Strike | Starts a note with a speed | Note-on velocity |
| Press | Pushes into the key after the strike | Channel pressure on the note channel |
| Glide | Moves the touch to the left or right | Pitch bend on the note channel |
| Slide | Moves the touch up or down on the key | CC 74 on the note channel |
| Lift | Releases the note with a speed | Note-off velocity |

Each note uses its own MPE member channel. This gives you separate control of each note even when you play them together.

The [gesture connections](EDITOR_UI.md#connect-an-mpe-gesture) in the shared editor set how each gesture changes the sound. For example, pressure on one key can change its level and cutoff together. The same connections apply to the piano and an external MPE instrument.

### See gestures on the keys

For each sounding note, the piano shows Strike, Press, Glide, Slide, and Lift in the [dimension hues](../../DESIGN.md#tokens). You see the same display for a note that you play on the piano or on an MPE MIDI instrument such as a Seaboard.

### Audition in the preset browser

The audition piano at the bottom of the preset browser is the same instrument as the Keytracking piano. It sends its gestures to the same engine and the loaded preset, and it shows the same per-note feedback. A gesture that you play in the browser sounds the same as that gesture on the SYNTH page. If you play a note on one piano and then change the page, the other piano shows the note until it ends.

## Acceptance

The piano must give the same per-note feedback for both ways of playing:

1. For two notes from the on-screen piano, each note has a separate MPE member channel. The five gestures send the messages in the table to the channel for that note.
2. The display shows all five gestures in their dimension hues for notes from the on-screen piano and from MPE MIDI input.
3. One gesture on the browser audition piano and on the SYNTH piano sends the same MIDI to the same preset, gives the same native audio, and shows the same feedback on both pianos.

## Delivery

Phase 4 connects the Keytracking piano to the plugin as an MPE instrument. The design for that phase defines how each pointer movement maps to a gesture. Phase 4 also updates the [Synth mock](../../.impeccable/mocks/README.md#synth) to show the gestures on the piano.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 4: Preset Control Wiring | [#6](https://github.com/sabbour/solstice/issues/6) | [Phase 4](../design/phase-4-preset-wiring.md#play-and-show-mpe-on-the-piano) | Pointer gestures, MPE messages, and per-note feedback |

## Related documents

[Editor interface](EDITOR_UI.md#shared-bottom-workspace) places the piano in the bottom workspace. [DESIGN.md](../../DESIGN.md) owns the visual system.
