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
| Duplicate an empty pair, exceed 256 stored routes, or give an inherited placeholder `coef="1.1"`. | `DuplicateRoute`, `RouteLimitExceeded` at route 257, or `UnsupportedCurveShape`, respectively. The route diagnostic gives the original one-based position and both IDs. |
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

The source issues #290 through #293 own live source behavior. Issue #283 owns legacy field aliases. The import phase leaves `1.x` routes with `mapping` and envelope slopes unchanged.

## Shared editor follow-up

The [core editor](../specs/EDITOR_UI.md#connect-an-mpe-gesture) lets musicians inspect and edit every connection from a gesture without a search through the matrix. The desktop application and Solstice VST3 share one dialog and one preset edit path. This follow-up uses the playback contract from the import phase.

### Reference images

The user supplied these references with the editor request. The image ID and the order of the four connection screenshots identify the evidence without copies in Git.

| Reference | Behavior |
| --- | --- |
| `b7689c` | The marked points and bend handles distinguish a node move from a change to the outgoing curve. |
| MPE connections, screenshot 1 of 4 | At least five live rows have different destinations and individual `Edit` and `DELETE` controls. |
| MPE connections, screenshots 2, 3 and 4 of 4 | The gesture title, transfer preview, destination choices, signed amounts and bottom add row define the common source dialog. Press includes Amp Envelope Level and Filter 1 Cutoff. |
| Modulation workspace, screenshot 1 of 2 | The searchable matrix groups the rows by source. The last row shows both empty selectors and the Add action. |
| Modulation workspace, screenshot 2 of 2 | The transfer card occupies the route area. Its graph, endpoint handles, title and toolbar keep the route context visible. The icons alone leave the file format open. |

### Share the matrix and transfer card

Extend the existing `ModulationConnectionModel` in [ModulationEditor.h](../../src/ui/panels/ModulationEditor.h) with the revision, original index, stored pair, amount scale, trace and permissions. The shared editor builds each row once on the message thread. [WorkspaceRegistration](../../src/editor/registrations/WorkspaceRegistration.cpp) and [ModulationPopupRegistration](../../src/editor/registrations/ModulationPopupRegistration.cpp) use the same rows. The stored weight remains separate from the signed display amount.

In [LowerWorkspace](../../src/ui/panels/LowerWorkspace.cpp), reuse `MatrixRow` and `matrixViewport`. `WorkspaceView` keeps the query, group choices, viewport anchor, draft endpoints, focused pair and control, and open card. Search produces a list of visible row references. Group order follows the first stored occurrence. A hidden row keeps its identity. Group selection never writes `EditorPanelState::activeSource`.

After a model refresh, restore focus by the stored pair and control. A checked endpoint replacement supplies the new pair. A missing or ambiguous pair closes the card. Move focus to a remaining control after the callback returns so a row cannot delete its own sender. A new document drops all old row references. Every edit carries the original revision, index and pair through `PresetWiring`. A stale action refreshes the model without a write.

Use one transfer card around `CurveGraph` in the matrix and both pop-up modes. Its model includes both labels, signed amount, selected point, trace and action permissions. The owner hides the covered controls from keyboard navigation and accessibility. The card emits typed point, bend, reset, copy and close actions. The editor copies the ordered normalized triples to the clipboard as text. A clipboard failure reports the error without touching the document. The file buttons send one selected-route action. It carries the revision, generation, index and stored endpoint pair. The shared editor rechecks that selection before and after the chooser. The existing codec reads the file, and the existing route replacement plan writes only the curve in one undo step.

Reset uses one checked curve replacement plan. It refuses a replacement that loses opaque bytes. The editor holds a preview by pair and revision until cancel or acceptance. Reject stale preview acknowledgments before updating the graph or ring. The [matrix contract](../specs/EDITOR_UI.md#open-the-transfer-function-card) defines focus, cancellation and view changes.

### Edit one ordered set of routes

The existing [source projection](../../src/editor/registrations/ModulationPopupRegistration.cpp) filters document connections in order. Right-click and Shift+F10 on a gesture capture the opener, gesture and selected lane. The shared editor opens [ModulationPopup](../../src/ui/panels/ModulationPopup.h) in source mode through `AppShell`. This keeps focus and dismissal inside the existing modal path.

Each row carries the document revision, original connection index and both stored endpoint IDs. A filtered row number cannot identify a document connection. The model also supplies the preview trace, destination choices, amount scale, signed amount and edit permissions. A scrollable viewport reveals the focused control. The title, close `X` and bottom draft stay reachable as the row count grows.

The view keeps focus, scroll position, the open graph and the pending choice. It sends one typed `ModulationPopupAction` for each route operation. A slider or curve drag sends preview values and one commit. The dialog never evaluates a transfer curve, edits preset bytes or writes audio.

On Add, the registration builds a typed route draft from the captured source and selected destination. It contains the revision, a macro index or MPE dimension and lane, the destination instance and parameter, signed weight and identity curve. The displayed +50% gives `weight = 0.5 / amountScale`. The initial points are `(0,0,0)` and `(1,1,0)`. Selecting a destination alone creates no connection.

The desktop [app/PresetWiring](../../src/app/PresetWiring.h) extends the shared [editor/PresetWiring](../../src/editor/PresetWiring.h). Both products use the shared message-thread implementation to validate the draft and dispatch one checked edit through `EditorEngine`. The desktop wrapper stays out of the plug-in. `compileRuntimePreset` on the worker turns the resulting document into the same macro and MPE records for both players.

The wiring checks the revision and endpoint IDs before a write. `findConnection` catches a duplicate before a default amount can overwrite the existing one. A stale delete or missing pair refreshes the list without a write. An unchanged edit creates no undo entry, revision or reload. `planModMatrixAdd` uses native destination order. Removal keeps the order and bytes of all other connections.

The destination list combines edit permissions with the native pair rules. The compiler must support `Press N:0` to `Amp Envelope:4` and `Filter 1:0` for lanes 1–4. The cutoff path needs the Press input as well as the existing Strike, Slide and Envelope inputs. A known index alone cannot enable an unsupported pair. A blocked choice carries a reason in the model.

An MPE route uses `RuntimeModulationRoute` with a dimension and lane instead of a macro index. The compiler resolves each numbered gesture to its exact `N:0` endpoint. `Glidetracking:0` stays distinct from `Glide 1:0`. Each voice applies its selected Expression curve before the route curve, then the signed amount once. A pressure event changes the matching channel at its sample offset.

### Use the same curve for the graph and the sound

The existing [curve evaluator](../../src/synth/Modulation.cpp) plays bends and repeated X coordinates. A graph that joins the stored points with straight lines hides the response between those points. `TransferCurve` gives the editor and audio processor one normalized form of the existing `ModulationCurve`. The compiler copies the result into each route or Expression lane. The audio thread reads that fixed value without a document reference.

Each populated `TransferCurve` holds a count and 2–16 ordered points `{x, y, coefficient}`. X and Y are finite in `[0,1]`. X can repeat but cannot decrease. Each finite coefficient in `[-1,1]` belongs to the outgoing segment. An absent coefficient means zero. The compiler retains the [empty curve rules](../specs/SYNTH_ENGINE.md#empty-endpoints-and-curves) before it builds a populated curve.

For Glide and relative Slide, the compiler maps both axes from `[-1,1]` to `[0,1]` with `(v + 1) / 2` after Slide mode conversion. Playback maps the input once and returns `2 × y − 1` before the next route. Preset edits map back to the stored domain. This keeps the graph normalized without a second polarity conversion or a change to the stored coordinates.

For a positive width, the [transfer rule](../specs/SYNTH_ENGINE.md#transfer-rule) selects the Expression bend or the route bend. The synth and graph use the same Expression segment calculation. Outside the point range, the nearest endpoint holds. At an exact X, the first Y wins. The following interval starts at the last Y of that run. Vertical steps and the final point retain their coefficients without an evaluation or a handle.

On the message thread, `editor` samples this evaluator into `CurveModel::trace` and includes every vertical point in order. Both [ModulationPopup](../../src/ui/panels/ModulationPopup.cpp) and [ModulationEditor](../../src/ui/panels/ModulationEditor.cpp) reuse [CurveGraph](../../src/ui/components/CurveGraph.h). The graph receives a handle at each positive-width segment midpoint on the trace. Typed bend actions identify the left point, coefficient and gesture. The component needs no `synth` dependency.

The existing mouse-down selects a point and retains its grab offset. Drag sends Preview. Mouse-up sends one Commit for a change. Escape sends Cancel and suppresses the later Commit. A bend drag changes the coefficient within its limits and keeps both point positions. A handle double-click commits zero, a point double-click selects it and a background double-click adds a point at the pointer.

Route ends keep X fixed and Expression ends keep both coordinates fixed. A route point can meet its neighbor without crossing it. Expression edits keep the [interior point rules](../specs/PRESET_EDITING.md#change-the-preset-structure). Insert uses the midpoint X and the evaluated Y of the selected outgoing segment of positive width. A new point starts with zero curvature and the preceding point keeps its coefficient. Delete or Backspace removes one interior point and leaves the preceding coefficient on the joined segment.

The editor sends a validated preview to the native route or Expression lane through a bounded snapshot. Cancel restores the accepted curve. The [structural plans](../../src/preset/Structural.cpp) add route point insertion, removal and `coef` edits on routes and Expression curves. Each edit changes owned spans in one undo step. An invalid count, stale revision or loss of unknown bytes rejects the edit and restores the accepted graph and sound.

### Shared editor tests

Run the [matrix cases](../specs/EDITOR_UI.md#matrix-acceptance) in the desktop and plug-in editors with the same interleaved preset. Compare route identities, focus, traces and signed amounts after search, group collapse, a view switch and undo. Send a stale callback after deleting an earlier row. Check that the next row keeps its bytes. Compare a canceled preview, an accepted reset and a rejected reset with unknown children. A no-edit save must reproduce the input exactly.

The editor tests cover drag, Escape, double-click insertion, handle reset, Delete, undo and reopen. A seventeenth point, an endpoint deletion and an unsafe byte replacement must leave the document unchanged. Both native players must render the same edited curve.

The dialog fixture interleaves five Press rows with two unrelated sources. It uses Amp Envelope Attack, Sustain, Release and Level plus Filter 1 Cutoff. `ModulationPopupContractTests` exercises both openers, scrolling, focus wrap, disabled choices, row actions and focus return. `PresetWiringTests` checks the original bytes after undo, preserved route order and zero reloads for a duplicate add or stale delete. `PluginEditorTests` runs the same action sequence and compares the resulting bytes with the desktop fixture.

The Press A/B fixture holds note 60 on channels 2 and 3 with straight identity curves. Channel 2 receives pressure 127 and channel 3 stays at zero. The control uses zero weights. The changed preset uses +0.25 for Level and −0.25 for Cutoff on bases of 0.5. After commit, channel 2 gives 0.75 and 0.25 without a new strike. Channel 3 keeps both bases.
