# Design: shared native performance layers

Part of [#237](https://github.com/sabbour/solstice/issues/237). Spec: [Performance](../specs/PERFORMANCE.md). Architecture: [Native performance](../ARCHITECTURE.md#native-performance).

## What this phase delivers

One held key can drive a timed chord in both native players. The player can move a macro or change an effect without a second attack or a break in the tail. The same performance must run in a DAW with the editor closed. This puts the clock, modulation and effects in `synth`.

## Starting point

At `4a82c5cb`, [LiveAudioEngine](../../src/host/LiveAudioEngine.cpp) and [SolsticeAudioProcessor](../../src/plugin/SolsticeAudioProcessor.cpp) both use [PresetProcessorAdapter](../../src/synth/PresetProcessorAdapter.cpp). The adapter merges MIDI and splits host blocks into chunks of at most 512 frames. The plug-in supplies its layout, local events and tempo. The desktop passes one MIDI buffer and uses the default adapter layout. That loses the distinction between local and external notes at this boundary.

[PresetProcessor](../../src/synth/RuntimePreset.cpp) annotates each event once before it sends the event to six source slots. It also owns the note clocks, filters, output buses and rack. A pattern inside [SourceProcessor](../../src/synth/SourceProcessor.cpp) counts a strike once per source. A timer in the editor cannot place a strike at an exact sample within a block.

The compiler already builds `RuntimeModulationRoute` records. Some macro paths still select a control by position, such as X for Chorus Speed and Y for Chorus Mix. [EffectRack](../../src/synth/EffectRack.h) already owns two stereo lanes and supports live Chorus and Big Reverb values. Replacing special cases inside these paths prevents a second matrix or rack from applying a change twice.

## Keep settings separate from notes

The shared editor uses the existing controls in `ui/components`, `MacroPad`, `LowerWorkspace`, the modulation views and the effect inspector. `ui` reads typed models and emits typed actions. The note controls change only `PerformanceConfig`. The message thread in `editor` validates each action and sends the complete value through [EditorEngine](../../src/editor/EditorEngine.h). No component sends generated notes, reads a processor or owns a clock.

The following values cross the native boundary:

| Value | Fields and lifetime |
| --- | --- |
| `PerformanceConfig` | Smart Chords switch, major or minor, Spread switch, Arpeggiator switch, up or down, gate percent 1–100, clock mode, `Subdivision` and free beat duration. Defaults: both tools and Spread off, major, up, 50%, Sync, 1/2 beat, 500 ms. |
| `PerformanceSnapshot` | Existing Macro 1–3, X, Y, Master, master enable and tempo, plus one copy of `PerformanceConfig` per host block. |
| `MidiEvent` | Chunk offset, kind, key, velocity, channel, local flag, stream, controller and value. The caller lends the ordered input for one call. |
| Scheduled note | A `MidiEvent` with a note edge, chunk offset, output pitch, velocity and original channel, local flag and stream. The transformer retains the owning key and strike serial until release. |

The desktop `HostService` and each plug-in processor own their settings beyond the lifetime of an editor or candidate. The switches and choices fit in one lock-free 32-bit word. The control side publishes one validated word. The audio thread reads it once at host block entry and reuses it for every chunk. An invalid action returns a reason and leaves the last value intact.

`DesktopEditorEngine` and `PluginEditorEngine` adapt the same actions. The native desktop path must pass its actual `MidiChannelLayout` and keep local piano events separate through `LiveAudio`. It uses the adapter's additional input for local events at block entry. The desktop router keeps device selection and feedback. The adapter applies the zone rule once, including master-channel expansion. Equal offsets keep input order, with external events before local events.

The plug-in stores the settings in [PluginState](../../src/plugin/PluginState.h) version 3. Eight bytes follow the version 2 fields: Smart Chords switch, chord, Spread switch, Arpeggiator switch, direction, gate percent, clock mode and subdivision index. A little-endian unsigned 16-bit value follows for the free beat duration in milliseconds. Switches use 0 or 1. Major, Up and Sync use 0. Versions 1 and 2 supply defaults.

A bad size or value rejects the restore before publication. Unknown versions retain the [opaque restore contract](../specs/SOLSTICE_VST3.md#save-and-restore-a-project). The processor restores settings with the project, never with a preset edit. The six existing automation IDs keep their meanings. The settings contain no held keys, clock phase or voice state. `preset` continues to read and edit bytes without JUCE or host types.

## Schedule before voice allocation

Each `PresetProcessor` owns one `MidiTransformer`. Its audio thread consumes the sorted input, the prepared sample rate, the block tempo, the settings and the current frame count. It emits events directly into the existing frame loop before `annotateModulationEvent`. Each scheduled strike thus gets one preset voice and serial for all sources. With both switches off, the loop passes the input through unchanged.

The transformer retains a fixed table of 16 held keys across chunks, equal to `mpeVoiceCount`. Each entry stores `(local, stream, channel, key)`, strike serial, velocity and up to three pitches. A separate clock and cursor serve each of the existing 32 streams. A stream covers one origin and one MPE zone or one Standard channel. The adapter filters invalid channels before expansion into chord tones.

Major uses offsets `(0, 4, 7)` and minor uses `(0, 3, 7)`. The transformer omits pitches outside 0–127. It groups equal output pitches on the same channel and origin. A 16-bit mask identifies the keys that own each tone. A repeated strike replaces its old entry before expansion. The native voice limit and oldest-voice rule still apply.

Without the Arpeggiator, the first owner starts a tone and the last release ends it. Spread gives each held key its own interval phase and next tone index. The root starts immediately. Each deadline adds the next tone to the owner mask. Release or replacement cancels the remaining tones by strike serial.

With the Arpeggiator, the transformer uses the complete chord instead of the Spread deadlines. It orders distinct tones by pitch and then channel. Down reverses the order. Step `n` selects `n mod count` from the current list. The earliest remaining owner supplies the velocity of a shared tone. The cursor starts at zero with the first key and clears with the last release.

The transformer keeps the latest bend, CC 74 and pressure for each held channel. It forwards changes at their input offsets. After a generated strike, it reapplies the current gestures before that sample sounds. This lets a pressure change during a gate gap reach the next tone. The final release clears the channel values. Note-on with velocity zero follows the note-off path.

At each frame, the transformer consumes input events in order before it tests the gate and step deadlines. The last owner to release a tone at a gate deadline supplies the real Lift. This cancels the pending release for that tone. A due gate sends note-off with velocity zero before the next step. A reset at a step boundary cancels the step. A deadline at the end of a chunk belongs to offset zero of the next chunk.

### Use one rational grid

`Subdivision` selects one reduced pair of positive integers `{numerator, denominator}`. The table reuses the 17 beat values of [modulationSyncBeats](../../src/synth/Modulation.cpp) in their existing order. That function can read the same pairs without a change to its normalized input. A quarter note is one beat. The stable indexes start at zero:

```text
1/128  1/96  1/64  1/48  1/32  1/24  1/16  1/12  1/8
1/6    1/4   1/3   1/2   2/3   1/1   3/2   2/1
```

The editor formats the fraction for display. The note controls emit only `PerformanceConfig`, never a floating-point note label or a timer event. The selector sets the index in that value. A double-click reset selects index 12. The editor rejects invalid indexes and free beat durations outside 50–2,000 whole milliseconds before publication.

Both tools use the same clock calculation. Sync uses `beatSeconds = 60 / BPM`. A nonfinite or nonpositive tempo uses 120 BPM. Free mode uses `beatSeconds = freeBeatMs / 1000` and ignores host tempo. A step lasts `sampleRate × beatSeconds × numerator / denominator` frames.

Each clock starts at phase zero and advances by the reciprocal of that duration per sample. The gate deadline is `gatePercent / 100` and the step deadline is one. The first sample at or past a deadline emits the event. The clock carries the division remainder across intervals and chunk boundaries. For a constant rate, event `n` falls at `start + ceil(n × stepFrames)`, never `start + n × ceil(stepFrames)`.

Each interval takes the current grid, clock mode and free duration at its start. Each arpeggio step also takes the gate and direction. A synchronized tempo change alters the increment at block entry without a phase reset. The clock admits at most one step per sample. A note tool switch, active Spread switch or active chord change ends the old outputs at offset zero. The transformer consumes releases at that offset before it rebuilds the outputs from held keys.

`AllNotesOff` releases the affected voices and `AllSoundOff` clears them. Both remove the corresponding keys and deadlines. Editor close releases local input alone. Reset, preset replacement, layout change and project restore clear the schedule. A compatible same-rate edit transfers the table, gestures and phase with `adoptVoicesFrom`. A stale gate must never release a newer strike.

The fixed table holds at most 48 tones. Direct emission avoids a second event queue and leaves space for every release. At capacity, an active tool refuses a new key and publishes a limit flag for the editor. It still accepts releases and replacements. With both tools off, the table mirrors the held native voices, including voice theft. This lets the player enable a tool without a new key press or a change to direct playback.

If the adapter exceeds its raw or expanded input budget, it discards the incomplete batch and clears the affected notes and schedule. It reports the overflow through the same flag. This prevents a lost note-off from leaving a permanent chord.

## Compile a macro connection once

`compileRuntimePreset` resolves each `MODMATRIX` pair on the worker. A `MacroRoute` is the macro form of [RuntimeModulationRoute](../../src/synth/Modulation.h) in the same ordered table of 128 routes. It uses the existing compiled curve and stores the following facts:

| Field | Meaning |
| --- | --- |
| Source | Index 0–4 for Macro 1, Macro 2, Macro 3, X and Y |
| Destination | `RuntimeModulationDestination`, target instance and parameter index |
| Transfer | Compiled `TransferCurve` and the signed finite `weight` |
| Range | Minimum, maximum and conversion for the target in its preset units |
| Scope | Voice for a note destination, global for a shared clock or rack setting |

The compiler derives scope and range from the resolved destination, not from the macro number. It keeps the [pair and curve validation](../specs/MODULATION_CONNECTIONS.md#decide-what-plays), including inactive slots and inherited pairs. An unsupported current pair reports its one-based row and both endpoint IDs. A failed compile leaves the accepted processor active.

`EditorEngine::setPerformance` keeps the existing gesture edges. The plug-in writes its stable DAW parameters and the desktop writes its live values. The audio thread reads normalized values in `[0,1]` at block entry. A newer automation revision wins over a delayed preset load. The feedback timer reads bounded snapshots for the macro controls and destination markers. It never drives the sound.

For input `u`, `evaluateModulationRoute` returns `weight × curve(u)`. Each destination starts from its base and sums the macro and other offsets in document order. It applies [Keytracking and range rules](../specs/MODULATION_CONNECTIONS.md#combine-routes-and-notes) before conversion to sound units. The display scale never changes the weight. A voice destination uses that voice's other inputs. A global destination evaluates once for the instrument, even during a tail with no keys down.

Each migrated destination stops reading its old positional macro path in the same change. For example, `Macro:4` to `Effect 7:16` reaches Chorus Dry / Wet through one global route. It must not also reach the old Y setter as a second offset.

## Use the same curve for the graph and the sound

The existing [curve evaluator](../../src/synth/Modulation.cpp) already plays bends and repeated X coordinates. A graph that joins the stored points with straight lines hides the response between those points. `TransferCurve` gives the editor and audio processor one normalized form of the existing `ModulationCurve`. The compiler owns the conversion and copies the result into each route or Expression lane. The audio thread reads that fixed value without a document reference.

Each populated `TransferCurve` holds a count and 2–16 ordered points `{x, y, coefficient}`. X and Y are finite in `[0,1]`. X can repeat but cannot decrease. Each finite coefficient in `[-1,1]` belongs to the outgoing segment. An absent coefficient means zero. The compiler retains the [empty curve rules](../specs/SYNTH_ENGINE.md#empty-endpoints-and-curves) before it builds a populated curve.

For Glide and relative Slide, the compiler maps both axes from `[-1,1]` to `[0,1]` with `(v + 1) / 2` after Slide mode conversion. Playback maps the input once and returns `2 × y − 1` before the next route. Preset edits map back to the stored domain. This keeps the graph normalized without a second polarity conversion or a change to the stored coordinates.

For a positive width, the [transfer rule](../specs/SYNTH_ENGINE.md#transfer-rule) uses `t = (x − x0) / (x1 − x0)` and `y = y0 + (y1 − y0) × t^(2^(2 × coefficient))`. Outside the point range, the nearest endpoint holds. At an exact X, the first Y wins. The following interval starts at the last Y of that run. Vertical steps and the final point retain their coefficients without an evaluation or a handle.

On the message thread, `editor` samples this evaluator into `CurveModel::trace` and includes every vertical point in order. Both [ModulationPopup](../../src/ui/panels/ModulationPopup.cpp) and [ModulationEditor](../../src/ui/panels/ModulationEditor.cpp) reuse [CurveGraph](../../src/ui/components/CurveGraph.h). The graph receives a handle at each positive-width segment midpoint on the trace. Typed bend actions identify the left point, coefficient and gesture. The component needs no `synth` dependency.

The existing mouse-down selects a point and retains its grab offset. Drag sends Preview. Mouse-up sends one Commit for a change. Escape sends Cancel and suppresses the later Commit. A bend drag changes the coefficient within its limits and keeps both point positions. A handle double-click commits zero, a point double-click selects it and a background double-click adds a point at the pointer.

Route ends keep X fixed and Expression ends keep both coordinates fixed. A route point can meet its neighbor without crossing it. Expression edits keep the [interior point rules](../specs/PRESET_EDITING.md#change-the-preset-structure). Insert uses the midpoint X and the evaluated Y of the selected outgoing segment of positive width. A new point starts with zero curvature and the preceding point keeps its coefficient. Delete or Backspace removes one interior point and leaves the preceding coefficient on the joined segment.

The editor sends a validated preview to the native route or Expression lane through a bounded snapshot. Cancel restores the accepted curve. The [structural plans](../../src/preset/Structural.cpp) add route point insertion, removal and `coef` edits on routes and Expression curves. Each edit changes owned spans in one undo step. An invalid count, stale revision or loss of unknown bytes rejects the edit and restores the accepted graph and sound.

## Keep the prepared stereo rack

`RuntimeEffectChain` replaces the name `EffectRackConfig` on `RuntimePreset::effects`. It contains rack bypass, `EffectRouting` and 12 ordered `EffectSlotConfig` values. A slot has an `EffectType`, power and its typed settings, such as `ChorusConfig`. The compiler reads the active type and validates its settings. It checks the delay storage budget before `EffectRack` allocates histories off the audio thread.

The processor owns the rack and three `StereoBlock` buses. Source and filter sends join before the per-voice output gains. The rack borrows four distinct channel buffers for FX 1 and FX 2, a frame count and tempo. Dry stays outside the rack.

The rack processes slots 1–6 first. In Mixed, it adds FX 1 to FX 2 and clears FX 1 before slots 7–12. Parallel keeps the lanes separate. Rack bypass returns both lane inputs unchanged. The processor sums the resulting lanes with Dry, then applies Preset Level and Master.

Live updates carry the accepted generation, slot index, expected type, parameter and finite value in preset units. The message thread publishes a fixed snapshot of active previews through the [triple buffer pattern](../../src/synth/LiveOutput.h). The audio thread reads it at block entry and combines each base with the live routes before the affected span. It uses the existing `setChorus` and `setBigReverbMix` paths and the Utility ramps. It finishes the previous span before a mid-block value change or reset. This keeps the new setting out of earlier samples.

The rack ignores stale generations and mismatched slot types. A cancel restores the accepted base. A commit uses the existing edit plan and keeps the preview until the accepted revision takes its place. A rejection removes the preview and reports the slot and field.

For a continuous edit, `adoptVoicesFrom` transfers the matching rack and applies the new targets to its existing histories. This extends the current identity check, which replaces the rack after a change to an effect setting. A type, power, order, routing or storage change requires a newly prepared rack. Feedback routing and invalid settings fail before the swap.

The callback adopts at most one prepared candidate at block entry. The control side keeps the old processor and borrowed assets alive until audio acknowledges the swap. It then retires them off the audio thread. Audio code never allocates, frees, locks, parses, opens files, calls the UI or reads plug-in state.

## Compare the same performance

The native tests use generated presets and fixed events. They run without ROLI software. The optional desktop comparison uses the existing `host` probe and the patched Studio Player 1.4.1 VST3. The probe checks the hash, loads the same preset through `PresetStateAdapter`, waits for [readback](../specs/PRESET_FORMAT.md#state-replacement-and-readback) and primes one silent block. The measured timeline starts after priming.

The note test compares the transformer output against a written event list. The sound test then feeds that same list to both instruments with note generation off. This isolates sound differences from timing errors. A test of a reference note tool needs observable output events and matching settings. Audio alone cannot establish which MIDI notes the reference generated.

Each A/B pair records the fixture ID, build and reference identities, preset and asset hashes, MPE layout, sample rate, block sizes and tempo timeline. Both runs use the same initial settings, event order, trim and latency compensation. The report keeps three separate results:

| Evidence | Comparison |
| --- | --- |
| MIDI | Exact input and scheduled absolute frame, kind, key, channel, origin, velocity, controller and value. Name the first missing, extra or different event. |
| Parameters | Requested ID, normalized value, block frame, observed ID and readback. Check the UUID and changed preset fields separately. Map X and Y to [Synth Macro 4 and 5](../specs/PRESET_FORMAT.md#public-parameters). |
| Audio | Finite stereo output, onset, peak, RMS, side RMS and release tail for control and changed runs. Apply the [differential limits](differential-parity.md#decide-the-case-outcome) and record the first failed metric. |

An unavailable observation gets a blocked result and a reason. A successful state load gives no MIDI or audio pass. A mismatch identifies the first difference. Native repeats require equal samples on both channels for the same timeline. Rendered audio and reference state stay local. Git holds generated inputs and scalar evidence.

## Build order

The three paths share existing processor boundaries, so their focused tests can start independently. The combined fixture needs all three paths.

```text
A  Note schedule ───────┐
B  Macro routes ────────┼──> D  Combined performance and reference replay
C  Stereo rack ─────────┘
```

### Slice A: Note schedule

Branch `synth/performance-notes`. Add the transformer, shared settings, editor actions, adapter inputs and project restore.

The fixture uses 48 kHz, 120 BPM, major chords, ascending eighth notes and a 50% gate. A strike on key 60 at frame 511 uses channel 2 and velocity 96. Notes 60, 64 and 67 start at frames 511, 12,511 and 24,511. The first release falls at 6,511. A tempo change to 60 BPM at 6,511 moves the second strike to 18,511.

The synth, host and plug-in tests repeat the timeline across splits at 511, 512 and 513. They cover simultaneous releases, channel expression during gaps, shared tones, overload, reset, bypass, a live swap and old project restore.

The fine-grid A/B fixture uses 1/128 beat at 48 kHz and 120 BPM. Spread starts the triad at relative frames 0, 188 and 375. The Arpeggiator adds steps at 563 and 750. At frame 375, a change to 60 BPM moves the next synchronized strike to 750. The free control uses 500 ms per beat and keeps the strike at 563. An early key release at 187 cancels both later Spread tones.

### Slice B: Macro routes

Branch `synth/performance-macros`. Replace positional reads with the compiled records. A held tone compares Macro 1 to Source Level against a zero-weight control. A second case drives Chorus Mix with Y. Inputs 0, 0.5 and 1 exercise a bent curve, both signs and a mixed-sign sum. One and three voices must give the same global value. Desktop gestures and DAW automation must reach the same block without a reload.

The curve A/B fixture holds Macro 1 at 0.5 on a Source Level route with unit weight and zero base. The straight identity control gives 0.5. A left coefficient of 0.5 gives 0.25. The trace, destination snapshot, saved coefficient and stereo level must agree with each shape. A step through `(0.5,0.25)` and `(0.5,0.75)` gives 0.25 at the tie and starts the next interval at 0.75.

The editor tests cover drag, Escape, double-click insertion, handle reset, Delete, undo and reopen. A seventeenth point, an endpoint deletion and an unsafe byte replacement must leave the document unchanged. Both native players must render the same edited curve.

### Slice C: Stereo rack

Branch `synth/performance-effects`. Reuse the typed chain and add continuous updates to the prepared rack. An asymmetric stereo impulse distinguishes channel exchange from a gain change. A mute in slot 7 cuts FX 1 in Mixed and preserves it in Parallel. Dry must match in both cases. A live mix change during a tail, cancel, reset, stale update and failed storage plan exercise the state transitions.

### Slice D: Combined performance and reference replay

Branch `test/performance-replay`. A held triad drives the two macro cases through a Chorus in slot 7. Compare the native players with the editor closed and replay the fixed notes through the optional probe. The tests distinguish a wrong release frame, a missing parameter and an audio mismatch. They also exercise a missing reference and a rejected candidate without loss of the accepted sound.

## Not in this phase

The note tools play the native instrument. MIDI export, a pattern editor, extra DAW automation IDs and new `.equatorpreset` fields are outside this phase. The existing effect and modulation specifications own new algorithms and destination coverage. The Solstice VST3 never hosts Studio Player. All native processing uses original Solstice code.
