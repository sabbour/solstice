# Design: Random and Keytracking source dots

Issue: [#725](https://github.com/sabbour/solstice/issues/725). Spec: [Editor interface](../specs/EDITOR_UI.md#equator2-source-selector-analysis), [Modulation connections](../specs/MODULATION_CONNECTIONS.md#read-the-two-roles), and [Preset editing](../specs/PRESET_EDITING.md#change-the-preset-structure). Architecture: [UI state](../ARCHITECTURE.md#ui-state). Visual contract: [Random tab](../../.impeccable/mocks/README.md#random-tab) and [Keytracking source](../../.impeccable/mocks/README.md#keytracking-source).

## What this phase delivers

The Random, Flip Flop, and Keytracking dots select sources for the existing destination-ring workflow. The selected dot marks the active source. A second click clears it. The selected Keytracking curve determines its source instance.

The editor and ring behavior are shared by standalone Solstice and the Solstice VST3. The existing ring gesture, destination mapping, amount scale, and preset writer stay in use.

## Starting point

The [source-selector record](../specs/EDITOR_UI.md#equator2-source-selector-analysis) describes a static trace of Equator2 2.5.1. The trace connects these dots to the shared selector. The live spot-check in [#722](https://github.com/sabbour/solstice/issues/722) remains open, including its destination-ring amount. Equator2 2.0.11 behavior remains unproven.

`LowerWorkspace.cpp` disables the five Random row dots and the Keytracking dot. `EditorPanelState` already holds an optional `ModulationSourceId`, but `SelectModulator` accepts only envelopes and LFOs. `WorkspaceView::keytrackingCurve` separately holds the shown curve.

`PanelStateRegistration.cpp` sends a committed `RingDrag` through `ConnectionEdit`, `routeSourceText`, and `PresetWiring::setConnection`. `ModulationPopupRegistration.cpp` projects the active source and document connections to the destination rings. The existing route path handles the destination scale and the preset edit.

## Select a source

Keep `SelectModulator` as the typed dot action. Add `FlipFlop` to `ModulatorKind`. Accept Random indexes 0 to 3, Flip Flop index 0, and Keytracking indexes 0 to 3. Reject an invalid index or unexpected lane without changing state. Keep the existing Envelope and LFO tab behavior and keep Macro and Expression dot behavior unchanged.

`RandomRow` sends its own typed source on a dot click. The Keytracking dot sends the instance of the shown curve. Clicking the active source clears `activeSource`. Clicking a different supported source replaces it. These actions change presentation state only. The dot state comes from the same `activeSource` value that drives the rings.

A curve square currently changes `WorkspaceView` without an editor action. Keep that view as the owner of the shown curve. Add a typed `SelectKeytrackingCurve { int curve; }` panel action for a curve change. Its zero-based index identifies the stored instance, not the position in the projected curve list. `StructureProjection::projectKeytracking` can produce a sparse list, so derive the instance from the shown curve identity. Send the action after the view changes, including changes through `setView`. When Keytracking is active, the action replaces its source index without toggling it off. When another source is active or no source is active, the action leaves that source unchanged. An invalid curve changes nothing. A repeated selection of the same curve is a no-op.

Enable the dots when their workspace is available. The Keytracking dot needs an available shown curve. Keep it disabled when the preset has no curve, and never select an out-of-range curve. After a document change, synchronize an active Keytracking source to the shown curve. Clear that source if no curve remains. Replace the unsupported help notices with the normal source-dot help. Selection and curve changes never write preset bytes, create undo entries, or reload audio.

## Map the selected source to a route

Extend `routeSourceText` with the exact source identities from the [connection spec](../specs/MODULATION_CONNECTIONS.md#read-the-two-roles):

| Typed source | Stored source |
| --- | --- |
| Random index 0 to 3 | `Note On Randomise 1:0` to `Note On Randomise 4:0` |
| Flip Flop index 0 | `Note On Flip Flop 1:0` |
| Keytracking index 0 to 3 | `Keytracking 1:0` to `Keytracking 4:0` |

Use the full stored ID for ring lookup and writes. Keep destination identity and scale in the existing route path. Extend the source projection and popup identity lookup for these exact IDs, so a newly added route and an imported route show the same source and amount. Preserve unknown source IDs as their stored text. The matrix and popup continue to read the document rather than a second route list.

A committed ring drag adds a missing pair or changes the existing pair. Preview and cancel keep the existing ring behavior. Selection alone changes no document. The edit keeps unknown bytes, unrelated routes, their order, and existing curve nodes. An amount edit changes the owned weight token. The existing add planner also enables an effect when a new route targets its slot. An unsupported destination, read-only document, invalid source, or rejected plan leaves the document unchanged.

## Build order

One implementation slice extends the typed selection, projection, and existing route path together. The route checks depend on the source mapping and selection state.

```text
Selection and source IDs -> Dot wiring and ring projection -> Focused tests
```

### Slice A: Source dots and route edits

Create a fresh implementation branch and worktree after this design lands. Update the source-dot help and add a Changeset for the user-visible change. Keep the existing layout and the current source-dot drawing. The [Random tab](../../.impeccable/mocks/README.md#random-tab) mock shows `RANDOM 1` as the active source, and the [Keytracking source](../../.impeccable/mocks/README.md#keytracking-source) mock shows the active Keytracking dot for curve 1. Update the `mod-random` gallery snapshots and add the `mod-keytracking-source` snapshots to match these mocks.

The focused tests cover these results:

- `tests/ui/CrossPanelTests.cpp` and `WorkspaceTests.cpp`: click each dot, clear it, switch sources, and show the active mark.
- Select each Keytracking curve with Keytracking active, inactive, and after another source. Include repeated, invalid, sparse, and missing-curve cases.
- Selection and curve changes leave preset bytes, revision, undo history, and audio reload count unchanged.
- `tests/app/PanelStateRegistrationTests.cpp`: add and update a route for Random, Flip Flop, and Keytracking. Cover all instance-to-ID mappings.
- Check the stored weight and shown amount for a normal destination and a half-scale destination. Check the ring, matrix, and popup after a refresh and reopen.
- Check an existing imported pair, a duplicate pair, an unsupported destination, and a read-only document. Keep unrelated bytes, route order, and curve nodes intact.
- Cancel and preview create no committed connection. A committed edit reaches the shared editor in both products.

Run the smallest affected UI and editor test targets for the implementation. Use synthetic preset data for the preservation tests.

## Reference evidence

The implementation follows the recorded 2.5.1 static trace and the current Solstice ring workflow. The live spot-check in [#722](https://github.com/sabbour/solstice/issues/722) records the version, disposable preset, selected instance, repeated clicks, active indication, and each ring result and amount. Compare that record with this design and update the owning spec if the observed behavior differs. Keep proprietary presets, binaries, and captures local.

## Not in this phase

The live Equator2 spot-check stays in #722. Source DSP, destination mappings, and the preset format remain unchanged.
