# Phase 6 design: CI, architecture docs, and host acceptance

Issue: [#8](https://github.com/sabbour/solstice/issues/8). Specs: [Preset editing](../specs/PRESET_EDITING.md#acceptance) and [VST3 auditioning](../specs/VST3_HOST.md#acceptance). Architecture: [Testing and CI](../ARCHITECTURE.md#testing-and-ci).

## What this phase delivers

Contributors get a Windows x64 build and test result for each pull request. Maintainers get a local acceptance report that shows how a specific build behaves with the supported ROLI applications. Release users get an x64 ZIP with the same version as the app and the GitHub release tag. The archive includes the Solstice setup helper, so first launch can prepare a local ROLI installation as before.

## Starting point

`CMakePresets.json` defines the Ninja `x64-debug` and `x64-release` presets for configure, build, and test. `tools/dev.ps1` locates Visual Studio 2022 and starts each command in the MSVC x64 environment. The script already selects the ARM64-to-x64 tools on a Windows ARM64 development machine. CMake fetches JUCE 8.0.10 and doctest 2.4.11. JUCE contains the VST3 SDK, so Solstice does not fetch it separately.

CTest registers the native module tests, a gallery snapshot test, and the Python schema tests. Two executables use the `realhost` label and return skip code 77 by default. The gallery already draws into a JUCE software image and compares it with committed PNGs. The repository has no GitHub Actions workflows.

Changesets records release notes and updates the private `package.json`. CMake and `SolsticeApplication::getApplicationVersion()` each have a separate `0.1.0` literal. The JUCE app gets its default resource version from CMake. The build places `solstice-setup-helper.exe` next to `Solstice.exe`, but it has no distribution target.

## Build and test on Windows x64

The developer command can succeed on a machine with existing build files or dependencies that a fresh checkout lacks. GitHub Actions runs `x64-debug` on `windows-2022` for pull requests and pushes to `main`. That runner matches the Visual Studio generation in `tools/dev.ps1`. The workflow uses the existing presets and wrapper so the local and hosted builds select the same toolchain. The output remains x64 because the supported ROLI VST3 is x64. ARM64 matters for local toolchain selection, not for the CI matrix or release package.

The build cache stores the fetched JUCE source tree, including its VST3 SDK, and the fetched doctest source tree. The key includes the runner image label, x64, and the dependency declarations. An exact cache hit supplies the source paths to CMake through `FETCHCONTENT_SOURCE_DIR_JUCE` and `FETCHCONTENT_SOURCE_DIR_DOCTEST`. The wrapper passes those arguments to configure. A miss uses the existing CMake fetch path. The tagged release starts with fresh sources and a fresh build directory.

CI clears `SOLSTICE_REAL_HOST` and runs the full CTest preset with output on failure. Each portable test must pass. The `realhost` entries must report a skip. The table shows how the existing tests divide between CI and local acceptance:

| CTest entry | Where it runs |
| --- | --- |
| `solstice_tests_app`, `solstice_tests_host`, `solstice_tests_preset`, `solstice_tests_setup`, `solstice_tests_ui`, `solstice_tests_win` | CI. These tests use stubs, fixtures, or Windows services that do not require ROLI. |
| `schema_generator` | CI. This test exercises schema and control generation contracts. |
| `solstice_tests_ui_gallery` | CI. This test compares the editor pages and gallery sections with the committed PNGs. |
| `solstice_tests_host_realhost` | Local acceptance. This test uses patched Studio Player VST3, an Equator2 VST3 for the rejection case, and a working audio output for live cases. |
| `solstice_tests_setup_realhost` | Local acceptance. This test copies the original Studio Player backups and checks the patch results against the compatibility hashes. |

### Keep the gallery comparison useful

Font rasterization can differ between Windows images even with software drawing and the embedded Red Hat Display font. The snapshot test starts with its current limits: a channel difference of more than 8 counts as a changed pixel. More than 64 changed pixels fails the snapshot. A size difference fails before the pixel comparison. CI leaves `SOLSTICE_UPDATE_SNAPSHOTS` unset and uploads the actual and difference PNGs on failure from `build/x64-debug/tests/ui/snapshots/`.

If the runner shows a stable font difference, the maintainer first examines the PNGs from repeated runs. A font-only difference gets the smallest common tolerance that covers the measured difference. A layout error stays a test failure. A deliberate layout change must still fail the old snapshot at the new tolerance. This gives CI one comparison rule and keeps known pixel differences from hiding moved controls.

## Record host acceptance locally

The portable tests exercise Solstice logic. Host acceptance shows that a ROLI host accepts a preset, returns the expected values, and produces the expected sound. The local run covers the [host behavior](../specs/VST3_HOST.md#acceptance) and the [preset load and save-back contract](../specs/PRESET_FORMAT.md#host-proof-boundary). ROLI applications, backups, factory content, and local renders stay on the machine with the supported installs. CI uses project fixtures.

`tools/host-acceptance.ps1` builds the selected preset and runs CTest with `-L "^realhost$"`, `--no-tests=error`, and `--output-junit`. The script uses the documented Studio Player 1.4.1 patch state and the Equator2 2.0.11 installation. Before the run, the script checks for the supported patched VST3, the two original backups, and the Equator2 apps. It sets `SOLSTICE_REAL_HOST=1` for the test process. The report distinguishes a pass, a failure, and an incomplete run. A missing prerequisite or a skipped test makes the run incomplete.

The script keeps the full CTest log for the compatibility hashes and fixed MIDI render results. The VST3 test loads A, B, and A in one instance. It expects readback to match each load and the final render to match the first. The scalar readback test currently writes to tracked `host-vst3.json`. The script directs its output into the report directory so acceptance leaves the checkout unchanged.

The script also prompts for the two desktop app results. Equator2 must load and play the edited preset, then save it with all owned values and required opaque sections intact. Patched Studio Player EXE must list, load, and play that preset. The operator records the result for each check. A missing result keeps the report incomplete.

The report goes under `build/<preset>/host-acceptance/` with the test log. It lists the date, Git commit, working tree status, app version, architecture, host versions, and the result of each check. The report records measurements and error details. For release, the maintainer runs acceptance from a clean checkout of the candidate commit with `x64-release`. The release notes can cite the date, commit, and result without publishing the local log.

## Keep generated files, assets, and prose in sync

An edit to one generated schema view can leave the parser and UI with different facts. The native build already runs `solstice_verify_schema`, which uses `compile_schema.py --check` to regenerate both views in memory. CI builds that target as part of the normal build. The check fails if fresh output differs from `docs/specs/CONTROL_MATRIX.md` or `preset-schema/2.0.11.document.json`. The build also calls `compile_controls.py`, which compares the fields in both views before it produces the UI descriptors. CTest runs `schema_generator` for the generator tests. The workflow leaves generated source files in the build directory.

The contributor guide calls for SVG validation but gives no command. A small Python check parses the tracked SVGs in `assets/` and reports files with invalid XML or a missing SVG root. It also checks the 24 px icon view box for files in `assets/icons/`. This catches malformed source art. The gallery checks the effect of the assets on Solstice screens.

The prose scanner in `CONTRIBUTING.md` lives in a local Copilot skill. A hosted runner does not have that path. The repository will hold `cya_scan.py` and its MIT notice so local and hosted runs use the same scanner. The workflow uses the PR merge base to find changed Markdown prose. It skips code blocks and the generated control matrix. It scans the prose in a Changeset entry, not the metadata. The job reports the file and line for each hit.

Git paths alone cannot tell whether a change affects users. The PR author adds `User-visible change: yes` to the description to request the Changesets check. The existing PR review catches a missing declaration. The workflow runs on changes to the PR description as well as commits. For a declared change, it uses the locked Changesets CLI to read the release plan since the PR merge base. The job fails if the plan has no new entry for `solstice`. A docs or maintenance change with no user impact does not need an entry. The current npm lockfile points to one Azure Artifacts mirror. If a clean hosted runner cannot read that mirror, the slice moves the lockfile to the public npm registry and keeps the dependency versions fixed.

## Give native builds one version source

The version from `package.json` currently changes without a corresponding change in the executable. The CMake configure step reads the version with `string(JSON ...)` and adds `package.json` to the list of configure inputs. A change to the package version then triggers a new configure step. A malformed version stops the build before CMake configures JUCE.

CMake takes the numeric `major.minor.patch` part for `project(VERSION ...)` and the JUCE app resource. JUCE 8.0.10 writes the resource version into both text and numeric fields. It cannot put an alpha suffix in the numeric fields. `getApplicationVersion()` uses a compile definition with the full package version. The ZIP name uses that same full string. A stable release tag is `v` plus the package version. The `-alpha.N` form remains available for local builds and ZIPs.

[`VERSIONING.md`](../VERSIONING.md) owns this mapping and the release tag rule. A portable CTest check compares the built executable resource with the numeric part of the package version. This catches a stale or wrong executable in both CI and release builds.

## Build and publish the release

The package and changelog already start at `0.1.0`, but pending minor Changesets would advance the package to `0.2.0`. The first release keeps the documented `0.1.0` version. Its preparation commit incorporates the pending entries into the existing changelog section and removes those entries. Later releases use `npm run version:apply` before tagging. The package lock metadata must agree with `package.json`.

The tag starts the release workflow on Windows x64. The tag must point to a commit on `main` and match the stable package version. The changelog must have a section for that version. The workflow builds `x64-release` and runs the portable CTest suite and the asset check.

The workflow stages named files in an empty directory. The ZIP includes `Solstice.exe`, `solstice-setup-helper.exe`, the license and third-party notices, and a short start guide. The workflow checks the archive against this file list and checks that both executables are x64. The file list keeps test programs, local reports, ROLI binaries, presets, and samples out of the ZIP. The start guide tells the user to extract both executables together. It lists the x64 Visual C++ runtime that the release build uses.

The release workflow produces `Solstice-<version>-windows-x64.zip`, its SHA-256 checksum, and `Solstice-<version>-source.zip`. The source archive uses the tagged Solstice source and the pinned JUCE and doctest source trees. The archive keeps the license files and includes the instructions to build with those pinned copies. The workflow publishes the artifacts and the matching changelog section after the checks pass. Build and PR jobs have read access. The release publish job gets write access.

## Put commands in the contributor guide

[`CONTRIBUTING.md`](../../CONTRIBUTING.md) gains the local commands as each slice adds them. It explains which checks CI runs, how to inspect snapshot failure images, and how to mark a user-visible change. It also gives the path to the host acceptance report. It links to [`VERSIONING.md`](../VERSIONING.md) for the release steps. [`AGENTS.md`](../../AGENTS.md) already directs agents to the contributor guide and owns their rules. `.github/copilot-instructions.md` remains a pointer to `AGENTS.md`.

## Build order

Slices A, B, C, and D start together. They own the native CI workflow, local acceptance, version wiring, and repository checks, respectively. Slice E uses the x64 CI baseline from A and the acceptance report from B. It also uses the native version check from C and the asset check from D. Each slice has its own branch, worktree, and pull request.

```text
A Native CI          ──┐
B Host acceptance    ──┤
C Native version     ──┼──> E Release ZIP and workflow
D Repository checks  ──┘
```

### Slice A: Native CI

Branch `ci/phase-6-native`. Owner: Build maintainer. Dependencies: None. Add the Windows x64 build and CTest job, source caching, and gallery failure artifacts. Keep the local preset commands as the build entry point.

Tests: Run the debug job from an empty cache, then from an exact cache hit. Both builds pass the portable tests and report two skips. In a test run, change one gallery layout dimension. The job fails and uploads the actual PNG.

### Slice B: Local host acceptance

Branch `host/phase-6-acceptance`. Owner: Host maintainer with the supported local installs. Dependencies: None. Add the script, report, and local instructions in `CONTRIBUTING.md`.

Tests: Run with a missing prerequisite and inspect the incomplete report. On the supported installs, run both real-host tests and record the two desktop app results. Compare the tracked files before and after the run. A skipped test or unrecorded app result keeps the report incomplete.

### Slice C: Native version

Branch `build/phase-6-version`. Owner: Native build maintainer. Dependencies: None. Read `package.json` at configure time and use its version in the app and Windows resource. Register the executable resource check in CTest.

Tests: Change the version in a test checkout, then build in the same build directory. Inspect the app version and the executable resource after the new configure. Run this test with a stable version and with `-alpha.N`. A malformed version stops configure.

### Slice D: Repository checks

Branch `ci/phase-6-repo-checks`. Owner: Repository maintainer. Dependencies: None. Add the asset and prose commands and the PR Changesets job. Keep these checks separate from the native build so a PR description edit does not rebuild the application.

Tests: A stale generated view fails the existing schema target. An invalid SVG and a scanner phrase in changed prose fail the new checks. A PR with `User-visible change: yes` fails without a new Changeset and passes with one. A docs PR with no user impact passes without an entry.

### Slice E: Release ZIP and workflow

Branch `release/phase-6-zip`. Owner: Release maintainer. Dependencies: A, B, C, and D. Package the native release and publish its checksum and corresponding source. Add the release commands to `VERSIONING.md` and a Changeset for the ZIP.

Tests: A dry run from a matching tag produces the allowlisted ZIP, checksum, and corresponding source. A mismatched tag, missing changelog section, or extra file in the ZIP stops publication. Extract the ZIP on Windows x64 without a ROLI install and start Solstice. The app opens onboarding and keeps the setup helper next to the app.

## Not in this phase

The first x64 ZIP uses the current startup and setup flow. A future installer can use the same package version and stage the same app and helper. Native ARM64 distribution depends on a supported ARM64 plugin.
