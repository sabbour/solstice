# Solstice contributor guide

## Repository map

Read `docs/ARCHITECTURE.md` before changing source. Preset format details live in `docs/specs/PRESET_FORMAT.md`. User behavior lives in `docs/specs/SPEC.md`.

- `docs/specs/`: what the product must do. Behavior, file formats, and acceptance criteria.
- `docs/design/`: how one phase issue is built. Modules, work slices, tests, and order of work.
- `docs/ARCHITECTURE.md`: module boundaries, contracts, threading, and long-lived decisions.

## New feature

1. Start from a GitHub issue. Each phase issue lists its documents under `## Specification`.
2. If the feature changes product behavior or a file format, update the matching file in `docs/specs/` first.
3. Write the design in `docs/design/phase-<N>-<name>.md`. Record the facts that drive the design, the work slices and their dependencies, the tests for each slice, and what is out of scope. Keep it short.
4. Get one review of the design. Fix real problems. Ignore suggestions that only add process.
5. Commit the design to `main` and add a link to it at the top of the issue's `## Specification` list.
6. Create one branch and one fresh worktree for each pull request: `git worktree add .worktrees/<slug> -b <area>/<slug> main`. Do not reuse a worktree for a second pull request.
7. Build the slice with focused tests. Run the build and tests from [Build](#build). Add a Changeset for user-visible changes.
8. Review the complete diff locally once before you open the pull request. Fix real bugs.
9. Open the pull request with `Closes #<issue>` or `Part of #<issue>`. If the slice changes many files, split it into ordered commits that each build and pass tests, and submit them as stacked pull requests with `gh stack`. Merge each pull request when its review is done; do not wait to batch them. Merge with rebase: `gh pr merge <number> --rebase`. After the merge, remove the worktree and the local branch: `git worktree remove .worktrees/<slug>` and `git branch -D <area>/<slug>`.
10. If a long-lived decision changes, edit the document that owns it (see `docs/specs/SPEC.md` section 10). Do not add decision records in a separate folder.
11. Open a GitHub bug issue for each problem you find that is outside the current slice.

## Development version

The project starts at `0.1.0`. Use Changesets for every user-visible change. Solstice is a private native application, so Changesets versions the application and writes release notes without npm publication.

```bash
npm install
npm run changeset
npm run version:plan
```

## Build

Install Visual Studio 2022 Build Tools with the C++ workload. The project uses MSVC x64, C++17, JUCE 8, and CTest.

Run these commands from the repository root:

```powershell
./tools/dev.ps1 configure -Preset x64-debug
./tools/dev.ps1 build -Preset x64-debug
./tools/dev.ps1 test -Preset x64-debug
```

Run `./tools/dev.ps1 all -Preset x64-debug` to perform all three steps. Use `x64-release` for a release build.

CTest skips tests labeled `realhost` unless `SOLSTICE_REAL_HOST=1`. A real-host test executable must return 77 to report this skip.

Add one test executable with `solstice_add_test(<module> SOURCES <files> [LABELS <labels>])` in `tests/<module>/CMakeLists.txt`.

Do not commit `build/`, CMake cache, Visual Studio files, local binaries, or ROLI payloads.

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
