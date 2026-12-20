# Get started

Solstice runs on Windows 10 or 11 x64. It plays and edits presets with its own engine, so you do not need ROLI software. On the first launch, Solstice opens `SYNTH` with the built-in `init MPE` preset. Play a note to hear it. ROLI Studio Player 1.4.1 is optional. If you use it, prepare it later from **ROLI Setup**.

## Install Solstice

1. Download the [signed Windows x64 Dev installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe).
2. Compare the SHA-256 hash of the installer with the [checksum file](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe.sha256).
3. Run the installer and open **Solstice** from the Start menu.

For a portable copy, download the [Windows x64 ZIP](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64.zip). Compare its hash with the [ZIP checksum](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64.zip.sha256). Extract the ZIP to a folder that you own and start `Solstice.exe`.

## Configure ROLI Studio Player

<figure class="sol-frame">
  <img src="/images/onboarding.png" alt="The setup page with the two ROLI Studio Player files and the preset and Soundpack folders">
  <span class="sol-pin sol-badge" style="--x: 11%; --y: 31%;">1</span>
  <span class="sol-pin sol-badge" style="--x: 11%; --y: 61%;">2</span>
  <span class="sol-pin sol-badge" style="--x: 52%; --y: 31%;">3</span>
  <span class="sol-pin sol-badge" style="--x: 75%; --y: 72%;">4</span>
</figure>

<ol class="sol-legend">
  <li><span class="sol-badge">1</span><div><strong>EXE and VST3 status:</strong> shows whether <code>ROLI Studio Player.exe</code> and <code>ROLI Studio Player.vst3</code> are <code>missing</code>, <code>original</code>, <code>patched</code> (configured to load presets and soundpacks from Solstice), <code>unsupported</code>, <code>busy</code>, or <code>unreadable</code>.</div></li>
  <li><span class="sol-badge">2</span><div><strong>Check Again / setup button:</strong> runs a fresh file scan or starts the administrator setup helper.</div></li>
  <li><span class="sol-badge">3</span><div><strong>Preset and Soundpack folders:</strong> sets the preset folder and the Soundpack install folder.</div></li>
  <li><span class="sol-badge">4</span><div><strong>Continue to Synth Editor:</strong> opens the editor after both files are configured to load presets and soundpacks from Solstice and both folders are ready.</div></li>
</ol>

1. Close ROLI Studio Player and each DAW that has the VST3 loaded.
2. Select **Patch (administrator needed)**.
3. Approve the Windows Administrator prompt.

The setup helper checks the SHA-256 hash of both files before it writes a byte. It keeps a `.before-equator2-presets.bak` backup of each original file. If one file fails, the helper restores both files.

## Confirm the folders

Solstice reads presets from `ROLI\Equator2\Presets` in your Documents folder. Select **Change** to use a different preset folder. Solstice installs Soundpacks to `%PUBLIC%\Documents\ROLI\Soundpacks`. If a folder is missing, select **Create Folders** to create it.

## Open the editor

Solstice opens `SYNTH` with the native engine without ROLI Studio Player. Open **ROLI Setup** from `INSTALL` or the app menu to inspect, prepare, and patch Studio Player 1.4.1. Select **Return to Editor** to keep the open preset and return to the previous page.
