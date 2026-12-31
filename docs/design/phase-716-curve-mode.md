# Phase 716 design: Keytracking mode

Issue: [#716](https://github.com/sabbour/solstice/issues/716). Spec: [Footer](../specs/EDITOR_UI.md#footer). Architecture: [Shared editor](../ARCHITECTURE.md#dependency-rules).

## What this phase delivers

Both editors use the existing footer selector to change the mode of the shown curve. Native playback already reads that value. The selector currently displays the mode but rejects edits.

## Select the stored curve

Equator2 2.5.1 showed Add, Scale, Limit MAX and Limit MIN in that order for curve 2 of `3 is the Analog Number`. Studio Player preserved modes `0` through `3` and all nodes on synthetic copies of `init MPE`. The fresh-instance test passed 497 checks. Equator2 exports and their readback remain open on #716.

`LowerWorkspace` sends the stored curve number with the choice because a preset can omit intermediate curves. The shared editor resolves that number against the current document. It rejects unknown modes and read-only edits. A changed choice replaces the mode token in one edit plan. An equal choice preserves the original spelling.

## Build order

First test the selector with a gap between curves. Then edit curve 2 through the shared editor and compare the saved bytes after reopen. Route that curve to a native destination to measure the change.
