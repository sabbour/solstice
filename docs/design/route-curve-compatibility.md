# Native compatibility for modulation routes and MPE Expression curves

Issues: [#294](https://github.com/sabbour/solstice/issues/294), [#295](https://github.com/sabbour/solstice/issues/295), and [#296](https://github.com/sabbour/solstice/issues/296) in [#286](https://github.com/sabbour/solstice/issues/286).
Specs: [Preset format](../specs/PRESET_FORMAT.md#modulation-and-curves) and [Solstice synth engine](../specs/SYNTH_ENGINE.md#route-and-expression-curves).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

Musicians can play older presets that keep empty modulation slots, bend a route, or use a vertical step in an Expression curve. The editor keeps the original curve bytes. A failed load leaves the previous sound active.

## Starting point

The [library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) groups files by their first error. These examples identify the failing records in the installed library:

| Issue | Files | Example | Record |
| --- | ---: | --- | --- |
| #294 | 2 | Hunter Killer, `2.0.9` | Route 1 connects `Lift 1:0` to `No Modulation:0`. Other routes put the empty endpoint at the source. |
| #295 | 49 | Trigger Happy, `2.0.9` | Route 38 connects `Macro:4` to `Effect 7:3`. The first `coef` is `0.8292682766914368`. |
| #296 | 64 | Amazon Gold Texture, `2.0.6` | Points 2 and 3 of `LIFT0` share X. The curve has four points. |

The [route index batch](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) maps effect index 3 to Bitcrusher Tone. Trigger Happy uses Simple Delay in slot 7. Acceptance of that inherited curve cannot prove an audible bend. A generated preset with a live destination provides that test.

On `655831ff`, `preset::parse` keeps ordered nodes and optional coefficients. `upgradeTo2011` carries the original endpoint pairs into the working document. In `src/synth/RuntimePreset.cpp`, `inheritedBaseSetting` expects a real destination. In `src/synth/Modulation.cpp`, `compileModulationCurve` rejects nonzero route coefficients and equal X values. The evaluator already uses the left coefficient and the first matching interval.

[PR #285](https://github.com/sabbour/solstice/pull/285) proposes a shared curve validator and inherited empty slots. Its empty endpoint check accepts unknown opposite IDs. Its empty curve branch skips duplicate detection. The implementation must keep both checks. The audit after integration determines which files still fail.

## Keep playback separate from editing

`PresetDocument` owns the input bytes, spans, and endpoint history. The parser reports missing attributes and bad decimal text at the affected span. A missing or duplicate curve wrapper must not turn a damaged connection into an empty route. Unknown attributes and unrelated blocks stay opaque. The parser must not infer a destination from a name prefix or use a standard XML writer.

The compiler borrows the document on the worker thread. It checks the stored count before it selects live routes. For each connection, it checks the endpoint pair, numbers, curve shape, and duplicate pair before it omits an empty slot. A placeholder has no destination field to resolve and no source value to evaluate. Substitution of a zero source value fails because a curve can return a nonzero value at zero.

The compiler copies validated points and weights into `RuntimePreset`. The audio thread reads fixed storage without parsing, allocation, or locks. `compileMpeCurves` keeps its identity and Slide conversion paths. Route and Expression compilation share one point validator. It checks ranges and X order before conversion to float so rounding cannot hide an invalid token.

The evaluator finds the first point at or above the input. An exact match returns that point directly. For a greater input, the search passes the entire run of equal X values.

The [Expression edit plans](../specs/PRESET_EDITING.md#change-the-preset-structure) retain their stricter rules for interior points. Import does not grant ownership of an unknown node line. A plan that cannot preserve it fails without a new revision. The compiler never writes a converted Slide coordinate, an implied zero, or an inheritance flag into the file.

## Build order and tests

Slices A and B can start together. They cover separate decisions in the route compiler and the curve evaluator. Slice C uses both because a file can contain several of these cases.

```text
A  Empty slots and byte preservation ──┐
                                       ├── C  Installed library audit and render
B  Bends and vertical steps ───────────┘
```

### A. Empty slots and byte preservation

Extend `tests/preset/PresetParserTests.cpp` and `tests/synth/SourceProcessorTests.cpp` with generated documents. Use the existing upgrade fixtures and `GeneratedAssets`. The comparisons distinguish the stored connections from the live route count.

| Input or action | Expected result |
| --- | --- |
| Upgrade each version from `2.0.6` through `2.0.10` with both Hunter Killer endpoint forms and a supported Glide route. Use weights `0.75` and `-0.5` and constant Y of `1` on the empty slots. | Three stored routes, one live Glide route. Both channels match the render without the two slots, sample for sample. Glide still changes pitch. |
| Change an unrelated parameter, undo, then reopen the saved `2.0.11` copy. | The edit keeps both inherited pairs. Undo restores all bytes. Reopen checks current routes and rejects the first placeholder as `UnsupportedRoute`. |
| Add or retarget a route to the placeholder after upgrade. Try `No Modulation:1`, `no modulation:0`, two placeholders, an unknown source, and `Source 99:1` opposite a placeholder. | The planner refuses unsupported destinations. A supplied new pair or invalid pair fails compilation as `UnsupportedRoute`. |
| Use an empty route curve with `-0.0` on a supported pair. Repeat with weight `1`, one node, or an invalid populated curve at zero weight. | The first case has no live route. The other cases give `UnsupportedCurveShape`. |
| Duplicate an empty pair, exceed 128 stored routes, or give an inherited placeholder `coef="1.1"`. | `DuplicateRoute`, `RouteLimitExceeded` at route 129, or `UnsupportedCurveShape`, respectively. The route diagnostic gives the original one-based position and both IDs. |
| Omit `dest`, omit a route or Expression node's `y`, or supply `coef=""`. Break a closing tag or omit a route wrapper. | The parser reports `invalid-connection`, `invalid-node` or `invalid-expression-node`, `invalid-number`, or a structural error. No candidate replaces the accepted sound. |
| Keep CRLF, unknown attributes and blocks, repeated X, an omitted final coefficient, and a three-node route with `coef="-0.25"`. | No-edit output matches the input. Upgrade and an unrelated edit preserve each complete route and Expression block. A weight edit changes its token alone. Removal of the three-node route stays blocked. |

### B. Bends and vertical steps

Replace the zero-only route assertions in `SourceProcessorTests.cpp`. Run these vectors through both the route and Expression paths. Use an absolute tolerance of `0.000001` for interpolated values and exact comparisons at stored points.

| Input or action | Expected result |
| --- | --- |
| Use `(0,0)` to `(1,1)` at input `0.5` with left coefficients `-1`, `-0.5`, absent, `0`, `0.5`, `1`. | Outputs are `0.840896415`, `0.707106781`, `0.5`, `0.5`, `0.25`, `0.0625`, respectively. |
| Use `(0,0), (0.5,1), (1,0)` with middle coefficient `0.5`, input `0.75`, and weight `-2`. | Curve output `0.75`, weighted offset `-1.5`. The first segment remains linear. |
| Use `(0,0), (0.5,0), (0.5,1), (1,1)`. Evaluate at the adjacent floats below and above `0.5` and at `0.5` itself. | Below gives `0`, equality gives `0`, and above gives `1`. |
| At X `0.5`, use Y values `1, 0.75, 0` between `(0,0)` and `(1,1)`. Set the last repeated point's coefficient to `0.5`. | Inputs `0.25`, `0.5`, `0.75` give `0.5`, `1`, `0.25`. The vertical coefficients do not affect the result. |
| Use `(0,1), (0,0), (1,0), (1,1)`, then `(0.5,1), (0.5,0)` alone. | Inputs `-1, 0, 0.5, 1, 2` give `1, 1, 0, 0, 1` for the first curve and `1, 1, 1, 0, 0` for the second. |
| Try 2, 16, 1, and 17 points. Try decreasing X, coordinates outside the family range, nonfinite inputs to the validator, and coefficients `-1.01` and `1.00000001`. | Counts 2 and 16 pass with valid points. All invalid cases fail, including a bad final coefficient. The compiler returns no partial runtime preset. |
| Compile all four instances of each family with empty curves and repeated X. Put a Slide step at relative X `0` or absolute X `0.5`. | Empty curves give identity. Both mode conversions preserve the step and its first Y at equality. A Slide start at `-0.5` fails. |
| Feed Strike `0.5` through a straight segment from `(0,0)` to `(1,0.5)` and a unit route with `coef="0.5"` and weight `0.5`. | The Expression output is `0.25`. The route adds `0.03125` to Filter 1 Cutoff before the limit. |

Render the Strike case at MIDI velocity 64 with Filter 1 active and its base cutoff at `0.25`. Compare the output with the same preset at zero route coefficient. The samples must differ. The exact `0.5` input belongs to the numeric test because Strike expands MIDI velocity to 14 bits.

Keep the allocation test for curve evaluation. Exercise a bent segment and a repeated X in that test. In the desktop and plug-in diagnostics tests, put a bad route after a valid slot. Check the original route number, both IDs, and continuous audio from the accepted preset. A bad `LIFT0` with valid envelope settings must report an Expression error, not an envelope error.

### C. Installed library audit and render

Run the focused targets and the common audit from [PR #284](https://github.com/sabbour/solstice/pull/284) on the integrated revision:

```powershell
ctest --preset x64-release -R '^solstice_tests_(preset|synth|host|plugin|host_local_presets)$' --output-on-failure
python tools\preset_audit.py
```

Match each installed file by path and source version, not just its name. Include both Hunter Killer and Trigger Happy variants and the `2.0.6` Amazon Gold Texture. Compare no-edit bytes in memory and leave the installed files untouched. The original audit stops after compilation and asset resolution. A compatibility pass also requires a successful native render of that same document with the required local assets.

Use the render in `tests/host/LocalPresetTests.cpp`: 94 stereo blocks of 512 frames at 48 kHz. Play note 60 on channel 2 at velocity 100 at the start of block 0. Release it at the start of block 47. Require finite samples and combined RMS above `0.0001`. Compare Hunter Killer with an in-memory copy without the placeholders. Both renders must match sample for sample.

Report the first remaining failure for each file. Missing assets, skipped tests, and a different first error do not count as passes. Rerun the full audit after the curve changes merge. Keep factory presets and audio local.

## Not in this phase

The source issues #290 through #293 own live source behavior. Issue #283 owns legacy field aliases. This phase does not convert `1.x` routes with `mapping`, change envelope slopes, or add curve editing gestures.
