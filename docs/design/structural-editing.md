# Build design: Effects and structural preset editing

Issue: [#108](https://github.com/sabbour/solstice/issues/108). Spec: [Preset editing](../specs/PRESET_EDITING.md#change-the-preset-structure). Architecture: [Preset editing contract](../ARCHITECTURE.md#preset-editing). Visual contract: [Editor interface](../specs/EDITOR_UI.md).

## What this phase delivers

The editor changes which effect, route, source type, wavetable, or Keytracking point a preset contains. Each edit can change the sound immediately after commit. Save uses the native format, and undo restores the sound and the original bytes.

## Starting point

`src/preset/Preset.cpp` reads root parameters and the values in `MODMATRIX`. `planParamValue` and the `planModMatrix*` functions replace individual tokens in an `EditPlan`. The parser records top-level block spans but has no typed effect slots or Keytracking points. The [survey](../specs/PRESET_FORMAT.md#survey-results) shows why the canonical preset is not enough. It has no effects, and its block presence and curve shapes are one case among several.

`app::PresetSession` owns the current document, saved bytes, edit permission, and session revision. The existing reload path sends the committed document through `host/PresetStateAdapter`. The probe reads scalar state today. Structural proof needs the same load path with ordered readback for the owned blocks.

## Plan changes against the original bytes

The tolerant lexer records the complete span and attribute spans of each supported record. These spans let a structural planner add, remove, or move one record without making a new document from a tree. The parser keeps optional blocks absent on import. If a controlled fixture and host load establish that a block is optional, the schema separates that rule from the canonical baseline shape.

Each planner accepts an immutable document and a typed request that names the target in that revision. The plan names each owned span and its expected bytes. A zero-length span adds a record. An empty replacement removes a record. For a new record, the planner uses the fixture order and copies the local indentation and line ending. An insertion next to an opaque sibling does not copy that sibling. Multiple additions at one offset form one replacement.

The planner returns an empty plan for an unchanged request. Apply rejects stale revisions, overlapping edits, and mismatched expected bytes. It splices the replacements in descending offset order and parses the result once. If the plan cannot preserve data outside its ownership, it returns an error. Open and Save without edits return the original bytes.

| Edit | Byte ownership and validation |
| --- | --- |
| Change effect type | Update type, power, and slot metadata together as the fixture shows. Put new default `PARAM` records at the fixture anchors. Remove superseded owned records where the fixture requires removal. Preserve other root records. Remove routes to known departing settings in the same plan after the user approves the named removals. |
| Move or swap effects | Solstice swaps effects when the destination is occupied. Use the controlled exports from Slice A to define the plan. Write the slot, `PARAM`, and route order that Equator2 writes after its move or swap. Map both slots in one plan and move settings, power, and slot metadata together. Preserve route weights and curves. If the plan finds an unmapped slot reference, reject the move and preserve the data. |
| Add or remove a route | Match a supported source and destination and use the fixture for insertion order and curve defaults. A duplicate pair selects the existing route. Remove the selected connection by its revision and occurrence, not by a search for matching text. Keep the other connections byte-identical and in order. If the target contains unknown attributes or children, preserve it and return an error. |
| Switch source type | Replace `Source N Type`. Add required defaults for the new type if they are absent and part of the fixture. Leave common fields, inactive settings, and references in place. Keep all Sampler and Granular bytes. |
| Choose a wavetable | The app resolves a choice from the base library or an installed Soundpack to its ID and name. The planner writes the selected slot, with `name` presence as the fixture requires. Treat IDs as opaque tokens. Preserve the other five slots and reject values with no supported escape form. |
| Add, move, or remove a Keytracking point | Edit the `NODE` spans under one `KEYTRACKINGN`. A move updates pitch and amount and keeps the point between its neighbors. Preserve `mode` and the other points. Keep unfamiliar curves with decreasing pitches readable, and do not enable point edits on them until their order is understood. |

The generator adds effect fields from facts for loaded types instead of adding them to `init MPE`. It keys the settings by active type, slot, and native ID. A shared delay parameter has one stored token even when more than one type uses it. The canonical New preset stays unchanged. The host adapter converts the edited document to plugin state. It does not write the preset file.

## Prove that the hosts preserve each structure

Create before and after fixtures from a user-created preset for the [structural fixture cases](../specs/PRESET_FORMAT.md#structural-fixtures). The fixtures give the spans, native defaults, and order. Use local references from the base library and installed Soundpacks in live cases. Keep vendor assets and factory exports out of the repository.

For every structural fixture that Solstice writes, load it in Equator2 2.5.1 and save it back. Compare the ordered owned records and their values with the Solstice output. Compare the hashes of all required opaque sections with those of the Solstice output. Record the result for each fixture as part of the [host proof](../specs/PRESET_FORMAT.md#host-proof-boundary).

Extend `solstice-vst3-probe` to load the baseline, the planner result, and the baseline again in one patched Studio Player VST3 instance. Give each load a distinct root UUID. Wait for its readback after the startup settle period. Pump messages and silent blocks as in Phase 4. Compare ordered owned records and unchanged neighbors. Make sure that removed entries are absent.

Use fixed MIDI and matched levels for both states. Route a source through the edited effect, and choose two effects whose order changes the output. Test a new route with nonzero depth and a moving modulator. If the native default is zero, prove that default by readback and test the audible route in a second state. Choose distinct wavetables and notes around the edited Keytracking point. For Wavetable and Noise, use a reproducible spectral measure if the Noise waveform differs between repeat loads.

Compare the difference with the repeat-load noise for each context. Use the Phase 4 RMS threshold for deterministic renders. Record the input and the pass limit for a spectral measure before accepting the result. The return to baseline must restore its structure and sound within the measured repeat-load variation. Store scalar results and fixture identifiers, not rendered audio or plugin state dumps.

## Prove each effect setting

Reuse the [Phase 4 batch proof](phase-4-preset-wiring.md#prove-each-field-in-the-vst3). One loaded slot can have one active type. Put compatible active types on separate slots and separate conflicting assignments into other batches. Use the proven type planner for proof presets so that the evidence covers the bytes that the editor writes.

Read back the minimum, maximum, interior step, and choices of each field as applicable. Check an out-of-range value for clamping. Retry a mismatch with one field alone. Render one direct instance of each setting template in an audible context. Other slots inherit the direct render result after their own value and clamp checks pass. The template includes the effect type when a native ID has different dependencies or sound in two types.

The existing proof compares the raw readback value with the expected value within its numeric tolerance. A field that the host normalizes stays read-only in V1. The proof uses no readback transform. Equator2 display transforms apply only to the controls.

Record display text and transforms from Equator2 observations. The writer uses the current facts and the VST3 report. `compile_schema.py` and `compile_controls.py` keep fields with failed or missing proofs read-only. A type or structural action stays unavailable until its own transition proof passes. No parse, planning, VST3 state build, or catalog work runs in the audio callback.

## Commit one gesture and keep one history

The app checks edit permission and session revision before it uses a plan. A drag updates the view until release. An accepted commit publishes one document and one projected view state, then requests one audition reload. Cancel, rejection, and no change publish nothing. Host status uses the revision and generation checks from Phase 4, so a late result cannot replace current status.

Reuse the history behind [#66 Slice C](https://github.com/sabbour/solstice/pull/102). Each history entry keeps the immutable before and after documents. Undo and redo publish the exact snapshot with a fresh session revision. The dirty state compares its bytes with the saved bytes.

New and Open start a new history. Save updates the saved bytes. Save As starts history for the new identity, so undo cannot restore the old UUID. Live macros and piano events stay outside this history.

## Share the fixed editor canvas

[#66](https://github.com/sabbour/solstice/pull/102) owns the `AppShell` transform, panel rectangles, and shared state. Its UI slices build and test with fixtures. #108 binds typed actions and data to those seams. #66 accepts route add and delete, effect type changes and moves, source type and wavetable changes, and Keytracking point structure with fixture state only. #108 owns the acceptance for the live preset writes of these edits. `EffectChain` keeps the two lanes and one generated inspector from #66 Slice F. The selected slot toggles and the inspector read the same model.

The destination pop-up from #66 Slice I and the matrix from Slice G use one route projection. #66 Slice I builds and tests add and delete against fixture state. It has no dependency on #108 to build or to finish. #108 Slice F binds these actions to the shared route projection after #108 Slices B and D provide the plans and app actions.

#66 Slice D owns the source row and wavetable browser. Slice G owns the Keytracking graph and piano. #108 adds the edit actions to those views. Do not make a second editor state, history stack, or page. The first UI slice that changes a composition updates its mock and compares both fixed-canvas snapshots with it.

## Build order

Implementation starts after [#7](https://github.com/sabbour/solstice/issues/7) closes. Each slice has its own branch and worktree. The core proof does not wait for the UI layout. The UI bindings start when their app actions and matching #66 panels exist.

```text
#7 closes → A Fixtures → B Plans → C Host proof and schema
#7 closes → #66 A Contract → B Canvas → N Panel state → C/D/F/G/I/J UI seams
C + #66 C history → D App edits and history
D + #66 F/J → E EFFECTS
B + D + #66 G/I/J fixtures → F Routes
D + #66 D/G/J → G Sources and Keytracking
```

### Slice A: Fixtures

Branch `test/structural-fixtures`. Owner: format evidence agent. Capture the controlled transitions and effect display facts. Tests compare each fixture pair and name the changed spans, native defaults, and affected routes.

Export Filter, Model Dist, and Noise Gate in preset format 2.0.11 with Equator2 2.5.1. If Equator2 does not offer a type, record its absence. Solstice preserves the records for that type and leaves it out of editing.

Capture controlled before and after exports for moves to empty and occupied slots within and between lanes. Record the actual Equator2 gesture and its result. Use distinct settings and power states, with routes to the moved effects. The fixture pairs must establish the resulting slot, `PARAM`, and route order before Slice B defines the move planner. The Solstice gesture for an occupied slot remains a swap.

### Slice B: Exact edit plans

Branch `preset/structural-plans`. Owner: preset core agent. Add typed records and planners. Preset tests cover the smallest byte diff, mixed layout and unknown bytes, a first and last route, slot swaps, and rejected stale plans. Add one no-op round trip for each grammar variant the slice supports.

### Slice C: Host proof and effect schema

Branch `host/structural-proof`. Owner: host proof agent. Record Equator2 load and save-back acceptance for every structural fixture that Solstice writes. Add VST3 readback and render scenarios, then generate the proven descriptors and control matrix. Tests reject a save-back that reorders owned records or changes an opaque-section hash. VST3 tests cover lost values, a normalized field, a batched retry, and a stale report.

### Slice D: App actions and history

Branch `app/structural-edits`. Owner: app wiring agent. Bind the planners to `PresetSession`, reload, and the shared history. Resolve wavetable IDs and names from the base library and installed Soundpacks. App tests cover one commit and reload per gesture, byte-exact undo and redo, saved state, and a late action after undo.

### Slice E: Effects controls

Branch `ui/structural-effects`. Owner: Claude Opus 5.5. Connect the slot type, generated inspector, and move actions to #66 Slice F. Test the Bitcrusher order, a second type, empty and occupied drop targets, keyboard moves, and focus at both scales. Use the [loaded effects mock](../../.impeccable/mocks/14-effects-loaded.png).

### Slice F: Route controls

Branch `ui/structural-routes`. Owner: Claude Opus 5.5. Connect the matrix, pop-up, and rings to the same route actions. Test an empty matrix, a duplicate add, and removal in one view followed by updates in the others. Compare both scales with the [pop-up](../../.impeccable/mocks/09-modulation-popup.png) and [matrix](../../.impeccable/mocks/11-mod-matrix.png) mocks.

### Slice G: Source and Keytracking controls

Branch `ui/structural-sources-keytracking`. Owner: Claude Opus 5.5. Connect type and content choices, plus point edits, to the shared canvas views. Test a Soundpack wavetable choice, missing content, and type changes. At both scales, test key and point hit areas, keyboard actions, and drag cancel. Use the [source](../../.impeccable/mocks/13-source-expanded.png) and [SYNTH](../../.impeccable/mocks/01-synth.png) mocks.

## Not in this phase

Sampler and Granular edits and external audio assets stay outside V1. Effect and chain preset import and export are separate from editing a full `.equatorpreset`. The phase does not add filter topology changes or point insertion in other modulation curves.
