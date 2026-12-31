<p align="center">
  <img src="assets/solstice-wordmark.svg" width="720" alt="Solstice">
</p>


Solstice is a Windows desktop MPE preset editor and Soundpack builder. It plays presets with its own synth engine. The patched `ROLI Studio Player.vst3` stays available as the compatibility reference for Equator2 behavior.

Download the [signed Windows x64 Dev installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe). The [user guide](https://sabbour.me/solstice/guide/) covers setup and sound design. The [release notes](https://sabbour.me/solstice/release-notes) describe the Dev download.

## Watch the sound design tour

[![Watch the Solstice sound design tour](docs/site/public/images/hero-synth.png)](https://github.com/sabbour/solstice/releases/download/sound-design-tour/Solstice.mp4)

[Watch the video (3:06)](https://github.com/sabbour/solstice/releases/download/sound-design-tour/Solstice.mp4) · [English captions](https://github.com/sabbour/solstice/releases/download/sound-design-tour/Solstice.srt)

Hear how detuning changes a brass sound and how FM sharpens a bass line. Follow PRISM from a four-second recording to a playable lead. Listen to the organ, bass and lead from Veridis Quo on their own, then together. The tour ends with Smart Chords, MPE and two Maqam tunings.

## What Solstice does

- **Onboarding and setup:** Checks ROLI Studio Player 1.4.1 hashes, creates backups, configures `ROLI Studio Player.exe` and `ROLI Studio Player.vst3` to load presets and soundpacks from Solstice on user confirmation, and recovers interrupted setup steps.
- **Preset editing:** Reads, edits, and creates preset format 2.0.11 `.equatorpreset` files with byte-range patches so unknown content stays unchanged. Opens formats 2.0.6 to 2.0.10 as editable 2.0.11 documents, and `SAVE` writes format 2.0.11. Supports Wavetable, Sampler, Granular, and Noise sources, Filter 1 and Filter 2, Routing, Effects, Global settings, Macros, Envelopes, LFOs, Math, Random, and MPE expression curves.
- **Solstice engine:** Plays six sources, both filters, routing, envelopes, note modulation, and MPE expression. The rack has 16 effect types, including chorus, distortion, delay, reverb, and dynamics. If the engine cannot play a preset, `Solstice Error` shows the reason. `Select VST3` plays the preset through ROLI Studio Player. The [differential status table](test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#active-workstream) records the match with Equator2.
- **Live MPE audition:** Plays notes from the on-screen Keytracking piano or external MIDI and MPE controllers. A control edit changes the sound of held notes while you drag. A preset change holds new notes until the new sound is ready, and then swaps the sound in one step.
- **Performance and tuning:** Plays Smart Chords and arpeggios in `PERFORM`. The degree faders include Sus4, 6th, 7th, 9th, and 11th. The piano plays Rast and Bayati tuning.
- **PRISM:** Separates up to two clips into stems, selects a stem, detects notes, and matches a preset. Compare each clip with the candidate, loop playback, audition notes, and save the candidate as a new preset.
- **Preset library:** Browses factory presets and **My presets**, filters by location, type, and tags, and marks each row with an MPE or Standard type icon. Manages favorites and `.rolicollection` playlists, edits factory presets in place or as copies with `SAVE AS`, and plays presets before format 2.0.6 with read-only controls.
- **Soundpack builder:** Organizes presets and original or custom 13:20 cover art into saved drafts, validates manifests and UUIDs, and installs packs atomically to `%PUBLIC%\Documents\ROLI\Soundpacks` with per-pack backup and recovery.
- **Context help and diagnostics:** Shows tooltips and the `F1` Info panel for controls and pages, and records isolated session logs and crash dumps under `%LOCALAPPDATA%\Solstice\`.

## Project documents

- [User website and guide](https://sabbour.me/solstice/) — installation, workflows, and troubleshooting for musicians
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — module boundaries, contracts, threading, and tests
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — build, Changesets, and contribution workflow
- [`docs/TESTING.md`](docs/TESTING.md) — test layers, audio proof rules, and when an issue closes
- [`AGENTS.md`](AGENTS.md) — source-of-truth rules for coding agents
- [`docs/specs/CONTROL_MATRIX.md`](docs/specs/CONTROL_MATRIX.md) — observed control inventory
- [`PRODUCT.md`](PRODUCT.md) — product scope and constraints
- [`docs/specs`](docs/specs/README.md) — feature specifications
- [`docs/specs/PRESET_FORMAT.md`](docs/specs/PRESET_FORMAT.md) — exact-format parser, emitter, field ownership, and compatibility tests
- [`docs/design`](docs/design) — implementation design for each phase issue
- [`preset-schema/2.0.11.document.json`](preset-schema/2.0.11.document.json) — observed preset format 2.0.11 field and document schema
- [`.impeccable/mocks`](.impeccable/mocks) — Solstice UI mocks

## Supported Studio Player binaries

Solstice accepts only original ROLI Studio Player 1.4.1 binaries:

- **ROLI Studio Player.exe**
  - Original SHA-256: `E777EE1565C54781D2AD234942171CB31A6BE868E8205290AABF10336318F0C5`
  - Configured SHA-256: `3A79708CFA8F44FA8F12C2C3E081FB32A6C58660DC307F059A1B515E5CDBA928`
- **ROLI Studio Player.vst3**
  - Original SHA-256: `6F380C1D473B4AF8007F13CF380DAD5B190896390B06E0DE985FEFAC2C95917A`
  - Configured SHA-256: `3A8E62F879649039870902CAB4196ACC39F0C61A7E8E86F066C51AF6111B7EA5`

Close ROLI Studio Player and any DAW before setup. The setup helper creates one `.before-equator2-presets.bak` backup per file and refuses to overwrite mismatched backups or unknown hashes.

The setup step configures ROLI Studio Player 1.4.1 to load presets and soundpacks from Solstice. Every other byte stays unchanged.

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

## Development model usage

AI agents helped build Solstice over 125.54 agent compute hours.

| Family | Group | AIU share | Calls | Agent hours | Input | Output | Cache read | Cache write |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| <img src="assets/model-icons/claude.svg" width="16" height="16" alt=""> Claude | Claude Opus 5.5 | 48.36% | 16,862 | 33.59 h | 2.244 B | 11.025 M | 2.194 B | 49.639 M |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.3-Astra | 19.81% | 3,552 | 7.50 h | 0.463 B | 1.674 M | 0.450 B | 12.452 M |
| <img src="assets/model-icons/microsoft.svg" width="16" height="16" alt=""> Microsoft | MAI Code 2 | 15.37% | 23,770 | 60.90 h | 7.099 B | 8.946 M | 6.912 B | 0 |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.2-Sol | 5.72% | 4,345 | 7.97 h | 0.540 B | 1.965 M | 0.527 B | 13.272 M |
| <img src="assets/model-icons/gemini.svg" width="16" height="16" alt=""> Gemini | Gemini 4 Hydrogen | 3.93% | 2,026 | 3.84 h | 0.454 B | 1.256 M | 0.433 B | 0 |
| <img src="assets/model-icons/gemini.svg" width="16" height="16" alt=""> Gemini | Gemini 4 Neon | 3.29% | 280 | 1.02 h | 0.160 B | 0.152 M | 0.148 B | 0 |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.2-Astra | 2.11% | 328 | 1.21 h | 0.037 B | 0.259 M | 0.035 B | 1.524 M |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.1-Terra | 0.60% | 1,142 | 2.13 h | 0.119 B | 0.336 M | 0.115 B | 3.796 M |
| <img src="assets/model-icons/microsoft.svg" width="16" height="16" alt=""> Microsoft | MAI Code 2.1 | 0.42% | 1,243 | 4.79 h | 0.241 B | 0.819 M | 0.237 B | 4.301 M |
| <img src="assets/model-icons/other.svg" width="16" height="16" alt=""> Other | Other models | 0.38% | 1,229 | 2.59 h | 0.116 B | 0.936 M | 0.108 B | 3.967 M |
| **Total** | | **100%** | **54,777** | **125.54 h** | **11.472 B** | **27.367 M** | **11.160 B** | **88.952 M** |
