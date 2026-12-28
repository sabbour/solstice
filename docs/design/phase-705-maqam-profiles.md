# Phase 705 design: More Maqam tuning profiles

Issue: [#705](https://github.com/sabbour/solstice/issues/705). Spec: [Maqam tuning](../specs/MAQAM_TUNING.md). Architecture: [Native performance](../ARCHITECTURE.md#native-performance). Visual contract: [Maqam tuning mocks](../../.impeccable/mocks/README.md#maqam-tuning).

## What this phase delivers

Players can select Hijaz (Rast), Suznak, Bayati (Rast), or Nairuz from the existing Maqam profile selector in desktop and VST3. Saved Rast and Bayati selections keep their pitches and tonics. The same keys, labels, and gestures work with each new profile.

## Starting point

`PerformanceConfig.h` defines two profile IDs. `makeTuningSettings` in `MidiTransformer.cpp` turns a profile and tonic into a 12-entry table. Both native players use this table, and the playing surfaces use it for the labels. The [original Maqam design](maqam-tuning.md#resolve-tuning-once-at-strike) explains how each strike captures its tuning.

`HostService` stores the profile ID as a desktop setting. `PluginState` stores it as one byte in the DAW project. `TuningView.h` treats the selector index as the profile ID. These three input paths and synth validation currently stop at the second profile.

## Extend the profile table

Keep the profile IDs and selector order aligned. This lets the current actions and saved records use the same number without a conversion table:

| ID | Profile |
| --- | --- |
| `0` | Rast (Upper Rast) |
| `1` | Bayati (Nahawand) |
| `2` | Hijaz (Rast) |
| `3` | Suznak |
| `4` | Bayati (Rast) |
| `5` | Nairuz |

Use one fixed table of tonic-relative offsets in `MidiTransformer.cpp`. Copy the values from the [profile rows](../specs/MAQAM_TUNING.md#play-a-profile). Leave zeroes for keys without an offset. In `makeTuningSettings`, write each offset at `(tonic + pitchClass) % 12`. Standard and Quarter-tone keys keep their current paths.

Keep the existing selector layout. The focused [open-selector mock](../../.impeccable/mocks/README.md#maqam-tuning) shows all six names in saved ID order. The gallery snapshot supplies the matching desktop evidence.

Expose one profile ID range check in `PerformanceConfig.h` for the table builder, settings validation, and all three input paths. Check the ID before any table lookup. Keep the existing tuning handoff and strike snapshots. A profile change then changes new strikes without retuning notes or generated events that already have a snapshot.

## Keep saved settings compatible

Keep `midi.maqamProfile` and the existing VST3 state version and record size. The four new IDs fit in the current field. The reader accepts IDs `0` to `5` and still checks the mode and tonic separately. A profile also remains valid while Standard or Quarter-tone keys is active, so switching modes keeps the choice.

Keep the default Rast profile and C tonic. Keep the version 4 Quarter-tone migration and the version 5 and 6 tuning reads. If a desktop setting contains an invalid profile, use the current default settings. If a DAW record contains an invalid profile, reject the record and keep the accepted state. Older releases do not recognize IDs `2` to `5`.

## Use the existing selector and labels

Append the four names in `maqamProfileNames` in `AudioMidiSettings.cpp`. Both settings panels already use that list. Keep the same selector, focus order, and label layout. The closed-selector and C Rast mocks still show the same state. The open selector gains four items.

Update the profile help in `src/ui/schema/help-descriptions.json` and the Maqam text in the site home page and playing guide. Describe the fixed profiles without maintaining another offset table. Add a Changeset with the implementation.

## Build order

The table, readers, and selector form one slice. Deliver them together so every visible choice saves and restores in both products.

### Slice A: Add the four profiles

Branch `synth/705-maqam-profiles`. Extend the shared tuning table, profile validation, selector, and help. Run the existing cases that cover the changed paths:

- In `tests/synth/PerformanceTests.cpp`, compare all 12 table entries for the four new profiles at C and B. Use the spec values as the expected results.
- Extend the desktop `LiveAudioEngineTests` and VST3 `ProcessorTests` strike cases with Suznak. Hold E in C Suznak. Change the tonic to B. Strike E and D♯ across two octaves. Measure the held and new offsets with the existing sine fixture. Separately change the profile at a fixed tonic. Compare one held strike with one new strike.
- Extend the desktop settings and `PluginStateTests` cases to round-trip all four new IDs at a nondefault tonic. Read old Rast and Bayati records and the version 4 Quarter-tone record. Use ID `6` to test desktop fallback and VST3 rejection. In the VST3 restore case, check that rejection leaves the accepted state intact. Compare the preset bytes before and after each valid round trip.
- In the desktop settings and `PluginEditorTests` cases, select the new names with the keyboard. Compare each selection with the expected profile ID. At B Suznak, check the D♯ label on the existing targets and its accessible name. Keep the current mode switch and reset cases.

## Not in this phase

[#704](https://github.com/sabbour/solstice/issues/704) owns access to the settings from the playing surfaces. This phase adds choices to the existing settings. It uses the same fixed grid and chromatic tonics as the original profiles.
