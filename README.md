# Equator2 presets in ROLI Studio Player

This repository contains a Windows PowerShell patch for ROLI Studio Player 1.4.1. The patch lets its embedded Equator2 engine load user Equator2 presets and custom Soundpack presets. It does not require a standalone Equator2 application or VST3 plug-in.

## Supported binary

The script accepts only the original 1.4.1 executable:

- Original SHA-256: `E777EE1565C54781D2AD234942171CB31A6BE868E8205290AABF10336318F0C5`
- Patched SHA-256: `3A79708CFA8F44FA8F12C2C3E081FB32A6C58660DC307F059A1B515E5CDBA928`

Back up the application and close ROLI Studio Player before patching. The script changes the executable. It creates one backup named `ROLI Studio Player.exe.before-equator2-presets.bak` and refuses to overwrite that backup. It also rejects binaries with any other hash.

## Patch

Run Windows PowerShell as Administrator for the default `Program Files` target:

```powershell
.\Patch-RoliStudioPlayer.ps1
```

To patch a copied executable:

```powershell
.\Patch-RoliStudioPlayer.ps1 -Path 'C:\PatchTest\ROLI Studio Player.exe'
```

The patch does three things:

1. For Equator2 engine ID 2, the preset-gate check produces an empty UUID allowlist, so all Equator2 presets pass. Other engine IDs use the original check.
2. It routes custom Soundpack cards through the existing all-valid-manifests path.
3. It preserves every other byte in the executable.

The patch contains no preset GUID or Soundpack ID overrides. Use a unique 32-character hexadecimal UUID for each preset.

## Direct presets

Put valid Equator2 `.equatorpreset` XML files in:

```powershell
$presetPath = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'ROLI\Equator2\Presets'
New-Item -ItemType Directory -Force -Path $presetPath
```

This path is under `OneDrive\Documents` when Windows redirects the Documents folder. Each file must contain valid Equator2 preset XML and its own 32-hex UUID. Create or convert preset data with a separate tool.

## Soundpacks

Use this layout under the public Documents folder:

```text
%PUBLIC%\Documents\ROLI\Soundpacks\<Pack Name>\
  <Pack Name>.manifest
  Equator2\
    Presets\
      MPE\
        *.equatorpreset
      Standard\
        *.equatorpreset
```

A minimal manifest is:

```xml
<SoundPack name="My Pack" version="1.0.0"
           id="com.example.mypack" publicId="com.example.mypack">
  <Preset engine="Equator2"
          name="My Sound"
          path="Equator2/Presets/MPE/My Sound.equatorpreset"
          uuid="0123456789abcdef0123456789abcdef" />
</SoundPack>
```

The manifest `path` is relative to the pack folder. `uuid` must match the UUID in the preset XML and must be unique.

Restart ROLI Studio Player after adding or changing preset files. Check the `.equatorpreset` extension, filename, XML, UUID, and resolved Documents path if a preset does not appear.
