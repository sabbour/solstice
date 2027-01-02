# Phase 6 design: CI, architecture docs, and host acceptance

Issue: [#8](https://github.com/sabbour/solstice/issues/8). Specs: [Preset editing](../specs/PRESET_EDITING.md#acceptance) and [VST3 auditioning](../specs/VST3_HOST.md#acceptance). Architecture: [Testing and CI](../ARCHITECTURE.md#testing-and-ci).

## What this phase delivers

Contributors get a Windows x64 build and test result for each pull request. Maintainers get a local acceptance report that shows how a specific build behaves with the supported ROLI applications. Release users get an x64 ZIP with the same version as the app and the GitHub release tag. The archive includes the Solstice setup helper, so first launch can prepare a local ROLI installation as before.

## Starting point

`CMakePresets.json` defines the Ninja `x64-debug` and `x64-release` presets for configure, build, and test. `tools/dev.ps1` locates Visual Studio 2022 and starts each command in the MSVC x64 environment. The script already selects the ARM64-to-x64 tools on a Windows ARM64 development machine. CMake fetches JUCE 8.0.10 and doctest 2.4.11. JUCE contains the VST3 SDK, so Solstice does not fetch it separately.

CTest registers the native module tests, a gallery snapshot test, and the Python schema tests. Two executables use the `realhost` label and return skip code 77 by default. The gallery already draws into a JUCE software image and compares it with committed PNGs. The repository has no GitHub Actions workflows.

Changesets records release notes and updates the private `package.json`. CMake, Solstice, and the Component Gallery each have a separate `0.1.0` literal. Both JUCE apps get their default resource version from CMake. The build places `solstice-setup-helper.exe` next to `Solstice.exe`, but it has no distribution target.

## Build and test on Windows x64

The developer command can succeed on a machine with existing build files or dependencies that a fresh checkout lacks. GitHub Actions runs `x64-debug` on `windows-2022` for pull requests and pushes to `main`. That runner matches the Visual Studio generation in `tools/dev.ps1`. The workflow uses the existing presets and wrapper so the local and hosted builds select the same toolchain. The output remains x64 because the supported ROLI VST3 is x64. ARM64 matters for local toolchain selection, not for the CI matrix or release package.

The build cache stores the fetched JUCE source tree, including its VST3 SDK, and the fetched doctest source tree. The key includes the runner image label, x64, and the dependency declarations. An exact cache hit supplies the source paths to CMake through `FETCHCONTENT_SOURCE_DIR_JUCE` and `FETCHCONTENT_SOURCE_DIR_DOCTEST`. The wrapper passes those arguments to configure. A miss uses the existing CMake fetch path. The tagged release starts with fresh sources and a fresh build directory.

CI clears `SOLSTICE_REAL_HOST` and runs the full CTest preset with output on failure. Each portable test must pass. The `realhost` entries must report a skip. The table shows how the tests divide between CI and local acceptance:

| CTest entry | Where it runs |
| --- | --- |
| `solstice_tests_app`, `solstice_tests_host`, `solstice_tests_preset`, `solstice_tests_setup`, `solstice_tests_ui`, `solstice_tests_win` | CI. These tests use stubs, fixtures, or Windows services that do not require ROLI. |
| `schema_generator` | CI. This test exercises schema and control generation contracts. |
| `solstice_tests_ui_gallery` | CI. This test compares the editor pages and gallery sections with the committed PNGs. |
| `solstice_native_version` (new) | CI. This test compares the full app versions and the Windows resource versions with `package.json`. |
| `solstice_tests_host_realhost` | Local acceptance. This test uses patched Studio Player VST3, an Equator2 VST3 for the rejection case, and a working audio output for live cases. |
| `solstice_tests_setup_realhost` | Local acceptance. This test copies the original Studio Player backups and checks the patch results against the compatibility hashes. |

### Keep the gallery comparison useful

Font rasterization can differ between Windows images even with software drawing and the embedded Red Hat Display font. The snapshot test starts with its current limits: a channel difference of more than 8 counts as a changed pixel. More than 64 changed pixels fails the snapshot. A size difference fails before the pixel comparison. CI leaves `SOLSTICE_UPDATE_SNAPSHOTS` unset and uploads the actual and difference PNGs on failure from `build/x64-debug/tests/ui/snapshots/`.

If the runner shows a stable font difference, the maintainer first examines the PNGs from repeated runs. A font-only difference gets the smallest common tolerance that covers the measured difference. A layout error stays a test failure. A deliberate layout change must still fail the old snapshot at the new tolerance. This gives CI one comparison rule and keeps known pixel differences from hiding moved controls.

## Record host acceptance locally

The portable tests exercise Solstice logic. Host acceptance shows that a ROLI host accepts a preset, returns the expected values, and produces the expected sound. The local run covers the [host behavior](../specs/VST3_HOST.md#acceptance) and the [preset load and save-back contract](../specs/PRESET_FORMAT.md#host-proof-boundary). ROLI applications, backups, factory content, and local renders stay on the machine with the supported installs. CI uses project fixtures.

`tools/host-acceptance.ps1` builds the selected preset and runs CTest with `-L "^realhost$"`, `--no-tests=error`, and `--output-junit`. The script uses the documented Studio Player 1.4.1 patch state and an Equator2 installation that writes preset format 2.0.11. Before the run, the script checks for the supported patched VST3, the two original backups, and the Equator2 apps. It sets `SOLSTICE_REAL_HOST=1` for the test process. The report distinguishes a pass, a failure, and an incomplete run. A missing prerequisite or a skipped test makes the run incomplete.

The script keeps the full CTest log for the compatibility hashes and fixed MIDI render results. The VST3 test loads A, B, and A in one instance. It expects readback to match each load and the final render to match the first.

The scalar readback test in `tests/host/RealHost.cpp` currently overwrites the tracked `host-vst3.json`. The script sets `SOLSTICE_HOST_EVIDENCE_OUTPUT` to the absolute path of `host-vst3.json` in the report directory. The test writes the JSON to that path. If the variable is unset, the test checks the readback without writing a file. The script requires a clean tracked checkout and runs `git status --porcelain --untracked-files=no` before and after acceptance. A change to a tracked file fails the run.

The script also prompts for the two desktop app results. Equator2 must load and play the edited preset, then save it with all owned values and required opaque sections intact. Patched Studio Player EXE must list, load, and play that preset. The operator records the result for each check. A missing result keeps the report incomplete.

The report goes under `build/<preset>/host-acceptance/` with the test log. It lists the date, Git commit, working tree status, app version, architecture, host versions, and the result of each check. The report records measurements and error details. Before submitting a host-affecting change, the contributor runs acceptance on the local candidate. The report stays local.

## Keep generated files, assets, and prose in sync

An edit to one generated schema view can leave the parser and UI with different facts. The native build already runs `solstice_verify_schema`, which uses `compile_schema.py --check` to regenerate both views in memory. CI builds that target as part of the normal build. The check fails if fresh output differs from `docs/specs/CONTROL_MATRIX.md` or `preset-schema/2.0.11.document.json`. The build also calls `compile_controls.py`, which compares the fields in both views before it produces the UI descriptors. CTest runs `schema_generator` for the generator tests. The workflow leaves generated source files in the build directory.

The contributor guide calls for SVG validation but gives no command. A small Python check parses the tracked SVGs in `assets/` and reports files with invalid XML or a missing SVG root. It also checks the 24 px icon view box for files in `assets/icons/`. This catches malformed source art. The gallery checks the effect of the assets on Solstice screens.

The prose scanner in `CONTRIBUTING.md` lives in a local Copilot skill. A hosted runner does not have that path. The repository will hold `cya_scan.py` and its MIT notice so local and hosted runs use the same scanner. The workflow uses the PR merge base to find changed Markdown prose. It skips code blocks and the generated control matrix. It scans the prose in a Changeset entry, not the metadata. The job reports the file and line for each hit.

Git paths alone cannot tell whether a change affects users. Contributors add a Changeset for user-visible changes as described in `CONTRIBUTING.md`. The PR reviewer checks the diff for user impact and looks for the Changeset. The prose scan covers the text of an entry.

## Give native builds one version source

The version from `package.json` currently changes without a corresponding change in the executable. The CMake configure step reads the version with `string(JSON ...)` and adds `package.json` to the list of configure inputs. A change to the package version then triggers a new configure step. A malformed version stops the build before CMake configures JUCE.

CMake generates one `SolsticeVersion.h` in the build directory with the full package version. Every native app uses this header for `getApplicationVersion()`, including the Component Gallery. CMake uses the numeric `major.minor.patch` part for `project(VERSION ...)` and the JUCE app resources. JUCE 8.0.10 writes that version into both text and numeric fields. The ZIP name uses the full package version. A stable release tag is `v` plus the package version.

The portable CTest check reads `package.json` independently of the generated header. It starts each app with `--version-file <path>` to write the value from `getApplicationVersion()` and exit before it opens a window. The check compares that value with the full package string, including an alpha suffix. It also reads each executable resource and compares the numeric fields with the package version core. This catches a stale executable or a suffix that the app loses. [`VERSIONING.md`](../VERSIONING.md) owns the mapping and the release tag rule.

## Build and publish the release

The package and placeholder changelog already say `0.1.0`. From that version, the pending minor Changesets would advance the package to `0.2.0`. For the first release, the maintainer sets the bootstrap package version to `0.0.0` and removes the placeholder section. `npm run version:apply` then creates `0.1.0`, writes the changelog section, and consumes the pending entries. The maintainer tags the resulting release commit `v0.1.0`. Later releases use the same command from the last release version.

The npm lockfile currently points to an Azure Artifacts mirror. The release slice regenerates it against `registry.npmjs.org` and refreshes the package version in the lockfile after `version:apply`. The release workflow uses `actions/setup-node` and `npm ci` to install the locked tools on a fresh runner.

The tag starts the release workflow on Windows x64. The tag must point to a commit on `main` and match the stable package version. The changelog must have a section for that version. The workflow builds `x64-release` and runs the portable CTest suite and the asset check.

The workflow stages named files in an empty directory. The ZIP includes `Solstice.exe`, both helper executables, the full `Solstice.vst3` bundle, the license and third-party notices, and a short start guide. The workflow checks each executable for the x64 PE architecture and compares the staged and archived file lists. The file list keeps test programs, local reports, ROLI binaries, presets, and samples out of the ZIP. The start guide tells the user to keep the desktop files together and explains the manual VST3 copy path. The release build links the Visual C++ runtime statically, so the guide does not ask for a runtime install.

The same stage builds `Solstice-<version>-windows-x64-setup.exe`. The installer keeps a per-user install at low privilege. Its all-users mode exposes a VST3 task that installs the complete bundle into `%CommonProgramFiles%\VST3\Solstice.vst3`. The workflow produces SHA-256 checksums for the ZIP and installer. It also produces `Solstice-<version>-source.zip`. The source archive uses the tagged Solstice source and the pinned JUCE and doctest source trees. The archive keeps the license files and includes the instructions to build with those pinned copies. The workflow stages the artifacts and the matching changelog section after the checks pass. A local signed publisher creates the GitHub release after Azure Trusted Signing verification succeeds. Build and PR jobs have read access.

## Put commands in the contributor guide

[`CONTRIBUTING.md`](../../CONTRIBUTING.md) gains the local commands as each slice adds them. It explains which checks CI runs and how to inspect snapshot failure images. It gives the command and report path for local host acceptance before a host-affecting change. It links to [`VERSIONING.md`](../VERSIONING.md) for the release steps. [`AGENTS.md`](../../AGENTS.md) already directs agents to the contributor guide and owns their rules. `.github/copilot-instructions.md` remains a pointer to `AGENTS.md`.

## Build order

Slices A, B, C, and D start together. Slice E uses the x64 CI baseline from A, the native version check from C, and the asset check from D. Slice B serves contributors who change host behavior. It has no release dependency. Each slice has its own branch, worktree, and pull request.

```text
A Build and test Solstice ──┐
C Native version          ──┼──> E Release ZIP and workflow
D Repository checks       ──┘

B Local host acceptance
```

### Slice A: Build and test Solstice

Branch `ci/phase-6-native`. Owner: Build maintainer. Dependencies: None. Add the Windows x64 build and CTest job, source caching, and gallery failure artifacts. Keep the local preset commands as the build entry point.

Tests: Run the debug job from an empty cache, then from an exact cache hit. Both builds pass the portable tests and report two skips. In a test run, change one gallery layout dimension. The job fails and uploads the actual PNG.

### Slice B: Local host acceptance

Branch `host/phase-6-acceptance`. Owner: Host maintainer with the supported local installs. Dependencies: None. Add the script, report, and local instructions in `CONTRIBUTING.md`.

Tests: Run with a missing prerequisite and inspect the incomplete report. On the supported installs, run both real-host tests and record the desktop app results. The report directory gets the scalar evidence and the tracked checkout stays clean. Run the scalar test with the output variable unset. It must leave the tracked evidence unchanged. A skipped test or unrecorded app result keeps the report incomplete.

### Slice C: Native version

Branch `build/phase-6-version`. Owner: Native build maintainer. Dependencies: None. Generate one version header from `package.json` for all native apps. Register the full version and resource checks in CTest.

Tests: Run the CTest check with `0.1.0`, then change the test checkout to `0.1.0-alpha.1`. Rebuild in the same build directory. CTest expects the alpha suffix from both apps and `0.1.0.0` in both Windows resources. A malformed version stops configure.

### Slice D: Repository checks

Historical branch: `ci/phase-6-repo-checks`. Owner: Repository maintainer. Dependencies: None. Add the asset and prose checks. Keep these checks separate from the native build so a prose check does not wait for compilation.

Tests: A stale generated view fails the existing schema target. An invalid SVG and a scanner phrase in changed prose fail the new checks. A phrase in a new Changeset entry also fails the prose check.

### Slice E: Release ZIP and workflow

Branch `release/phase-6-zip`. Owner: Release maintainer. Dependencies: A, C, and D. Regenerate the npm lockfile against `registry.npmjs.org`. Package the native release and publish its checksum and corresponding source. Add the release commands to `VERSIONING.md` and a Changeset for the ZIP.

Tests: On a fresh runner, `npm ci` uses the public registry and the lockfile lists no Azure mirror URLs. In a test checkout, apply the bootstrap release and inspect the `0.1.0` version and changelog. A dry run from a matching tag produces the allowlisted ZIP, installer, checksums, and corresponding source. The package test compares the ZIP bundle with the built bundle and reads its x64 PE header. A mismatched tag, missing changelog section, or extra file in the ZIP stops publication. Extract the ZIP on Windows x64 without a ROLI install and start Solstice. The app opens onboarding and keeps both helpers next to the app.

## Not in this phase

The release contains the current startup and setup flow plus the x64 Solstice VST3. Native ARM64 distribution depends on a supported ARM64 plugin.
