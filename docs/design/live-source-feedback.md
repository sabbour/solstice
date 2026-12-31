# Phase 7 design: live source traces and route markers

Issue: [#237](https://github.com/sabbour/solstice/issues/237). Specs: [Show source playback](../specs/SYNTH_ENGINE.md#show-source-playback) and [Read a live destination](../specs/MODULATION_CONNECTIONS.md#read-a-live-destination). Phase: [Full synthesis and feedback](full-synthesis.md#slice-h-source-and-modulation-feedback). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#live-source-trace).

## What this phase delivers

While a note plays through the Solstice engine, each powered-on source row and the expanded source show the trace of that source only. A sine in Source 1 and a saw in Source 2 show a sine and a saw. Each routed knob shows the live marker, not only the knobs of the [live destination design](phase-470-live-modulation.md). An envelope routed to Coarse or to an LFO Rate moves the marker during the note and its release. The marker clears when the voice ends. The hosted Studio Player path stays static, because it has no internal values.

## Starting point

`SynthPage::setLiveOutput()` receives one analyzed snapshot of the device output. The page gives the same waveform to every source row and expanded panel. The user cannot see what one source plays, because the trace is the mix of all sources after the filters and effects.

`PresetProcessor::processBlock()` already has the output of each source for each voice in `sourceFrames`, before the filters. It also stages one `LiveDestinationValue` at the end of each chunk. That value holds 48 applied positions and the effect mixes. Each of them needs a read point in the consumer, so this method does not scale to the 230 runtime destinations.

`StructureProjection` already computes the static span of each routed knob. It adds, for each stored connection, the amount times the curve output at the ends of the source range. The amount uses the `amountScale` of the destination field, so the span is in dial units.

## Trace each source

The processor keeps one ring of `LiveSourceSnapshot::capacity` samples for each of the six sources. For each frame, the ring gets the mono output `(left + right) / 2` of the most recent voice that the source renders, or zero when the source renders no voice. The most recent voice is the same voice that the markers follow. One voice gives a clean cycle of the source shape. A sum of a chord would not show the shape. The ring writes six floats for each frame and does not allocate.

After each quarter of the ring, the processor copies the rings in time order into a caller slot. `LiveSourceExchange` owns three slots, the same triple buffer as `LiveOutputCapture`. The audio thread writes the free slot and commits it, so the reader never sees a partial copy and the audio thread needs no large stack buffer. `LiveAudio` and `SolsticeAudioProcessor` each own one exchange and fill it after each native callback. The hosted engine never fills it.

The editor reads the snapshot on its 30 Hz timer through `EditorEngine::sourceOutput()`. It reuses the trigger-aligned waveform of the analyzer for each source. A source with a peak under the analyzer silence floor gives an empty trace, so its graph shows the static shape. A sequence that does not advance clears the traces, as for the analyzer. `SynthPage::setLiveSources()` gives each row and panel its own trace. The analyzer keeps the mixed output.

## Mark every routed knob

The audio thread does not read each consumer. It sends the current value of each route source for the selected voice. There are 51 source lanes: the Amp Envelope, Envelope 2 to 5, LFO 1 to 5, Multi-mod 1 and 2, Math 1 to 4, four lanes of Strike, Glide, Slide, Press, and Lift, Glidetracking, five macros, Keytracking 1 to 4, Note On Randomise 1 to 4, and the Flip Flop. The processor reads each lane once at the end of the chunk with `modulationSourceValue()`, the same function that the routes use. It records the value and its polarity. This adds 51 fixed reads for each chunk and no allocation.

`liveRouteInput()` maps a stored source name, for example `LFO 2:0`, to its lane with the same parser as the compiler. `projectStructure()` puts one `LiveRoute` in `StructureChoices` for each stored connection that has a lane and a mapped destination field. The route holds the compiled curve and the amount in dial units. On each tick, the editor adds `evaluateModulationRoute()` or `evaluateBipolarModulationRoute()` for each route of a knob. The sum is the marker offset from the base, in the units of the static span. A knob with a route from a source that has no value shows no marker.

The static span must use the same rule, or the marker can leave the range that the knob shows. The engine reads a bipolar source, for example a bipolar LFO, Glide, or relative Slide, as `2 × curve(x) - 1`. The span therefore maps the lowest and highest curve output of a bipolar source the same way. It reads the polarity from the same preset fields as the compiler: `LFO N Polarity`, `Multi-mod N Polarity`, `Randomise N`, `Flip Flop 1`, and `Slide Absolute To Relative Mode Enabled`.

This marker is the route sum, not the value that the consumer applies. It does not include the clamp of the consumer or the Keytracking modes. The 48 applied positions and the effect mixes stay on their exact path, and the route sum does not replace them. The engine stamp, the stale limit, and the page rules of the live destination design apply to both.

The editor finds the knobs on the shown page. It checks `SYNTH`, `ROUTING`, or `EFFECTS` and the lower workspace for visible knobs with a static span. A page change clears the old markers. A tick does not rebuild a model or run layout, and `Knob::setModulationCurrent()` does nothing for an equal value.

## Build order

The two parts are independent. The source trace and the route marker share only the existing feedback timer.

### Slice A: source traces

Add the source rings, the exchange, the engine read, and the page setter.

Tests:

- A synth test plays a sine in Source 1 and a saw in Source 2. Each published trace has the shape of its source, and a source without a voice has a zero trace. The render allocates nothing.
- A UI test gives two different traces to the page. Each row shows its own trace, and a powered-off source keeps its static shape.

### Slice B: route markers

Add the route lanes to the destination value, the lane parser, the projected routes, and the editor sum.

Tests:

- A synth test routes Envelope 2 to Coarse and to LFO 1 Rate. The Envelope 2 lane moves during the attack and the release and is empty after the voice ends.
- An editor test sends lane values through the 30 Hz path. The Coarse and LFO Rate knobs show the route sum, and the marker clears without a voice.

## Not in this phase

The Studio Player host has no internal values, so it stays static. A Keytracking Scale or Limit route adds to the sum and does not use its mode.
