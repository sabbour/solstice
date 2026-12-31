# Phase 932 design: Follow a PRISM search

Issue: #932. Spec: [PRISM](../specs/PRISM.md). Architecture: [Runtime threading](../ARCHITECTURE.md#runtime-threading).

## What this phase delivers

A player can hear a trial, see which controls changed and identify the original Factory preset. The score history still shows whether those changes improved the match.

## Starting point

The [first search plot](phase-916-prism-search-samples.md) used the first two controls in alphabetical order. Two trials could land on the same point even if their envelopes, oscillators and effects differed. The map needs to include all free controls without changing which trials the search evaluates.

## Keep the map steady

`PrismCmaEs` already samples each control on a scale from zero to one. Principal component analysis finds two directions that capture variation across the first batch. Keep those directions fixed for the run. Otherwise the map can rotate while a player compares two points.

Project the trial coordinates, the best point and the search center onto the same axes. Project the sampling covariance onto those axes to draw the ellipse. Report the fraction of the current variation that the map shows. When that fraction is small, nearby dots can still sound different.

## Keep the sound with the point

The match worker already renders each trial. Keep the audio for the visible generations and use the run and render numbers to identify a preview. A click on a retired point must never play a newer trial in its place. Keep the original Factory name with the selected result so that later edits cannot replace it.

The heatmap needs a smaller history. Keep one row of normalized values per generation, from the trial with the lowest mean loss. The panel groups the controls and displays generations from left to right. This view keeps the same scale for a control across the entire run.

## Build order

First compare seeded searches with and without the projection. The draws, losses and winner must agree. Then check preview identity, the original preset name and mode changes in the controller. Use the live and expanded gallery cases to check the map and heatmap at different widths.
