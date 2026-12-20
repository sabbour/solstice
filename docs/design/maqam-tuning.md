# Phase design: Maqam tuning

Issue: [#488](https://github.com/sabbour/solstice/issues/488). Spec: [Maqam tuning](../specs/MAQAM_TUNING.md). Architecture: [Native performance](../ARCHITECTURE.md#native-performance). Visual references: [MIDI settings and playing surfaces](#keep-the-existing-keys).

## What this phase delivers

Both native players tune existing keys from a profile and tonic. The first slice proves the same C Rast tuning in desktop and VST3 before it adds controls or changes Performance. Later slices add scheduled tones, persistence, and visual feedback. The current Quarter-tone targets and hosted Studio Player path keep their roles.

## Starting point

Desktop `LiveAudio` and `SolsticeAudioProcessor` already pass the Quarter-tone setting to `PresetProcessorAdapter`. The adapter merges local and external MIDI. `PresetProcessor::captureQuarterToneOffset` selects a local target bit or an external channel's CC 119 bit before `MidiTransformer` processes the strike. `MidiTransformer` carries that bit through held keys, Strum, and arpeggio events. `SourceProcessor::updateVoicePitch` applies the bit when Pitch Keytracking is on.

`HostService` stores the desktop switch as `midi.quarterTones`. `PluginState` stores the plug-in switch in state version 4. The editor already uses typed settings actions and `EditorController` already tells the piano and Seaboard when to show the extra targets.

## Resolve tuning once at strike

Use stable mode and profile IDs and a tonic pitch class. Build the 12-entry signed cents table from the [profile rows](../specs/MAQAM_TUNING.md#play-a-profile) on the control side. Initialize other pitch classes to zero. For each row entry, write its offset at `(tonic + semitones) % 12`. Use the same table for MIDI note 0 through 127 and for the editor labels.

Publish the validated settings and table as one coherent block-boundary value through the existing desktop and plug-in setting handoffs. Neither player recompiles the preset to change tuning. The callback reads the value without a lock, allocation, or parser. A change between two mode values must invalidate CC 119 even if the audio thread first sees the final mode. Keep that revision distinct from a profile or tonic edit.

Keep the local raised-target bit at the input boundary. Internally replace the resolved Quarter-tone bit with signed cents in the event and voice. At note-on with positive velocity, resolve exactly one branch before `MidiTransformer`:

| Mode | Strike input |
| --- | --- |
| Standard | Zero cents. |
| Quarter-tone keys | `+50` or `0` cents from the local target bit or the external CC 119 selection. Never both. |
| Maqam | The table entry for `note % 12`. The target bit and CC 119 do not enter the calculation. |

Keep the MIDI event and its sample offset. Use the existing VST3 CC 119 ordering in Quarter-tone keys. Use the existing note-off and velocity-zero paths at every offset. A local target does not send MIDI CC 119. Clear the external selections at the existing reset boundaries and on mode transitions. Ignore CC 119 for tuning outside Quarter-tone keys.

Pass the captured cents through the existing voice lifetime, including a retained voice across a live preset edit. If a native handoff replays an already-held strike that it keeps alive, it also reuses that strike's captured tuning. A preset or engine change that releases notes still follows its existing reset rules. The processor does not look up a held voice in the current table again.

Apply `cents / 100` in the existing source semitone sum, separately from Glide. Reuse that pitch for the oscillator and playback rate, with the current Granular update rule. Preserve the old zero-offset path. Leave key, sample region lookup, fixed pitch, and all other gesture paths unchanged.

## Resolve each generated MIDI pitch

A held Performance key keeps a bounded value copy of its strike's tuning: a constant offset for Standard or Quarter-tone keys, or the immutable 12 cents values for Maqam. This uses no profile pointer with a lifetime beyond the input callback. Build the generated MIDI pitch with the current Performance rules. Then resolve cents at that pitch from the held key's value.

Pending Strum and active Arpeggiator events retain the resolved cents for their output note. Arpeggio Hold retains the key's value for future hits. A different key can use a newer table in the same pattern. Keep generated tone ownership on the existing note stream. Include cents in comparisons that share or deduplicate a tone on the same MIDI pitch. Compare `100 * note + cents` for pitch sorting, before Glide. Resolve each owner's cents before sharing or transferring a tone. An owner with a different offset must not sustain or release the old tone.

Keep Smart Chords Key and Scale independent of Maqam. This preserves the currently selected voicing without claiming a maqam chord system. The normal generation path already handles notes outside MIDI 0–127 before the tuning lookup.

## Keep the existing keys

The incumbent [desktop MIDI settings](../../.impeccable/mocks/README.md#audio-midi-settings) and [VST3 MIDI settings](../../.impeccable/mocks/README.md#plugin-midi-settings) show where tuning belongs. Replace the tuning toggle with the existing native selector primitive. Put **Maqam profile**, **Tonic**, and **50-cent approximation** together under the selector. Hide that group in Standard and Quarter-tone keys. In keyboard order, visit the mode, the two Maqam selectors when visible, and then the following existing controls. Return focus to the mode if its child hides. Keep the MPE controls independent.

Use the [PERFORM piano](../../.impeccable/mocks/62-perform-multi.png) and [Seaboard](../../.impeccable/mocks/seaboard-block.png) as the existing-key references. The [C Rast mock](../../.impeccable/mocks/README.md#maqam-tuning) shows `−50¢` on E and B without changing the key geometry. Use existing caption and contrast tokens in `Tokens.h`. Each label is part of the existing target, not a hit region or tab stop. Reserve its text area away from the gesture marks and Seaboard glide ribbons. A `−50¢` label is wider than a piano key, so the piano draws its labels in one caption line directly above the keys, centred on each altered key. That line is not a hit region, and the keys keep their size and move down by the line height, as they do for the `+50¢` row. On the Seaboard, each label sits at the top of its keywave field, under the gesture marks and clear of both glide ribbons. The keyboard focus ring and accessibility name belong to the key. Labels follow the visible octave and clipping. The typed view model supplies the table and availability. The component neither reads settings nor sends tuning MIDI.

At the editor scale floor, check raised and natural keys with a transposed tonic, focus, and active gestures. Update the MIDI settings and playing-surface mocks with the UI slice, including the Standard and Quarter-tone regressions. The [existing Quarter-tone mocks](../../.impeccable/mocks/README.md#quarter-tones-on-screen) remain the reference for the extra targets.

## Preserve portable state and preset bytes

Keep desktop migration in `HostService` and plug-in schema migration in `PluginState`. Map a legacy `true` to Quarter-tone keys and `false` or missing to Standard. Use the default profile and tonic for old records. Add explicit mode, profile ID, and tonic fields to the next plug-in state version. Keep the current validation and unknown-version rules. Reject out-of-range values in a known plug-in state without replacing accepted state. A malformed desktop setting falls back to Standard and the default profile and tonic.

Restore tuning with the per-instance settings, before the first strike and without an editor window. Force the transient MIDI reset on a project restore, even when the saved tuning matches the current tuning. Do not serialize tables, held snapshots, or channel selections. Keep tuning outside the preset byte buffers, undo stack, and automation parameters. Preserve the exact requested and accepted bytes, including when a preset candidate fails.

## Build order

```text
A: Shared native strike proof → B: Generated notes and restore → C: Controls and key labels
```

### Slice A: Shared native strike proof

Branch `synth/maqam-strike`. Use C Rast and a transposed Rast table to prove signed cents through desktop `LiveAudioEngine` and VST3 `SolsticeAudioProcessor`. Drive the typed setting directly in tests. Keep the public mode controls, Bayati, and new state fields out of this slice. Keep the Quarter-tone tests unchanged.

Use `solstice_tests_synth`, `solstice_tests_host`, and `solstice_tests_plugin` for the relevant cases. Use an asset-free sine preset at A440. Compare native desktop and plug-in renders with a tolerance of one cent. MIDI 64 in C Rast is about 320.244 Hz. MIDI 60 and 61 remain at about 261.626 and 277.183 Hz. Verify that a new E strike changes pitch under D Rast while a held C Rast E does not. Include local and external note paths, separate MPE bends, same-sample CC 119, and velocity-zero release.

### Slice B: Generated notes and restore

Branch `synth/maqam-performance-state`. Add the second profile, per-output-note lookup, and migrations. In `solstice_tests_performance`, cover the mixed-offset C triad, a pending Strum tone, an Arpeggiator Hold tone after a table change, and independent releases on the same base pitch. In `solstice_tests_plugin` and the desktop settings tests, cover both legacy values, separate instances, reset on restore, and exact requested and accepted preset bytes.

### Slice C: Controls and key labels

Branch `ui/maqam-tuning`. Add the native selectors and altered-key labels. Cover the [spec acceptance](../specs/MAQAM_TUNING.md#acceptance) with focused settings, input, and gallery tests. Compare the normal, Quarter-tone keys, and Maqam states on both playing surfaces. Add a Changeset with the controls that make the feature available.

## Not in this phase

The profiles use fixed 50-cent steps. Custom tuning files, editable cents, and melodic or chord generation from maqam rules are separate features. This phase adds no MaqamWorld notation or audio.
