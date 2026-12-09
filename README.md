<p align="center">
  <img src="assets/solstice-wordmark.svg" width="720" alt="Solstice">
</p>


Solstice is a Windows desktop MPE preset editor, Soundpack builder, and ROLI Studio Player 1.4.1 patcher. It hosts the patched `ROLI Studio Player.vst3` for live audio output instead of implementing a separate synth engine.

Read the [Solstice user guide](https://sabbour.me/solstice/) for setup, editing, and Soundpack instructions.

## What Solstice does

- **Onboarding and patching:** Checks ROLI Studio Player 1.4.1 hashes, creates backups, patches `ROLI Studio Player.exe` and `ROLI Studio Player.vst3` through a native setup helper on user confirmation, and recovers interrupted pairs. `Patch-RoliStudioPlayer.ps1` stays in the repository as a manual fallback.
- **Preset editing:** Reads, edits, and creates preset format 2.0.11 `.equatorpreset` files with byte-range patches so unknown content stays unchanged. Supports Wavetable and Noise sources, Filter 1 and Filter 2, Routing, Effects inspection, Global settings, Macros, Envelopes, LFOs, Math, Random, and MPE expression curves.
- **Live MPE audition:** Plays notes from the on-screen Keytracking piano or external MIDI and MPE controllers. Updates the five live macros immediately and reloads full preset state on control release.
- **Preset library:** Browses factory presets and **My presets**, filters by location, type, and tags, manages favorites and `.rolicollection` playlists, plays older formats read-only, and saves editable copies with `SAVE AS`.
- **Soundpack builder:** Organizes presets and original or custom 13:20 cover art into saved drafts, validates manifests and UUIDs, and installs packs atomically to `%PUBLIC%\Documents\ROLI\Soundpacks` with per-pack backup and recovery.
- **Context help and diagnostics:** Shows tooltips and the `F1` Info panel for controls and pages, and records isolated session logs and crash dumps under `%LOCALAPPDATA%\Solstice\`.

## Project documents

- [User website and guide](https://sabbour.me/solstice/) — installation, workflows, and troubleshooting for musicians
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — module boundaries, contracts, threading, and tests
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — build, Changesets, and contribution workflow
- [`AGENTS.md`](AGENTS.md) — source-of-truth rules for coding agents
- [`docs/specs/CONTROL_MATRIX.md`](docs/specs/CONTROL_MATRIX.md) — observed control inventory
- [`PRODUCT.md`](PRODUCT.md) — product scope and constraints
- [`docs/specs`](docs/specs/README.md) — feature specifications
- [`docs/specs/PRESET_FORMAT.md`](docs/specs/PRESET_FORMAT.md) — exact-format parser, emitter, field ownership, and compatibility tests
- [`docs/design`](docs/design) — implementation design for each phase issue
- [`preset-schema/2.0.11.document.json`](preset-schema/2.0.11.document.json) — observed preset format 2.0.11 field and document schema
- [`.impeccable/mocks`](.impeccable/mocks) — Solstice UI mocks

## Supported Studio Player binaries

`Patch-RoliStudioPlayer.ps1` accepts only original ROLI Studio Player 1.4.1 binaries:

- **ROLI Studio Player.exe**
  - Original SHA-256: `E777EE1565C54781D2AD234942171CB31A6BE868E8205290AABF10336318F0C5`
  - Patched SHA-256: `3A79708CFA8F44FA8F12C2C3E081FB32A6C58660DC307F059A1B515E5CDBA928`
- **ROLI Studio Player.vst3**
  - Original SHA-256: `6F380C1D473B4AF8007F13CF380DAD5B190896390B06E0DE985FEFAC2C95917A`
  - Patched SHA-256: `3A8E62F879649039870902CAB4196ACC39F0C61A7E8E86F066C51AF6111B7EA5`

Close ROLI Studio Player and any DAW before patching. The script creates one `.before-equator2-presets.bak` backup per file and refuses to overwrite mismatched backups or unknown hashes.

## Patch

Run Windows PowerShell as Administrator to patch both default `Program Files` targets:

```powershell
.\Patch-RoliStudioPlayer.ps1
```

To patch a specific file:

```powershell
.\Patch-RoliStudioPlayer.ps1 -Path 'C:\PatchTest\ROLI Studio Player.exe'
```

For Equator2 engine ID 2, the patch clears the preset allowlist gate so all Equator2 presets pass, and routes custom Soundpack cards through the valid-manifests path. Every other byte stays unchanged.

## Versioning

Run `npm run changeset` for each user-visible change. Run `npm run version:plan` to inspect the pending release and `npm run version:apply` to apply versions and release notes. Solstice is a private native application, so Changesets does not publish an npm package.

## Build

- Windows 10/11
- Visual Studio 2022 Build Tools (Desktop development with C++ / MSVC v143)

The build uses Visual Studio's CMake and Ninja tools. CMake fetches JUCE 8.0.10 and doctest 2.4.11.

Run these commands from the repository root:

```powershell
./tools/dev.ps1 configure -Preset x64-debug
./tools/dev.ps1 build -Preset x64-debug
./tools/dev.ps1 test -Preset x64-debug
```

Use `./tools/dev.ps1 all -Preset x64-debug` to run all three steps. Replace `x64-debug` with `x64-release` for a release build.

CTest skips tests labeled `realhost` unless `SOLSTICE_REAL_HOST=1`. A real-host test executable must return 77 to report this skip.

## Direct presets

Put valid preset format 2.0.11 `.equatorpreset` files in:

```powershell
$presetPath = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'ROLI\Equator2\Presets'
New-Item -ItemType Directory -Force -Path $presetPath
```

This path is under `OneDrive\Documents` when Windows redirects the Documents folder. Each file must use the Equator2 `.equatorpreset` dialect and contain its own 32-character lowercase hexadecimal UUID. The format includes nonstandard tag names, so a standard XML serializer is not suitable for editing it.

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


## License

Solstice code uses the MIT License. Binary releases link JUCE under the AGPLv3. A person who redistributes a Solstice binary must follow the AGPLv3 terms and make the complete corresponding source available.

ROLI binaries, soundpacks, presets, samples, wavetables, cover art, trademarks, and other third-party assets are not covered by this license and are not included unless their own license permits redistribution.

The default Soundpack covers in [`assets/soundpack-covers/`](assets/soundpack-covers/README.md) are original Solstice art and use the MIT License. Their README records the provenance of each cover.
