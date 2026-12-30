# Phase 896 design: Parallel PRISM refinement

Issue: [#896](https://github.com/sabbour/solstice/issues/896). Spec: [PRISM](../specs/PRISM.md). Architecture: [Solstice architecture](../ARCHITECTURE.md).

## What this phase delivers

Factory and From scratch render two independent native CMA-ES candidates at a time. The two modes keep the same score, seed, search budget, and progress contract. The goal is to score more candidates before the existing deadline.

## Starting point

The two modes call `runPrismRefinement` after initialization. Each candidate runs an offline native engine and scores one stereo render per clip. The [paired 300-second runs](https://github.com/sabbour/solstice/pull/893) found that both modes still reached the deadline after the note-length and batch edit improvements.

## Candidate order and worker ownership

CMA-ES draws candidates on the calling thread in seed order. It requests at most two evaluations at once and accepts their results in draw order. Ties keep their old order. A partial generation cannot change the distribution.

Each evaluation owns one native engine at a time. The pair holds at most four completed stereo clip renders, because a candidate uses at most two clips. Each clip has the existing four-second frame limit. A renderer without a concurrency contract stays serial.

The calling thread checks cancellation and run identity while it waits. Render workers see a stop flag. Only the calling thread updates the best result, counts renders for progress, and calls progress. The final count includes renders that started but did not produce an accepted result.

## Build order

Add ordered pair evaluation and the native renderer opt-in. Compare the serial and paired paths for overlap, output, progress order, and cancellation. Then measure both Factory and From scratch against the serial build with the same clip, model, notes, preset library, and 300-second deadline. Record the render count, best score, wall time, and peak memory.

Keep the note-length and batch edits in [#893](https://github.com/sabbour/solstice/pull/893). Keep the calling-thread progress contract for [#895](https://github.com/sabbour/solstice/pull/895).

## Not in this phase

This phase does not change model inference, initialization, scoring, settings, or the desktop interface.
