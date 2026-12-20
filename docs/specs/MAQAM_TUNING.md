# Maqam tuning

Select a maqam profile and tonic to change the pitch of selected keys on the piano, Seaboard, and your MIDI controller. The same keys still play, and Glide stays available for expression.

## Background

[MaqamWorld](https://www.maqamworld.com/en/maqam.php) describes Arabic maqam as a melodic practice with scale fragments, characteristic phrases, modulation, and ornamentation. A scale joins fragments called [ajnas](https://www.maqamworld.com/en/jins.php), starting with a root jins on the tonic. The next jins starts at the first fragment's modulation point. A Solstice profile covers one fixed, octave-repeating pitch pattern. It does not teach or reproduce a maqam's melodic course.

[Quarter-tone mode](QUARTER_TONE.md) offers pitches between keys. Maqam tuning instead changes the pitch of selected existing keys. The two modes serve different playing tasks.

## Behavior

### Select a tuning mode

**Tuning mode** replaces the **Quarter tones** switch in desktop **Audio and MIDI Settings** and plug-in **MIDI Settings**. It sits outside the MPE controls because tuning also works with conventional MIDI.

| Mode | What plays |
| --- | --- |
| **Standard** | The usual pitches, with no added tuning offset. |
| **Quarter-tone keys** | The usual keys plus the existing `+50¢` row and strip. Incoming CC 119 selects the offset for new external strikes as before. |
| **Maqam** | The usual keys and keywaves with the selected profile's offsets. There is no extra row or strip. |

**Maqam** shows two selectors, **Maqam profile** and **Tonic**, and the text **50-cent approximation**. Tonic selects one of the 12 existing chromatic pitch classes for degree one. It is independent of the Smart Chords **Key** and **Scale** controls. A new setting starts in **Standard**. The first Maqam selection starts with **Rast (Upper Rast)** and **C**. Switching modes keeps the last profile and tonic. **Reset to Defaults** restores all three values.

The desktop disables **Tuning mode** while hosted ROLI Studio Player plays. It shows **Tuning modes require the Solstice engine**. Studio Player plays the usual MIDI and does not get Solstice tuning offsets. Returning to the native engine restores the saved settings.

### Play a profile

The table gives the existing keys for each profile relative to its tonic. Each entry is `semitones from tonic / added cents`. These are Solstice's fixed 50-cent approximations, not exact performance intonation. The links describe the maqam structures that inform the profiles.

| Profile | Chosen structure | Keys and offsets within one octave |
| --- | --- | --- |
| **Rast (Upper Rast)** | [Rast](https://www.maqamworld.com/en/maqam/rast.php) with Jins Rast at degree 1 and [Jins Upper Rast](https://www.maqamworld.com/en/jins/upper_rast.php) from degree 5. | `0/0, 2/0, 4/−50, 5/0, 7/0, 9/0, 11/−50` |
| **Bayati (Nahawand)** | [Bayati](https://www.maqamworld.com/en/maqam/bayati.php) with Jins Bayati at degree 1 and [Jins Nahawand](https://www.maqamworld.com/en/jins/nahawand.php) from degree 4. | `0/0, 2/−50, 3/0, 5/0, 7/0, 8/0, 10/0` |

In C Rast, E and B play 50 cents lower in each octave. A key outside the profile plays at its usual pitch. Solstice neither mutes it nor moves it to another note. Transposing the tonic moves the whole pattern, including across the octave boundary.

On the PERFORM piano and SEABOARD page, each visible altered key has a small signed label such as `−50¢`. The key or keywave keeps its current size and input area. While the key has focus, its accessible name includes the note and offset, such as **E4, minus 50 cents**. Labels show the tuning for the next strike. After a setting change, a held-note mark still belongs to the original key, even when its sounding pitch differs from the new label.

Incoming MIDI and on-screen notes use the same mapping. Note numbers, channels, event times, and release identity stay the same. CC 119 changes the tuning offset in **Quarter-tone keys** only. It cannot add another 50 cents to a Maqam note or prime the next Quarter-tone strike. A mode change clears the old channel selections. The existing Quarter-tone reset rules also apply.

### Change settings while notes play

A new mode, profile, or tonic applies to new strikes from the next audio block. An active note keeps the offset from its original strike through release. A change also preserves the tuning for notes from already-held Performance keys. When a mode change hides the Quarter-tone row and strip, the notes from those targets end by their current rule.

The tuning offset adds to the preset pitch on Wavetable, Sampler, and Granular when source Pitch Keytracking is on. The original note still selects the sample region and drives modulation and filter Keytracking. Fixed pitch and Noise keep their current behavior. Centered Glide leaves the tuning offset in place. Moving Glide bends from that pitch.

### Use Performance layers

Smart Chords uses its current Key, Scale, shapes, and voicing rules. Maqam neither selects those controls nor adds chord shapes. After Smart Chords chooses notes, each tone uses its own pitch class in the profile. For example, a C Major triad in C Rast plays C at `0¢`, E at `−50¢`, and G at `0¢`. An out-of-profile chord tone still plays at its normal pitch.

Strum and Arpeggiator Hold use the tuning from the key's strike, even for notes that sound later. Each note uses its own MIDI pitch after chord, inversion, bass, or octave selection. Arpeggio pitch orders use the resulting pitch before Glide. In **Quarter-tone keys**, generated tones keep the trigger's offset instead, as they do today.

## Rules

Desktop settings keep the mode, profile, and tonic across restarts. Solstice VST3 keeps them per instance in the DAW project, even when the editor is closed. Old projects keep their Quarter-tone choice. A restore starts without held notes, pending Performance events, or CC 119 selections. This prevents the restored instance from sounding a note that the user did not strike.

Tuning settings do not write to an `.equatorpreset` file, change preset undo history, or mark the preset as edited. An unchanged preset saves with the same bytes. Tuning settings are not DAW automation parameters.

## Acceptance

1. Select **Maqam**, **Rast (Upper Rast)**, and **C**. Check that the same piano and Seaboard targets show `−50¢` on E and B. Check their accessible names and the unchanged range and focus controls.
2. Play E using the piano, Seaboard, plain MIDI, and MPE on both native players. Check for `−50¢` with centered Glide. Check that C and the out-of-profile C♯ stay unchanged.
3. Change tonic during an E note. Check that it keeps its original pitch through release and that a new E strike uses the new tonic. Check that Glide still controls each MPE note.
4. Play a C Major triad in C Rast. Check C/E/G offsets of `0/−50/0`. Change tonic during Strum and Arpeggiator Hold. Check that later notes from the held key use its original profile and tonic.
5. Send CC 119 in Maqam, then switch to **Quarter-tone keys**. Check that the first external strike starts at zero and the next responds to a new CC 119. Check that the existing `+50¢` targets still work.
6. Restore two DAW instances with different settings and restart the desktop application. Check restored settings, silence until a new strike, and exact unchanged preset bytes. Check that hosted Studio Player keeps its usual pitch and that a version 4 project keeps its old Quarter-tone choice.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Maqam tuning | [#488](https://github.com/sabbour/solstice/issues/488) | [Maqam tuning design](../design/maqam-tuning.md) | Shared native tuning, existing-key feedback, and per-instance settings. |

## Related documents

- [Quarter-tone mode](QUARTER_TONE.md): The extra targets, CC 119, and reset behavior.
- [MPE piano](MPE_PIANO.md): Piano and Seaboard gestures.
- [Performance layers](PERFORMANCE.md): Chord generation and arpeggio timing.
- [Solstice VST3](SOLSTICE_VST3.md#save-and-restore-a-project): Per-instance project state and preset bytes.
