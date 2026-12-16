# Note and Multi-mod sources

You can play a chord with a different sound on each key. Keytracking follows the key, Randomise varies each strike, and Flip Flop alternates between two values. Multi-mod moves a control along a shape as the note plays. The desktop engine and Solstice VST3 use the same rules.

## Background

The [library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) counts the first error in each file. An upgrade can preserve a connection and still play the destination at its stored value. For example, a fixed Pan setting loses the alternating stereo image of a Flip Flop route. A live route must change the sound.

The [Equator2 manual](https://roli.com/eu/manuals/equator2) describes the controls. [Field values](FIELD_VALUES.md#lfos-and-multi-mod) gives the stored ranges. This spec sets the Solstice playback targets. The [comparison campaign](../design/differential-parity.md) measures the reference timing, mode mappings and destination response before a pair counts as supported.

## Behavior

### Start and release a note

A valid Note-on with positive velocity starts one note at its sample offset, before that sample sounds. Events at one offset keep input order. Each new strike counts once, even on the same key or when a voice replaces another voice. All six source slots and all routes receive the same note values.

The [MIDI layout](SOLSTICE_VST3.md#play-midi-and-mpe) selects the accepted channels. Local and external notes keep separate identities. A note stream comprises one input origin and one MPE zone, or one channel in Standard mode. Member channels share the sequence of strikes in a zone. Each voice keeps its own results, even on the same pitch.

Note-off and Note-on with zero velocity start release. All Notes Off releases the affected voices. All Sound Off discards them. These events, rejected messages and changes to Glide, Slide or Press never add a strike. A stolen voice loses its old values. A release tail keeps its note values until the voice ends.

### Keytracking

Each of `Keytracking 1:0` through `Keytracking 4:0` reads its own `KEYTRACKING` curve. The played key selects a position on the [piano axis](EDITOR_UI.md#lower-workspace). The target positions for MIDI notes 0, 60 and 120 are 0, 0.5 and 1. Higher notes use the end position. Glide, oscillator tuning, source Pitch Keytracking and filter Keytracking do not move that position.

The curve gives the amount at each stored pitch. Between pitches the amount changes linearly. Outside the points it holds the nearest end value. The route then shapes this amount.

The mode determines how the result combines with other routes at that destination. Add contributes an offset. Scale multiplies the other modulation. Limit MAX sets a ceiling and Limit MIN sets a floor on the resulting setting. A limit on one voice never restricts another voice.

### Note On Randomise

`Note On Randomise 1:0` through `Note On Randomise 4:0` each give one independent draw per strike. A draw stays constant through release. If two destinations use lane 4, both receive the same draw before their separate route curves. The sequence stays the same across route edits, slot mutes and audio block sizes.

`Randomise N` selects bipolar output at `0` and unipolar output at `1`. A uniform draw `u` from `[0,1)` gives `2u − 1` or `u`, respectively. After reset, the same input sequence gives the same draws. A second instrument has its own sequence state.

### Multi-mod

`Multi-mod 1:0` and `Multi-mod 2:0` each read a separate shape, rate, level and polarity. The curve gives a value `y` from 0 to 1 at the current position. Polarity `0` gives `y`. Polarity `1` gives `2y − 1`. Level multiplies this result before the route curve. The two lanes can move different controls at different rates.

The first sample reads the starting position. Each subsequent sample advances by elapsed time. With Sync off, Frequency `v` gives `40 × v` full shapes per second. Zero holds the position. With Sync on, the selected beat division sets the duration. A tempo change alters the speed without a phase jump.

Each mode determines how the position changes during a note:

| Mode | Position during a note | At release |
| --- | --- | --- |
| `0` One-Shot | Each strike starts at the first point and stops at the last. | Playback continues to the last point. |
| `1` Sustain | Each strike starts at the first point and holds at Sustain. | Playback continues from the current position to the end. |
| `2` Loop | Trigger on starts a separate pass per strike. Trigger off follows one free clock per lane, even through silence. The position wraps from Loop End to Loop Start. | With Release on, the voice leaves the loop at Loop End and plays the tail. Otherwise it continues to loop. |
| `3` Manual | The position control selects a point on the curve instead of a clock. | The position still controls the value. |
| `4` Node Step Seq | Each strike selects the next node in file order for that stream. The first strike selects the first node. The sequence wraps after the last node. | The voice holds its selected value. |

A completed pass holds the last value until the voice ends. A free clock continues for the other notes while a released voice plays its own tail. Manual position, step order and sync divisions require controlled exports and timed comparisons. An unknown mapping cannot substitute a free loop for the requested mode.

### Note On Flip Flop

`Note On Flip Flop 1:0` alternates once per strike in a note stream. The first strike after reset takes the low value. The next takes the high value. A held note keeps its original value as later notes alternate. Two routes from the same strike always see the same side.

`Flip Flop 1` selects bipolar output at `0` and unipolar output at `1`. The bipolar pair is −1 and +1. The unipolar pair is 0 and 1. A negative route amount reverses the movement without changing the sequence.

### Apply a connection

Each live connection uses its own transfer curve and signed stored `weight`. For a unipolar value `u`, the offset is `weight × curve(u)`. For a bipolar value `b`, the target offset is `weight × (2 × curve((b + 1) / 2) − 1)`. A straight identity curve thus keeps the sign.

The amount display for Fine and Pan uses half scale. Playback uses the stored weight once. A zero weight removes the contribution, even for a scale or limit. It never excuses an invalid endpoint or a malformed curve.

The engine sums additive offsets with other live modulation in preset units. Keytracking Scale acts on the offsets before the engine adds the base. Keytracking limits apply after that addition. The engine then limits the result to the destination range and converts it to sound units. The stored setting never changes. Each sample starts from that setting, not the previous result.

For example, a base of 0.8 with offsets +0.4 and −0.3 gives 0.9, not 0.7. A voice applies its own cutoff and mixer gains before voices mix. A shared effect needs a separate rule for simultaneous notes. It cannot use whichever voice happens to play last.

## Rules

An [upgrade](PRESET_FORMAT.md#imported-preset-path) marks the original endpoint pairs in memory. A supported active pair always plays live, even on an inherited route. A known inactive destination keeps its bytes and receives no write. Once the correct type returns, the engine checks the pair again.

An inherited pair with a known destination outside live support can keep the base setting under the [older route rule](SYNTH_ENGINE.md#load-a-preset). It contributes no offset and cannot cancel another live route. It earns no live support credit. A new unsupported pair, an unknown endpoint, a duplicate or an invalid active curve stops compilation. The error names the route number and both endpoints. The previous sound continues.

An amount or curve edit keeps the pair. Replacing an endpoint creates a current pair. A reopened `2.0.11` file has no inherited status. Playback writes no counters, draws, phases or voice values to preset or project state. A no-edit save preserves every byte of a current file. An explicit [older format save](PRESET_EDITING.md#save-or-make-a-copy) preserves all bytes outside the format changes, including unknown data.

A processor reset, a fresh preset or a project restore clears the voices and restarts the sequences and clocks. An accepted live edit keeps the strike identities, draws, sides and compatible phases of continuing voices. A replay of a held note during that transfer is not another strike. A failed edit changes none of this state.

## Native implementation gates

Solstice uses an additive route for Keytracking mode values `0` and `2`. It blocks the other values with a named route error. The installed Gritty Sub Bass comparison gives the measured gate for mode `2`.

Solstice supports Multi-mod One-Shot, Sustain and Loop behavior. It blocks Manual and Node Step Seq until controlled exports define position input and step selection. BPM Sync uses a fixed 17-step division table from a 128th note to two beats. The installed Hold the Note comparison gives a finite-audio and route-movement gate for the sync mapping.

The native compiler keeps route curves at 16 points and Multi-mod shapes at 33 points. A shape can repeat an X position. Transfer curves keep exact file order. A zero-weight Multi-mod self-route stays valid and adds no input dependency.

Older presets can use the text wavetable IDs `digital_11` and `sawtooth`. The local asset resolver maps `digital_11` to the installed Digital wavetable. It supplies a fixed sawtooth table for `sawtooth`. The original slot bytes remain unchanged.

## Acceptance

1. Two held notes on separate member channels follow their own Keytracking curves. A point edit changes the target notes without a pitch bend.
2. All four Randomise lanes vary across repeated strikes. Two routes from one lane agree before transfer. Reset reproduces the sequence.
3. Both Multi-mod lanes reach their nodes at the expected samples. Trigger, release, tempo, polarity and level changes affect the intended lane.
4. Four successive Flip Flop strikes give low, high, low, high. A held first note stays low. A separate stream starts low.
5. A live inherited pair and the same current pair give equal sound. A zero amount gives the control sound. An unsupported replacement leaves the accepted sound intact.
6. Each design names an installed preset and a controlled comparison. A pass requires native compilation, active assets, rendered audio, live destination movement and byte preservation.

## Delivery

Each issue has its own implementation design:

| Issue | Design | Installed case |
| --- | --- | --- |
| [#290](https://github.com/sabbour/solstice/issues/290) | [Keytracking and shared route evaluation](../design/phase-290-keytracking.md) | Gritty Sub Bass |
| [#291](https://github.com/sabbour/solstice/issues/291) | [Note On Randomise](../design/phase-291-note-on-randomise.md) | Trombone Ensemble Brass and Triple Suns |
| [#292](https://github.com/sabbour/solstice/issues/292) | [Multi-mod](../design/phase-292-multi-mod.md) | Hold the Note |
| [#293](https://github.com/sabbour/solstice/issues/293) | [Note On Flip Flop](../design/phase-293-note-on-flip-flop.md) | Bamboo Garden Granularium |

## Related documents

[Synth engine](SYNTH_ENGINE.md#route-and-modulate-sound) defines the signal order. [Preset format](PRESET_FORMAT.md#modulation-and-curves) defines the stored connections. [MPE piano](MPE_PIANO.md) defines the gestures.
