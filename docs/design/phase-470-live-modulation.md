# Phase 7 design: live modulation on destination knobs

Issue: [#470](https://github.com/sabbour/solstice/issues/470). Spec: [Live destinations](../specs/MODULATION_CONNECTIONS.md#read-a-live-destination). Phase: [Full synthesis and feedback](full-synthesis.md#slice-h-source-and-modulation-feedback). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this slice delivers

Filter 1 Cutoff shows the native modulation value while a note plays and releases. The same dial keeps its base tick and route range. The slice connects the existing marker to a played value in the standalone and Solstice VST3 editors.

## Starting point

`DesktopEditorEngine::feedback()` maps the `HostMidiRouter` snapshot through `LiveAudio` and `HostService`. `PluginEditorEngine::feedback()` builds a snapshot from the played MIDI queue and its release list. Both return `EngineFeedback` to the 30 Hz `EditorController` timer. The timer sends note gestures to the pianos and Expression graphs. `expressionMarkers()` picks the highest active feedback `voiceId`. In the plug-in, that ID encodes channel, key, and note owner, not DSP voice order. Neither path knows the final cutoff or when a voice finishes its audio release.

`LiveOutputCapture` already uses a fixed triple buffer for audio-to-editor data. Both native products also publish `PerformanceActivity` after render, but that buffer permits a read to mix fields from different blocks. A cutoff value must stay with its voice and revision. The destination snapshot uses the `LiveOutputCapture` exchange pattern beside the existing post-render activity calls. It does not copy waveform samples or change the note feedback path.

`StructureProjection` fills `ModulationVisual` with a static span and leaves `current` empty. It sums the reachable limits of the route curves with their signed weights and display scales. `Knob` puts those values on the slider. `SolsticeTheme::drawModulationSpan()` draws the base tick, arc, and optional dot. The renderer reads `current` as an offset from the base in dial coordinates, not as an absolute value.

## Take the cutoff from the audio path

`PresetProcessor::modulationFrames()` advances note-owned lanes in dependency order and supplies their values to the voice. For Filter 1 Cutoff, `SourceProcessor::renderPresetFrame()` uses `routedValue()` for the general routes. That function applies source polarity, curve, weight, and Keytracking rules. It skips the inputs that use the dedicated path. The dedicated path adds Strike 1, Slide 1, and Envelope 2 from `SourceOutputModulation`. That path advances a separate Envelope 2 state with the source voice gate. The voice mix passes the combined offset to `FilterProcessor::modulateCutoff()`.

`modulateCutoff()` bounds the combined offset to `[-1, 1]` and retunes at the existing control threshold. At a retune, `tune()` uses `clamp(baseHz × 750^offset, 20, 15000)` before the filter applies note keytracking. The schema maps raw cutoff `x` to `20 × 750^x` Hz. Thus the dial value is `clamp(baseRaw + tunedCutoffOffset, 0, 1)`. It represents the route-controlled cutoff before keytracking and sample-rate limits. The read uses the offset that the filter last applied, not the requested offset that still waits for a retune.

On the last rendered frame of each native chunk, `PresetProcessor` takes the value from the existing Filter 1 lane for one voice. It uses the greatest nonzero `VoiceMix::serial` among rendered voices. That serial comes from native note allocation and stays with the voice through release. A stolen or finished voice stops supplying a frame. There is no marker when Filter 1 has no cutoff consumer or no active compiled route to `Filter1Cutoff`. A routed zero offset is a valid value.

The tap does not evaluate curves again or change filter coefficients. Shared effects use their own `effectValue()` selection and release hold. A later effect marker must use the value that the shared effect receives.

## Publish one bounded value

The processor owns one staged value that the audio thread can read through `PresetProcessorAdapter`. It replaces the staged value after every nonempty chunk, including a chunk that ends without a rendered voice. For the first destination, the snapshot has one optional value for `Filter 1 Cutoff`, the selected voice serial, an engine stamp, and a sequence. The destination identity is fixed, so the snapshot needs no strings or route array.

`LiveAudio` and `SolsticeAudioProcessor` each own one preallocated exchange. The audio thread publishes the result of the last chunk once per nonempty callback. The message thread copies the latest complete snapshot. The exchange keeps just the latest value and permits no partial read. The callback does not allocate, lock, parse, or call the UI.

The engine stamp identifies the adopted native candidate and its reset epoch. The desktop maps the active `LiveAudio` generation to the document that it compiled. It compares the document object and not its revision, because each parsed preset starts again at revision zero. The plug-in uses the adopted compile request and its source document, not the editor restore count. The editor accepts a snapshot only for the current view state and reset epoch. This rule prevents old audio from moving a knob on a new or rejected preset.

Reset clears the staged value. A known reset, preset replacement, route or base edit, or engine switch clears the dot before the next valid sample. A pending preview keeps the dot clear until the audio matches the base and routes on screen. A rejected compile keeps the prior sound but leaves the dot unset for the changed view.

Hosted, empty, and missing snapshots clear the dot. If the sequence does not advance for 150 ms, the editor treats the snapshot as missing. Leaving `SYNTH` or detaching the editor clears the dot. On return, the editor waits for a publication newer than the snapshot present at entry.

## Update the existing dial

The desktop and plug-in include the destination snapshot in the existing `EditorEngine::feedback()` result. `EditorController` reads it on the existing 30 Hz timer. On `SYNTH`, it reaches the cutoff knob through `SynthPage::filter(0)` and `FilterCard::control("Filter 1 Cutoff")`. A narrow knob setter updates the existing `modulationCurrent` property. It repaints that dial when its marker changes and does nothing for an equal value.

The controller subtracts the knob's current normalized base from the reported absolute value. The theme adds the base back and limits the result to the dial endpoints. The dot follows the full dial and does not clamp to the static span. This path keeps the scalar control, static span, accessibility range, and edit state unchanged. A feedback tick does not rebuild a model, run layout, or send an edit action.

## Build order

### Slice A: Filter 1 Cutoff

Add the single cutoff value, connect it to the shared editor, and prove both ends with the existing synth and editor test targets. Keep other destinations on the static path.

In `solstice_tests_synth`, use the generated preset pattern from `overlapping notes keep separate Envelope 2 and Filter 1 state`. Route `Envelope 2:0` to `Filter 1:0` with nonzero attack, sustain, and release. Use an amp release long enough for the cutoff to move after Note Off. The value must move during attack, stay on the held plateau, and move toward base during release. Compare fixed samples with the expected normalized value from the envelope settings and route weights. A signed second route and a clipped endpoint expose double weighting, early clipping, and Hz in place of dial coordinates.

Start a higher-offset, higher-pitch note first and a lower-offset, lower-pitch note second, on separate member channels. The dot follows the second note, not the larger offset or the higher note number. Release the second note while the first stays held. The dot stays with the second through its release, then returns to the first. After the first voice ends, the snapshot has no cutoff value. The render must stay sample-equal with and without the tap, and the callback must allocate nothing.

In `solstice_tests_editor`, feed fixed snapshots into the 30 Hz update path. Check a changed value, a valid zero offset, and a repeated value. Check that idle, stale sequence, reset, and an older candidate clear the marker without a change to the base or arc. A hosted engine with note gestures and no destination value keeps both static. The update must touch the target knob instead of refreshing the page. Use a generated preset and the existing gallery for the dial proof.

## Not in this slice

Other destination read points, shared effect markers, source playback phase, and route coverage stay with their own slices. The dial uses the existing art and layout.
