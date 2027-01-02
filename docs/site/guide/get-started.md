# Get started

Solstice runs on Windows 10 or 11 x64. It makes sound on its own. You can play your first note with a mouse and headphones or speakers.

## Install Solstice

Automated Windows builds are **unsigned**. Windows SmartScreen can show an unknown publisher warning. Check the [Dev release](https://github.com/sabbour/solstice/releases/tag/dev) before installation.

1. Download the [Windows x64 Dev installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe).
2. Compare the SHA-256 hash of the installer with the digest beside that file on GitHub or in **View Release** in Solstice.
3. Verify the build source. Run the installer only if the checks pass and you trust the source. Open **Solstice** from the Start menu.

In PowerShell, run these commands in the download folder. The first shows the SHA-256 hash. The second uses GitHub CLI to check that the Solstice workflow built the file. A GitHub attestation does not provide an Authenticode signature or Windows publisher trust.

```powershell
Get-FileHash .\Solstice-dev-windows-x64-setup.exe -Algorithm SHA256
gh attestation verify .\Solstice-dev-windows-x64-setup.exe --repo sabbour/solstice --signer-workflow sabbour/solstice/.github/workflows/dev-release.yml
```

The [Dev source archive](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-source.zip) contains the code for this build. You do not need it to install Solstice.

For Stable, use the numbered installer and `release.yml` instead of `dev-release.yml`. Stable also offers a portable ZIP and checksum files. Earlier builds can lack attestations. Stop if a check fails or the release says publication is incomplete.

## Hear your first note

1. Connect headphones or speakers.
2. Set their volume low.
3. Select **SYNTH**.
4. Wait for `Solstice Ready` in the top bar.
5. Click and hold a white key on the **KEYTRACKING** piano at the bottom of the editor.
6. Release the key.

On the first launch, the top bar shows `init MPE`. The key shows a mark while you hold it. You hear a steady synth note. The note ends after you release the key.

## If you hear nothing

1. Open the app menu.
2. Select **Audio and MIDI Settings…**.
3. Select the **Output device** that connects to your headphones or speakers.
4. Select **Play Test Tone**.

If the test tone is silent, try a different audio driver or output device. If the tone plays, close the settings and raise **MASTER** a little. If the piano is still silent, use [No sound](/guide/troubleshoot#no-sound).

Next, [find a preset and save a copy](/guide/find-and-save-presets). To play from a physical keyboard, see [Connect a controller](/guide/play-and-audition#connect-a-controller).

## Configure ROLI Studio Player

<figure class="sol-frame">
  <img src="/images/onboarding.png" loading="lazy" alt="ROLI Setup shows the player files and the folders for presets and Soundpacks.">
  <figcaption>Use this screen for Studio Player. Solstice can play its own sounds without this step.</figcaption>
</figure>

ROLI Studio Player is optional. **ROLI Setup** prepares version 1.4.1 for the compatibility engine and installed Soundpacks.

1. Open **ROLI Setup** from **INSTALL** or the app menu.
2. Close ROLI Studio Player and each DAW that has the VST3 loaded.
3. Select **Patch (administrator needed)**.
4. Approve the Windows Administrator prompt.
5. Select **Return to Editor**.

The setup helper checks the SHA-256 hash of both files before it writes a byte. It keeps a `.before-equator2-presets.bak` backup of each original file. If one file fails, the helper restores both files.

## Confirm the folders

Solstice reads presets from `ROLI\Equator2\Presets` in your Documents folder. Select **Change** to use a different preset folder. Solstice installs Soundpacks to `%PUBLIC%\Documents\ROLI\Soundpacks`. If a folder is missing, select **Create Folders** to create it.

## Open the editor

Solstice opens `SYNTH` with the native engine without ROLI Studio Player. Open **ROLI Setup** from `INSTALL` or the app menu to inspect, prepare, and patch Studio Player 1.4.1. Select **Return to Editor** to keep the open preset and return to the previous page.
