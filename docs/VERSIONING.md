# Solstice Native Versioning

The application package version starts at `0.1.0`.

## Source of truth

Changesets updates `package.json`. The CMake configure step reads `package.json` as JSON and passes the parsed semantic version to the JUCE application as `PROJECT_VERSION`, CMake `project(VERSION ...)`, Windows `VERSIONINFO`, and release artifact names.

## Validation

- `version:plan` lists pending Changesets.
- `version:apply` updates `package.json`, `CHANGELOG.md`, and the native release metadata at configure time.
- CI fails if the package version does not match the configured native version.
- Release tags use `v<major>.<minor>.<patch>`.
- Closing the `0.1.0` milestone requires one tag, one changelog section, and all milestone issues closed.



## Prerelease versions

Keep all initial work under the GitHub `0.1.0` milestone. The application can report sequential prerelease versions in release metadata and installer filenames:

- `0.1.0-alpha.1`: onboarding and native EXE/VST3 patching.
- `0.1.0-alpha.2`: exact preset core and reusable unwired UI controls.
- `0.1.0-alpha.3`: VST3 host and audible preview.
- `0.1.0-alpha.4`: control-to-preset editing and live reload.
- `0.1.0-alpha.5`: multi-Soundpack workspace and install.
- `0.1.0`: combined stable release.

These are application versions. They are not required GitHub labels or Git tags. Close the milestone when the stable release ships.


## Work visibility

GitHub keeps one `0.1.0` milestone. Numbered issue titles and feature labels show the next implementation order. The `next` label marks the current feature. Alpha strings are application version values, not GitHub labels and not required Git tags.
