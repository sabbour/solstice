# Quarter-tone mode

Quarter-tone mode lets you play the notes between the keys of a standard piano. In Solstice 0.3.0, you can mix these notes with ordinary notes without changing your keyboard layout or giving up MPE Glide.

## Background

A piano divides each octave into 12 equal steps of 100 cents. Quarter-tone mode gives you 24 equal steps of 50 cents (24-EDO). It keeps every piano note and adds one pitch halfway to the next note. The [Solstice synth engine](SYNTH_ENGINE.md#play-a-source) applies this tuning independently of the [five MPE gestures](MPE_PIANO.md#play-a-note).

## Behavior

### Enable quarter-tone mode

Select **Quarter-tone keys** in **Tuning mode** under **Audio and MIDI Settings** in the desktop application or **MIDI Settings** in Solstice VST3. The mode starts in **Standard**. **Reset to Defaults** selects **Standard** in either native player. The **Tuning** button on the SEABOARD tab opens the same settings, as [Maqam tuning](MAQAM_TUNING.md#find-tuning-from-the-playing-view) describes.

Quarter-tone mode works in both native players. If you select the [hosted ROLI Studio Player](VST3_HOST.md#change-the-engine), the setting becomes unavailable and shows **Tuning modes require the Solstice engine**. Studio Player receives the usual MIDI and keeps its normal pitch and bend behavior. If you switch back, the Solstice engine uses your saved setting.

### Play the notes between the keys

With the switch on, MIDI CC 119 selects the offset for new notes on the same channel. A value from 64 to 127 selects +50 cents. A value from 0 to 63 selects 0 cents. A new channel starts at 0 cents. Each note keeps the offset from its strike.

The nominal frequency is `440 × 2^((n − 69 + q/2)/12)` Hz. Here `n` is the unchanged MIDI note number from 0 to 127 and `q` is 0 or 1. MIDI note 69 stays at 440 Hz without the offset and is approximately 452.893 Hz with it. Both offsets work at notes 0 and 127.

On a conventional controller, assign a button or pedal to CC 119. Send 127 before the notes that need +50 cents. Send 0 before the next ordinary notes. A keyboard without an assigned control still plays its usual notes.

MIDI devices that share a channel in the desktop application also share its selection. Assign separate channels to control them independently.

In a DAW, place the CC event before the note-on on the same MIDI channel. The DAW must deliver both events to the plug-in with their channels intact. Solstice VST3 applies CC 119 before a note-on at the same sample. To play the same key at both offsets together, use separate note channels. A repeat on the same channel and key replaces the prior strike.

In MPE, send CC 119 on the member channel of the note, not on the master channel. Set its value before each strike if the controller reuses member channels. The offset adds to the pitch from the preset. Pitch bend, pressure, CC 74 and release velocity keep their current roles. For example, a centered Glide leaves a raised note at +50 cents.

### Play quarter tones on screen

When **Quarter-tone keys** is selected and the Solstice engine plays, the piano of the PERFORM view shows a `+50¢` row above its keys. Each cell of the row starts at the centre of one key and ends at the centre of the next key, so it sits between the two pitches and plays the lower key 50 cents higher. The keys keep their sizes and pitches, and the modules above the piano move up by the height of the row. The Keytracking piano and the audition piano of the preset browser keep their measured layout and show no row.

On the SEABOARD page, a `+50¢` strip under the body shows the raised pitches without taking space from the keywaves or glide ribbons. Its 25 cells start at the keywave centres. The strip moves with the octave buttons, and an octave change ends each held note on the strip, as it does on the surface.

Play an ordinary note and its raised neighbor together without a modifier. Each touch owns its own strike and release, also when both touches use the same base key. A touch on the row or the strip keeps the keyboard focus where it is, so a held key continues. Keyboard users press Tab to move from the keys to the row, or from Octave up to the strip. Left, Right, Up, Down, Space and Escape then work as on the main surface.

The editor sends the offset with the note itself. It sends no CC 119, and the CC 119 selection of each channel stays the same. A raised editor note keeps its offset when the desktop engine replays held notes. When another tuning mode is selected, or when hosted Studio Player plays, the extra row and strip are hidden. Hiding them ends each note that they hold.

### Change settings while notes play

When you change **Tuning mode**, each sounding note and each note already held by the performance layers keeps its offset. The new setting applies to new strikes from the next audio block. A fresh strike after a mode change starts at 0 cents until it receives a new CC 119 value.

All Notes Off and All Sound Off clear the offset selection on each affected channel as they release or stop notes. A MIDI reset, MPE layout change, preset replacement, engine change, or project restore also clears the selection. The notes stop or release by the existing rules for that action.

### Play a preset and its performance layers

The base MIDI key still selects the sample region, Keytracking values, and filter note. Wavetable, Sampler and Granular add the offset to their pitch when source Pitch Keytracking is on. With Pitch Keytracking off, the source keeps its fixed pitch rule. Noise gets no pitch offset. Preset transpose, Fine Tune and Glide still apply. For Granular, **Update Grain Pitch** keeps its existing control over grain playback rates.

Smart Chords uses the base MIDI key and its usual semitone intervals. Every tone takes the triggering key's offset. An ordinary C Major triad and one raised by 50 cents can sound together. Tones at distinct offsets do not share a voice.

The Arpeggiator takes each held key's offset, including keys kept by **Hold**. Octave shifts still add 12 MIDI notes. **Up** and **Down** sort by the tuned pitch before Glide. Strum, gate, release, macro and effect behavior stay the same.

## Rules

Desktop Solstice stores the switch in its application settings. Solstice VST3 stores it per instance in the DAW project as a setting, not an automation parameter. When you reopen a project, the switch returns without held notes or CC 119 selections. Older projects start with the switch off.

The switch and CC 119 do not edit the open preset, add its `*` marker, or add an undo entry. They add no data to an `.equatorpreset` file. Thus opening and saving an unchanged preset preserves its bytes.

## Acceptance

1. On both native players, render MIDI 69 at 0 and +50 cents. Measure 440 Hz and 452.893 Hz within 1 cent with an untuned sine preset.
2. Exercise keys 0, 60, 69 and 127 at both offsets. Check exact note identity and sample offsets for note-on and note-off, including velocity-zero note-on.
3. In a DAW, play the same key on two MPE member channels at different offsets. Bend one voice and apply Press and Slide. Confirm that the other voice and its release are independent.
4. Strike a raised note and hold it. Turn the switch off, then release the note. Its pitch stays the same. The next strike is ordinary. Repeat with Strum pending and with Arpeggiator Hold.
5. Measure the +50-cent pitch difference in a pitch-tracked Sampler and Granular fixture. Check that the same region plays. Check fixed pitch and Noise output against mode-off renders.
6. Play ordinary C and raised E on one channel with Triad in C Major. Check that their two G tones are 50 cents apart. Release C and check that the raised G keeps playing.
7. Save and reopen a DAW project with two different instance settings. Check a desktop restart and an older project restore. Compare untouched preset bytes before and after each action.
8. Switch the desktop to Studio Player and back. Check that Studio Player plays its usual notes and that Solstice restores the switch without a stale offset.
9. In each native player, play an ordinary note and its raised neighbor together on the piano and Seaboard. Release each independently. Check keyboard focus, range changes, and the unchanged layout with the mode off.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 0.3.0 | [#428](https://github.com/sabbour/solstice/issues/428) | [Quarter-tone mode](../design/quarter-tone.md) | Fixed 24-EDO offsets in standalone Solstice and Solstice VST3. |

## Related documents

- [MPE piano](MPE_PIANO.md): MIDI gestures and on-screen note access.
- [Solstice VST3](SOLSTICE_VST3.md#play-midi-and-mpe): DAW MIDI and per-instance project state.
- [Performance layers](PERFORMANCE.md): Smart Chords, Arpeggiator, macros and effects.
- [Preset format](PRESET_FORMAT.md): Exact preset bytes and hosted plug-in state.
