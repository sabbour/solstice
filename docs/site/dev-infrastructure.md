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

Solstice generates its schema, documentation, and C++ control tables from structured data and evidence.

- `compile_schema.py` generates `preset-schema/2.0.11.document.json` and the `docs/specs/CONTROL_MATRIX.md` reference from schema data, control groups, and evidence.
- `compile_controls.py` generates `ControlCatalog.cpp` from the schema, control groups, and help descriptions. `compile_baseline.py` generates `Baseline.cpp` from the schema and baseline preset.
- Layout and geometry test fixtures live under `tests/ui`. Update these fixtures when the editor or help layout contract changes.

Two automated checks catch mismatches:

- The `solstice_verify_schema` build target checks the schema during compilation.
- `tools/repo/checks.ps1` also checks the control matrix and field value references, structural fixtures, and route indexes.
