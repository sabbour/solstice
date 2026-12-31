# Manage Soundpacks

A Soundpack groups presets under one name and cover. Build one from a sound that you saved in [My presets](/guide/find-and-save-presets). **Save Pack** keeps the draft in Solstice. **Install Selected** copies the pack into the ROLI Soundpacks folder.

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

1. Select **INSTALL** in the top bar.
2. Select **New pack**.
3. Enter a pack name and Pack ID.
4. Add a preset from **My presets** or select **Add From File**.
5. Set **MPE** or **Standard** for the preset.
6. Select **Save Pack**.

The pack list shows the saved draft. The package preview shows the folders and files that Solstice will install. To use your own cover, select **Select Image**. Select **Crop** to frame it.

<figure class="sol-frame">
  <img src="/images/cover-crop.png" alt="The cover crop dialog with the crop frame, the zoom slider, and the previews">
</figure>

## Import and duplicate

`Import` reads an installed Soundpack folder into the draft library. `Duplicate` makes a copy with a new Pack ID and new preset UUIDs.

## Install packs

1. Check the packs to install.
2. Select `Install Selected`. Solstice validates unique UUIDs and pack names across the selected packs.
3. Read the destination and confirm the install. Each replacement of an installed pack needs its own approval.

Solstice installs each pack to `%PUBLIC%\Documents\ROLI\Soundpacks`. It keeps a backup of each replaced pack in `ROLI\.solstice-soundpacks`. If Solstice stops during an install, the next start restores or completes each interrupted pack. Restart ROLI Studio Player to see the new packs.

If the pack is missing, check its install status and open the ROLI folder to see the installed copy. If a preset in the pack is silent, try it in Solstice first. If a source reports `Asset unavailable`, install the content that the preset uses.

## Open the ROLI folder

In `INSTALL`, **ROLI FOLDER** shows the ROLI folder in Public Documents, usually `C:\Users\Public\Documents\ROLI`. Equator2 and ROLI Studio Player read their content from this folder. Select **Open ROLI folder** to open it in File Explorer. If the folder does not exist, Solstice makes the empty folder first.
