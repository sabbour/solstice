# Phase 894 design: PRISM match time limit

Issue: [#894](https://github.com/sabbour/solstice/issues/894). Spec: [Start a match](../specs/PRISM.md#mark-clips-and-start-a-match). Architecture: [Module boundaries](../ARCHITECTURE.md). Visual contract: [PRISM controls](../../.impeccable/mocks/README.md#prism-separator).

## What this phase delivers

The desktop starts a match as soon as it finds notes. A musician must therefore see the time limit before separation starts. A compact number editor shares the mode row and leaves room for the explanation below it. The desktop stores the number of seconds in user settings, outside the preset.

## Starting point

`PrismController` starts one worker for a single clip or a pair. Both modes already check a stop request and report complete candidates. The controller snapshots the limit at submission and starts a steady clock on the worker. Queue time does not consume the limit.

## Keep the best completed result

The stop callback checks Cancel before the clock. It records a timeout when the matcher observes the deadline. The worker keeps the best valid score from progress and the final result. A final audition render uses the user cancellation signal, so the expired clock does not silence the candidate.

The worker and message thread share the active limit. The first request to stop or expire closes the limit to later extensions. The controller accepts an extension or **Stop and keep** only for the current run. Neither action changes the saved limit.

The score graph and its buttons use the right column directly above Match. The separator, mode, time limit and Start analysis use the left column. A narrow page stacks these groups. This keeps the full waveform available for selection.

The matcher already renders each improvement. The worker adjusts that audio to the reference level and keeps the latest three clips. For a pair, it keeps audio from the clip that the user selected at the start. The graph sends a run token and render number. The message thread checks both before it plays the clip through the existing audition output. A later improvement does not interrupt playback.

An editor change, a mode change or source removal still rejects obsolete results. The panel and job tray distinguish a timeout with a candidate from one without a candidate. The command line keeps its own deadline and exit rules.

## Build order

Factory proposals, the first From scratch render and each completed refinement evaluation report the current and accepted scores. A per-run buffer keeps up to 256 real samples. At capacity it retains every other sample before adding new ones. The message thread reads the buffer on its existing timer and repaints the score graph. The last result takes the final buffer so a late score cannot disappear at the deadline.

The panel sends whole seconds to the controller. The desktop connects its settings store after startup. Controller tests use local fixtures and short limits to cover both modes, paired clips, cancellation and saved settings. The gallery shows the field at canvas, 1024 and 600 widths.
