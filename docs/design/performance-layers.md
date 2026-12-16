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
| `PerformanceConfig` | Smart Chords enabled, major or minor, Arpeggiator enabled, up or down, eighth or sixteenth, integer gate percent 1–100. Defaults: both off, major, up, eighth, 50%. |
| `PerformanceSnapshot` | Existing Macro 1–3, X, Y, Master, master enable and tempo, plus one copy of `PerformanceConfig` per host block. |
| `MidiEvent` | Chunk offset, kind, key, velocity, channel, local flag, stream, controller and value. The caller lends the ordered input for one call. |
| Scheduled note | A `MidiEvent` with a note edge, chunk offset, output pitch, velocity and original channel, local flag and stream. The transformer retains the owning key and strike serial until release. |

The desktop `HostService` and each plug-in processor own their settings beyond the lifetime of an editor or candidate. The switches and choices fit in one lock-free 32-bit word. The control side publishes one validated word. The audio thread reads it once at host block entry and reuses it for every chunk. An invalid action returns a reason and leaves the last value intact.

`DesktopEditorEngine` and `PluginEditorEngine` adapt the same actions. The native desktop path must pass its actual `MidiChannelLayout` and keep local piano events separate through `LiveAudio`. It uses the adapter's additional input for local events at block entry. The desktop router keeps device selection and feedback. The adapter applies the zone rule once, including master-channel expansion. Equal offsets keep input order, with external events before local events.

The plug-in stores the settings in [PluginState](../../src/plugin/PluginState.h) version 3. Six bytes follow the version 2 fields: Smart Chords switch, Arpeggiator switch, chord, direction, division and gate percent. Switches use 0 or 1. Choices use 0 for the first choice and 1 for the second. Versions 1 and 2 supply defaults.

A bad size or value rejects the restore before publication. Unknown versions retain the [opaque restore contract](../specs/SOLSTICE_VST3.md#save-and-restore-a-project). The processor restores settings with the project, never with a preset edit. The six existing automation IDs keep their meanings. The settings contain no held keys, clock phase or voice state. `preset` continues to read and edit bytes without JUCE or host types.

## Schedule before voice allocation

Each `PresetProcessor` owns one `MidiTransformer`. Its audio thread consumes the sorted input, the prepared sample rate, the block tempo, the settings and the current frame count. It emits events directly into the existing frame loop before `annotateModulationEvent`. Each scheduled strike thus gets one preset voice and serial for all sources. With both switches off, the loop passes the input through unchanged.

The transformer retains a fixed table of 16 held keys across chunks, equal to `mpeVoiceCount`. Each entry stores `(local, stream, channel, key)`, strike serial, velocity and up to three pitches. A separate clock and cursor serve each of the existing 32 streams. A stream covers one origin and one MPE zone or one Standard channel. The adapter filters invalid channels before expansion into chord tones.

Major uses offsets `(0, 4, 7)` and minor uses `(0, 3, 7)`. The transformer omits pitches outside 0–127. It groups equal output pitches on the same channel and origin. A 16-bit mask identifies the keys that own each tone. A repeated strike replaces its old entry before expansion. The native voice limit and oldest-voice rule still apply.

Without the Arpeggiator, the first owner starts a tone and the last release ends it at the input offset. With the Arpeggiator, the transformer orders distinct tones by pitch and then channel. Down reverses the order. Step `n` selects `n mod count` from the current list. The earliest remaining owner supplies the velocity of a shared tone. The cursor starts at zero with the first key and clears with the last release.

The transformer keeps the latest bend, CC 74 and pressure for each held channel. It forwards changes at their input offsets. After a generated strike, it reapplies the current gestures before that sample sounds. This lets a pressure change during a gate gap reach the next tone. The final release clears the channel values. Note-on with velocity zero follows the note-off path.

At each frame, the transformer consumes input events in order before it tests the gate and step deadlines. The last owner to release a tone at a gate deadline supplies the real Lift. This cancels the pending release for that tone. A due gate sends note-off with velocity zero before the next step. A reset at a step boundary cancels the step. A deadline at the end of a chunk belongs to offset zero of the next chunk.

The clock counts fractional steps, not callbacks. With `beats` equal to 0.5 or 0.25, the advance per sample is `BPM / (60 × sampleRate × beats)`. The first strike starts at phase zero. The gate ends at `gatePercent / 100`. At the first sample at or past one step, the clock subtracts one and retains the remainder. This prevents drift from rounding each period to a whole sample.

A step keeps its division, gate and direction until the next strike. A tempo change alters the increment at block entry. A nonfinite or nonpositive tempo uses 120 BPM. The clock admits at most one step per sample. A switch or active chord change ends the old outputs at offset zero. The transformer consumes releases at that offset before it rebuilds the outputs from held keys.

`AllNotesOff` releases the affected voices and `AllSoundOff` clears them. Both remove the corresponding keys and deadlines. Editor close releases local input alone. Reset, preset replacement, layout change and project restore clear the schedule. A compatible same-rate edit transfers the table, gestures and phase with `adoptVoicesFrom`. A stale gate must never release a newer strike.

The fixed table holds at most 48 tones. Direct emission avoids a second event queue and leaves space for every release. At capacity, an active tool refuses a new key and publishes a limit flag for the editor. It still accepts releases and replacements. With both tools off, the table mirrors the held native voices, including voice theft. This lets the player enable a tool without a new key press or a change to direct playback.

If the adapter exceeds its raw or expanded input budget, it discards the incomplete batch and clears the affected notes and schedule. It reports the overflow through the same flag. This prevents a lost note-off from leaving a permanent chord.

## Compile a macro connection once

`compileRuntimePreset` resolves each `MODMATRIX` pair on the worker. A `MacroRoute` is the macro form of [RuntimeModulationRoute](../../src/synth/Modulation.h) in the same ordered table of 128 routes. It uses the existing compiled curve and stores the following facts:

| Field | Meaning |
| --- | --- |
| Source | Index 0–4 for Macro 1, Macro 2, Macro 3, X and Y |
| Destination | `RuntimeModulationDestination`, target instance and parameter index |
| Transfer | `ModulationCurve` with up to 16 points and the signed finite `weight` |
| Range | Minimum, maximum and conversion for the target in its preset units |
| Scope | Voice for a note destination, global for a shared clock or rack setting |

The compiler derives scope and range from the resolved destination, not from the macro number. It keeps the [pair and curve validation](../specs/MODULATION_CONNECTIONS.md#decide-what-plays), including inactive slots and inherited pairs. An unsupported current pair reports its one-based row and both endpoint IDs. A failed compile leaves the accepted processor active.

`EditorEngine::setPerformance` keeps the existing gesture edges. The plug-in writes its stable DAW parameters and the desktop writes its live values. The audio thread reads normalized values in `[0,1]` at block entry. A newer automation revision wins over a delayed preset load. The feedback timer reads bounded snapshots for the macro controls and destination markers. It never drives the sound.

For input `u`, `evaluateModulationRoute` returns `weight × curve(u)`. Each destination starts from its base and sums the macro and other offsets in document order. It applies [Keytracking and range rules](../specs/MODULATION_CONNECTIONS.md#combine-routes-and-notes) before conversion to sound units. The display scale never changes the weight. A voice destination uses that voice's other inputs. A global destination evaluates once for the instrument, even during a tail with no keys down.

Each migrated destination stops reading its old positional macro path in the same change. For example, `Macro:4` to `Effect 7:16` reaches Chorus Dry / Wet through one global route. It must not also reach the old Y setter as a second offset.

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

### Slice B: Macro routes

Branch `synth/performance-macros`. Replace positional reads with the compiled records. A held tone compares Macro 1 to Source Level against a zero-weight control. A second case drives Chorus Mix with Y. Inputs 0, 0.5 and 1 exercise a bent curve, both signs and a mixed-sign sum. One and three voices must give the same global value. Desktop gestures and DAW automation must reach the same block without a reload.

### Slice C: Stereo rack

Branch `synth/performance-effects`. Reuse the typed chain and add continuous updates to the prepared rack. An asymmetric stereo impulse distinguishes channel exchange from a gain change. A mute in slot 7 cuts FX 1 in Mixed and preserves it in Parallel. Dry must match in both cases. A live mix change during a tail, cancel, reset, stale update and failed storage plan exercise the state transitions.

### Slice D: Combined performance and reference replay

Branch `test/performance-replay`. A held triad drives the two macro cases through a Chorus in slot 7. Compare the native players with the editor closed and replay the fixed notes through the optional probe. The tests distinguish a wrong release frame, a missing parameter and an audio mismatch. They also exercise a missing reference and a rejected candidate without loss of the accepted sound.

## Not in this phase

The note tools play the native instrument. MIDI export, a pattern editor, extra DAW automation IDs and new `.equatorpreset` fields are outside this phase. The existing effect and modulation specifications own new algorithms and destination coverage. The Solstice VST3 never hosts Studio Player. All native processing uses original Solstice code.
