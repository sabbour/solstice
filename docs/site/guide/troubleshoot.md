# Troubleshoot

## No sound

Test the output first. Then test the built-in piano. Use the results to find the next step:

| What you see or hear | What to do |
| --- | --- |
| The test tone is silent | Open **Audio and MIDI Settings…**. Select a different **Output device** or driver. Check the Windows output and speaker volume. |
| The test tone plays but the built-in piano is silent | Select **SYNTH**. Raise **MASTER** a little. If the top bar shows `Solstice Loading`, wait for `Solstice Ready`. |
| Another preset plays but your edit is silent | Check the source power, source level, and path to an output in [Routing](/guide/routing). |
| The built-in piano plays but the controller is silent | Enable the desktop input or route MIDI to the plug-in track. [Match the channel and mode](/guide/play-and-audition#set-midi-channels-and-pitch-bend) to the controller. |
| Dreamy appears under **NEW** but fails to load | Install **Rhodes - Sustain** and **VP330 - Strings**. The template uses both instruments. |
| A repeated chord loses a note | In **GLOBAL**, select **Poly**. Set [Voice Count](/guide/global-settings#voice-allocation-and-envelope-restart) high enough for all chord tones and release tails. |
| A note continues after you release the key | Turn off Arpeggiator **Hold** in [Perform](/guide/perform). If a note is stuck, select **MIDI reset**. |

If a preset gives an error, select **NEW** in the top bar. Select **Blank preset**, which shows `init MPE`. Select **Create**. If Solstice asks about unsaved edits, save a copy first. Then play the on-screen piano again.

## PRISM shows stems but no notes

Select the stem that contains the instrument. Wait for the model name and note count under **NOTES**. If the count stays at zero, listen with **Play stem**. Try another stem or a phrase with a clearer pitch.

## PRISM cannot download the note model

Open **Audio and MIDI Settings…** > **PRISM settings**. Select **Review model license**. Check access to the selected size with the Hugging Face account that issued your token. Each size has its own model page.

If the token has expired, select **Get a read token**. Save the replacement in Solstice and retry the analysis. If you are offline, choose a model that has already finished downloading. See [Choose a note model](/guide/prism#choose-a-note-model).

## Solstice Error

`Solstice Error` tells you that the engine cannot play the selected preset. Point at the status or press F1 to read the reason. A missing wavetable or sample shows `Asset unavailable`. A failed load keeps the previous sound active. If you prepared ROLI Studio Player, select **Select VST3…** in the app menu to try the compatibility engine.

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
