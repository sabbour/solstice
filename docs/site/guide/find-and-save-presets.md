<script setup>
import GuideVideo from '../.vitepress/theme/GuideVideo.vue'
</script>

# Find and save presets

A preset is a saved sound. Use the preset browser to listen to sounds before you change them. Use **SAVE AS** to keep the original sound.

## Listen and save your first copy

1. Select the preset name in the top bar.
2. Clear the search box if the list is empty.
3. Select a preset in the list.
4. Wait for `Solstice Ready`.
5. Play a note on the piano in the browser.
6. Press Escape to close the browser.
7. Select **SAVE AS**.
8. Enter a new name, such as `My first sound`.
9. Read the target file path before you save.
10. Select **Save As** in the dialog.

The copy appears under **User** in the preset browser. If the dialog shows **Update**, that name already exists. Enter a different name to keep both files.

If the list has no sounds, close the browser. Select **NEW**. Select **Blank preset**, which shows `init MPE`, then select **Create**. Play a note. Then save your first copy.

## Start from a template

In the desktop app or Solstice VST3, open **NEW** > **TEMPLATES**. Select **init Standard** for standard MIDI or [Dreamy](/guide/perform#play-a-melody-inside-a-dreamy-chord) for expressive chords. Then select **Create**.

Both templates appear without a Factory Library folder. Dreamy needs the installed **Rhodes - Sustain** and **VP330 - Strings** instruments for sound. It sets C Major triads, enables all five gestures and turns off **Add Bass** and the **Arpeggiator**.

Other templates keep your performance settings. **Cancel** keeps the current preset and settings. **Create** opens a new, unsaved sound.

## Read the browser

<figure class="sol-frame">
  <img src="/images/presets-browser.png" alt="The preset browser with filters, search, the preset list, and preset details">
  <span class="sol-pin sol-badge" style="--x: 22%; --y: 24%;">1</span>
  <span class="sol-pin sol-badge" style="--x: 22%; --y: 12%;">2</span>
  <span class="sol-pin sol-badge" style="--x: 53%; --y: 9%;">3</span>
  <span class="sol-pin sol-badge" style="--x: 73%; --y: 18%;">4</span>
  <span class="sol-pin sol-badge" style="--x: 57%; --y: 5%;">5</span>
</figure>

<ol class="sol-legend">
  <li><span class="sol-badge">1</span><div><strong>Location:</strong> filters presets by <code>Soundpacks</code>, <code>Factory</code>, or <code>User</code>.</div></li>
  <li><span class="sol-badge">2</span><div><strong>Type:</strong> filters by <code>MPE</code> or <code>Standard</code> expression mode.</div></li>
  <li><span class="sol-badge">3</span><div><strong>Search:</strong> narrows the preset list by name, tag, or description.</div></li>
  <li><span class="sol-badge">4</span><div><strong>Favorites:</strong> marks presets with a heart so you can find them quickly.</div></li>
  <li><span class="sol-badge">5</span><div><strong>Playlists:</strong> switches between the preset list, saved playlists, and the playlist editor.</div></li>
</ol>

## Load a preset

- Click a preset to load it. If the open preset has edits, the unsaved dialog opens first.
- While the new sound loads, the status shows `Solstice Loading`, and the current sound continues. New notes start when the preset is ready.
- Press Up or Down to load the previous or next preset in the list or in the open playlist.
- Press Escape to close the browser and keep the loaded preset.

Each row shows a type icon. The blue icon marks an `MPE` preset, and the orange icon marks a `Standard` preset. A dot and a version number mark a preset in an older format.

## Keep favorites and playlists

[Find the playlist video and downloads in the tutorial library](/guide/tutorial-library#playlists).

<GuideVideo clip="playlists" title="Put three presets in concert order" />

Click the heart on a row to add the preset to your favorites. Solstice keeps favorites in its local data folder. Solstice reads the factory and user playlists. You can create, rename, reorder, edit, and delete user playlists.

## Save a preset

<figure class="sol-frame">
  <img src="/images/save-as.png" alt="The SAVE AS modal over the SYNTH page">
</figure>

Select `SAVE` to write the open preset. Select `SAVE AS` to set the name, the type, the tags, and the description. The modal shows the target file. If a preset with that name exists, the modal shows `Update` and a warning before it replaces the file.

## Editable, factory, and play-only presets

| Preset kind | Format | Controls | Save behavior |
| --- | --- | --- | --- |
| User preset | 2.0.11 | Editable | `SAVE` overwrites the file. `SAVE AS` writes a new copy. |
| Factory preset | 2.0.11 | Editable | The banner tells you that `SAVE` replaces the factory file. The banner `Save As` keeps the original and writes a copy in My presets. |
| Older preset | 2.0.6 to 2.0.10 | Editable | Opens as format 2.0.11. A setting that the older format does not store has no value until you set it. `SAVE` writes the file in format 2.0.11. `SAVE AS` writes a 2.0.11 copy and keeps the original. |
| Supported older preset | Before 2.0.6 | Play-only | Plays with read-only controls. |

Solstice translates supported Equator 1 presets for native playback. In the local audit, 667 of the 675 installed Equator 1 presets play. The native engine plays the Equator 1 oscillator waveforms, samplers, FM, Ring Mod, Keytracking and Expression curves. Some oscillator waveforms come from the installed Equator2 or ROLI Studio Player plug-in. [Play Equator 1 presets](https://github.com/sabbour/solstice/blob/main/docs/specs/EQUATOR1_TRANSLATION.md#what-plays) lists the presets that do not play and the reasons. A preset that needs an unsupported setting or a missing asset gives a reason in the top bar. To hear the Studio Player sound, select **Select VST3**.

## Use presets from your own archive

Solstice reads loose `.equatorpreset` files from your My presets folder. The default folder is `ROLI\Equator2\Presets` in your Documents folder. If Windows moves Documents, for example to OneDrive, Solstice uses the moved folder. If you selected a different folder in **ROLI Setup**, Solstice uses that folder.

1. Open the preset browser and click the folder icon, **Open My presets folder**. File Explorer opens the folder. If the folder does not exist yet, Solstice makes it first.
2. Copy the `.equatorpreset` files from your archive into the My presets folder. Put them at the top level or in the `MPE` and `Standard` subfolders.
3. In the preset browser, select **Refresh**. The presets show with the `User` location.

To play one file without a copy, select **Open** in the app menu and select the file. Solstice keeps the file in its location. **Save** writes back to that file.

You can also double-click a `.equatorpreset` file in File Explorer. The Solstice installer connects the file type to Solstice. Solstice starts, or comes to the front if it is already open, and loads the preset. If the open preset has edits, the unsaved dialog opens first. A factory preset opens unchanged, the same as from the preset browser. If Solstice cannot open the file, it shows the reason and keeps the open preset. If another app opens `.equatorpreset` files on your computer, right-click the file, select **Open with**, and select Solstice.

A full Soundpack keeps its manifest and its folder structure. Copy the complete pack folder, unchanged, into `ROLI\Soundpacks` in your Public Documents folder.

A preset points to its samples or wavetables. It does not contain those audio files. If a source shows `Asset unavailable`, install the matching licensed ROLI content or try a different preset. The built-in `init MPE` preset plays without these files.

Next, [follow the sound through the synth](/guide/edit-sounds).
