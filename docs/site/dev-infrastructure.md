# Developer infrastructure

Solstice proves audio behavior, preset format preservation, and schema consistency with automated checks.

## Audio and format correctness

`FieldProof` verifies preset edits offline against `ROLI Studio Player.vst3`.

1. `FieldProof` loads the baseline preset into `ROLI Studio Player.vst3`.
2. It renders 96,000 frames (2 s at 48 kHz) twice and measures `noiseRms` as the repeat-load noise floor.
3. It writes the edited parameter value to the preset and loads the updated preset.
4. It renders 96,000 frames again and compares the output with the baseline render.

`FieldProof` checks three pass flags for each field:

- `readbackPass`: The plugin state readback matches the written value within 32-bit float tolerance.
- `clampPass`: Out-of-range values clamp to the declared field bounds.
- `renderPass`: The audio difference `rmsDelta` is greater than `1e-5` and greater than `4 * noiseRms`.

Solstice also verifies byte-identical no-op preset preservation. Opening and saving a preset without edits preserves all bytes, including unknown attributes and raw sections.

## Single-source schema and drift checks

Solstice generates its schema, documentation, and C++ control tables from a single source.

- `compile_schema.py` generates `preset-schema/2.0.11.document.json` and `docs/specs/CONTROL_MATRIX.md`.
- `compile_controls.py` generates `Baseline.cpp` and `ControlCatalog.cpp` from the schema definitions.

Two automated checks block mismatched builds when generated files drift from the source:

- The `solstice_verify_schema` build target runs during compilation and fails the build if generated files drift.
- `tools/repo/checks.ps1` verifies generated schema files, structural fixtures, and route indexes before a pull request merges.
