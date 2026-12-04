# Solstice contributor guide

## Repository map

Read `docs/ARCHITECTURE.md` before changing source. Preset format details live in `docs/PRESET_FORMAT.md`. User behavior lives in `docs/SPEC.md`.

## Development version

The project starts at `0.1.0`. Use Changesets for every user-visible change. Solstice is a private native application, so Changesets versions the application and writes release notes without npm publication.

```bash
npm install
npm run changeset
npm run version:plan
```

## Build

Install CMake 3.22+ and Visual Studio 2022 Build Tools with the C++ workload. The project uses MSVC x64, C++17, JUCE 8, and CTest.

Commands will be finalized when `CMakeLists.txt` and `CMakePresets.json` land in Phase 0. Do not commit `build/`, CMake cache, Visual Studio files, local binaries, or ROLI payloads.

## Change boundaries

- Keep UI, preset, host, setup, Soundpack, and Windows modules independent.
- Do not let JUCE or filesystem types enter the `preset` module.
- Do not call file or plugin services from JUCE component classes.
- Generate controls from the typed schema. Put reusable primitives in `src/ui/components` and domain composites in `src/ui/panels`.
- Preserve unknown `.equatorpreset` bytes. A normal Open/Save must be byte-identical.
- Keep VST3 work off the audio thread except audio and MIDI processing.
- Treat onboarding patching and each Soundpack replacement as separate recoverable operations.

## Commit cadence

Commit complete, verified slices often. Keep each commit focused on one phase, design decision, or bug fix. Do not combine unrelated work in one commit. Never commit build output, local binaries, ROLI assets, samples, or secrets.

Keep plans and reviews direct. Use the smallest process that proves real behavior, prevents data loss, or removes a concrete build/runtime risk. Do not add approval steps, process gates, or abstractions without an immediate owner and use case.

## Required checks

Run the smallest check that covers the change. Add focused tests for logic, state transitions, path handling, parser boundaries, and recovery. A UI change updates the component gallery snapshot and the relevant surface mock when the composition changes.

Before a pull request, run the local build, CTest targets, SVG/asset validation, and the dehedge scan for user-facing text. Never commit ROLI binaries, factory assets, samples, or extracted presets.
