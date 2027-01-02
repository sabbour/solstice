<p align="center">
  <img src="assets/solstice-wordmark.svg" width="720" alt="Solstice">
</p>

Solstice is an open-source synthesizer and Equator2 preset editor for Windows. Play it as a standalone instrument or a VST3 plug-in. Use a MIDI keyboard, an MPE controller or the on-screen keys.

Start with a sound you hear in a song. **PRISM** separates the instruments and finds the notes in the part you select. It plays those notes with different synth settings and compares each result with the recording. Open a match, change the sound and save it as a playable preset.

Download the [Windows x64 Dev installer](https://github.com/sabbour/solstice/releases/download/dev/Solstice-dev-windows-x64-setup.exe). Automated Windows builds are **unsigned**. Check the [release notes](https://github.com/sabbour/solstice/releases/tag/dev) and [verify the download](https://sabbour.me/solstice/guide/get-started#install-solstice) before you run it.

## Meet Solstice

[![Watch Meet Solstice](docs/site/public/images/hero-synth.png)](https://sabbour.me/solstice/)

[Watch the full demo (14:45)](https://sabbour.me/solstice/) · [Download MP4](https://github.com/sabbour/solstice/releases/download/sound-design-tour/Meet-Solstice.mp4) · [English captions](https://github.com/sabbour/solstice/releases/download/sound-design-tour/Meet-Solstice.srt)

At 3:46, build a rhythm with six short hits and a long seventh. At 6:05, hear one note jump an octave while the rest of the chord keeps ringing. At 6:52, follow PRISM from a four-second recording to a playable preset. Skip to 13:03 to hear Bayati tuning.

## Try it at the keyboard

Hold C in [Dreamy](https://sabbour.me/solstice/guide/perform#play-a-melody-inside-a-dreamy-chord). You hear C, E and G. Press harder to add B. Slide up to move just the E up an octave.

To repeat the whole chord, open the arpeggiator and choose **Chord Repeat** on **Layer 1**. For six short hits and a long seventh, [download the Six Plus One pattern and follow the steps](https://sabbour.me/solstice/guide/perform#play-six-short-hits-and-a-long-seventh). The pattern changes the time between hits and how long each note sounds.

The [tutorial library](https://sabbour.me/solstice/guide/tutorial-library#prism-performance-and-editor-controls) has captioned videos for both exercises, PRISM, MIDI setup and sound editing.

## What Solstice does

- **Onboarding and setup:** Checks ROLI Studio Player 1.4.1 hashes, creates backups, configures `ROLI Studio Player.exe` and `ROLI Studio Player.vst3` to load presets and soundpacks from Solstice on user confirmation, and recovers interrupted setup steps.
- **Preset editing:** Reads, edits, and creates preset format 2.0.11 `.equatorpreset` files with byte-range patches so unknown content stays unchanged. Opens formats 2.0.6 to 2.0.10 as editable 2.0.11 documents, and `SAVE` writes format 2.0.11. Supports Wavetable, Sampler, Granular, and Noise sources, Filter 1 and Filter 2, Routing, Effects, Global settings, Macros, Envelopes, LFOs, Math, Random, and MPE expression curves.
- **Solstice engine:** Plays six sources, both filters, routing, envelopes, note modulation, and MPE expression. The rack has 16 effect types, including chorus, distortion, delay, reverb, and dynamics. If the engine cannot play a preset, `Solstice Error` shows the reason. `Select VST3` plays the preset through ROLI Studio Player. The [differential status table](test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#active-workstream) records the match with Equator2.
- **Live MPE audition:** Plays notes from the on-screen Keytracking piano or external MIDI and MPE controllers. A control edit changes the sound of held notes while you drag. A preset change holds new notes until the new sound is ready, and then swaps the sound in one step.
- **Performance and tuning:** Try five independent Smart Chord gestures with `NEW` → `TEMPLATES` → `Dreamy`. Install `Rhodes - Sustain` and `VP330 - Strings` for playback. In `PERFORM`, choose `5+12` for two fifths an octave apart. Choose `Chord Repeat` to play the whole chord on each hit. The piano plays Rast and Bayati tuning.
- **PRISM:** Mark up to two clips in a recording. Select a separated stem to find its notes with MuScriptor. Compare Factory and From scratch matches, loop a phrase, audition notes, and save a new preset.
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

- Windows 10/11 x64
- Git and Python 3 on `PATH`
- Visual Studio 2022 Build Tools with MSVC x64, the Windows SDK, CMake, and Ninja

Install the C++ tools with WinGet in PowerShell:

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools --exact --source winget `
    --silent --accept-package-agreements --accept-source-agreements --disable-interactivity `
    --override '--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --add Microsoft.VisualStudio.Component.VC.CMake.Project'
```

Install [Git](https://git-scm.com/install/windows) and [Python 3](https://www.python.org/downloads/windows/) if they are not on `PATH`. Open a new PowerShell window after installation.

Install Inno Setup 6 to create an installer:

```powershell
winget install --id JRSoftware.InnoSetup --exact --source winget `
    --silent --accept-package-agreements --accept-source-agreements --disable-interactivity `
    --override '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /CURRENTUSER'
```

Inno Setup is not needed to build or test Solstice. See [Windows release packaging](docs/VERSIONING.md) for the packaging steps.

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

From December 4 through December 31, 2026 at 23:48 UTC, I sent **1,640 direct prompts** across **8 GitHub Copilot CLI sessions**. The agents made **132,435 model calls** and completed **216,077 tool calls**.

The models processed **27.77 billion input tokens** and generated **64.72 million output tokens**. Cache reads account for **97.68%** of the input. The same code and conversation can appear in many requests.

Direct prompts exclude scheduled tasks, automatic continuations and agent messages. The **299.83 agent hours** add up the duration of each model call, including calls that ran in parallel.

| Family | Group | AIU share | Calls | Agent hours | Input | Output | Cache read | Cache write |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| <img src="assets/model-icons/claude.svg" width="16" height="16" alt=""> Claude | Claude Opus 5.5 | 57.04% | 48,401 | 94.68 h | 9.866 B | 30.904 M | 9.666 B | 200.325 M |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.3-Astra | 20.80% | 18,767 | 42.98 h | 2.451 B | 6.259 M | 2.409 B | 42.321 M |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.2-Sol | 9.56% | 12,914 | 28.09 h | 3.018 B | 5.126 M | 2.980 B | 38.064 M |
| <img src="assets/model-icons/microsoft.svg" width="16" height="16" alt=""> Microsoft | MAI Code 2 | 6.22% | 36,343 | 89.15 h | 9.133 B | 13.821 M | 8.871 B | 0 |
| <img src="assets/model-icons/gemini.svg" width="16" height="16" alt=""> Gemini | Gemini 4 Hydrogen | 1.27% | 2,116 | 4.17 h | 0.471 B | 1.376 M | 0.448 B | 0 |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.1-Terra | 1.04% | 2,508 | 5.14 h | 0.589 B | 0.876 M | 0.581 B | 7.688 M |
| <img src="assets/model-icons/gemini.svg" width="16" height="16" alt=""> Gemini | Gemini 4 Neon | 1.04% | 297 | 1.12 h | 0.168 B | 0.170 M | 0.155 B | 0 |
| <img src="assets/model-icons/openai.svg" width="16" height="16" alt=""> GPT | GPT-6.2-Astra | 0.85% | 464 | 1.49 h | 0.051 B | 0.309 M | 0.048 B | 2.132 M |
| <img src="assets/model-icons/claude.svg" width="16" height="16" alt=""> Claude | Claude Sonnet 5.6 | 0.68% | 612 | 1.01 h | 0.272 B | 0.340 M | 0.269 B | 3.174 M |
| <img src="assets/model-icons/microsoft.svg" width="16" height="16" alt=""> Microsoft | MAI Code 2.1 | 0.64% | 6,341 | 23.71 h | 1.292 B | 3.364 M | 1.268 B | 24.026 M |
| <img src="assets/model-icons/other.svg" width="16" height="16" alt=""> Other | Other models | 0.86% | 3,672 | 8.27 h | 0.460 B | 2.170 M | 0.433 B | 9.628 M |
| **Total** | | **100%** | **132,435** | **299.83 h** | **27.770 B** | **64.715 M** | **27.127 B** | **327.358 M** |
