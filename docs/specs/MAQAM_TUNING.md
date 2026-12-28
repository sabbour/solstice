# Maqam tuning

Select a maqam profile and tonic to change the pitch of selected keys on the piano, Seaboard, and your MIDI controller. The same keys still play, and Glide stays available for expression.

## Background

[MaqamWorld](https://www.maqamworld.com/en/maqam.php) describes Arabic maqam as a melodic practice with scale fragments, characteristic phrases, modulation, and ornamentation. A scale joins fragments called [ajnas](https://www.maqamworld.com/en/jins.php). The root jins starts on the tonic. The next jins starts at the first fragment's modulation point. See Johnny Farraj and Sami Abu Shumays, [*Inside Arabic Music*](https://global.oup.com/academic/product/inside-arabic-music-9780190658366), for the role of these fragments in performance.

A Solstice profile fixes one pitch pattern across octaves. The player supplies the melodic course (_sayr_), modulation, and ornamentation. The profiles use the written notes as a guide. For example, players often narrow the interval between [Jins Hijaz](https://www.maqamworld.com/en/jins/hijaz.php) degrees 2 and 3. Solstice keeps the written pitches on its fixed grid.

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

### Find tuning from the playing view

A player looks for tuning where notes play. The names **Audio and MIDI Settings** and **MIDI Settings** describe devices and channels, so the SEABOARD tab gives a direct path to the same controls.

A **Tuning** button sits at the right of the **Seaboard** and **Perform** switch, at the same place in both views of the SEABOARD tab. The button shows the current mode as `Standard`, `Quarter tones`, or `Maqam`. While hosted ROLI Studio Player plays, it shows `Unavailable`. Its tooltip and accessible name give the full setting and the action, such as **Tuning: Maqam, Rast (Upper Rast), C. Opens Audio and MIDI Settings.**

A click, Enter, or Space opens desktop **Audio and MIDI Settings** or plug-in **MIDI Settings** with the keyboard focus on **Tuning mode**. The button has no tuning control of its own, so each setting keeps one owner and the app menu path stays the same. A change in the settings shows on the button at once. When **Done** or Escape closes the settings, the focus goes back to the button.

While hosted ROLI Studio Player plays, the desktop disables **Tuning mode**, and a disabled control cannot take the keyboard focus. The button then gives the focus to the settings card itself. A screen reader reads the card title and the reason **Tuning modes require the Solstice engine. Select Solstice Engine in the app menu.** The focus ring shows on the reason next to the selector. Tab moves to the first enabled control, and Escape returns the focus to the button. The app menu opens the settings with its current focus in every state.

On both views, Tab moves from the view switch to **Tuning**. The Seaboard view still gives the focus to the playing surface when it opens.

### Play a profile

The profile selector currently offers Rast (Upper Rast) and Bayati (Nahawand). The [profile expansion](https://github.com/sabbour/solstice/issues/705) adds four choices in the same selector. Bayati (Rast) and Hijaz (Rast) select the Rast upper fragment in their source charts. Suznak and Nairuz use different upper fragments over a Rast root.

The table gives the keys for each profile relative to its tonic. Each entry is `semitones from tonic / added cents`. A half-flat lowers the corresponding key by 50 cents on this grid. A written flat or sharp uses its existing key without an offset.

| Profile | Chosen structure | Keys and offsets within one octave |
| --- | --- | --- |
| **Rast (Upper Rast)** | [Rast](https://www.maqamworld.com/en/maqam/rast.php) with Jins Rast at degree 1 and [Jins Upper Rast](https://www.maqamworld.com/en/jins/upper_rast.php) from degree 5. | `0/0, 2/0, 4/−50, 5/0, 7/0, 9/0, 11/−50` |
| **Bayati (Nahawand)** | [Bayati](https://www.maqamworld.com/en/maqam/bayati.php) with Jins Bayati at degree 1 and [Jins Nahawand](https://www.maqamworld.com/en/jins/nahawand.php) from degree 4. | `0/0, 2/−50, 3/0, 5/0, 7/0, 8/0, 10/0` |
| **Hijaz (Rast)** | [Hijaz](https://www.maqamworld.com/en/maqam/hijaz.php) with Jins Hijaz at degree 1 and Jins Rast from degree 4. | `0/0, 1/0, 4/0, 5/0, 7/0, 9/−50, 10/0` |
| **Suznak** | [Suznak](https://www.maqamworld.com/en/maqam/suznak.php) with Jins Rast at degree 1 and Jins Hijaz from degree 5. | `0/0, 2/0, 4/−50, 5/0, 7/0, 8/0, 11/0` |
| **Bayati (Rast)** | [Bayati](https://www.maqamworld.com/en/maqam/bayati.php) with Jins Bayati at degree 1 and Jins Rast from degree 4. | `0/0, 2/−50, 3/0, 5/0, 7/0, 9/−50, 10/0` |
| **Nairuz** | [Nairuz](https://www.maqamworld.com/en/maqam/nairuz.php) with Jins Rast at degree 1 and Jins Bayati from degree 5. | `0/0, 2/0, 4/−50, 5/0, 7/0, 9/−50, 10/0` |

The tonic always sounds at its usual pitch. The table repeats every 12 keys in both directions. A key outside the profile plays at its usual pitch. For example, C Suznak lowers E by 50 cents. B Suznak lowers D♯ by 50 cents in the next octave and leaves E at its usual pitch.

An all-zero pattern gives the same pitches as Standard because every key still plays. For that reason, the expansion does not add [Kurd](https://www.maqamworld.com/en/maqam/kurd.php), [Nahawand](https://www.maqamworld.com/en/maqam/nahawand.php), or [Ajam](https://www.maqamworld.com/en/maqam/ajam.php) from their written semitone scales. [Saba](https://www.maqamworld.com/en/maqam/saba.php) needs a rule for its lowered eighth degree. [Sikah](https://www.maqamworld.com/en/maqam/sikah.php) needs a rule for its half-flat tonic. The expansion keeps the 12 unaltered tonics and defines neither profile.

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
7. Select each new profile in both native players. Compare all 12 pitch classes with the table at C and B across two octaves. Check the labels on the altered keys. Check that the tonic and unlisted keys keep their usual pitches.
8. Hold E in C Suznak. Select B as the tonic. Check that the held E keeps its offset through release. Check that a new E has no offset. Check that a new D♯ plays 50 cents lower.
9. Save each new profile and its tonic in desktop settings and in a DAW project. Restart the desktop app. Reopen the project. Check that each profile and tonic return. Check that existing Rast and Bayati settings and the default selection stay the same.
10. In both native players, open the Seaboard view and the PERFORM view. Use only the keyboard. Press Tab from the view switch to **Tuning** and press Enter. Check that the settings open with the focus on **Tuning mode**. Select **Maqam** and check that the button shows `Maqam`. Press Escape and check that the focus is on the button. Check that the app menu opens the same settings as before.
11. In the desktop app, select hosted Studio Player. Press Tab to **Tuning** and press Enter. Check that the settings card has the focus and that a screen reader reads **Tuning modes require the Solstice engine**. Check the focus ring on the reason. Press Tab and check that the focus moves to the first enabled control. Press Escape and check that the focus is on the button. Open the settings from the app menu and check that the focus is the same as before.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Maqam tuning | [#488](https://github.com/sabbour/solstice/issues/488) | [Maqam tuning design](../design/maqam-tuning.md) | Shared native tuning, existing-key feedback, and per-instance settings. |
| Profile expansion | [#705](https://github.com/sabbour/solstice/issues/705) | [Existing profile rules](../design/maqam-tuning.md#resolve-tuning-once-at-strike) | Four fixed profiles in the existing selector. |
| Tuning button | [#704](https://github.com/sabbour/solstice/issues/704) | [Tuning button design](../design/phase-704-tuning-button.md) | A keyboard path from the SEABOARD tab to the existing tuning settings. |

## Related documents

- [Quarter-tone mode](QUARTER_TONE.md): The extra targets, CC 119, and reset behavior.
- [MPE piano](MPE_PIANO.md): Piano and Seaboard gestures.
- [Performance layers](PERFORMANCE.md): Chord generation and arpeggio timing.
- [Solstice VST3](SOLSTICE_VST3.md#save-and-restore-a-project): Per-instance project state and preset bytes.
