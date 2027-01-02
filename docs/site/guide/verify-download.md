# Verify your download

Check the installer hash and build attestation before you run it. Stop if a check fails or the release says publication is incomplete. Earlier builds can lack attestations.

Automated Windows builds are unsigned. A GitHub attestation does not provide an Authenticode signature or Windows publisher trust. Windows SmartScreen can show an unknown publisher warning.

Install [GitHub CLI](https://cli.github.com/) and sign in with `gh auth login`. Run the commands for your release in PowerShell from the download folder.

## Dev

Download the [Dev installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe). Compare the hash with the digest beside the installer on the [Dev release](https://github.com/sabbour/solstice/releases/tag/dev) or in **View Release** in Solstice. The second command verifies that the Dev release workflow built the file.

```powershell
Get-FileHash .\Solstice-dev-windows-x64-setup.exe -Algorithm SHA256
gh attestation verify .\Solstice-dev-windows-x64-setup.exe --repo sabbour/solstice --signer-workflow sabbour/solstice/.github/workflows/dev-release.yml
```

Dev does not publish a portable ZIP or a checksum file.

## Stable

Download the numbered installer from the [releases page](https://github.com/sabbour/solstice/releases). Set `$version` to the version in the installer file name. Compare the hash with the installer digest on GitHub or its matching checksum file. The second command verifies that the Stable release workflow built the file.

```powershell
$version = '1.2.3'
Get-FileHash ".\Solstice-$version-windows-x64-setup.exe" -Algorithm SHA256
gh attestation verify ".\Solstice-$version-windows-x64-setup.exe" --repo sabbour/solstice --signer-workflow sabbour/solstice/.github/workflows/release.yml
```

Stable also offers a portable ZIP and checksum files.
