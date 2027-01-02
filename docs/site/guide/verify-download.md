# Verify your download

Check the installer hash and build attestation before you run it. Stop if a check fails or the release says publication is incomplete. Earlier builds can lack attestations.

Automated Windows builds are unsigned. A GitHub attestation does not provide an Authenticode signature or Windows publisher trust. Windows SmartScreen can show an unknown publisher warning.

## Dev

Download the [Dev installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe). In PowerShell, run these commands in the download folder. Compare the hash with the digest beside the installer on the [Dev release](https://github.com/sabbour/solstice/releases/tag/dev) or in **View Release** in Solstice. The second command uses GitHub CLI to verify the workflow that built the file.

```powershell
Get-FileHash .\Solstice-dev-windows-x64-setup.exe -Algorithm SHA256
gh attestation verify .\Solstice-dev-windows-x64-setup.exe --repo sabbour/solstice --signer-workflow sabbour/solstice/.github/workflows/dev-release.yml
```

The [Dev source archive](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-source.zip) contains the code for this build. Dev does not publish a portable ZIP or a checksum file.

## Stable

Download the numbered installer from the [releases page](https://github.com/sabbour/solstice/releases). In PowerShell, set `$version` to the version in its file name. Compare the hash with the installer digest on GitHub or its matching checksum file. Stable also offers a portable ZIP and checksum files.

```powershell
$version = '1.2.3'
Get-FileHash ".\Solstice-$version-windows-x64-setup.exe" -Algorithm SHA256
gh attestation verify ".\Solstice-$version-windows-x64-setup.exe" --repo sabbour/solstice --signer-workflow sabbour/solstice/.github/workflows/release.yml
```
