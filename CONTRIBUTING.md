# Solstice contributor guide

## Repository map

Read `docs/ARCHITECTURE.md` before changing source. User behavior lives in the feature specs in `docs/specs/`. [`docs/specs/README.md`](docs/specs/README.md) lists them. Preset format details live in `docs/specs/PRESET_FORMAT.md`.

- `docs/specs/`: what the product must do. Behavior, file formats, and acceptance criteria.
- `docs/design/`: how one phase issue is built. Modules, work slices, tests, and order of work.
- `docs/ARCHITECTURE.md`: module boundaries, contracts, threading, and long-lived decisions.
- [`docs/TESTING.md`](docs/TESTING.md): test layers, audio proof rules, evidence storage, and when an issue closes.

## New feature

1. Start from a GitHub issue. Each phase issue lists its documents under `## Specification`.
2. If the feature changes product behavior or a file format, update the matching spec in `docs/specs/` first. For a new feature, copy [`docs/specs/TEMPLATE.md`](docs/specs/TEMPLATE.md) and add the spec to [`docs/specs/README.md`](docs/specs/README.md).
3. Copy [`docs/design/TEMPLATE.md`](docs/design/TEMPLATE.md) to `docs/design/phase-<N>-<name>.md` and write the design. Explain what the phase delivers, the current code, each problem and the reason for its solution, the work slices and their tests, and what is out of scope.
4. Get one review of the design. Fix real problems. Ignore suggestions that only add process.
5. Merge the design into `main` through a pull request. Link it first in the issue's `## Specification` list.
6. Create one branch and one fresh worktree for each pull request: `git worktree add .worktrees/<slug> -b <area>/<slug> main`. Do not reuse a worktree for a second pull request.
7. Build the slice with focused tests. Run the build and tests from [Build](#build). Add header contracts and comments as [Code comments](#code-comments) tells you. Add a Changeset for user-visible changes.
8. Review the complete diff locally once before you open the pull request. Fix real bugs.
9. Open the pull request with `Closes #<issue>` or `Part of #<issue>`.
   - If the slice changes many files, split it into ordered commits. Each commit must build and pass its tests.
   - Submit these commits as stacked pull requests with `gh stack`.
   - Merge each pull request when its review is done. Do not wait to merge pull requests together.
   - Merge with rebase: `gh pr merge <number> --rebase`.
   - After the merge, remove the worktree with `git worktree remove .worktrees/<slug>`. Then remove the local branch with `git branch -D <area>/<slug>`.
10. If a long-lived decision changes, edit the document that owns it (see `Where decisions live` in `docs/specs/README.md`). Do not add decision records in a separate folder.
11. Open a GitHub bug issue for each problem you find that is outside the current slice.

## Development version

Include a Changeset in each pull request that changes what users see or hear. Select `solstice`, choose the version change, and describe the result for users. Commit the new Markdown file in `.changeset/` with the change. Documentation and test changes need no Changeset when product behavior stays the same.

Changesets updates the application version and release notes without publishing to npm. Leave the version update to the release maintainer.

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

`solstice_tests_ui_gallery` is not a CTest target. Visual PNG diffing runs only for a selected UI test case during development.

If `sccache` is installed, configure uses it as the compiler launcher. Install it with `winget install Mozilla.sccache`. CMake finds it on `PATH` or in the WinGet package directory. `sccache` reuses an object when the source path, the include paths, and the compiler flags are the same as in a cached compile. Thus a rebuild in the same build directory and the `solstice_native_version` rebuilds use the cache. A worktree at a different path compiles its objects again. With `sccache`, Debug builds put debug data in each object file (`/Z7`) and not in a shared PDB. To build without `sccache`, add `-ConfigureArgs '-DCMAKE_CXX_COMPILER_LAUNCHER='` to configure. Debug builds then use `/Zi` again. Run `sccache --show-stats` to see cache hits. CMake 3.22 to 3.24 build without `sccache`.

CTest skips tests labeled `realhost` unless `SOLSTICE_REAL_HOST=1`. A real-host test executable must return 77 to report this skip.

Tests run without desktop windows by default. Tests that prove native desktop integration run when `SOLSTICE_DESKTOP_TESTS=1`.
CI sets this variable. The headless test check rejects desktop APIs outside `tests/ui/DesktopTest.h`.
The deterministic GLOBAL scrim case uses a pointer peer without cursor movement. With `SOLSTICE_DESKTOP_TESTS=1`, set `SOLSTICE_NATIVE_POINTER_TESTS=1` to run the separate real-pointer check.
The real-pointer check requires an unlocked and unobstructed desktop. Without the opt-in, doctest reports the check as skipped. Do not pass `--no-skip` to the ordinary desktop suite.

### Local preset compatibility

Run the native compiler on the installed Factory Library and Soundpacks from an x64 Visual Studio tools prompt:

```powershell
.\tools\dev.ps1 configure -Preset x64-release
cmake --build --preset x64-release --target solstice_tests_preset_audit
python tools\preset_audit.py
```

The audit scans both folders under Public Documents. It upgrades older presets in memory and resolves active assets. It compares unedited bytes and the saved digest with the original file. It renders each compiled preset through note release. The [audit summary](test-data/equator2-2.0.11/evidence/preset-audit.md) lists the first failures by cause.

For one exact name, use `--render-name Sychronized`. For part of a path, set `SOLSTICE_PRESET_AUDIT_FILTER` to the case-sensitive text. Filtered reports go to `build\<preset>\preset-audit-filtered`, so they do not replace the full report. Before a full audit, clear the filter. A filtered baseline comparison checks the selected paths and their hashes. To compare all 2,434 paths with a previous report, save the report outside the output folder and run:

```powershell
python tools\preset_audit.py --jobs 4 --expect-count 2434 --baseline build\previous-report.json
```

The jobs split the sorted paths between native processes. The audit rejects duplicate paths, a wrong count, or a different set of paths. If the baseline contains preset hashes, the audit also rejects changed files. Two files with the same name count separately.

`build\x64-release\preset-audit\report.json` contains each file path and its result. `report.md` gives counts, examples, the reported routes, and the installed Flanger acceptance result. Keep both files local. Run `python tools\test_preset_audit.py` to check the report logic without installed content.

### Local host acceptance

Run host acceptance from a clean tracked checkout before you submit a host change:

```powershell
./tools/host-acceptance.ps1 -Preset x64-debug
```

The script builds the preset and runs the two `realhost` CTest entries. It inspects the supported ROLI binaries and original backups first.

The script waits for an active `solstice-vst3-probe` process and memory use above 85 percent to clear. It then runs one CTest process.

After the tests pass, record the Equator2 result and the patched Studio Player result. The script asks for each result.

The report stays in `build/<preset>/host-acceptance/report.json`. The directory also contains the CTest log, JUnit file, and scalar host evidence.

The report status is `pass` only when every prerequisite, test, and desktop app check passes. A missing prerequisite, skipped test, or missing desktop app result gives `incomplete`.

The real-host tests write scalar evidence only when `SOLSTICE_HOST_EVIDENCE_OUTPUT` names a file. The acceptance script sets this variable to the report directory.

The script also examines the tracked working tree before and after the run. A tracked change fails acceptance.

Use these parameters when no prompt is available:

```powershell
./tools/host-acceptance.ps1 -Preset x64-debug `
    -Equator2Result pass `
    -StudioPlayerResult pass `
    -NonInteractive
```

Use `-NonInteractive` without a desktop app result to produce an incomplete report.

Add one test executable with `solstice_add_test(<module> SOURCES <files> [LABELS <labels>])` in `tests/<module>/CMakeLists.txt`.
Use `NO_CTEST` only for a standalone development tool that CTest must not run.

Do not commit `build/`, CMake cache, Visual Studio files, local binaries, or ROLI payloads.

## Continuous integration

For pull requests and pushes to `main`, `Repository checks` defines `Generated views`, `Assets`, and `Changed prose`. For pull requests, `Build and test Solstice` runs `windows-x64` when the changed files need a build. `PR build gate` reports success for a verified documentation-only skip or a passing build. It fails when the decision or required build fails or is cancelled. If a check is missing, ask the maintainer to check the workflow status before merging.

The `windows-x64` job runs the `x64-debug` configure, build, and CTest commands on `windows-2022`. The job runs the portable module tests and schema tests. It reports the `realhost` entries as skips. It does not use ROLI applications or ROLI content.

The job caches the JUCE source tree, including the VST3 SDK, and the doctest source tree. An exact cache hit supplies both paths during configure. The key includes the Windows image, x64 architecture, and dependency declarations from `CMakeLists.txt`.

### Fork pull requests

Before you approve a fork workflow run, review the full diff for that revision. Check workflows, local actions, build scripts, dependencies, and tests for unexpected commands or access to secrets. If a command is unsafe, request a change instead of approving the run. Repeat the review after each push.

Run fork checks with a read-only token and no repository secrets. Do not run fork code in a release job. Approval to run checks does not approve the pull request. For changes to [owned files](.github/CODEOWNERS), request review from `@sabbour`.

## Change boundaries

- Keep UI, preset, host, setup, Soundpack, and Windows modules independent.
- Do not let JUCE or filesystem types enter the `preset` module.
- Do not call file or plugin services from JUCE component classes.
- Generate controls from the typed schema. Put reusable primitives in `src/ui/components` and domain composites in `src/ui/panels`.
- Preserve unknown `.equatorpreset` bytes. A normal Open/Save must be byte-identical.
- Keep VST3 work off the audio thread except audio and MIDI processing.
- Treat onboarding patching and each Soundpack replacement as separate recoverable operations.

## Code comments

- Each public header documents three contracts for each type and function: ownership and lifetime, the thread that can call it, and how it fails.
- In source files, add a short comment where the behavior is not obvious. Examples: a format quirk, the reason for a Windows API choice, or the order of steps in a recovery path.
- Do not write a comment that repeats the code.

## Writing

Write code comments, commit messages, docs, issue text, pull request text, and UI strings in Simple Technical English (ASD-STE100 style):

- Use a maximum of 20 words in an instruction and 25 words in a description.
- Write one fact or one instruction in each sentence.
- Use active voice and simple tenses.
- Use only the modal verbs `can`, `will`, and `must`.
- Do not use semicolons or contractions.
- Do not use "we", "our", or "us". Make Solstice, the user, or the thing itself the subject.
- Put a condition before its instruction: "If the build fails, read the log."
- Use one word for one thing in the full text.
- Do not change code, identifiers, paths, or quoted errors.

Remove all fine print. Do not write hedges, exclusions that nobody asked about, "only if" gates, or notes about what you checked. Say what the thing is and what to do.

Write designs and specs for a person who reads them from start to end. Start with what the work gives the user. Then explain each problem, the facts behind it, and why the design solves it that way. Connect the sentences into paragraphs that follow one line of thought. The rules above make each sentence clear. They do not replace the explanation. A list of correct sentences without that explanation is not a design.

Before you commit text or post it on GitHub, scan it with the dehedge scanner and fix each hit:

```powershell
python $env:USERPROFILE\.copilot\skills\dehedge\scripts\cya_scan.py <files>
```

## Commit cadence

Commit complete, verified slices often. Keep each commit focused on one phase, design decision, or bug fix. Do not combine unrelated work in one commit. Never commit build output, local binaries, ROLI assets, samples, or secrets.

Keep plans and reviews direct. Use the smallest process that proves real behavior, prevents data loss, or removes a concrete build/runtime risk. Do not add approval steps, process gates, or abstractions without an immediate owner and use case.

## Required checks

Run the smallest check that covers the change. [`docs/TESTING.md`](docs/TESTING.md) explains each test layer and the proof that each kind of change needs. Add focused tests for logic, state transitions, path handling, parser boundaries, and recovery. A UI change updates the component gallery snapshot and the relevant surface mock when the composition changes.

`solstice_tests_ui_gallery` compares gallery views with the PNG files in `tests/ui/snapshots/`. It is not a CTest target.
Run `build/<preset>/tests/ui/solstice_tests_ui_gallery.exe -tc="<case>"` while you develop a UI view.
If a UI change is correct, set `SOLSTICE_UPDATE_SNAPSHOTS=1`, run the gallery test, and commit the new PNG files.
If the test fails, open the actual and difference images in `build/<preset>/tests/ui/snapshots/`. Run the gallery app from the `solstice-component-gallery` target.

Before a pull request, run the local build, CTest targets, SVG/asset validation, and the dehedge scan for user-facing text. Never commit ROLI binaries, factory assets, samples, or extracted presets.

Run the generated-view, asset, and changed-prose checks with:

```powershell
./tools/repo/checks.ps1 -Base origin/main
```

The prose check scans added Markdown and Changeset text. It skips fenced and indented code blocks, Changeset metadata, and the generated control matrix.

### Mock fidelity

1. **Layout contract.** Generate a test from the control tables in [EDITOR_UI.md](docs/specs/EDITOR_UI.md). Include the panel tables that list controls in [PRISM.md](docs/specs/PRISM.md) and [HELP.md](docs/specs/HELP.md). The test compares each live page's component tree with the expected labels, letter case, order, and control types. A missing, extra, or misordered control fails the build.
2. **Gallery snapshots.** Capture each editor screen and state at its canvas size and at 75% scale. Capture workflow surfaces at 1024 and 600 logical px. List both snapshot names in [SCREENS.md](.impeccable/mocks/SCREENS.md). The gallery test fails on pixel drift beyond its tolerance.
3. **Pull request comparison.** For each changed screen, show the gallery snapshot next to its mock in the UI pull request. Link both with full-commit-SHA blob URLs. Compare the two images region by region in one review pass. Fix each difference or record it in [SCREENS.md](.impeccable/mocks/SCREENS.md) with the reason.
4. **Tokens.** Use colors and sizes from [Tokens.h](src/ui/theme/Tokens.h). A mock color that differs from the token does not count as a difference.
5. **Verified status.** After the contract test, both snapshots, and the mock comparison pass, mark the screen **Verified** in [SCREENS.md](.impeccable/mocks/SCREENS.md).
