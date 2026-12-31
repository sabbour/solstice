# Phase 290 design: Keytracking

Issue: [#290](https://github.com/sabbour/solstice/issues/290). Spec: [Keytracking](../specs/MODULATION_SOURCES.md#keytracking). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

A chord can use a different Wavetable Position on each key. The same note values reach the desktop engine and Solstice VST3. The other three [source designs](../specs/MODULATION_SOURCES.md#delivery) use the route and note rules in this design.

## Starting point

`PresetDocument::keytrackingCurves()` exposes the mode and ordered points of each block. The [point fixtures](../../test-data/equator2-2.0.11/evidence/mpe-init-keytracking/README.md) show the file changes. `tests/host/RealHost.cpp` routes the first curve to Filter 1 Cutoff. Host readback preserves even [unsorted points](../../test-data/equator2-2.0.11/evidence/host-vst3-structure/README.md#keytracking-points). A render must establish how those points sound.

The [modulation comparison](../../test-data/equator2-2.0.11/evidence/equator2-differential-modulation.json) reports an unsupported route to `Amp Envelope:4`. The [library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) groups 263 first errors under Keytracking. In the installed Gritty Sub Bass `2.0.9`, route 4 connects `Keytracking 1:0` to `Source 2:4`. Its mode is `2`. The [route index batch](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) proves the Wavetable index on Source 1. The Source 2 pair needs its own render.

## Shared route compilation

`compileRuntimePreset` in `src/synth/RuntimePreset.cpp` runs on the control worker. It reads the upgraded document, with the original format for [#283](https://github.com/sabbour/solstice/issues/283) defaults. A current field wins over its alias. The worker copies the source kind and instance into `RuntimeModulationRoute`. It keeps the destination kind, slot, weight, curve and file order. It retains no document spans.

The worker resolves exact source IDs and continuous destination indexes against the active type. It checks the 256-route limit, duplicate pairs, finite amounts and the shared route curve rules. [#294](https://github.com/sabbour/solstice/issues/294) owns empty endpoints. [#295](https://github.com/sabbour/solstice/issues/295) and [#296](https://github.com/sabbour/solstice/issues/296) own the curve extensions. The source shapes and the 16-point route curves have separate limits.

The worker chooses a live implementation before `inheritedBaseSetting`. [PR #285](https://github.com/sabbour/solstice/pull/285) proposes more inherited exceptions. Those exceptions must never hide an implemented pair or a malformed active shape. For a known inactive type or a permitted inherited fallback, the worker emits no write. A new pair outside live support fails with its one-based row and endpoint IDs. The [format rules](../specs/PRESET_FORMAT.md#imported-preset-path) supply provenance without a file flag.

An offset can open a silent source or send. The asset check must include that path before publication. A required missing asset or a failed compile leaves the active processor and its state intact.

## Shared note and route evaluation

`PresetProcessorAdapter` filters channels and rebases offsets into chunks of at most 512 frames. It must pass the stream identity from the layout and `MidiEvent::local` with each accepted strike. `PresetProcessor::processBlock` handles the strike once before it distributes the event to the six `SourceProcessor` slots. A fixed note record carries the stream, channel, key and strike serial. A region miss in one slot cannot change that serial in another slot.

On each frame the audio thread processes events in adapter order, reads the source values, then applies the [route calculation](../specs/MODULATION_SOURCES.md#apply-a-connection). `ContinuousModulation` currently has separate Strike and Envelope 2 fields. A fixed list of route indexes per target lets several sources add offsets without replacing those fields or clamping each term. The processor evaluates envelope inputs before their outputs. It applies source settings before the source filter and voice sends before the bus mix.

The audio thread owns the fixed voice and stream state. It never parses, allocates, locks, reads files or calls the editor. A MIDI Reset clears the state at its offset. A control-thread `reset()` requires stopped callbacks.

At a same-rate settings swap, `adoptVoicesFrom` transfers the continuing notes and stream state once at block entry. A fresh processor starts clean. No playback state enters `PresetDocument` or the plug-in state codec.

## Compile and apply the key curve

The worker selects `KEYTRACKING1` through `KEYTRACKING4` by number, not file order. It copies 2 to 16 finite pitch and amount pairs in `[0,1]` with strictly increasing pitches. A missing or ambiguous active block, unsupported mode or invalid point returns a diagnostic. The worker never sorts, truncates or repairs imported data.

The voice samples the curve at `clamp(note / 127.0, 0.0, 1.0)` on a strike. Direct controls and modulation sources use the same position. An adopted voice samples a changed curve with its original key. The evaluator interpolates adjacent amounts and holds the end values. It passes the result through the connection once. The [mode](../specs/MODULATION_SOURCES.md#keytracking) selects the operation on the destination.

The [manual](https://roli.com/eu/manuals/equator2) names four modes but does not map their stored numbers. Paired exports must identify each code, including `2`. A flat curve with positive and negative Strike offsets distinguishes addition, scale and limits. Measure the mode alone and with a second mode in both orders. Block unproven combinations instead of treating every mode as Add.

## Build order

```text
Mode and pitch exports → Key curve and live destinations → Installed comparison
Shared route and note tests ────────────────┘
```

Branch `synth/keytracking`. The export cases and the shared tests can start together. `tests/synth/SourceProcessorTests.cpp` covers all four lanes, notes 0, 60, 120 and 127, an interior point and a pitch between points. It compares a bent route with the source curve alone. Two channels hold different keys during Glide, release, reuse and a live point edit.

The first destination cases cover `Amp Envelope:4`, `Filter 1:0` and Wavetable Position. A switched Noise slot receives no Position write. The same fixture tests live and inherited routes together, a changed endpoint, a duplicate and an unknown ID. Reopen the saved copy as a current document. Compare Gritty Sub Bass with a zero-weight control at low and high notes.

## Shared evidence

Each issue uses [the common audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/CONTRIBUTING.md#local-preset-compatibility) on its installed cases. `python tools\preset_audit.py` supplies file, version, first failure and asset results. A compile count cannot establish playback. Join each result to a native fixed-MIDI render in `tests/host/LocalPresetTests.cpp` by file hash. Require resolved active assets, finite audible output and the expected destination change against a muted route. Report the next failure instead of counting a fallback as a pass.

The [differential campaign](differential-parity.md) compares the controlled edit with Equator2 under [#274](https://github.com/sabbour/solstice/issues/274). Record the revision, preset hash, exact pair, mode, amount and curve. Include MIDI offsets, tempo, rate, block size, repeats and the first failed metric. Use the campaign tolerances and require an `audible-pass` for field credit. Keep audio and installed files local. Commit scalar results.

`solstice_tests_preset` compares current no-edit bytes and the unchanged spans of an older upgrade. `solstice_tests_synth` compares events at frames 511 and 512 across different block splits. Host and plug-in tests cover a rejected candidate, a settings transfer and a fresh restore. The tests also compare the next strike after each transition.

## Not in this phase

The existing editor owns point edits. This phase adds no controls or file fields. A shared effect destination needs its own voice selection evidence under #274.
