# Preset library

The preset library lets you find and play Equator2 presets without leaving Solstice. It shows the Equator2 factory presets and your own presets in one list. When you select a preset, Solstice loads it into the hosted plugin, so you hear it at once. You can edit and save your own presets and the factory presets in preset format 2.0.11. **Save** replaces the open file, and **Save As** makes a copy only when you ask for one.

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

The preset name in the top bar opens the [preset browser](EDITOR_UI.md#preset-browser). The browser lists the presets of both sources in one list. In the `LOCATION` filter, `Factory` selects the Equator2 Factory Library and `User` selects My presets. The `Soundpacks` location and the `Equator` engine match no preset, because those sources are outside the library. The pack tiles show the factory collections, which are the first folders under the Factory Library. They also show each installed Soundpack in `Public Documents\ROLI\Soundpacks` that has Equator or Equator2 presets. All tiles are in one list in name order.

A Soundpack tile shows the cover art of the pack. Solstice reads the pack name and the `mainPath` image from the `<CoverArt>` element of the manifest, and the first square `<Crop>` element sets the part of the image. If there is no square crop, the tile shows the center square of the image. If the main image does not open, Solstice uses the `thumbnailPath` image. Solstice reads JPEG and PNG files of any file name and letter case. A relative path starts at the pack folder. Solstice does not read an image outside the pack folder, so a path with `..` or an absolute path to another folder gives no art. A pack with a missing, outside, or unreadable image shows the empty art well, and the other tiles stay as they are.

A click on a tile filters the list by that pack, and a second click removes the filter. A factory collection tile shows the presets in that folder of the Factory Library. A Soundpack tile cannot show the files in the pack, because Soundpacks are outside the library. It shows each library preset whose UUID is the UUID of a preset in the pack manifest, from the Factory Library or from My presets. The UUID is the identity of a preset. Solstice does not match a preset by its name or by its folder name, because two presets with the same name can be different sounds. A pack also often has an MPE preset and a Standard preset with the same name. A copy with a new UUID, for example a copy that a pack draft made, does not show under the tile. Search for its name to find it. If a factory collection and an installed Soundpack have the same name, they share one tile, and the tile shows the presets of both. If no library preset has a UUID from the pack, the list shows that the pack has no presets in the library and that Soundpack files stay outside the library. Solstice reads the Soundpacks folder in the same background job as the library, and **Refresh** reads it again.

The type comes from the last root tag of the preset: `5D` is `MPE` and `2D` is `Standard`. Studio Player marks the type from this tag and ignores the folder, as the [Soundpack format](SOUNDPACK_FORMAT.md#preset-type) records. Solstice also ignores the folder and the preset name, so a preset named `init MPE` with the `2D` tag shows as `Standard`. The type sets the type icon of the row in the browser list. A preset with neither tag shows no type and no type icon. In the Factory Library, the tag and the folder agree for each preset.

The search field filters the list by preset name. Inside one filter group, a preset matches any selected chip. Across groups, a preset must match each group that has a selection. The tag chips match the root tags of the preset. The list sorts by name, and the sort control switches to the last modified date. If the current preset is in one of the two folders, its row is highlighted and visible when you open the browser.

Solstice reads the two folders in a background job when the editor opens. The list fills when the job ends, and the editor stays usable during the scan. **Refresh** reads both folders again, for example after you save a preset in Equator2. Solstice also reads them again after it saves a preset into My presets. If Solstice cannot read a file, the row shows the file name and the error, and you cannot select it. If a folder is missing, the footer of the list tells you, and the other source still shows its presets.

The folder icon at the top of the browser is **Open My presets folder**. You can click it or press Enter or Space when it has focus. It opens the My presets folder that Solstice uses, which is the folder from ROLI Setup or `ROLI\Equator2\Presets` in the Documents folder that Windows reports, also when Windows moves Documents to OneDrive. On a new computer, or after you delete the folder, the folder does not exist yet. The footer then says so, and a click on the icon makes that one folder and its missing parents, opens it in File Explorer, and reads the library again. Solstice makes no subfolder and copies, moves, or changes no preset, so the open preset and its unsaved edits stay as they are. If Solstice cannot make the folder, or File Explorer does not open it, a message shows the folder path and the Windows error. The help for the icon tells you the next steps: copy `.equatorpreset` files into the folder and click **Refresh**, or use **Open** to play one file where it is. A full Soundpack keeps its manifest and its assets, so you install it as a pack and not as loose presets.

### Play a preset

When you select a row, Solstice loads that preset into the audio engine and shows its values in the editor. Each control, source, and graph shows the loaded preset. No value or preview from the previous preset or from the layout sample stays. The five `MACROS` knobs in `PRESET INFO` play the loaded preset, so they show the macro names that it stores, as SYNTH and PERFORM do. A macro without a stored name shows its default label, such as `Macro 1` or `Macro X`. The top bar shows a loading state with the preset name. Solstice releases held notes and disables both audition pianos. MIDI input accepts no new note until the new engine is ready. The top bar then shows the ready state, and you can play the preset from a MIDI input or the [Keytracking piano](MPE_PIANO.md).

You can also audition presets from the keyboard while you play. With focus in the list, Up and Down load the previous or next preset in the filtered list, as in Equator2. The highlight always marks the loaded preset. Enter does nothing, and Escape closes the browser and keeps the loaded preset. The [preset browser](EDITOR_UI.md#preset-browser) rules give the full key behavior.

Solstice reads the file again when you select its row, so it plays the file as it is on disk now. If the file is gone or Solstice cannot read it, the current preset stays, Solstice shows the error, and it reads the folders again.

If the current preset has unsaved changes, Solstice asks before it loads another preset. You can save, discard the changes, or cancel. If you cancel, or if the save fails, the current preset and its changes stay.

### Edit and save

What you can do with a preset depends on where it is and on its version:

| Preset | Controls | **Save** | **Save As** |
| --- | --- | --- | --- |
| Preset format 2.0.11 in My presets or in another folder that you open | Editable | Writes the same file | Writes a copy in My presets |
| Preset format 2.0.11 in the Equator2 Factory Library | Editable | Writes the same factory file | Writes a copy in My presets and opens the copy |
| A supported preset in format 2.0.6 through 2.0.10, in any folder | Editable | After an edit, writes the same file in format 2.0.11 | Writes a `2.0.11` copy in My presets and opens the copy |
| Other playable formats and unsupported older presets | Read-only | Not available | Not available |

You can edit a preset format 2.0.11 factory preset in place. **Save** writes your changes into the open factory file and keeps its UUID, so its favorites and playlist entries stay correct. The banner above the editor tells you that **Save** replaces the factory file. To keep the original, use **Save As**. Solstice writes a copy in My presets and opens that copy. **Save As** never writes a new file into the Factory Library folder.

Most factory presets and Soundpack presets use an older format. Solstice opens a [supported older preset](PRESET_FORMAT.md#native-import-compatibility) as an editable `2.0.11` copy in memory. The banner shows the source format and tells you that **Save** writes edits in format 2.0.11. Without an edit, **Save** keeps the original bytes. The library row shows the format on disk. The same save rules apply outside the library.

**Save As** asks for a preset name and for the type, `MPE` or `Standard`. The [SAVE AS](EDITOR_UI.md#save-as) panel also sets the tags and the description. The type of the source preset is the default. If the source has no type, `MPE` is the default. **New** starts from `init MPE`, so its first save also uses `MPE`. Solstice writes the file into the matching subfolder of My presets. It also writes the type as the last root tag, so the copy plays as the type that you chose. The name must be a valid Windows file name, and the panel tells you why a name is not valid.

For a `2.0.11` source, Solstice asks before it replaces a file with the same name in the target folder. If you cancel, the existing file stays as it is. If the target is the open file, **Update** saves that file and keeps its UUID. The UUID rules for **New**, **Save**, and **Save As** stay as [Preset editing](PRESET_EDITING.md#save-or-make-a-copy) defines them.

**Save** of an older preset keeps its UUID, so its favorites and playlist entries stay correct. **Save As** gives the copy a new UUID. Favorites and playlists still refer to the original.

If another app changed the open file after Solstice read it, **Save** does not write. Solstice keeps your edits and tells you to use **Save As**. There, **Update** asks first and then replaces the file, or a new name keeps both versions. If the file is gone, **Save** writes it again.

### Favorites and playlists

Favorites and playlists help you find the presets that you use most. Both refer to a preset by its UUID, so they stay correct when you rename or move a preset file. A copy from **Save As** has a new UUID, so it starts outside your favorites and playlists.

Equator2 2.5.1 and Studio Player keep no favorites file on the development machine. Their settings files hold the window, audio, and plugin state, and the ROLI folders under Documents and Public Documents hold no favorites list. Thus Solstice keeps its own favorites in `%LOCALAPPDATA%\Solstice\favorites.json`. Equator2 does not show these favorites.

The heart on a preset row adds the preset to your favorites or removes it, and it does not load the preset. The heart in the list tools shows only your favorites. An unreadable row has no heart. If Solstice cannot read the favorites file, the hearts are unavailable, and Solstice tells you which file it cannot read. Solstice does not replace that file.

Equator2 keeps playlists in `.rolicollection` files, and Solstice reads and writes the same files. Equator2 thus shows the playlists that you make in Solstice, and Solstice shows the playlists that you make in Equator2:

| Source | Folder | Who writes it |
| --- | --- | --- |
| Factory playlists | `Playlists` in the Factory Library | The ROLI installer |
| Your playlists | `ROLI\Equator2\Playlists` in your Documents folder | You, Equator2, and Solstice |

The development machine has 28 factory playlists with 1,082 entries and one playlist of your own. A playlist file holds the playlist name and UUID and, in order, the UUID and name of each preset. Solstice finds each entry in the library by its UUID and shows the name of the library preset. If no preset in the library has that UUID, the entry shows its stored name as missing, and you cannot load it.

`PLAYLISTS` lists the playlists with the number of presets in each. Click a playlist to open it and see its presets in order. One click on a preset loads it, as in the preset list. While a playlist is open, `<` and `>` in the top bar step through that playlist. Up and Down in the list do the same. Both skip missing entries. **New Playlist** makes an empty playlist and opens it in `EDIT PLAYLIST`.

In `EDIT PLAYLIST`, you can rename the playlist and remove an entry. You can drag a preset from the preset list into the playlist, and drag an entry to another position. **Delete** moves the playlist file to the Recycle Bin, so you can get it back. **Done** returns to `PLAYLISTS`. Each change writes the file at once. If another app changed the file after Solstice read it, Solstice does not write the change. It reads the file again, shows the new playlist, and tells you. A factory playlist is read-only, so `EDIT PLAYLIST` and **Delete** are not available for it. Solstice also keeps a playlist read-only if its file holds data that Solstice does not know, so that a write cannot lose that data.

The file name of a playlist is its name with the `.rolicollection` extension. A new playlist gets the name `New Playlist`, or `New Playlist 2` and so on if that file exists. The rename keeps the old name if another playlist has the new name, and Solstice tells you why. The name must be a valid Windows file name.

## Rules

**Save** can replace the open, editable factory preset after an edit. Solstice never adds, renames, moves, or deletes another file in that folder. A ROLI reinstall can replace the edited factory file.

The library scan only reads files. It never changes, moves, or deletes a preset.

Solstice never replaces unsaved changes without a question. Selecting another preset, **New**, and **Open** all ask first when the current preset has unsaved changes. If you cancel, or if the save fails, Solstice keeps the current preset and does not continue.

**Save** never writes over a change that another app made to the open file.

## Acceptance

The library must meet these results with the Factory Library and a My presets folder that holds preset format 2.0.11 presets:

1. The library lists every `.equatorpreset` file under both folders. With the `Factory` location chip, the count equals the file count of the Factory Library. With the `User` chip, it equals the file count of My presets.
2. For each distinct `EQUATOR_PRESET` version in the Factory Library, select one preset of that version. The plugin readback holds its uuid, and a fixed-MIDI render is not silent.
3. Select a preset format 2.0.11 factory preset, change a control, and use **Save**. The factory file holds the change and keeps its UUID, and the Factory Library folder holds no new file. Then change a control and use **Save As**. The copy is in My presets with a new UUID, and the factory file has the same SHA-256 as before **Save As**. Select a factory preset in format 2.0.9. Its controls are editable, and its file keeps its SHA-256 until you use **Save**.
4. Select a format 2.0.11 preset in My presets and use **Save As**. The copy opens with editable controls and a new UUID.
5. Select a playable preset without a supported upgrade. The library shows its format and read-only controls. **Save** and **Save As** are not available.
6. Open a supported preset in format 2.0.9 from another folder. Without an edit, **Save** keeps its SHA-256. **Save As** opens a `2.0.11` copy with a new UUID and leaves the source unchanged. Reopen the source. Edit a control. **Save** writes format 2.0.11 and keeps the original UUID.
7. Use **New**, then **Save As**. The file appears in the `MPE` subfolder of My presets, and the library lists it. Equator2 lists it too.
8. Use **Save As** with the name of an existing preset and cancel the replacement. The existing file has the same SHA-256.
9. Change a control. Then select another preset, use **New**, and use **Open**, and choose **Cancel** each time. The first preset and its change stay after each action.
10. Change a control, select another preset, and choose to save. Make the save fail, for example with a read-only file. Solstice keeps the first preset and its change.
11. Choose another preset folder in onboarding. With the `User` location chip, the library lists the presets in that folder.
12. Open the browser and press Down three times. The plugin readback holds the uuid of each loaded preset in turn. Press Escape. The browser closes, and the readback still holds the uuid of the third preset.
13. Use **Save As** with the `Standard` type on an `MPE` preset. The copy is in the `Standard` subfolder of My presets, and its last root tag is `2D`.
14. Open a preset from My presets and change a control. Change the file in another app, then use **Save**. The file keeps the change from the other app, and the edit stays open in Solstice.
15. Add a factory preset and a preset from My presets to your favorites. Rename the file of the second preset and use **Refresh**. With the favorites filter on, the list shows both presets. Restart Solstice, and the list still shows both.
16. Make a playlist in Solstice, add three presets, move the last one to the top, and remove one. Equator2 shows the playlist with the two presets in the same order. A playlist that you make in Equator2 shows in Solstice with its presets in order.
17. Open a factory playlist. `EDIT PLAYLIST` and **Delete** are not available, and the SHA-256 of each file in the Factory Library stays the same.
18. Delete a playlist. Its file is in the Recycle Bin.
19. Open a factory preset in format 2.0.9 and use **Save As**. The copy appears in My presets. The factory file keeps its SHA-256 and its favorite and playlist references.
20. Open a preset in format 2.0.9, change the file in another app, then use **Save**. The file keeps the change from the other app, and the preset stays open in Solstice.
21. Select a preset that names Macro 1 and then a preset without names. The first `MACROS` knob shows the stored name and then `Macro 1`. Each knob plays the same macro, and both files keep their bytes.

## Delivery

The library needs the hosted plugin from Phase 3 and the preset editing and **Save** path from Phase 4.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Phase 7 | [#57](https://github.com/sabbour/solstice/issues/57) | [Preset library](../design/phase-7-preset-library.md) | The library list, the folder scan, play-only presets, saves into My presets, favorites, and playlists |

## Related documents

- [Preset editing](PRESET_EDITING.md): the version rule, **Save**, **Save As**, and UUIDs.
- [Editor interface](EDITOR_UI.md#preset-browser): the browser layout, its keys, and the **SAVE AS** panel.
- [VST3 auditioning](VST3_HOST.md): how the plugin loads a preset and reports the status.
- [Onboarding](ONBOARDING.md): how Solstice finds the My presets folder.
- [Preset library mock](../../.impeccable/mocks/README.md#preset-library): the library panel, the read-only editor, the unsaved-changes prompt, and **Save As**.
