# Phase 980 design: Source previews

Issue: #980. Spec: [Source previews](../specs/EDITOR_UI.md#source-previews). Architecture: [Shared editor](../ARCHITECTURE.md#dependency-rules). Visual contract: [Synth](../../.impeccable/mocks/01-synth.png).

## What this phase delivers

Musicians can compare sources before they play a note. Slate panels and violet controls separate the graphs from the background. Warm ink keeps the labels distinct from the five modulation colors.

## Starting point

`StructureProjection` clears the gallery waves when a preset opens. The content catalog supplies names but no samples. `SynthPage` also replaces the source preview with the empty catalog preview. The live traces disappear at silence, so the rows have no shape to show.

## Read each selected source once

Both products use `EditorController`. A worker resolves the selected assets and reduces the signal to graph points. This keeps file access out of paint and audio callbacks. The controller keeps the points for each unchanged source. It compares each result with the current selection before it updates the graph. A content scan clears the cache so a removed file cannot leave a stale shape.

`SourcePreviews` runs the native oscillator for one cycle after its initial transient. It uses the stored position, morph, symmetry and pulse width. Noise uses the same processor with the selected noise type, width and density. The worker takes another block if sparse noise starts with silence.

For sample sets, `LocalAssetResolver` decodes one region instead of the entire instrument. Granular index mode selects that region directly. Otherwise the graph uses middle C at velocity 100, or the first region if none covers that note. Each graph column keeps the low and high sample values so short peaks stay visible.

The row and expanded graph share the same points. A live trace replaces them for the duration of the signal. Source and filter lines use lavender. Coral envelope lines and orange LFO lines separate the two groups in the lower workspace. The existing power overlay dims the graph with the rest of the source.

## Check the result

Compare two different waves, then select an unavailable asset. Play a note and compare the active row with the analyzer. After silence, the row must return to its original shape. Repeat the check with a local factory preset.
