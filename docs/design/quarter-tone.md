# Phase 0.3.0 design: Quarter-tone mode

Issue: [#428](https://github.com/sabbour/solstice/issues/428). Spec: [Quarter-tone mode](../specs/QUARTER_TONE.md). Architecture: [Native performance](../ARCHITECTURE.md#native-performance). Visual contract: [desktop MIDI settings](../../.impeccable/mocks/README.md#audio-and-midi-settings) and [plug-in MIDI settings](../../.impeccable/mocks/README.md#plugin-midi-settings).

## What this phase delivers

Both native players use an independent pitch offset on each strike. A regular keyboard still plays the same notes. A controller or DAW can select the intermediate pitches without using Glide as a tuning control.

## Starting point

| Path | Current behavior |
| --- | --- |
| `src/host/LiveAudio.cpp`, `src/host/LiveAudioEngine.cpp` | The MIDI input callback sends messages to the collector. Local editor commands use a separate queue in the native path. `processBlockWithLocal` calls the shared adapter. The hosted engine calls the Studio Player processor with JUCE MIDI. |
| `src/plugin/SolsticeAudioProcessor.cpp` | `processBlock` supplies DAW MIDI and local editor commands to the same adapter through `PreparedPreset`. The processor owns state and the sound when the editor window is closed. |
| `src/synth/PresetProcessorAdapter.cpp` | The adapter maps bytes to `MidiEvent`, filters MPE channels and expands master bend and resets. It merges local and external events and splits blocks at 512 frames. It accepts CC 74 and the MIDI channel panic messages. It drops CC 119. |
| `src/synth/MidiTransformer.cpp`, `src/synth/RuntimePreset.cpp` | `MidiTransformer` schedules chords and arpeggios. `PresetProcessor::annotateModulationEvent` assigns a voice and serial before an event reaches the sources. |
| `src/synth/SourceProcessor.cpp` | `updateVoicePitch` uses the MIDI key, source tuning and Glide route. It computes the oscillator phase step and sample playback step. Region selection and Keytracking use the integer note. |
| `src/editor/PresetSession.cpp`, `src/plugin/PluginState.cpp`, `src/app/HostService.cpp` | The session owns preset edits and the desktop keeps MIDI layout in application settings. The plug-in codec stores the exact requested and accepted preset bytes and separate performance settings. |

## Keep MIDI note meaning

A full keyboard remap gives a quarter tone on each adjacent key. It also turns a 12-key span into half an octave. That changes existing MIDI clips and changes how a player navigates the keys. It reduces the pitch span of 128 input keys to just over five octaves.

Keep the MIDI key and add a bit for the intermediate pitch. CC 119 gives a regular MIDI 1.0 controller a switch without taking a note key or member channel. A pitch bend cannot do the same job. It uses the existing Glide route and moves notes that already sound on the channel.

Accept CC 119 in the native adapter with the same channel validation as CC 74. Consume it in `PresetProcessor` just before `midiTransformer.input`, so it never becomes a modulation event. Store selection in a fixed table by channel. The desktop collector merges physical inputs, so physical inputs that share a channel also share its selection. The plug-in has one external MIDI stream after the DAW routes it. Editor commands keep a separate origin and do not read the CC 119 selection.

Apply the mode and clear selections at block entry before events. Apply CC 119 and note-on in delivered order before the relevant sample. Capture the bit only for positive-velocity note-on. Do not look up the current bit to release a note. Preserve the existing identity of `(origin, stream, channel, key)` and the scheduled voice serial. A velocity-zero note-on follows the release path.

Use the [JUCE 8.0.10 VST3 wrapper](https://github.com/juce-framework/JUCE/blob/8.0.10/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp). It maps MIDI CC to VST3 controller parameters by channel. It adds those changes to the MIDI buffer before note events, so CC comes first at the same sample. Verify channel, value and event order through the built VST3. Do not add translation to `HostMidi`, `HostSession`, or `PresetStateAdapter` for Studio Player.

## Carry the pitch into the voice

Add a default-zero quarter-tone bit to the native `MidiEvent` in `SourceProcessor.h`. Copy it into each source voice at note-on and across supported live preset edits that retain the voice. In `SourceProcessor::updateVoicePitch`, add `0.5` semitones to the oscillator and playback-rate formulas if the bit and Pitch Keytracking are on. Keep the original note table and its A440 reference. The zero path keeps the same calculations as before.

Keep asset band selection on the effective oscillator frequency. Keep Sampler and Granular region selection on the original key and velocity. Granular inherits the pitch through `voice.sampleStep`. Existing grains still use the launch or current step that **Update Grain Pitch** selects. Noise generation, filter key, Keytracking curves and note feedback keep their existing inputs. The offset does not enter the Glide curve or its modulation values.

## Carry the pitch through performance scheduling

Keep the offset on each held `MidiTransformer::Key`, including keys that `mirror` tracks when both layers are off. Copy it to rebuilt notes, scheduled tones and layer strikes. Scale membership and inversion intervals still use the integer key. For Strum order, the Arpeggiator pitch sort and duplicate tone checks, compare `2 × MIDI note + offset bit`. Include the bit in the shared-tone identity beside channel and origin. Thus two chords share a tone only if their tuned pitches match.

Keep note-off matching on the input key or the scheduled serial, not the tuned pitch. The Arpeggiator copies the held bit even after the mode changes. Hold, strum cancellation and gate release retain their current owners. No extra voice, clock or event queue is necessary.

## Store the switch outside preset state

Add the switch to typed MIDI settings in the shared editor. Bind the desktop through `DesktopAudioSettings` and `HostService`. Bind the plug-in through `TopBarRegistration`, `PluginEditorEngine` and `SolsticeAudioProcessor`. Use the existing settings panels and tokens. Show the switch beside the MPE controls, separate from the channel layout, because it applies in both Standard and MPE modes. Add context help that names CC 119 and its two values.

Store one Boolean in desktop application settings. Store one validated byte in a version 4 `PluginState` after the version 3 performance block. Decode versions 1 through 3 with the switch off. Preserve the current unknown-version and corrupt-state rules. Save the plug-in switch under its state lock. Snapshot the switch and a change revision once for the native callback. Pass both through the shared adapter without a preset compile.

At a new switch revision, clear the CC selections and leave captured bits alone. At a full restore, reset input owners, scheduled notes and selections before the restored mode accepts MIDI. Read the latest switch at the callback, not from a candidate prepared before that change. `PresetProcessor::adoptVoicesFrom` retains the CC selections for a live edit with the same switch revision and layout. Clear affected selections on panic or external MIDI overflow so an old CC cannot tune the next strike.

Do not store selectors, voices or the bit from a held note in project state. There is no new field in `PresetSession`, the preset parser or either preset blob. The desktop hosted engine neither reads nor applies the saved switch.

## Build order

```text
A: MIDI offset and voice pitch → B: Performance notes → C: Settings and host proof → D: On-screen notes
```

### Slice A: Native MIDI and source pitch

Branch `synth/quarter-tone-pitch`. Prove the bit and the pitch formula before either settings panel can enable the feature.

Tests: Extend `tests/synth/SourceProcessorTests.cpp` and `tests/plugin/ProcessorTests.cpp`. Cover controller thresholds, event order across chunk boundaries, MPE channels, reset, and ordinary versus raised source pitch. Compare mode-off renders bit for bit and raised pitches within 1 cent. Use prepared fixed-size arrays and verify zero allocations in the MIDI and voice paths.

### Slice B: Performance notes

Branch `synth/quarter-tone-performance`. Preserve the offset from key capture through scheduled notes and release.

Tests: Extend `tests/synth/PerformanceTests.cpp` and `tests/performance/PerformanceCombinedTests.cpp`. Compare emitted pitch and sample offsets through chords, Bass, Strum, Hold and octave shifts. Enable a layer while a raised note is held and measure the rebuilt pitch. Release overlapping offsets independently. Reuse the current velocity, gate and repeat cases.

### Slice C: Settings, state and host proof

Branch `editor/quarter-tone-settings`. Update the two linked MIDI settings mocks and their gallery contracts with the switch. Add the 0.3.0 Changeset with the user-visible work.

Tests: Extend `tests/plugin/PluginStateTests.cpp` and `tests/host/LiveAudioEngineTests.cpp`. Exercise version 3 restore, version 4 round trip, malformed state, native-to-hosted switching and a desktop restart. Compare requested and accepted preset bytes before and after the state round trip. Extend `tests/plugin/HostLoadTests.cpp` to exercise CC 119 in the built VST3. In a DAW that routes CC 119 and MPE, record and replay the notes in the [acceptance cases](../specs/QUARTER_TONE.md#acceptance). Save the project, reopen it with the editor closed and measure the resulting pitch.

### Slice D: On-screen notes

Branch `ui/quarter-tone-keys`. Use the existing native piano and Seaboard gestures for the raised note targets. Their typed note-on action carries the offset bit. The audio path captures it on the local voice without changing a channel's CC 119 selection. Each touch keeps its own note identity, including when two touches share the same base key. The normal row and the glide ribbons stay where they are.

Update the Piano, Seaboard, and Perform mocks for the visible and hidden states. Test independent note release, keyboard focus, octave changes and the switch during a held note. Render an ordinary and raised pitch together through the shared native path. Verify that hiding the raised controls does not leave a held local note.

One `QuarterToneRow` component in `src/ui/components` draws the raised targets for both instruments. The owner gives it one cell for each base note, so the piano puts each cell between two key centres and the SEABOARD page puts its 25 cells between the keywave centres. The piano keeps the row as a child above its keytracking bar, so the PERFORM layout grows by one row and the keys keep their size. The page puts the strip at `tokens::canvas::seaboard::quarterTones` under the body. The Keytracking strip and the audition piano have measured canvas bounds and no free space, so they show no row. A click on the row does not take the keyboard focus, because the piano and the Seaboard surface end each gesture on focus loss. Tab still reaches the row.

`PianoGestureAction::quarterTone` carries the bit. The desktop router stores it on the local voice and `LiveAudio` sets `AdditionalMidiEvent::quarterToneOffset` on each note-on of that voice, also for a replay. The plug-in sets the same field through `PluginMidiEvent`. `PresetProcessor::captureQuarterToneOffset` reads the field for local notes and the CC 119 table only for external notes. Each touch gets its own member channel, so two touches on one base key have separate owners. The editor controller shows the targets only while the engine has Quarter tones on and plays natively, and its timer shows a change from the settings card.

## Not in this phase

- Full-keyboard remaps, alternate reference pitches and imported tuning maps.
- VST3 Note Expression, MIDI Tuning Standard and MIDI 2.0 pitch input.
- Quarter-tone tuning in hosted Studio Player.
