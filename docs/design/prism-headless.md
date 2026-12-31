# Headless PRISM

Issue: [#816](https://github.com/sabbour/solstice/issues/816). Spec: [PRISM](../specs/PRISM.md#run-without-the-desktop-ui). Related: [#788](https://github.com/sabbour/solstice/issues/788). Architecture: [runtime threading](../ARCHITECTURE.md#runtime-threading).

## What this phase delivers

The shipped Solstice executable runs the existing PRISM separation and matching operations without opening the editor. This gives a direct route to reproduce cache publication and reuse under a redirected, deep LocalAppData folder. The command does not replace the desktop flow, install a separate runtime, or expose private assets.

## Starting point

`PrismController` composes local import, separation, stem choice, note analysis, and the bundled Factory matcher. The operations take owned paths and a cache. The application already supplies the separation and note model manifests beside the executable. The controller currently ties those operations to its page and job tray. `Main.cpp` starts a window and a single-instance handoff before it runs any PRISM operation.

## Run the shipped operations without the editor

`LaunchArguments` recognizes the headless command before desktop startup and allows it to run beside an existing window. `Main.cpp` dispatches it to a worker before constructing `MainWindow`. The worker returns a result to the message thread, which writes output and quits. The executable remains a Windows GUI application, so the command also accepts an output file and writes to standard output when a handle exists. It does not open a console window.

The headless workflow calls the same production importer, separator, note analyzer, and joint matcher as `PrismController`, and the stem chooser `choosePrismStemForClip`. The default separator remains HTDemucs. The default stem choice of the command remains automatic, because a command has no stem chip. The desktop page leaves the choice to the user. The headless command adds no alternative matching algorithm. It defaults to the normal cache root and never overrides Windows Known Folders. `--cache-root` gives an isolated run a different PRISM root, without a desktop setting. The second run can give the source ID instead of the input file, so it does not need that original file.

The output writer stages a new file and publishes it without replacement. A competing creator wins, and the writer removes its own staged file. The command rejects paths inside the cache separately, so it does not scan the cache to protect outputs.

Matching needs the bundled Factory model, its labels, and an installed Factory Library. The command uses the same factory library scan as the desktop and accepts an explicit root for a redirected installation. It reports model and factory errors instead of substituting another matcher. The command writes an improved candidate only when the user supplies an explicit destination. It does not write to the Factory Library.

The matcher shares the desktop progress callback contract. Headless keeps the best valid scored snapshot and reports incomplete native refinement. If cancellation follows that snapshot, it keeps the candidate and returns exit 3. An optional `--match-deadline-seconds` uses the same cancellation checks for match operations. The clock starts after notes and preset reads, before model loading. It includes model loading, Factory scanning, reference reading, and the matcher. It excludes import, separation, stem choice, and notes. The check uses elapsed whole seconds and fires at the exact boundary. The command checks between stages and at matcher cancellation points, not during a render. The default remains 150 generations.

The deadline reports `deadline_exceeded`, `refinementIncomplete: true`, and exit 3. It saves the best valid snapshot to an explicit new candidate path, and writes no candidate before one exists. A later render failure keeps its original error and exit 1. If a valid snapshot exists, it can still save it and reports incomplete refinement. The command holds progress in RAM and publishes JSON only after return. An external hard kill loses that progress and output.

## Work and tests

The first slice covers command parsing, process dispatch, import and separation, explicit stem selection, and the production matching boundary. Focused tests cover quoted paths, frame bounds, duplicate and unknown options, model and stage errors, and a real separation path with a reusable cache entry. The native build and suite wait for the current build-slot owner.

The separate shipped-app proof needs a redirected deep Windows LocalAppData path, the pinned separation model, and a short local WAV. That proof runs the same executable twice and checks that the second run reports a cache hit. It reads the published stem files and checks their WAV headers.
