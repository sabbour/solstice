# Phase 980 design: Source previews

Issue: #980. Spec: [Source previews](../specs/EDITOR_UI.md#source-previews). Architecture: [Shared editor](../ARCHITECTURE.md#dependency-rules). Visual contract: [Synth](../../.impeccable/mocks/01-synth.png).

## What this phase delivers

Musicians can compare sources before they play a note. Slate panels and violet controls separate the graphs from the background. Warm ink keeps the labels distinct from the five modulation colors.

## Starting point

`StructureProjection` clears the gallery waves when a preset opens. The content catalog supplies names but no samples. `SynthPage` also replaces the source preview with the empty catalog preview. The live traces disappear at silence, so the rows have no shape to show.

## Read each selected source once

Both products use `EditorController`. A worker resolves the selected assets and reduces the signal to graph points. This keeps file access out of paint and audio callbacks. The controller discards late results after a change. The row and expanded graph share the same points. A live trace replaces them for the duration of the signal.

## Check the result

Compare two different waves, then select an unavailable asset. Play a note and compare the active row with the analyzer. After silence, the row must return to its original shape. Repeat the check with a local factory preset.
