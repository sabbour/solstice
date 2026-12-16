# Troubleshoot

## No sound

Open `Audio and MIDI Settings…` from the menu and play the test tone. If the test tone is silent, select a working audio driver and output device.

If the test tone plays but the piano is silent, check the engine status in the top bar. Wait for `Solstice Ready`, check `MASTER` level, and click the MIDI reset button if notes are stuck.

## Solstice Error

`Solstice Error` tells you that the engine cannot play the selected preset. Point at the status or press F1 to read the reason. A missing wavetable or sample shows `Asset unavailable`. An effect that the engine does not play yet, such as Phaser, Model Distortion, Flanger, or Noise Gate, also stops the preset. The previous sound continues. Select `Select VST3` to play the preset through ROLI Studio Player.

## VST3 does not load

This section applies after you select `Select VST3`. Open the setup page from the menu and check `ROLI Studio Player.vst3`. Both `ROLI Studio Player.exe` and `ROLI Studio Player.vst3` must be configured to load presets and soundpacks from Solstice (`patched`).

If the top bar shows `VST3 Error` after setup, inspect the log files in `%LOCALAPPDATA%\Solstice\logs\`.

## Preset does not appear

Restart ROLI Studio Player after you save a preset or install a Soundpack.

In Solstice, open the setup page and verify that the preset folder matches your `ROLI\Equator2\Presets` path. Make sure no filter or search text is hiding the preset in the browser.

<figure class="sol-frame">
  <img src="/images/help-f1.png" alt="A control tooltip and the Info panel with the help of a control">
</figure>

If a control does not accept edits, point at the control or press F1 to read its help. A preset in a format before 2.0.6 plays with read-only controls.

## Setup cannot run

Close ROLI Studio Player and every DAW that has the VST3 loaded, then select **Check Again**. The setup page names the application that holds the file open.

- If the setup page shows `unsupported`, install ROLI Studio Player 1.4.1 and start Solstice again.
- If the setup page shows `unreadable`, grant your Windows account read access to the ROLI Studio Player folder.
- If the administrator prompt is cancelled, select **Patch (administrator needed)** again and approve the prompt.

## Soundpack install failed

Read the validation status on the `INSTALL` page and fix any duplicate pack name or duplicate preset UUID.

If the install fails during file copy, check disk space and permissions on `%PUBLIC%\Documents\ROLI\Soundpacks`. Inspect `%LOCALAPPDATA%\Solstice\logs\` for the exact file error.

## Recovery required

Restart Solstice to run automatic recovery. Solstice restores or completes interrupted Soundpack installs from `ROLI\.solstice-soundpacks` and rolls back failed setup changes from `.before-equator2-presets.bak`.

If recovery reports an error, do not delete the backup folders. Open an issue on [GitHub](https://github.com/sabbour/solstice/issues) with the Solstice version, your steps, and the log files from `%LOCALAPPDATA%\Solstice\logs\`.
