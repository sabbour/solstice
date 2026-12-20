# Phase 7 design: live modulation on destination knobs

Issue: [#470](https://github.com/sabbour/solstice/issues/470). Spec: [Live destinations](../specs/MODULATION_CONNECTIONS.md#read-a-live-destination). Phase: [Full synthesis and feedback](full-synthesis.md#slice-h-source-and-modulation-feedback). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this slice delivers

Filter 1 and Filter 2 Cutoff, Resonance, and Drive show the native modulation value while a note plays and releases. Source 1 to Source 6 filter Cutoff, Resonance, and Drive show the same values when the filter displays and consumes the control.

Source 1 to Source 6 Level, Pan, Wavetable Position, and Wavetable Symmetry use the same path. The selected effect also shows its routed Dry / Wet control, or the equivalent Wet or Mix control, from the shared effect value. Each dial keeps its base tick and route range. The slice connects the existing markers to played values in the standalone and Solstice VST3 editors.

## Starting point

`DesktopEditorEngine::feedback()` maps the `HostMidiRouter` snapshot through `LiveAudio` and `HostService`. `PluginEditorEngine::feedback()` builds a snapshot from the played MIDI queue and its release list. Both return `EngineFeedback` to the 30 Hz `EditorController` timer. The timer sends note gestures to the pianos and Expression graphs. `expressionMarkers()` picks the highest active feedback `voiceId`. In the plug-in, that ID encodes channel, key, and note owner, not DSP voice order. Neither path knows the final cutoff or when a voice finishes its audio release.

`LiveOutputCapture` already uses a fixed triple buffer for audio-to-editor data. Both native products also publish `PerformanceActivity` after render, but that buffer permits a read to mix fields from different blocks. A cutoff value must stay with its voice and revision. The destination snapshot uses the `LiveOutputCapture` exchange pattern beside the existing post-render activity calls. It does not copy waveform samples or change the note feedback path.

`StructureProjection` fills `ModulationVisual` with a static span and leaves `current` empty. It sums the reachable limits of the route curves with their signed weights and display scales. `Knob` puts those values on the slider. `SolsticeTheme::drawModulationSpan()` draws the base tick, arc, and optional dot. The renderer reads `current` as an offset from the base in dial coordinates, not as an absolute value.

## Take the cutoff from the audio path

`PresetProcessor::modulationFrames()` advances note-owned lanes in dependency order and supplies their values to the voice. For the shared filter cutoffs and the source filter cutoffs, `SourceProcessor::renderPresetFrame()` uses `routedValue()` for the general routes. That function applies source polarity, curve, weight, and Keytracking rules. It skips the inputs that use the dedicated path. The dedicated Filter 1 path adds Strike 1, Slide 1, and Envelope 2 from `SourceOutputModulation`. That path advances a separate Envelope 2 state with the source voice gate. The voice mix passes each combined offset to `FilterProcessor::modulateCutoff()`.

`modulateCutoff()` bounds the combined offset to `[-1, 1]` and retunes at the existing control threshold. At a retune, `tune()` uses `clamp(baseHz × 750^offset, 20, 15000)` before the filter applies note keytracking. The schema maps raw cutoff `x` to `20 × 750^x` Hz. Thus the dial value is `clamp(baseRaw + tunedCutoffOffset, 0, 1)`. It represents the route-controlled cutoff before keytracking and sample-rate limits. The read uses the offset that the filter last applied, not the requested offset that still waits for a retune.

On the last rendered frame of each native chunk, `PresetProcessor` takes the applied filter values for one voice. It selects the greatest nonzero `VoiceMix::serial` once among rendered voices. That serial comes from native note allocation and stays with the voice through release. A stolen or finished voice stops supplying a frame. A filter control has no value when its filter has no displayed consumer or no active compiled route reaches that control. A routed zero offset is a valid value.

The filter keeps the normalized Resonance and Drive values after each consumer update. `FilterProcessor` returns no Resonance value for a Comb or waveshaper type because its UI hides Resonance. It returns no Drive value for a Comb type because its UI hides Drive. These rules keep the feedback marker on displayed controls that change the filter sound.

The source processor keeps the normalized Level and raw Pan positions that its gain stage consumes for each voice. Level routes store an offset from the normalized Level base. The gain stage combines and limits that value before it converts the normalized position to linear gain. Pan routes store the raw value from -1 to 1 that the stereo pan gains consume. The feedback path converts Pan to dial coordinates once per block. It does not recover Level from the Amp Envelope, converted gain, stereo channel, or post-fader output.

The wavetable renderer keeps Position in the dial range `0..1` after it combines the route offset with the base. It keeps Symmetry in the raw `-1..1` range used by the phase warp. The feedback path reads those applied values on the final rendered frame and converts Symmetry to dial coordinates once per block. It does not evaluate a route curve again. A non-Wavetable source, a disabled source, and a source that did not render the selected voice publish no Wavetable value.

The tap does not evaluate curves again or change filter coefficients. Shared effect markers use the value from `effectValue()` after its preview, route, limit, voice selection, and tail hold. The audio path records that applied value. It does not select a voice again for the marker or calculate a second route value.

## Publish one bounded value

The processor owns one staged value that the audio thread can read through `PresetProcessorAdapter`. It replaces the staged value after every nonempty chunk, including a chunk that ends without a rendered voice. The fixed snapshot has Filter 1 and Filter 2 Cutoff, Resonance, and Drive.

The snapshot also has Cutoff, Resonance, Drive, Level, Pan, Wavetable Position, and Wavetable Symmetry for six sources. Each of the 12 effect slots has one bounded mix value and the current effect type. Simple Delay also has its second Wet value. The snapshot includes the selected per-note voice serial, an engine stamp, and a sequence.

The processor reads each source destination on the final rendered frame. It reads only an explicitly routed and active source that rendered the selected voice. The Wavetable controls also require an available Wavetable source. The processor samples the already-applied effect mix values once at the end of the chunk. The supported destination identities are fixed, so the snapshot needs no strings or route array.

`LiveAudio` and `SolsticeAudioProcessor` each own one preallocated exchange. The audio thread publishes the result of the last chunk once per nonempty callback. The message thread copies the latest complete snapshot. The exchange keeps just the latest value and permits no partial read. The callback does not allocate, lock, parse, or call the UI.

The engine stamp identifies the adopted native candidate and its reset epoch. The desktop maps the active `LiveAudio` generation to the document that it compiled. It compares the document object and not its revision, because each parsed preset starts again at revision zero. The plug-in uses the adopted compile request and its source document, not the editor restore count. The editor accepts a snapshot only for the current view state and reset epoch. This rule prevents old audio from moving a knob on a new or rejected preset.

Reset clears the staged value. A known reset, preset replacement, route or base edit, or engine switch clears the dot before the next valid sample. A pending preview keeps the dot clear until the audio matches the base and routes on screen. A rejected compile keeps the prior sound but leaves the dot unset for the changed view.

Hosted, empty, and missing snapshots clear the dot. If the sequence does not advance for 150 ms, the editor treats the snapshot as missing. Leaving `SYNTH`, leaving `EFFECTS`, or detaching the editor clears the dot. On return, the editor waits for a publication newer than the snapshot present at entry.

## Update the existing dial

The desktop and plug-in include the destination snapshot in the existing `EditorEngine::feedback()` result. `EditorController` reads it once on the existing 30 Hz timer. On `SYNTH`, it reaches the shared cutoff knobs through `SynthPage::filter()`, the source filter knobs through each expanded `SourcePanel`, and the source Level and Pan knobs through `SourceCard`. On `EFFECTS`, it finds the selected slot's existing Dry / Wet, Wet, or Mix knob. The page copies the static route span from the setting's `FieldValue`. A narrow knob setter updates the existing `modulationCurrent` property. It repaints each dial when its marker changes and does nothing for an equal value.

The controller subtracts the knob's current normalized base from the reported absolute value. The theme adds the base back and limits the result to the dial endpoints. The dot follows the full dial and does not clamp to the static span. This path keeps the scalar control, static span, accessibility range, and edit state unchanged. A feedback tick does not rebuild a model, run layout, or send an edit action.

## Build order

### Slice A: Filter 1 Cutoff

Add the single cutoff value, connect it to the shared editor, and prove both ends with the existing synth and editor test targets. Keep other destinations on the static path.

In `solstice_tests_synth`, use the generated preset pattern from `overlapping notes keep separate Envelope 2 and Filter 1 state`. Route `Envelope 2:0` to `Filter 1:0` with nonzero attack, sustain, and release. Use an amp release long enough for the cutoff to move after Note Off. The value must move during attack, stay on the held plateau, and move toward base during release. Compare fixed samples with the expected normalized value from the envelope settings and route weights. A signed second route and a clipped endpoint expose double weighting, early clipping, and Hz in place of dial coordinates.

Start a higher-offset, higher-pitch note first and a lower-offset, lower-pitch note second, on separate member channels. The dot follows the second note, not the larger offset or the higher note number. Release the second note while the first stays held. The dot stays with the second through its release, then returns to the first. After the first voice ends, the snapshot has no cutoff value. The render must stay sample-equal with and without the tap, and the callback must allocate nothing.

In `solstice_tests_editor`, feed fixed snapshots into the 30 Hz update path. Check a changed value, a valid zero offset, and a repeated value. Check that idle, stale sequence, reset, and an older candidate clear the marker without a change to the base or arc. A hosted engine with note gestures and no destination value keeps both static. The update must touch the target knob instead of refreshing the page. Use a generated preset and the existing gallery for the dial proof.

### Slice B: shared and source filter cutoffs

Add Filter 2 Cutoff and Source 1 to Source 6 Filter Cutoff to the same fixed snapshot. The source processor reports the cutoff position after its filter applies the route. The preset processor reads all supported cutoffs from the one selected voice and reports an unsupported or inactive destination as empty.

The synth test routes Envelope 2 and Macro to all eight cutoffs. It checks the applied coordinates through release, sample equality, and no allocation. It also counts source cutoff reads to prove that one 512-frame block performs one read per available routed and enabled source and no read for a disabled or unavailable source. A split-zone case leaves one source marker empty while its peer shows. The two-voice test checks the shared and source filter values against the newest voice through release and no allocation. The editor test sends all eight values through the existing 30 Hz path and checks the base values and static ranges remain unchanged.

### Slice C: source Level and Pan

Add Source 1 to Source 6 Level and Pan to the same fixed snapshot. The source processor reports the normalized Level and Pan positions that its gain stage consumes. It does not report envelope amplitude, converted mixer gain, or post-fader volume. The preset processor reads one selected source serial on the final rendered frame and leaves unavailable split sources empty.

The synth test routes Envelope 2 and Macro to both controls on all six sources. It checks the consumer positions through release, sample equality, and zero allocation. Read counters make sure that one 512-frame block reads each available route once. The split-zone test leaves one source static, and the two-voice test keeps the newest held or released voice. The editor test sends all 12 values through the 30 Hz path and keeps the base values and route ranges unchanged.

### Slice D: shared and source filter Resonance and Drive

Add Filter 1 and Filter 2 Resonance and Drive to the fixed snapshot. Add the same two source-filter controls for Source 1 to Source 6. The filter processor reports the normalized value passed to its displayed consumer. A source value stays empty when the route was not compiled, the source did not render the selected voice, the filter is off, or the current filter type hides that control.

The synth test routes Envelope 2 to all 16 controls. It checks the applied coordinates through release, sample equality, disabled and unrouted states, one read per active routed source, and zero allocation. The two-voice test checks these controls with the newest held or released voice. The editor test routes all 16 controls and moves only the existing markers. The plug-in test proves the shared controls and the Source 1 equivalents through its real render path.

### Slice E: source Wavetable Position and Symmetry

Add Wavetable Position and Symmetry for Source 1 to Source 6 to the same fixed snapshot. The existing controls read the exact Position and phase-warp Symmetry values that the selected voice last used. Convert only Symmetry from the raw range to dial coordinates.

The synth test routes an envelope and Macro to all 12 controls. It checks the applied coordinates through release, the newest rendered voice, reset, sample equality, and zero allocation. It proves one read per available routed source and no read for disabled, unrouted, or non-Wavetable sources. The editor test moves the existing `WT Pos` and `Symmetry` knobs without changing their base values, route ranges, preset bytes, or hosted behavior. The native and plug-in integration tests prove the Source 1 path.

### Slice F: shared effect mix

Add one live mix value for each active effect slot. Include the left and right Wet controls of Simple Delay. The processor captures the exact value that `effectValue()` sends to the current type's effect control. It copies the fixed values at the end of one native chunk. No feedback path evaluates a route or reads a voice during the sample.

The snapshot leaves a value empty when the slot is off or the route targets another type. It also leaves the value empty when the mix has no active global route, note, or held tail. The hold keeps a per-note value through release and the shared effect tail. The editor checks the snapshot type against the selected slot type before it moves the existing knob marker. Reset, stale feedback, a hosted engine, and a page change clear the marker.

The synth test uses a routed Big Reverb Dry / Wet value. It compares every sample with a fixed mix, checks the exact applied position, and checks zero allocations. It proves the marker through note release and the effect tail. It also proves that disabled and type-mismatched slots stay empty. The editor test proves the static span, current marker, type mismatch, reset, and hosted clears. The native and plug-in tests prove the fixed publication path in Release.

## Not in this slice

Other destination read points, source playback phase, and route coverage stay with their own slices. The dials use the existing art and layout.
