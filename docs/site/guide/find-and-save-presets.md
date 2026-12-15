# Find and save presets

Select the preset name in the top bar to open the preset browser. The browser has filters, the preset list, playlists, preset details, and an audition piano.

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
- Press Up or Down to load the previous or next preset in the list or in the open playlist.
- Press Escape to close the browser and keep the loaded preset.

## Keep favorites and playlists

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
| Factory preset | 2.0.11 | Read-only | Banner shows `Save As` to write an editable copy in My presets. |
| Older preset | 2.0.6 to 2.0.10 | Editable | Opens as format 2.0.11. A setting that the older format does not store has no value until you set it. `SAVE` writes the file in format 2.0.11. `SAVE AS` writes a 2.0.11 copy and keeps the original. |
| Other formats | Before 2.0.6 | Play-only | Plays with read-only controls. |
