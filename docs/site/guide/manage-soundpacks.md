# Manage Soundpacks

Select `INSTALL` in the top bar to open the Soundpack library. Solstice keeps each pack as a saved draft with its own copies of presets and cover art. Drafts stay after a restart.

<figure class="sol-frame">
  <img src="/images/soundpacks-install.png" alt="The INSTALL page with the pack list, pack details, cover art, preset list, package preview, and Install Selected button">
  <span class="sol-pin sol-badge" style="--x: 3%; --y: 10%;">1</span>
  <span class="sol-pin sol-badge" style="--x: 52%; --y: 10%;">2</span>
  <span class="sol-pin sol-badge" style="--x: 52%; --y: 32%;">3</span>
  <span class="sol-pin sol-badge" style="--x: 3%; --y: 55%;">4</span>
  <span class="sol-pin sol-badge" style="--x: 52%; --y: 72%;">5</span>
  <span class="sol-pin sol-badge" style="--x: 52%; --y: 90%;">6</span>
</figure>

<ol class="sol-legend">
  <li><span class="sol-badge">1</span><div><strong>Pack list:</strong> lists draft and installed packs with checkboxes for batch install.</div></li>
  <li><span class="sol-badge">2</span><div><strong>Pack details:</strong> sets the pack name, Pack ID, version, author, and description.</div></li>
  <li><span class="sol-badge">3</span><div><strong>Cover art:</strong> previews the 1024 × 1024 PNG cover and opens image selection and cropping.</div></li>
  <li><span class="sol-badge">4</span><div><strong>Preset list:</strong> selects presets from My presets or external files and marks each preset as <code>MPE</code> or <code>Standard</code>.</div></li>
  <li><span class="sol-badge">5</span><div><strong>Package preview:</strong> shows the target folder structure, manifest, cover images, and preset paths before install.</div></li>
  <li><span class="sol-badge">6</span><div><strong>Install Selected:</strong> validates and installs the checked packs to the ROLI Soundpacks folder.</div></li>
</ol>

## Build a pack

1. Create a pack. Solstice gives it one of 12 original default covers.
2. Set the Pack ID, the version, the author, and the description.
3. Select presets from My presets or with `Add From File`.
4. Set `MPE` or `Standard` for each preset.
5. Select **Select Image** to use your own cover, then select **Crop** to frame it.
6. Select `Save Pack`.

<figure class="sol-frame">
  <img src="/images/cover-crop.png" alt="The cover crop dialog with the crop frame, the zoom slider, and the previews">
</figure>

## Import and duplicate

`Import` reads an installed Soundpack folder into the draft library. `Duplicate` makes a copy with a new Pack ID and new preset UUIDs.

## Install packs

1. Check the packs to install.
2. Select `Install Selected`. Solstice validates unique UUIDs and pack names across the selected packs.
3. Confirm the install. Each replacement of an installed pack needs its own approval.

Solstice installs each pack to `%PUBLIC%\Documents\ROLI\Soundpacks`. It keeps a backup of each replaced pack in `ROLI\.solstice-soundpacks`. If Solstice stops during an install, the next start restores or completes each interrupted pack. Restart ROLI Studio Player to see the new packs.

## Restore a ROLI backup

Copy a ROLI backup into the ROLI folder in Public Documents. Equator2 and ROLI Studio Player read their content from this folder.

1. Extract the backup.
2. In `INSTALL`, find **ROLI FOLDER**. It shows the folder path, usually `C:\Users\Public\Documents\ROLI`.
3. Select **Open ROLI folder**. File Explorer opens the folder. If the folder does not exist, Solstice makes the empty folder first.
4. Copy the contents of the extracted backup into this folder. Keep the `Equator2` and `Soundpacks` folders.
5. Restart Equator2 or ROLI Studio Player.

Solstice does not copy or change the backup files. To open your personal presets, use **Open My presets folder** in the preset browser.
