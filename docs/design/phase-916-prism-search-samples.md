# Phase 916 design: PRISM search samples and ranked sounds

Issue: [#916](https://github.com/sabbour/solstice/issues/916). Spec: [PRISM](../specs/PRISM.md). Architecture: [Module boundaries](../ARCHITECTURE.md#dependency-rules).

## What this phase delivers

Factory and From scratch report the search area and up to three distinct sounds for comparison. The match worker supplies the preset and exact audio for each sound. The controller can keep the last complete list at the time limit.

## Starting point

`PrismCmaEs` already owns the bounded coordinates for each generation. `PrismRefinement` accepts completed renders in draw order. Its progress callback reports improvements, so it misses a close second place that arrives after the winner.

## Search coordinates

The first two active controls define fixed axes for the run. Each axis spans the full control range. With fewer than two controls, the matcher sends no plot. Reference audio has no known preset coordinates.

Each completed generation reports the bounded samples, the previous samples and the best accepted point. The ellipse shows one standard deviation of the actual sample positions along each principal axis. A sample limit bounds the payload for large populations.

## Ranked sounds

`PrismJointMatch` keeps one list across initialization and refinement. It ranks complete renders by mean loss and preserves draw order for ties. Identical preset bytes or identical audio across all clips count once. The list keeps both clips in request order, so playback needs no new render.

The worker lends the list to the optional callback when the list changes. The existing score and progress callbacks still report the optimizer's decisions. Comparison never changes which candidate seeds the next generation.

## Build order

First compare projected samples with the objective inputs and check the ellipse and generation boundaries. Then test rank changes, duplicate sounds, incomplete pairs and cancellation through the matcher. Controller state and page layout use separate changes for #916.
