# Phase 917 design: Choose a stem and compare PRISM results

Issues: #917, #915 and #916. Spec: [PRISM](../specs/PRISM.md). Architecture: [Runtime threading](../ARCHITECTURE.md#runtime-threading).

## What this phase delivers

The musician can hear the suggested stem and select another one before a search starts. Compare both runs Factory and From scratch on the same notes. The musician can switch between the results and give the search another minute.

## Starting point

`PrismController` starts a match after note analysis and repeats it after a mode change. Its deadline ends the optimizer. The [search callbacks](phase-916-prism-search-samples.md) provide the actual samples and ranked audio, but the controller keeps only recent improvements.

## Keep one set of inputs

The controller keeps the notes in the clip slot. Start matching and Match both clips take a snapshot of the selected inputs. Both searches use the same reference files, notes, pins and editor revision. Each search owns its scores, last generation, candidate and three ranked sounds. A result switch changes the source of playback and Save As, not the next search.

One heavy job owns both searches. It starts one extra worker for Compare both. Each search uses serial refinement in this mode, so two renders can run at once. The worker records a model failure separately from the other result.

## Keep the optimizer at the deadline

Both searches use one steady clock. At the deadline, the stop callback waits instead of returning a stop request. The call stack keeps the current generation and random sequence. Continue shifts the start time by the pause duration and adds 60 seconds to the active limit. The saved limit stays the same.

Stop and keep wakes the workers and returns the best complete result. Cancellation and revision changes also end the wait. The message thread rejects results from a retired run before they can replace the new result.

## Build order

First separate note analysis from the two start actions. Then connect the clock and the search callbacks to the controller. Controller tests cover the explicit start, parallel searches, result selection, a failed model, continuation and the two-clip path.
