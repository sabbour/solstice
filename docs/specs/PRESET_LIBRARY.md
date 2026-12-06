# Preset library

The preset library lets you find and play Equator2 presets without leaving Solstice. It shows the Equator2 factory presets and your own presets in one list. When you select a preset, Solstice loads it into the hosted plugin, so you hear it at once. You can edit and save your own presets. The factory presets stay as ROLI installed them.

## Background

Equator2 keeps its presets in two folders, and the library reads both:

| Source | Folder | Who writes it |
| --- | --- | --- |
| Equator2 Factory Library | `%PUBLIC%\Documents\ROLI\Equator2\Factory Library\Presets` | The ROLI installer |
| My presets | `ROLI\Equator2\Presets` in your Documents folder | You, Equator2, and Solstice |

Solstice uses the My presets folder as its own preset folder. **New** and **Save As** write there, so Equator2 lists a preset from Solstice next to the presets that you made in Equator2. [Onboarding](ONBOARDING.md) already finds this folder, and it handles a Documents folder that Windows redirects, for example to OneDrive. If you choose another preset folder in onboarding, the library uses that folder.

Each source sorts its presets into folders. The factory presets are in one folder for each collection, and most collections have `MPE` and `Standard` subfolders. My presets has `MPE` and `Standard` subfolders, and presets can also sit at its top level.

The presets do not all have the same format version. On the development machine, the Factory Library holds 1,835 presets with `EQUATOR_PRESET` versions from 1.9.0 to 2.0.9, and the 13 presets in My presets use preset format 2.0.11. Solstice edits only preset format 2.0.11, as [Preset editing](PRESET_EDITING.md) explains. Solstice sends each preset to the hosted plugin through the [VST3 state contract](PRESET_FORMAT.md#vst3-state-contract), and the adapter does not check the version. Thus the library sends presets that Solstice cannot edit to the plugin as well. The acceptance tests prove that the plugin plays each factory version.

Installed Soundpacks and Equator 1 presets are outside the library. Equator 1 presets need the older Equator engine, and Solstice loads every preset into the Equator2 engine of the plugin. The [Soundpack workspace](SOUNDPACKS.md) handles Soundpack content.

## Behavior

### Find a preset

The preset name in the top bar opens the library. The library shows two groups, **Equator2 Factory** and **My presets**. Inside each group, the presets follow the folder structure of their source. Each row shows the preset name, its collection or folder, and its type.

The type comes from the folder. A preset in an `MPE` folder has the type `MPE`, and a preset in a `Standard` folder has the type `Standard`. A preset in another folder shows no type.

A search field filters both groups by preset name. If the current preset is in one of the two folders, its row is selected and visible when you open the library.

Solstice reads the two folders in a background job when the editor opens. The list fills when the job ends, and the editor stays usable during the scan. **Refresh** reads both folders again, for example after you save a preset in Equator2. If Solstice cannot read a file, the row shows the file name and the error, and you cannot select it.

### Play a preset

When you select a row, Solstice loads that preset into the hosted plugin and shows its values in the editor. The status in the top bar shows `VST3 Loading` until the plugin plays the new preset. Then it shows `VST3 Ready`. You can then play the preset from your MIDI input or the [Keytracking piano](MPE_PIANO.md).

You can also audition presets from the keyboard while you play. Up and Down move the highlight, and Solstice plays each highlighted preset. Enter keeps the highlighted preset and closes the library. Escape closes the library and loads the preset that was current when you opened it. The footer of the library shows these keys.

If the current preset has unsaved changes, Solstice asks before it loads another preset. You can save, discard the changes, or cancel. If you cancel, or if the save fails, the current preset and its changes stay.

### Edit and save

What you can do with a preset depends on where it is and on its version:

| Preset | Controls | **Save** | **Save As** |
| --- | --- | --- | --- |
| Preset format 2.0.11 in My presets or in another folder that you open | Editable | Writes the same file | Writes a copy in My presets |
| Preset format 2.0.11 in the Equator2 Factory Library | Read-only | Not available | Writes a copy in My presets and opens the copy |
| A format other than 2.0.11 | Read-only | Not available | Not available |

A factory preset belongs to the ROLI installation, so its controls are read-only. To change a preset format 2.0.11 factory preset, use **Save As**. Solstice writes a copy in My presets and opens that copy, and you then edit the copy.

A preset with a format other than 2.0.11 is play-only. Its controls show the values in a read-only state, and the library row shows the format. Solstice cannot save it, because Solstice writes only the exact preset format 2.0.11 and does not convert between formats. This rule applies in each folder, also to a file that you open from another folder.

**Save As** asks for a preset name and for the type, `MPE` or `Standard`. The type of the source preset is the default. If the source has no type, `MPE` is the default. **New** starts from `init MPE`, so its first save also uses `MPE`. Solstice writes the file into the matching subfolder of My presets. If a file with the same name exists, Solstice asks before it replaces it. If you cancel, the existing file stays as it is. The UUID rules for **New**, **Save**, and **Save As** stay as [Preset editing](PRESET_EDITING.md#save-or-make-a-copy) defines them.

## Rules

Solstice never writes into the Factory Library folder. The ROLI installer owns those files.

The library scan only reads files. It never changes, moves, or deletes a preset.

Solstice never replaces unsaved changes without a question. Selecting another preset, **New**, and **Open** all ask first when the current preset has unsaved changes. If you cancel, or if the save fails, Solstice keeps the current preset and does not continue.

## Acceptance

The library must meet these results with the Factory Library and a My presets folder that holds preset format 2.0.11 presets:

1. The library lists every `.equatorpreset` file under both folders. The count in each group equals the file count of its folder.
2. For each distinct `EQUATOR_PRESET` version in the Factory Library, select one preset of that version. The plugin readback holds its uuid, and a fixed-MIDI render is not silent.
3. Select a factory preset. Its controls are read-only, and **Save** is not available. After the test, the SHA-256 of each file in the Factory Library folder stays the same.
4. Select a format 2.0.11 preset in My presets and use **Save As**. The copy opens with editable controls and a new UUID.
5. Select a preset with a format other than 2.0.11. The library row shows its format, its controls are read-only, and **Save** and **Save As** are not available.
6. Open a file with a format other than 2.0.11 from another folder. **Save** and **Save As** are not available, and the SHA-256 of the file stays the same.
7. Use **New**, then **Save As**. The file appears in the `MPE` subfolder of My presets. After **Refresh**, the library lists it. Equator2 lists it too.
8. Use **Save As** with the name of an existing preset and cancel the replacement. The existing file has the same SHA-256.
9. Change a control. Then select another preset, use **New**, and use **Open**, and choose **Cancel** each time. The first preset and its change stay after each action.
10. Change a control, select another preset, and choose to save. Make the save fail, for example with a read-only file. Solstice keeps the first preset and its change.
11. Choose another preset folder in onboarding. The **My presets** group lists the presets in that folder.
12. Open the library and press Down three times. The plugin readback holds the uuid of each highlighted preset in turn. Press Escape. The readback holds the uuid of the preset from before the library opened.

## Delivery

The library needs the hosted plugin from Phase 3 and the preset editing and **Save** path from Phase 4.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| After Phase 4 | [#57](https://github.com/sabbour/solstice/issues/57) | Not written | The library list, the folder scan, play-only presets, and saves into My presets |

## Related documents

- [Preset editing](PRESET_EDITING.md): the version rule, **Save**, **Save As**, and UUIDs.
- [VST3 auditioning](VST3_HOST.md): how the plugin loads a preset and reports the status.
- [Onboarding](ONBOARDING.md): how Solstice finds the My presets folder.
- [Preset library mock](../../.impeccable/mocks/README.md#preset-library): the library panel, the read-only editor, the unsaved-changes prompt, and **Save As**.
