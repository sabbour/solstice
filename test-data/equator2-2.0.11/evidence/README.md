# Equator2 2.0.11 field evidence

These batches give export evidence for the first V1 scalar fields. Each batch is a set of user-created exports from Equator2 2.0.11 and a `confirmed.json` file. The [Phase 4 design](../../../docs/design/phase-4-preset-wiring.md#confirm-the-field-facts-in-equator2) defines the method. The [Controlled Mutation Protocol](../../../docs/specs/PRESET_FORMAT.md#controlled-mutation-protocol) defines one change for each export.

## Parity ledger

`parity-ledger.csv` has one row for every field in `preset-schema/2.0.11.document.json`. Each row records its control, host proof, differential proof, family, context, evidence, owner, and next action.

Generate the ledger after a schema or proof change:

```powershell
python tools/schema/parity_ledger.py --write
```

Check the generated file and the focused failure cases:

```powershell
python tools/schema/parity_ledger.py --check
python tools/schema/test_parity_ledger.py
```

Print the complete field totals by campaign family:

```powershell
python tools/schema/parity_ledger.py --summary
```

The check fails on a missing field, a duplicate field, or an unknown proof status. The ledger combines the source, routing, effect, and modulation evidence from the differential campaign. The `f4edcbcb2e9746820daa246f0caae8ae354ae5e4` campaign manifest groups fields as `sources`, `filters`, `routing`, `effects`, `modulation`, `mpe`, and `global`.

Each case has one of the outcomes `silence-pass`, `metric-pass`, `audible-pass`, `mismatch`, or `blocked`. The [differential parity design](../../../docs/design/differential-parity.md#decide-the-case-outcome) defines them. A field is `field-blocked` when at least one case cannot run. A field is `field-mismatch` when at least one case differs and no case is blocked. Otherwise, a field is `field-audible-pass` when one case changes the Equator2 sound, `field-metric-pass` when the cases match without an audible change, and `field-silence-pass` when every case is silent on both engines. A silent case cannot give a field pass, because two silent engines also agree when both ignore the setting. A field keeps `untested` when no scalar evidence exists.

The `differential_harness` column names the harness that made the evidence. The historical family sweeps have the value `v1-asymmetric`. That harness gave Equator2 one silent block before the MIDI and Solstice none. It also used different MPE layouts, 256-frame windows, and the same `1/32768` floor for every metric. Measure these fields again with the symmetric harness. A native compile rejection remains a blocker because it occurs before the audio comparison.

The [42-case symmetric report](equator2-differential-symmetric-42.json) records the first full run of the cross-family manifest. Its [ledger input](parity-ledger-symmetric-input.json) links each case to exact schema field IDs. It keeps labels outside the schema separate and records the first failure of each case. A field can link to cases with different outcomes, so the outcome totals can overlap. These links identify case coverage. They do not replace the field sweeps or give a field pass.

The Equator2 2.5.2 run gave one silence pass, 40 mismatches, and one blocked case. The `global-master-level` case was blocked because the reference VST3 has no `Volume` parameter. The run links 19 of the 458 schema fields to cases. It proves no complete fields.

Generate the same input from the scalar report:

```powershell
python tools/schema/parity_ledger.py --symmetric-input test-data/equator2-2.0.11/evidence/equator2-differential-symmetric-42.json
```

All exports start from the user preset `init MPE`. Its bytes match `../init-mpe.equatorpreset`. The exports contain no samples, wavetables, or factory presets.

| Batch | Start preset | Fields | Exports |
| --- | --- | --- | --- |
| [mpe-init](mpe-init/README.md) | `init MPE` | Shared baseline and unchanged re-export | 2 |
| [mpe-init-filter-1](mpe-init-filter-1/README.md) | `mpe-init/00-baseline` | `Filter 1 Enabled` | 1 |
| [mpe-filter-1-on](mpe-filter-1-on/README.md) | `mpe-init-filter-1/02-filter-1-enabled-on` | `Filter 1 Cutoff`, `Filter 1 Type` | 19 |
| [mpe-init-amp-env](mpe-init-amp-env/README.md) | `mpe-init/00-baseline` | `Amp Envelope Attack`, `Decay`, `Sustain`, `Release` | 15 |
| [mpe-init-lfo-1](mpe-init-lfo-1/README.md) | `mpe-init/00-baseline` | `LFO 1 Frequency`, `LFO 1 Wave Shape` | 10 |
| [mpe-init-source-1](mpe-init-source-1/README.md) | `mpe-init/00-baseline` | `Source 1 Enabled`, `Level`, `Coarse`, `Fine`, `Pan` | 17 |
| [mpe-init-unison](mpe-init-unison/README.md) | `mpe-init/00-baseline` | `Source 1 Wavetable Unison`, `Source 2 Wavetable Unison`, with Equator2 save-back | 6 |

In every changed export, the changed bytes are the root `uuid` and the value tokens of the named fields. All other bytes match the start preset. The Attack exports also change the `Amp Envelope Decay` token.

The records give raw ranges, enum indexes, UI labels, and defaults. The records do not give the value text with a unit. Equator2 does not show that text in a form that the automation can read. The `hosts` list names only Equator2, which saved each export.

FX 1, the global settings, and the modulation weight are not in these batches yet.

## Structural fixtures

A structural fixture is a pair of exports, one before and one after a single Equator2 gesture that adds, removes, or moves records. These batches are the Slice A evidence of the [structural editing design](../../../docs/design/structural-editing.md#slice-a-fixtures). Equator2 2.5.1 saved each export.

| Batch | Start preset | Edits | Exports |
| --- | --- | --- | --- |
| [mpe-init-effect-defaults](mpe-init-effect-defaults/README.md) | `init MPE` | All 16 effect types in two saves, with no knob change | 2 |
| [mpe-init-effect-types](mpe-init-effect-types/README.md) | `init MPE` | Each of the 16 effect types, a type change, a change to Empty, and a slot selection | 22 |
| [mpe-init-effect-moves](mpe-init-effect-moves/README.md) | `mpe-init-effect-types/x01-select-slot3` | Route add and remove, a move to an empty slot, and a swap between lanes | 13 |
| [mpe-init-sources](mpe-init-sources/README.md) | `mpe-init-effect-moves/m13-route-remove-lfo1-bitcrusher-drive` | Wavetable choice and each transition among Wavetable, Sampler, Noise, and Granular | 6 |
| [mpe-init-keytracking](mpe-init-keytracking/README.md) | `mpe-init-sources/s02-source1-noise-to-wavetable` | Add and move a Keytracking point | 2 |
| [mpe-init-dangling-routes](mpe-init-dangling-routes/README.md) | `init MPE` | Routes to settings that a type change, a change to Empty, or a source switch removes | 5 |

[mpe-init-route-indexes](mpe-init-route-indexes/README.md) is not a pair batch. It gives the setting that each route destination index reaches, as the Equator2 MOD MATRIX shows it. `route-indexes.json` holds the readings and the table of effect indexes that the structural planner accepts.

Each batch has a `structural.json` file. Each entry in `pairs` names the before and after exports with SHA-256, the edit `kind`, and the Equator2 `gesture`. `tools/schema/structural_fixtures.py --write` computes the other facts of each pair from the bytes:

- `changedSpans` gives the byte range and the records of each change in the before and after export. A `CONNECTION` block is one record. The root `uuid` is a separate span.
- `addedParams` and `removedParams` give the `PARAM` records that the gesture adds or removes. A record that only changes its value is in `changedSpans`.
- `nativeDefaults` gives the values that Equator2 writes for a new effect type, a new source type, or a new route.
- `affectedRoutes` gives each `CONNECTION` that the gesture adds, removes, or moves, with its position in `MODMATRIX`.

`tools/repo/checks.ps1` runs `structural_fixtures.py --check`. The check fails if a fact is missing or does not match the export bytes. All bytes outside `changedSpans` are the same in each pair.

## VST3 structure readback

[host-vst3-structure](host-vst3-structure/README.md) loads edited copies of these fixtures in the Studio Player VST3 and reads back the structures: wavetable references, Keytracking points, Slide curves, and route order.

## VST3 effect readback

The [vst3-effect-readback](vst3-effect-readback/README.md) batch loads probe presets from `mpe-init-effect-defaults` in the ROLI Studio Player VST3 and reads the plugin state back. It gives the setting list, the defaults, the permitted ranges, and the steps of all 16 effect types. Its render checks give the mappings of the Utility Gain, EQ, Compressor Out Gain, Compressor Threshold, and Noise Gate Attack settings.

## VST3 help facts readback

[host-vst3-help-facts](host-vst3-help-facts/README.md) loads edited copies of `init MPE` in the Studio Player VST3 and compares the renders. It gives the evidence for the legacy fields, the mixer inputs, and the envelope times and slopes in the control help.
