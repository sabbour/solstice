# Solstice Native Versioning

The first stable release of Solstice is `0.1.0`.

## Source of truth

Changesets updates `package.json`. CMake generates one version header for all native apps. The header and ZIP name use the full package version. CMake `project(VERSION ...)` and the Windows executable resources use its numeric `major.minor.patch` part. The [Phase 6 design](design/phase-6-ci-release.md#give-native-builds-one-version-source) adds this connection.

The About Solstice window shows the full version and the seven-character Git commit of the build. The [editor spec](specs/EDITOR_UI.md#top-bar) gives the strings.

## Validation

- `version:plan` lists pending Changesets.
- `version:apply` updates `package.json` and `CHANGELOG.md`. CMake reads the updated package version at configure time.
- A version change removes the stale JUCE resource files. The next build writes the numeric version in both Windows apps.
- The release commit includes the matching package version in `package-lock.json`.
- CTest compares each native app version with the full package version and its executable resource with the numeric part.
- The native version test uses a one-time CMake version override. The test never changes `package.json`.
- A configure without the override removes a stale test override and restores the package version.
- Stable release tags use `v<major>.<minor>.<patch>` and match `package.json`.
- Closing the `0.1.0` milestone requires one tag, one changelog section, and all milestone issues closed.

## First stable release

The pending minor Changesets create `0.1.0` from a bootstrap version of `0.0.0`. Prepare the first stable release as follows:

1. Set the bootstrap version in `package.json` to `0.0.0`.
2. Refresh `package-lock.json` against `registry.npmjs.org`.
3. Remove the placeholder `0.1.0` section from `CHANGELOG.md`.
4. Install the locked tools with `npm ci`.
5. Run `npm run version:apply`. Changesets generates the `0.1.0` version and changelog section and consumes the pending entries.
6. Refresh `package-lock.json` with the new package version.
7. Tag the release commit `v0.1.0` on `main`.

For later releases, run `npm run version:apply` from the last release version.

## Release build

Install Python 3 and put it on `PATH`.

Install the locked Node tools before the release build:

```powershell
npm ci --registry=https://registry.npmjs.org
```

Apply the pending Changesets and refresh the lockfile:

```powershell
npm run version:plan
npm run version:apply
npm install --package-lock-only --registry=https://registry.npmjs.org
```

Build and test the Windows x64 release:

```powershell
./tools/dev.ps1 all -Preset x64-release
```

Create the release ZIP, installer, checksums, source archive, and release notes:

```powershell
./tools/release/test-package.ps1 `
    -BuildDirectory build/x64-release `
    -ReleaseTag v<major>.<minor>.<patch> `
    -OutputDirectory release
```

The ZIP and installer contain the full `Solstice.vst3` bundle. The installer offers the VST3 task during an all-users install.
It installs the bundle into `%CommonProgramFiles%\VST3\Solstice.vst3`. A per-user install keeps its current low-privilege app folder.

After the release checks pass, create and push the version tag:

```powershell
git tag -a v<major>.<minor>.<patch> -m "Solstice <major>.<minor>.<patch>"
git push origin v<major>.<minor>.<patch>
```

The release workflow stops when the tag, package version, changelog, or ZIP contents do not match. Only a new maintainer tag on a commit reachable from `main` can publish Stable. The publisher checks the remote tag before draft creation and again before publication. It checks the five uploaded names, sizes and SHA-256 digests and the draft notes before it makes the release public. It refuses an existing draft or release. After an interruption, inspect the draft and its run. Keep the tag. Remove only a confirmed incomplete draft before retrying that run. Never replace a public Stable release.

## Windows Actions controls

Leave the repository variable `SOLSTICE_WINDOWS_PUBLISH` unset to stage only. A manual run or `release-test-*` tag never publishes. Use manual runs on `main` for both channels. For Stable, keep `dry_run` on. Run `none` for a complete package and `tag-mismatch`, `missing-changelog` and `extra-file` for three expected stops. Check a clean Windows installation, portable ZIP and x64 VST3 in a host. Rehearse draft and Dev recovery with the local release fixtures, not production tags.

Before activation, protect `main`, restrict `v*` creation to maintainers, and block version tag changes and deletion. Restrict the `windows-stable` environment to `v*` tags and `windows-dev` to the `main` branch. Neither needs a reviewer. Test the Dev publisher's access to move `dev`. Deny that access to other actors. Do not assume the workflow token can bypass a tag rule. Keep publication off if the token lacks access. Check that the repository permits Actions attestations and artifact storage.

After rehearsal and separate approval of the settings, set `SOLSTICE_WINDOWS_PUBLISH` to `enabled` for future eligible pushes in `sabbour/solstice`. Do not replay historical runs. Each Windows build runs desktop tests with read access. It stages the channel's files, notes and a manifest with the run ID, commit, channel, package version, signing mode, names, sizes and SHA-256 hashes. A separate job verifies the same artifact ID and manifest digest and attests the installer, archives and manifest. Only the publication job gets release write access. It verifies the files again without running them.

Both workflows set `SOLSTICE_SIGNING: unsigned`. Missing or unsupported modes, including `signed` without a hosted provider, stop promotion. [Verify your download](site/guide/verify-download.md) explains SmartScreen, checksums and GitHub provenance. Attestations do not sign Windows executables. To stop automatic publication, unset the variable and inspect any active run before recovery. Staging stays available.

For a separate signed local release, keep automatic publication off. Authenticate Azure CLI and GitHub CLI on the release computer. Publish from the tagged checkout:

```powershell
./tools/release/publish-release.ps1 -ReleaseTag v<major>.<minor>.<patch>
```

The local publisher signs the app, helpers, VST3 binary, and installer. It verifies the signatures and creates checksums from the signed files before it creates a draft release.

## Rolling dev prerelease

The GitHub `dev` prerelease tracks the latest built commit on `main`. The Dev workflow runs a decision on every push to `main` inside the publication queue. It builds `x64-release` and runs its tests when changes need a build. A manual run from `main` always builds and stages that commit without publication.

The decision skips a build when the public release, Dev tag, updater record and installer identity agree. It compares the published commit with the push commit. It skips for the root README and Markdown pages under `docs/site`. It builds for site configuration, unknown history, incomplete releases, or any other change. It skips an older queued push when Git proves that the push is an ancestor of current `main`. The publisher still checks the latest `main` before it changes the release.

Dev uploads only `Solstice-dev-windows-x64-setup.exe`. GitHub creates the source downloads for the rolling `dev` tag. Dev packaging creates no portable ZIP or checksum file. The updater checks the GitHub installer ID, size and digest against the release record. The build decision ignores legacy source metadata. The package and app keep their version from `package.json`. Dev builds use commit-based notes instead of a changelog section.

### Build from Dev source

Use the commit-specific links in the release notes or in the installed `THIRD_PARTY_NOTICES.md`. The rolling tag can move after you download an installer. The links identify the Solstice, JUCE and doctest revisions for that installer. JUCE contains the VST3 SDK.

Install Git, Visual Studio 2022 Build Tools with the C++ workload, and Python 3 on `PATH`. Extract the Solstice archive. Extract JUCE and doctest into `_deps\juce-src` and `_deps\doctest-src` inside the extracted Solstice folder. Run these commands from that folder:

```powershell
$root = (Get-Location).Path
.\tools\dev.ps1 configure -Preset x64-release -ConfigureArgs @(
    "-DFETCHCONTENT_SOURCE_DIR_JUCE=$root\_deps\juce-src",
    "-DFETCHCONTENT_SOURCE_DIR_DOCTEST=$root\_deps\doctest-src"
)
.\tools\dev.ps1 build -Preset x64-release
.\tools\dev.ps1 test -Preset x64-release
```

The commit's `CMakeLists.txt` pins the ONNX Runtime and WebView2 packages by version and hash. The build downloads those packages. The repository contains the Windows installer recipe in `tools/release/solstice.iss`.

The Windows packaging scripts stamp the build from Git. To recreate an installer, check out the linked Solstice commit in Git. Check out the linked JUCE and doctest commits in the dependency directories instead of extracting their ZIP files. Install Inno Setup 6 and set `SOLSTICE_BUILD_CHANNEL` to `Dev` before configure. After the build, run this command to package without publishing:

```powershell
.\tools\release\test-package.ps1 -BuildDirectory build\x64-release -ReleaseTag dev -DevBuild -OutputDirectory release
```

The former Dev ZIP bundled Solstice, JUCE, doctest, and build instructions. The separate links depend on the upstream projects keeping those revisions available. Before enabling the new publication, confirm that this source delivery meets the corresponding-source requirements for the distributed binaries.

The pull request workflow is named `Build and test Solstice` and uses `.github/workflows/build-and-test.yml`. Its `PR build gate` runs for each pull request. A verified documentation-only change skips the Windows build and passes the gate. A failed or cancelled required build fails the gate.

Before rollout, inspect the renamed workflow state. A new workflow path can have a different enabled state from the disabled `native-ci.yml`. Update required status checks to use `PR build gate` after confirming its reported name. Port branches that change `native-ci.yml` must move their jobs into `build-and-test.yml` when they rebase. Do not restore the old workflow.

To publish a signed Dev build locally, stop automatic publication first. Install Inno Setup 6. Authenticate Azure CLI and GitHub CLI. Run from the latest `main` checkout:

```powershell
./tools/release/publish-dev.ps1
```

Use `-SkipBuild` to reuse an existing `x64-release` build. The script moves the `dev` tag and replaces the release assets. Run it from a clean tracked checkout at the latest `origin/main` commit.

The Dev and Stable publishers resolve relative build and output paths against `-RepositoryRoot`. An absolute output path stays unchanged.
Packaging rejects the checkout, its ancestors, and filesystem roots as output. It replaces only its named artifacts and keeps unrelated files.

Release builds stamp the standalone executable with `Stable`, `Dev`, or `Local`, its full version, and its full commit. Packaging checks the executable in the staged package, including when publication uses `-SkipBuild`.

The local publisher signs and verifies the app, helpers, VST3 binary, and installer before it reads the remote release. `-SkipBuild` still packages and signs. A signing or verification error stops publication.

The first Dev release stays a draft until the installer and tag agree. The publisher stages the installer under a commit-qualified name and checks its GitHub ID, size and digest. It rechecks `origin/main` and removes the old update offer before it replaces the installer. The next eligible publication also removes the old canonical Dev source ZIP. The publisher moves the tag and writes the final record. It leaves historical uploads alone. A legacy transaction marker stops publication for inspection.

There are no backups, transaction journals or rollback. A failed replacement can leave a missing link or incomplete release. Do not install from it. Inspect the failed run, the `dev` tag and the installer ID. Retry the failed job while its commit is the tip of `main`, or publish the next eligible push. The publisher reuses a matching installer and finishes the update. Review abandoned staging files separately. Never delete uploads by name pattern.

The publisher retries explicit transport failures for release reads and asset renames, up to three attempts each.
After an ambiguous rename, it reads the exact asset ID and target name before it repeats the rename.
It accepts an exact committed name and stops on conflicts, unknown names, or nontransport errors. It keeps the original rename error if the read fails.

## Prerelease versions

Keep all initial work under the GitHub `0.1.0` milestone. The app and ZIP name can show sequential prerelease versions:

- `0.1.0-alpha.1`: onboarding and native EXE/VST3 patching.
- `0.1.0-alpha.2`: exact preset core and reusable unwired UI controls.
- `0.1.0-alpha.3`: VST3 host and audible preview.
- `0.1.0-alpha.4`: control-to-preset editing and live reload.
- `0.1.0-alpha.5`: multi-Soundpack workspace and install.
- `0.1.0`: combined stable release.

These are application versions. They are not required GitHub labels or Git tags. Close the milestone when the stable release ships.

## Work visibility

GitHub keeps one `0.1.0` milestone. Numbered issue titles and feature labels show the next implementation order. The `next` label marks the current feature. Alpha strings are application version values, not GitHub labels and not required Git tags.
