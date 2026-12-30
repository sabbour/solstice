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

The release workflow stops when the tag, package version, changelog, or ZIP contents do not match. The workflow stages the artifacts for a local publisher.

Authenticate Azure CLI and GitHub CLI on the release computer. Publish the signed release from the tagged checkout:

```powershell
./tools/release/publish-release.ps1 -ReleaseTag v<major>.<minor>.<patch>
```

The local publisher signs the app, helpers, VST3 binary, and installer. It verifies the signatures and creates checksums from the signed files before it creates a draft release.

## Rolling dev prerelease

The GitHub `dev` prerelease tracks the latest commit on `main`. The dev workflow builds `x64-release` and runs its tests before publication. It runs on code and workflow changes on `main` and supports manual runs from `main`. It skips Markdown and `docs/` changes.

The release contains `Solstice-dev-windows-x64-setup.exe`, `Solstice-dev-windows-x64.zip`, their `.sha256` files, and `Solstice-dev-source.zip`. Earlier installer assets remain under commit-qualified and backup names. The installer stays outside the ZIP. The release notes name the packaged commit. The package and app keep their version from `package.json`. Dev builds use commit-based notes instead of a changelog section.

To build and publish the same artifacts locally, install Inno Setup 6. Authenticate Azure CLI and GitHub CLI. Run from the latest `main` checkout:

```powershell
./tools/release/publish-dev.ps1
```

Use `-SkipBuild` to reuse an existing `x64-release` build. The script moves the `dev` tag and replaces the release assets. Run it from a clean tracked checkout at the latest `origin/main` commit.

For a fresh build, the local Dev publisher runs the full test suite after it verifies the signed ZIP and installer.
The stamp test launches the signed app from the extracted ZIP. It also checks that signature verification rejects the unsigned build output.
If a test fails, the publisher stops before it replaces local artifacts or updates GitHub.

The Dev and Stable publishers resolve relative build and output paths against `-RepositoryRoot`. An absolute output path stays unchanged.
Packaging rejects the checkout, its ancestors, and filesystem roots as output. It replaces only its named artifacts and keeps unrelated files.

Release builds stamp the standalone executable with `Stable`, `Dev`, or `Local`, its full version, and its full commit. Packaging checks the executable in the staged package, including when publication uses `-SkipBuild`.

The publisher signs and verifies the app, helpers, VST3 binary, and installer before it reads the remote release. The checksums use the final signed ZIP and installer bytes.

The first Dev release stays a draft until all five assets, the tag, and the release record agree.
The publisher stages the installer, ZIP, source archive, and both checksums under commit-qualified names without replacing canonical assets.
It verifies each staged asset by its GitHub ID, size, and SHA-256 digest. A retry reuses exact matching staged assets.
The publisher stores the prior asset IDs, tag, and release record in a temporary journal asset for recovery.
It recovers any interrupted publication before it stages a newer commit. It keeps temporary files in its own directory and preserves unrelated output files.
It renames previous assets to permanent backup names and restores the canonical names before it moves the tag and writes one final record.
If a mutation fails, the publisher reads GitHub and Git again. It finishes a verified publication or restores the prior assets, tag, and record.
The previous asset IDs and bytes remain available. The publisher removes the journal after it verifies the result.
If journal cleanup fails after publication, a retry keeps the completed release and removes the journal before it starts a newer commit.

The publisher retries explicit transport failures for release reads and asset renames, up to three attempts each.
After an ambiguous rename, it reads the exact asset ID and target name before it repeats the rename.
It accepts an exact committed name and stops on conflicts, unknown names, or nontransport errors. It keeps the original rename error if the read fails.
If rollback cannot recover, it keeps the journal for the next run. The five canonical names change in separate GitHub requests, so a short transition remains unavoidable.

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
