# Solstice Native Versioning

The application package version starts at `0.1.0`.

## Source of truth

Changesets updates `package.json`. The app and ZIP name use the full package version. CMake and the Windows executable resource use its numeric `major.minor.patch` part. The [Phase 6 design](design/phase-6-ci-release.md#give-native-builds-one-version-source) adds this connection.

## Validation

- `version:plan` lists pending Changesets.
- `version:apply` updates `package.json` and `CHANGELOG.md`. CMake reads the updated package version at configure time.
- The release commit includes the matching package version in `package-lock.json`.
- The native CTest suite compares the executable resource with the numeric part of the package version.
- Stable release tags use `v<major>.<minor>.<patch>` and match `package.json`.
- Closing the `0.1.0` milestone requires one tag, one changelog section, and all milestone issues closed.

## First stable release

The package and changelog start at `0.1.0`. For the first release, add the pending Changeset notes to that existing changelog section. Remove the entries that the commit includes. Apply later version changes with `npm run version:apply`.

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
