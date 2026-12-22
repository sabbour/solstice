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

The check fails on a missing field, a duplicate field, or an unknown proof status. The [42-case symmetric report](equator2-differential-symmetric-42.json) supplies the current case outcomes. The [ledger input](parity-ledger-symmetric-input.json) links each case to exact schema field IDs. It keeps labels outside the schema separate.

The ledger records all five outcome counts for each field with a v2 link. The primary outcome follows this order: `blocked`, `mismatch`, `audible-pass`, `metric-pass`, and `silence-pass`. The [differential parity design](../../../docs/design/differential-parity.md#decide-the-case-outcome) defines these outcomes. The outcome describes linked cases and leaves each field unproven. A field claim requires one actual value mutation in an active reference context and an audible control that changes for that mutation.

The `differential_harness` column names the harness that made the primary outcome. For a v2 row, `historical_evidence_file` keeps the links to v1 scalar files. A row without a v2 link keeps its `v1-asymmetric` or `untested` status. The asymmetric results differ in pre-roll, MPE setup, window size, and tolerance rules. Measure those cases again with v2.

The [earlier source sweep](equator2-source-differential-baseline.json) and [latest source sweep](equator2-source-differential.json) retain the source results before integration. The [routing baseline](equator2-routing-differential-baseline.jsonl) and [filter and mixer run](equator2-routing-differential-filter-mixer.jsonl) retain the fixed routing recipes. The [effect evidence](equator2-differential-effects/README.md) retains the 556 frozen input hashes and the isolated transfer measurements.

Generate the same input from the scalar report:

```powershell
python tools/schema/parity_ledger.py --symmetric-input test-data/equator2-2.0.11/evidence/equator2-differential-symmetric-42.json
```

## Fleet acceptance at `b6483038`

The x64 Release build passed at commit `b64830387529eb5c683d5c8d9d0edd7d35319bec`.
The portable `host_effect_matrix` test rebuilt all 556 frozen effect fixtures.
The native compiler accepted 556 fixtures and rejected none.
The test passed 17,321 assertions.
The `host_source_matrix`, `host_route_398_width`, and `host_route_398_fm` tests passed.

The ledger check passed with 458 unique field rows.
The ledger unit test passed all 12 tests.
The installed preset audit passed 2,284 of 2,434 paths and failed 150 paths.
It found no unsupported path.
All 1,759 Equator2 paths passed.
The Equator1 formats passed 525 of 675 paths and failed 150 paths.
All 2,434 installed presets kept their original bytes.
The installed `Sychronized` preset rendered finite audio, produced signal, and kept exact bytes.

The 150 Equator1 failures are the open installed-compatibility work for #380.
The largest groups are 85 named-wavetable lookups, 20 Keytracking-to-Sampler Level routes, and 8 Keytracking-to-Oscillator Level routes.
The remaining groups cover Keytracking routes, three invalid decimal tokens, and three inaudible renders.

Three blockers remain for #237:

- #271 still needs the clean 150-case and 395-pair source campaign.
- #398 still has open live-route, source-index, feedback, and per-note effect modulation work.
- #380 owns the 150 Equator1 audit failures.

## Six-slot source comparison

Run `python tools\differential\parity_run.py --filter source-matrix --no-web-audio` on the installed host. The runner rebuilds the 124 source presets and checks their original SHA-256 hashes. The [slot hashes](equator2-source-slots.json) cover each source type in slots 2 through 6 and a disconnected Dry send in all six slots. The complete comparison needs 150 cases, 16 load-order anchors and 395 aligned stereo pairs.

The Granular Sampler Index probe used the original three preset hashes and the same six MIDI events after the MPE setup. Each engine rendered three times per index at 48 kHz. Equator2 2.5.2 returned the requested controls and routes, but all nine reference renders were silent. The two anchors produced audio. Solstice repeated exactly at each index. These three mismatches leave the pitch and level comparison open.

| Index | Equator2 RMS | Solstice RMS | Left RMS | Right RMS | Peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0 | 0 | 0.09113025 | 0.09744996 | 0.08433830 | 0.52012163 |
| 0.5 | 0 | 0.05296719 | 0.05337653 | 0.05255467 | 0.36120388 |
| 1 | 0 | 0.10749033 | 0.12214118 | 0.09049792 | 0.44175968 |

## Symmetric campaign results

The [v2 run](equator2-differential-symmetric-42.json) compares Equator2 2.5.2 with the native Solstice processor. The `global-master-level` case uses ROLI Studio Player 1.4.1. Case IDs match the initial run at `5b2384c`. The Wavetable case now uses MIDI note 36, C2, instead of the initial middle C. The Granular case uses the controlled `t03-source1-noise-to-granular.equatorpreset` asset set: instrument `cb273f52-b8b0-4a0b-af1f-beb53bfba576` and 43 audio files. All six anchors give zero load-history spread in both engines.

| Outcome | Cases | Example |
| --- | ---: | --- |
| Silence pass | 1 | Mixed routing: all six peaks are `0`, below `1/32768`. |
| Metric pass | 13 | Direct Dry: onset is `1152` and `1088` frames. The difference is `64` frames, equal to its tolerance. |
| Audible pass | 28 | Utility Gain: loud level is `−49.120882` and `−49.523957` dB. The difference is `0.403075` dB, below `1.380649` dB. Equator2 moves `14.703639` dB from its control, above `1.054245` dB. |
| Mismatch | 0 | No case. |
| Blocked | 0 | No case. |

For each metric, the difference is the absolute difference of the two means. The [tolerance formula](../../../docs/design/differential-parity.md#decide-the-case-outcome) adds repeat spread or one standard error per independent render, both load-history terms, and the metric floor. Deterministic noise windows use their observed range. The floors stay at `0.05` dB for levels, `0.25` dB for shapes and stereo ratios, and `64` frames for onset.

The campaign has 28 audible passes, 13 metric-only passes, and one silence pass. It has no mismatch or block. These are 42 case outcomes, not 42 behavior proofs or 42 field proofs. The six source cases, 15 filter cases, six routing cases, five effect cases, modulation cases, MPE cases, and global cases cover campaign contexts. Master Level remains outside the preset schema. Studio Player records its actual live readback. The native default master is 1.0. `global-master-level` stays metric-only because its control and anchors use Equator2 2.5.2, not Studio Player. The ledger links 19 of the 458 IDs to v2 cases, and zero fields are proven by this input. The ledger keeps historical v1 links.

With the x64 Release build of `solstice_tests_host_differential` ready, run from the repository root:

```powershell
$env:SOLSTICE_DIFFERENTIAL_OUTPUT = Join-Path (Get-Location) 'build\x64-release\equator2-differential-symmetric-42.json'
python tools\differential\parity_run.py
ctest --preset x64-release -R '^(solstice_tests_(synth|host)|host_effect_matrix)$'
```

The runner builds the proof executable, then writes each campaign run to a new folder `<UTC time>Z-<Git revision>` in `%USERPROFILE%\Documents\SolsticeParityWavs`.
Use `--root` to select a different folder. If the run folder exists, the run stops and does not overwrite it.
The run folder has a 32-bit float stereo WAV pair for each render of each case and anchor. Each pair uses the same post-latency trim that the metrics use.
Each run record keeps the full-render SHA-256 and the SHA-256 of the written trimmed WAV data payload.
The index records the exact run sequence from 1 through each row's pair count. The report tool checks both payload hashes and the pair count.
The run folder also has `campaign.json`, `index.json`, and `report.html`. The local report path is `<run folder>\report.html`. The public report path is `<run folder>\public\index.html`. The report has one row for each case and anchor, with the outcome, the first failed metric or the blocker, and the A and B audio links.
A case that stops before both engines render aligned audio shows `No audio`.
The runner needs ffmpeg on `PATH`, or `--ffmpeg PATH`. ffmpeg writes a 320 kbps MP3 copy of each WAV file next to the WAV file. The report players use the MP3 files, and the plots use the WAV files.
The `public` folder is a public-safe copy of the report. Its source allowlist contains White Noise, Pink Noise, and Crackle Noise. It excludes every row with asset metadata, unknown provenance, or missing asset metadata. It has the MP3 and analysis files of included rows and no WAV, campaign JSON, or excluded file. Its page gives the number of rows that it leaves out and the reasons. `--no-web-audio` writes only `report.html`, and its players use the WAV files.
To write the reports again for a run folder, run `python tools\differential\parity_report.py <run folder>`.
`SOLSTICE_DIFFERENTIAL_OUTPUT` writes a second copy of `campaign.json`.
To run part of the campaign, add `--filter` with a case ID or family. The runner ignores an old `SOLSTICE_DIFFERENTIAL_FILTER` value.
The repository does not store these files. Do not commit, upload, or publish the WAV files, the MP3 files, or the `public` folder.

The full campaign exits `0` after the exact 42 cases, six anchors, 136 pairs, and status counts pass. A mismatch, block, identity error, index error, or payload hash error gives a nonzero exit. The portable fixture test matches all 556 frozen preset hashes across 146 settings. The native compiler accepts 556 and rejects zero. Compile acceptance does not show sound parity.

## Export batches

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
