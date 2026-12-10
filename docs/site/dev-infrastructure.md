# Developer infrastructure

Solstice uses automated checks, offline audio proofs, generated schemas, and deterministic UI tests to verify every change.

## Real-host VST3 audio and readback proofs

`FieldProof` verifies preset edits against the real `ROLI Studio Player.vst3` plugin offline.

1. `FieldProof` loads the baseline preset into `ROLI Studio Player.vst3`.
2. It renders 96,000 frames (2 s at 48 kHz) twice and measures `noiseRms` as the repeat-load noise floor.
3. It writes the edited parameter value to the preset and loads the updated preset.
4. It renders 96,000 frames again and compares the output with the baseline render.

`FieldProof` checks three pass flags for each field:

- `readbackPass`: The plugin state readback matches the written value within 32-bit float tolerance.
- `clampPass`: Out-of-range values clamp to the declared field bounds.
- `renderPass`: The audio difference `rmsDelta` is greater than `1e-5` and greater than `4 * noiseRms`.

## Single-source schema and control generation

Solstice generates its schema, documentation, and C++ control tables from a single source.

- `compile_schema.py` generates `preset-schema/2.0.11.document.json` and `docs/specs/CONTROL_MATRIX.md`.
- `compile_controls.py` generates `Baseline.cpp` and `ControlCatalog.cpp` from the schema definitions.
- The `solstice_verify_schema` build target runs during compilation and fails the build if generated files drift.

## Local host acceptance

Run `tools/host-acceptance.ps1` from a clean checkout before submitting host changes.

```powershell
./tools/host-acceptance.ps1 -Preset x64-debug
```

The script verifies the SHA-256 hashes of the local ROLI binaries and original backups. It builds the selected preset and runs the `realhost` CTest suite with `SOLSTICE_REAL_HOST=1`. CTest skips `realhost` targets when `SOLSTICE_REAL_HOST` is not set to `1`. The script writes `report.json`, logs, and scalar host evidence to `build/<preset>/host-acceptance/`.

## Deterministic UI gallery and layout contracts

Solstice tests UI structure and rendering without manual inspection.

- `solstice_tests_ui_layout_contract` compares every live page component tree against the control tables in `docs/specs/EDITOR_UI.md`, `docs/specs/PRISM.md`, and `docs/specs/HELP.md`.
- `solstice-component-gallery` renders every screen and state at canonical size and 75% scale for visual snapshot comparison.
- Tests run headless by default. Set `SOLSTICE_DESKTOP_TESTS=1` to run native Windows desktop integration tests.

## Repository checks and release pipeline

Run `tools/repo/checks.ps1` before opening a pull request.

```powershell
./tools/repo/checks.ps1 -Base origin/main
```

The script verifies generated schema files, structural fixtures, route indexes, and headless test rules. It runs `validate_assets.py` to check SVG and icon assets. It also runs the changed-prose check against `origin/main`.

Before committing docs or user-facing text, run `cya_scan.py` to catch hedges and fine print.

```powershell
python $env:USERPROFILE\.copilot\skills\dehedge\scripts\cya_scan.py <files>
```

The release pipeline packages, signs, and distributes Windows x64 builds.

- `tools/release/package.ps1` stages the executables and licenses, validates the ZIP allowlist, builds the installer, and packages the pinned source archive.
- `tools/release/sign.ps1` signs executables and the installer using SignTool and Azure Trusted Signing.
- `tools/release/solstice.iss` compiles `Solstice-<version>-windows-x64-setup.exe` with Inno Setup 6.
