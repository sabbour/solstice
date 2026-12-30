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

Add ordered pair evaluation and the native renderer opt-in. The focused tests compare the serial and paired paths for overlap, preset bytes, audio, losses, progress order, and cancellation. They also check that a complete improvement can publish before the other render finishes.

Keep the note-length and batch edits in [#893](https://github.com/sabbour/solstice/pull/893). Keep the calling-thread progress contract for [#895](https://github.com/sabbour/solstice/pull/895).

## Measure acceleration and quality

Compare a serial Dev Release build with a Dev Release build of this phase on the same computer. Both builds include the note-length and batch edit changes from #893. Use the same cached stem, clip bounds, analyzed notes, model files, Factory Library, pins, seed, population, and 150-generation budget. Use the same CPU architecture and power settings for both builds. Run one match at a time.

Run Factory and From scratch separately with `--match-deadline-seconds 300`. Use a new destination for each match result and candidate file. Record the build revisions, model hashes, clip identity, and wall time. Also record the first score time, completed candidate evaluations and generations, render count, peak process memory, and final scores and losses. Count complete candidates separately from renders. A render that starts before the deadline can stop without a score.

The headless result reports the score and render count. The benchmark driver must also read `PrismRefinementResult` for completed evaluations, generations, and per-clip losses. It measures the first valid score on the match worker. It must not estimate completed evaluations from the render count.

Calculate the acceleration for each mode as parallel completed evaluations divided by serial completed evaluations. Compare best scores at the same deadline and exact output at the same completed evaluation count. Report each pair of runs and the median ratio if the test includes multiple pairs. If a 600-second comparison is scheduled, report it separately. It does not replace the 300-second comparison or change the product deadline.

## Not in this phase

This phase does not change model inference, initialization, scoring, settings, or the desktop interface.
