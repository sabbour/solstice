# Design: shared native performance layers

Part of [#237](https://github.com/sabbour/solstice/issues/237). Spec: [Performance](../specs/PERFORMANCE.md). Architecture: [Native performance](../ARCHITECTURE.md#native-performance).

## What this phase delivers

One held key can drive a timed chord in both native players. The player can move a macro or change an effect without a second attack or a break in the tail. The same performance must run in a DAW with the editor closed. This puts the clock, modulation and effects in `synth`.

## Starting point

At `4a82c5cb`, [LiveAudioEngine](../../src/host/LiveAudioEngine.cpp) and [SolsticeAudioProcessor](../../src/plugin/SolsticeAudioProcessor.cpp) both use [PresetProcessorAdapter](../../src/synth/PresetProcessorAdapter.cpp). The adapter merges MIDI and splits host blocks into chunks of at most 512 frames. The plug-in supplies its layout, local events and tempo. The desktop passes one MIDI buffer and uses the default adapter layout. That loses the distinction between local and external notes at this boundary.

[PresetProcessor](../../src/synth/RuntimePreset.cpp) annotates each event once before it sends the event to six source slots. It also owns the note clocks, filters, output buses and rack. A pattern inside [SourceProcessor](../../src/synth/SourceProcessor.cpp) counts a strike once per source. A timer in the editor cannot place a strike at an exact sample within a block.

The compiler already builds `RuntimeModulationRoute` records. Some macro paths still select a control by position, such as X for Chorus Speed and Y for Chorus Mix. [EffectRack](../../src/synth/EffectRack.h) already owns two stereo lanes and supports live Chorus and Big Reverb values. Replacing special cases inside these paths prevents a second matrix or rack from applying a change twice.

### Reference evidence

The supplied Studio Player performance screenshot shows A Minor, Basic Triplets, the 24 Hits ring and the four Audio Effects rows. The separate `ec9414` image shows fine time divisions. Both images stay outside Git. The [Studio Player manual](https://roli.com/us/manuals/studio-player) confirms that zero Hits disables a layer and that Hold keeps a released pad active.

The live Windows view used `3 is the Analog Number` at 120 BPM. Its faders read `LPF Cutoff`, `LPF Res` and `Pluck`, all at 0%. Its pad read `Driven HPF` and `LPF Motion`. The following observations define the [view fixture](../specs/PERFORMANCE.md#high-fidelity-performance-view).

| Module | Live controls and state |
| --- | --- |
| Smart Chords | On. Root A and scale Minor are selectors. A through G show `5th` at slider value 0. Add Bass is on and Auto Invert is off. Strum is a signed slider at 0%. |
| Multi-Layer Arpeggiator | On. `Basic Triplets` has three radio tabs. Selecting each tab gave the [layer values](../specs/PERFORMANCE.md#play-a-multi-layer-pattern). Rate is a duration slider. Swing is 0 for all layers. Hold is off. Changing order marks the pattern with `*`. |
| Audio Effects | Off with Multi selected. Enabling it exposes Single and Multi radio buttons, four preset selectors and four separate Hold switches, all off. In Single, four radio buttons select a slot. The active row connects to the large pad. Its [axes](../specs/PERFORMANCE.md#play-audio-effects) change with the row. The last preset reads `Emulsion`. |

The accessibility tree gives help text for root, scale, shape, timing, order, layer selection, slot selection and Hold. Arrow navigation exposed the scale and order labels in the spec. The module header arrows identify BLOCKS assignment. Solstice gives collapse its own button. The live fixture covers one named pattern, Rate 8 and 16 and four named effect settings. Record the selector text and slider values for each additional fixture before adding it.

### Connect PERFORM to the SEABOARD tab

The PERFORM view is a production page now. [`PerformancePanel`](../../src/ui/panels/PerformancePanel.h) shows a typed `PerformancePanelModel` and sends a `PerformanceSettingsChange`, a `MacroAction` or `ShowSeaboard`. It holds no service. The shared [`EditorController`](../../src/editor/EditorController.cpp) converts each change with [`PerformanceSettings`](../../src/editor/PerformanceSettings.h) into one complete `PerformanceConfig` and sends it through `EditorEngine`. The desktop app and the VST3 use this one path, so a change has the same effect in both. A refused setting shows its reason, and the view reads the accepted value back. The macros use the same `MacroAction` path as the lower workspace, so a fader drag and DAW automation reach the same value.

The view belongs to the SEABOARD tab, not to a tab of its own. The user plays the instrument and changes how it plays in the same place, and the top bar keeps its width. A `Seaboard` and `Perform` switch at `canvas::seaboard::viewSwitch` sits at the same place on both views. The SEABOARD tab stays selected in both. The switch is the only addition to the instrument page, so the surface stays clear. The switch lives in one token and one callback, `SeaboardPage::setPerformCallback`, so another navigation can replace it without a change to the panel or the engine path. The [paired views](../../.impeccable/mocks/65-perform-seaboard-switch.png) are the recommended navigation. The [compact strip](../../.impeccable/mocks/66-perform-compact-strip.png) is the alternative: it puts each module power switch and a short state line under the instrument body, with `Open PERFORM` for the full view. The strip exists only in the gallery.

The settings belong to the instrument, so the SEABOARD surface, the piano and MIDI all play through Smart Chords, the Arpeggiator and the pads. The VST3 test opens PERFORM from the switch, turns Smart Chords on, returns to the instrument and plays the same note. The note then plays as an A Minor chord with its bass, and its RMS rises from 0.061 to 0.107. The desktop captures in [`evidence/379-perform`](evidence/379-perform) show the running app: the [instrument with the switch](evidence/379-perform/desktop-seaboard-switch.png), [Multi](evidence/379-perform/desktop-perform-multi.png) and [Single](evidence/379-perform/desktop-perform-single.png). Windows UI Automation drove each change and read back `Layer 2 Hits, 0, silent`, `Layer 2 Hits, 12` and `Basic Triplets*`.

The page follows the reference order. MACROS keeps Macro 1 to 3 as faders and Macro X and Y as the pad. The free space under the pad stays empty, because the top bar already has `MASTER`. Key and Scale sit above SMART CHORDS. Clock and BPM sit above ARPEGGIATOR. The last field shows Arp start in Sync and Free beat in Free. Scale lists all 19 reference names, and only Major and Minor are enabled, because only they have native interval tables. Each Smart Chords fader steps through `Off`, `5th`, `Triad`, `Sus4`, `6th`, `7th`, `9th` and `11th` and names its degree from the key and the scale. The step order is the stored shape ID order, so the arrow keys and old projects keep their meaning. Studio Player puts `5th` at the bottom of its fader and has no `Off`. Solstice keeps `Off` below `5th`, because `Off` already passes a degree through without a chord.

For [#879](https://github.com/sabbour/solstice/issues/879), the [clock strip](../../.impeccable/mocks/perform-arp-bpm.png) keeps the same three positions in both modes. The BPM stepper sends a tempo action to the [standalone clock](phase-717-standalone-clock.md) rather than a new performance configuration. The control retains the fractional value from TAP and truncates the display as GLOBAL does. In VST3, a read-only field identifies the DAW as the clock source. In Free, the field shows `60000 / freeBeatMs` to two decimal places. The player edits milliseconds, so a rounded display never changes the saved beat.

The controller test changes the shared clock from both pages. The panel test changes a Free beat with a fractional BPM equivalent. The scheduler test measures strikes on all three layers after a tempo change within a held step.

### Show the stored macro names

A preset can name its macros in the `MacroDescriptions` block, and SYNTH already shows those names. PERFORM and the browser `MACROS` knobs showed `Macro 1` to `Macro Y`, so one macro looked like two controls on two pages ([#480](https://github.com/sabbour/solstice/issues/480)). `projectStructure` already reads the block once for each loaded document into `SynthStructure::macroDescriptions`. The two views reuse that list and do not read the bytes again. `EditorController::refresh` copies it into `PerformancePanelModel`, and the browser registration copies it into `PresetDetailsModel` of the loaded row. Both sets of controls play the session preset, so the names always belong to the preset that the controls move, not to a row that only has the highlight. A load projects a new list, and an empty list gives the default labels, so no name of the previous preset stays.

`liveMacroLabel(macro, descriptions)` picks the stored name or the default label. The control IDs stay `Synth Macro 1` to `Synth Macro 5` and `browser.macro.1` to `browser.macro.5`, so automation, routing and help keep their IDs. The pad title joins the two axis names.

The ARPEGGIATOR puts the pattern selector in its title row. A layer that differs from the pattern adds `*`, and choosing the pattern again restores its layers. Hits and Offset sit left of the ring, and Rate and Octave sit right of it. Rate steps through the plain rates and then the 17 fine divisions. Each dial shows its value in the cap. Feel and Order sit under the ring. Gate belongs to the selected layer. Swing and `Pattern Hold` apply to all layers.

The ring draws all three layers at once. Layer 1 is the outer ring. The selected layer draws its hits in primary ink at full size, and the other layers draw smaller hits in secondary ink. A layer with zero Hits draws only its track. The ring reads, for example, `Layer 2 Hits, 0, silent` to a screen reader and announces a change. The ring uses only the ink ladder because the 5D hues belong to the MPE dimensions.

AUDIO EFFECTS uses one grid for the pads and the rows. Each row has its number, its native preset or `Off`, the names of its X and Y axes, and its own Hold, for example `Reverb Hold`. The selector box, the axis text and the Hold switch share one centre line, so each row reads as one line. The rows spread over the height of the pads, and Single and Multi sit at the right, level with the first row. In Multi, four pads form a 2 by 2 grid. Each pad shows its row number and family inside the top of its well, so a pad and its row match by number and name, not by color. Each pad cell is wider than its square, so the X and Y readout under the pad keeps its full text. In Single, one large pad shows the axis names of the selected row, and its caption names the row number, family and preset. A row arrow selects the row, and a line joins the selected row to the pad. A drag sets the contact and the position. Release ends the contact, and the effect stops unless its Hold is on. The large pad uses the `fill` field of `XyPadModel`. Other pads keep their token size, so no other snapshot changes.

The Studio Player replay of the macro cases now comes close to the reference. After [#597](https://github.com/sabbour/solstice/pull/597) and the Noise chord fix of [#605](https://github.com/sabbour/solstice/pull/605), Source is 0.41 dB RMS above the reference and Chorus is 0.52 dB above it, in the [scalar evidence](../../test-data/equator2-2.0.11/evidence/performance-slice4.json). The peaks differ by 0.88 dB and 0.65 dB, so the 0.05 dB peak limit still reports the first mismatch.

### Show what the engine plays

The view shows only what the engine reports. `MidiTransformer::activity` copies, on the audio thread and without allocation, the step 0 to 23 of the newest running clock of each layer and a 128-bit mask of the pitches that the note tools sound now. The Arpeggiator reports its clock note. Smart Chords alone reports its struck tones, so a strummed tone appears only when it sounds. Each owner publishes this value after each block into a `PerformanceActivityBuffer` of three atomic words: `LiveAudio` in the desktop app and the processor in the VST3. `EditorEngine::performanceActivity` reads it on the message thread, and the 30 Hz editor timer sends it to the view as a `PerformancePlayback`. The view keeps no clock. The ring outlines the reported step on each running layer, the piano marks the generated pitches, a short bar under a degree fader marks a held key in that degree, and the collapsed Arpeggiator shows `Playing` while a layer reports a step. Each change is a jump to the new report, with no fade, so reduced motion needs no other form. These marks use ink and shape, not hue. A missing report shows nothing, because the UI does not guess a step.

The reference shows the same kinds of feedback. The table records one observation pass of ROLI Studio Player 1.4.1 through Computer Use. The test used A Major, Basic Triplets, Up Down, Hold on, Add Bass on, and a single tap on key B. The captures stay local. The column on the right separates what was seen from what this pass could not show.

| Case | Observed in Studio Player | Not established by this pass |
| --- | --- | --- |
| Arpeggiator ring | The ring has 24 dashes. One dash at a time turns orange, and its position changes between captures. After Hold is off and the key is up, the last orange dash stays lit. | The step order and the step timing, because a capture takes longer than one triplet step. |
| Arpeggiator controls | With the Arpeggiator on, the Hits and Rate fader fills turn orange, and Hold shows an orange pill. | Behavior with the module collapsed. User input interrupted that capture. |
| Piano strip | The note that the pattern plays now has a bright ring, and the other tones of the chord have dim dots. | Whether the lights follow the note-on or the scheduled step. |
| Smart Chords | The degree of the held key, B, turns magenta in its label and shape text, and stays magenta after release. | Strum order and spacing for positive and negative Strum, and chords without the Arpeggiator. A mouse tap releases before a capture. |
| Interaction matrix | Not run. A held triad, release and retrigger, Swing against Strum spacing, whether the Arpeggiator takes chord tones before or after Strum, and what Hold keeps all need held keys and sample timing. | All rows. A mouse gives one short tap, and a screenshot cannot measure timing. The matrix needs MIDI or audio onset capture through the patched Studio Player VST3 with these settings in its state. |
| Audio Effects pads | Not run. Audio Effects was off. | Pad and Hold feedback. |

Two differences are deliberate. Solstice clears the step when a layer stops, while the reference keeps its last dash lit. Solstice marks the held degree only while the key is down, while the reference keeps it after release. Both reference behaviors are recorded above, so the production slice can change them after the matrix runs. The pass found no engine mismatch, because it did not measure timing. The Studio Player replay audio mismatch stays separate.

## Keep settings separate from notes

The main editor reuses the controls in `ui/components`, `MacroPad`, `LowerWorkspace`, the modulation views and the effect inspector. `ui` reads typed models and emits typed actions. It owns the selected tab, disclosure, Single or Multi view, selected pad and focus. The message thread in `editor` validates each performance action and sends a complete `PerformanceConfig` through [EditorEngine](../../src/editor/EditorEngine.h). The audio thread publishes a bounded snapshot of each layer's position and hit mask. The ring displays that snapshot. No component sends notes, reads a processor or runs a clock. `synth` owns no panels.

The following values cross the native boundary:

| Value | Fields and lifetime |
| --- | --- |
| `PerformanceConfig` | One `SmartChordConfig`, Arpeggiator power, pattern ID, three `ArpLayer` records, shared Swing 0–100%, Hold, Sync or Free, free beat 50–2,000 ms, Arp start, Audio Effects power and four pad assignments. Defaults: all modules off, Basic Triplets, Swing 0, Hold off, Sync, 500 ms, Key press. |
| `SmartChordConfig` | Power, root pitch class 0–11, scale ID, one shape per scale degree up to 12, Add Bass, Auto Invert, signed Strum percent and subdivision. Defaults: A Minor, seven fifths, bass on, inversion off, 0%, 1/2 beat. |
| `ArpLayer` | Hits 0–32, Offset 0–32, Rate, feel, octave count 1–4, order and gate percent 1–100. The first pattern uses the three rows in the spec with 50% gates. |
| Pad assignment | Typed setting ID and finite X and Y in `[0,1]`, Hold and a transient contact flag. Hold starts off. |
| `PerformanceSnapshot` | Existing Macro 1–3, X, Y, Master, master enable and tempo, plus one copy of `PerformanceConfig` and one `PerformanceTransport` per host block. |
| `MidiEvent` | Chunk offset, kind, key, velocity, channel, local flag, stream, controller and value. The caller lends the ordered input for one call. |
| Scheduled note | A `MidiEvent` with a note edge, chunk offset, output pitch, velocity and original channel, local flag and stream. An internal layer tag and strike serial identify the output until release. |

The desktop `HostService` and each plug-in processor own their settings beyond the lifetime of an editor or candidate. The control side serializes writes through the [triple buffer pattern](../../src/synth/LiveOutput.h). The audio thread reads one complete value at host block entry and reuses it for every chunk. A pattern choice replaces all three layer records together. An invalid action returns a reason and leaves the last value intact.

`DesktopEditorEngine` and `PluginEditorEngine` adapt the same actions. The native desktop path must pass its actual `MidiChannelLayout` and keep local piano events separate through `LiveAudio`. It uses the adapter's additional input for local events at block entry. The desktop router keeps device selection and feedback. The adapter applies the zone rule once, including master-channel expansion. Equal offsets keep input order, with external events before local events.

The plug-in appends a length-prefixed performance record to the version 2 fields in [PluginState](../../src/plugin/PluginState.h) version 3. Write the settings in table order, including all 12 shape IDs, three layers and four pad records. Use stable byte IDs for choices, 0 or 1 for switches and a signed byte for Strum. Store the length and free beat as little-endian unsigned 16-bit values and each axis as a little-endian 32-bit float. Omit contacts and view state. Versions 1 and 2 supply defaults. Version 6 makes the record 92 bytes long and adds the Arp start byte at its end, 0 for Key press and 1 for DAW grid. The length prefix tells the reader which record it has, and versions 3 to 5 keep their 91-byte record and restore Key press.

A bad size or value rejects the restore before publication. Unknown versions retain the [opaque restore contract](../specs/SOLSTICE_VST3.md#save-and-restore-a-project). The processor restores settings with the project, never with a preset edit. The six existing automation IDs keep their meanings. The settings contain no held keys, clock phase or voice state. `preset` continues to read and edit bytes without JUCE or host types.

## Schedule before voice allocation

Each `PresetProcessor` owns one `MidiTransformer`. Its audio thread consumes the sorted input, the prepared sample rate, the block tempo, the settings and the current frame count. It emits events directly into the existing frame loop before `annotateModulationEvent`. Each scheduled strike thus gets one preset voice and serial for all sources. With both switches off, the loop passes the input through unchanged.

The transformer retains a fixed table of 16 held or latched keys across chunks, equal to `mpeVoiceCount`. Each entry stores `(local, stream, channel, key)`, strike serial, physical key state, velocity and up to four pitches. Each of the existing 32 streams has three independent layer clocks and cursors. A stream covers one origin and one MPE zone or one Standard channel. The adapter filters invalid channels before expansion into chord tones.

Major uses pitch classes `(0, 2, 4, 5, 7, 9, 11)` from the root and Minor uses `(0, 2, 3, 5, 7, 8, 10)`. A fifth takes degrees `i` and `i+4`. A triad adds `i+2`. Sus4 takes `i`, `i+3` and `i+4`. The 6th, 7th, 9th and 11th add one degree to the triad: `i+5`, `i+6`, `i+8` and `i+10`. Wrap degrees into the next octave. The 9th and 11th have no seventh, because Studio Player gave C, E, G, D and C, E, G, F on the C Major tonic. All 98 held chords on the seven degrees of C Major and A Minor matched these degree steps. Shape IDs 0 to 2 keep `Off`, `5th` and `Triad`. IDs 3 to 7 are `Sus4`, `6th`, `7th`, `9th` and `11th`. A key holds up to five pitches, the bass and four chord tones, so 80 tone slots cover 16 keys. For Auto Invert on a Triad, compare root position and each upward inversion against the preceding voicing on that stream. Minimize the sum of absolute pitch changes over matching sorted voices. Auto Invert leaves the other shapes in their measured root position, because the live evidence covers no inversion of them. A preceding voicing with more than three pitches drops its lowest pitch from the comparison. A 5th with bass has three pitches, so its bass stays in the comparison. Break ties in favor of fewer inversions. Add Bass uses the original root minus 12. Omit pitches outside 0–127.

Without the Arpeggiator, group equal pitches on the same channel and origin with a 16-bit owner mask. The first owner starts a tone and the last release ends it. A repeated strike replaces the old key. At zero Strum, emit all tones at once. Otherwise sort by pitch in the selected direction. The first tone starts immediately. Each later deadline advances by `1 second × abs(Strum / 100)^(10/3)`. This gap is independent of Tempo, Free beat and Subdivision. Release or replacement cancels remaining tones by serial.

With the Arpeggiator on, a chord tone becomes a choice for each layer at its Strum deadline, so Strum runs before the Arpeggiator as it does in Studio Player. Each layer emits its own notes. For the native 24-position cycle, let `p = (step + 24 − offset) mod 24`. Strike when `(p × hits) mod 24 < hits`. This spaces hits evenly and gives silence for zero. Only a hit advances the note cursor. A change to zero releases that layer's current strike and cancels its gate.

Read tones in strike order or sort by pitch and channel for Up and Down. The earliest remaining owner supplies a shared tone's velocity. Repeat the list by octave within MIDI range. Up Down and Down Up alternate direction without repeating the end note. Up Up Down and Down Down Up repeat the first pass before the return. Random uses a per-layer generator with a fixed initial seed for replay.

The first key starts all clocks. Hold retains released keys until Hold turns off or the instrument clears the stream. A new strike on a latched key replaces its old serial. Each layer owns one current gate per stream. Pass the layer and serial through voice annotation so overlapping equal pitches get distinct voices. Release the exact serial. Ignore a gate for a stolen voice. The native voice limit and oldest-voice rule still apply.

The transformer keeps the latest bend, CC 74 and pressure for each held channel. It forwards changes at their input offsets. After a generated strike, it reapplies the current gestures before that sample sounds. This lets a pressure change during a gate gap reach the next tone. A latched key keeps its final gesture values when the member channel moves to another finger. The final release clears the channel values. Note-on with velocity zero follows the note-off path.

At each frame, the transformer consumes input events in order before it tests the gate and step deadlines. The last owner to release a tone at a gate deadline supplies the real Lift. This cancels the pending release for that tone. A due gate sends note-off with velocity zero before the next step. A reset at a step boundary cancels the step. A deadline at the end of a chunk belongs to offset zero of the next chunk.

### Use one rational grid

The Arpeggiator `Subdivision` selects one reduced pair of positive integers `{numerator, denominator}`. The table reuses the 17 beat values of [modulationSyncBeats](../../src/synth/Modulation.cpp) in their existing order. That function can read the same pairs without a change to its normalized input. A quarter note is one beat. The stable indexes start at zero:

```text
1/128  1/96  1/64  1/48  1/32  1/24  1/16  1/12  1/8
1/6    1/4   1/3   1/2   2/3   1/1   3/2   2/1
```

Rate stores either a fine grid index or a note denominator with a feel. The note selector uses `4 / denominator` beats, times `1`, `3/2` or `2/3` for Straight, Dotted or Triplet. Reduce the result before use. A direct fine selection bypasses the feel multiplier. Double-click reset selects index 12. Reject invalid indexes, unsupported denominators and free beats outside 50–2,000 whole milliseconds.

Each Arpeggiator layer uses the same clock calculation. Sync uses `beatSeconds = 60 / BPM`. A nonfinite or nonpositive tempo uses 120 BPM. Free mode uses `beatSeconds = freeBeatMs / 1000` and ignores host tempo. A step lasts `sampleRate × beatSeconds × numerator / denominator` frames.

Each clock starts at phase zero and advances by the reciprocal of that duration per sample. The gate deadline is `gatePercent / 100` and the step deadline is one. The first sample at or past a deadline emits the event. The clock carries the division remainder across intervals and chunk boundaries. For a constant rate, event `n` falls at `start + ceil(n × stepFrames)`, never `start + n × ceil(stepFrames)`.

Each interval takes the current duration, gate and order at its start. Swing follows the Studio Player rule. `swingShift` finds the beat of each step from the phase step of the clock. A step on an odd sixteenth line starts later by `swing / 100 × 1/12` beat, and every other step stays on its line. The deadline of the next step is the straight span from the anchor, minus the delay that the anchor step received, plus the delay of the next step. A rate or feel change starts a new straight grid at that step. A step shorter than the delay plays straight, so the steps never change order. A synchronized tempo change alters the increment at block entry without a phase reset. Each layer admits at most one step per sample. Process simultaneous gates before strikes in layer order. A note tool switch or active chord change ends the old outputs at offset zero. Consume releases at that offset before rebuilding from held keys.

`AllNotesOff` releases the affected voices and `AllSoundOff` clears them. Both remove the corresponding keys and deadlines. Editor close releases local input alone. Reset, preset replacement, layout change and project restore clear the schedule. A compatible same-rate edit transfers the table, gestures and phase with `adoptVoicesFrom`. A stale gate must never release a newer strike.

The fixed table holds at most 64 chord tones. Expand octaves by index during selection. Direct emission avoids a second event queue and leaves space for every release. At capacity, an active tool refuses a new key and publishes a limit flag for the editor. It still accepts releases and replacements. With both tools off, the table mirrors the held native voices, including voice theft. This lets the player enable a tool without a new key press or a change to direct playback.

If the adapter exceeds its raw or expanded input budget, it discards the incomplete batch and clears the affected notes and schedule. It reports the overflow through the same flag. This prevents a lost note-off from leaving a permanent chord.

### Start on the DAW grid

A pattern that starts on the key sounds late or early against the bars of a song, because a player never strikes exactly on the beat. `Arp start` gives the player a choice. `Key press` keeps the behavior above, and it stays the default so that old projects and the desktop application play as before. `DAW grid` moves only the first step of a new clock onto the DAW beat grid. Everything after that first step uses the same clock as `Key press`, so stepping, gates, Hold, Swing, MPE gestures and voice release need no second path.

The Studio Player evidence in [#379](https://github.com/sabbour/solstice/issues/379) shows straight eighth notes on DAW beat lines during playback. It also shows a first step 32 samples before the key when the key falls just after a line in the same host block. That pretrigger depends on the reference block layout, and a step before the key cannot come from the key. Solstice therefore uses the next line at or after the key and does not copy the pretrigger.

The plug-in reads `isPlaying` and the PPQ position from the JUCE play head at each host block. It passes them as `PerformanceTransport { playing, ppq }` in the `PerformanceSnapshot`. The transport is valid only when the position is playing, the PPQ value is finite and the tempo is finite and positive. The desktop application has no transport and always sends the default, which is not playing. The adapter splits the host block into chunks of 512 frames, so it gives each chunk its own PPQ: `ppq + chunkOffset × tempo / (60 × sampleRate)`. It copies the snapshot into a member for a later chunk, which needs no allocation. Each chunk thus reports the beat of its own first frame, and the result does not depend on the host block size.

`MidiTransformer` starts a clock as before, at the key sample. If the setting is `DAW grid`, Sync is on and the transport is valid, it also gives the clock a pending start. The layer interval is `n / d` beats from `performanceDivision`. The beat of the key is `p = ppq + (key − chunkStart) / samplesPerBeat`. The target line is `T = ceil(p × d / n) × n / d`. The start sample is `chunkStart + ceil((T − ppq) × samplesPerBeat)`, and it is never less than the key sample. A small tolerance of 1e-9 beat and 1e-6 sample keeps a key exactly on a line on that line, despite rounding in the host PPQ. The clock then sets its start and anchor to that sample. Its first strike waits in `frame` until the sample arrives, and the next steps follow from the anchor as for `Key press`. The grid uses the straight layer interval. Swing counts its sixteenth lines from DAW beat 0, so a first line on an odd sixteenth starts later by the Swing delay. Each layer computes its own line, so layers with different rates can start apart. A settings rebuild that starts clocks for held keys uses the same rule at its sample.

A pending clock has no gate and no voice, so the existing release paths already cancel it. A release without Hold empties the stream, and `stopEmpty` clears the clock before its strike. All Notes Off, All Sound Off, Reset and a tool change clear it the same way. At each chunk start, `beginBlock` checks each pending clock again. If the transport is still valid, it computes the start sample for the stored line `T` from the new chunk PPQ, so a tempo change moves the start with the beat. If the new PPQ is more than one sample past `T`, or more than one interval before `T`, the DAW position jumped, and the clock takes the next line after the new position. If the transport stopped or Sync turned off, the clock starts at the chunk start, as a key press would. The tempo change code skips pending clocks, so it cannot move a future start to the present. The activity report ignores a pending clock, so the ring shows no step before the first strike.

The work adds a few fields to `Clock` and two scalars to the snapshot. It allocates nothing and parses nothing on the audio thread. It adds no scheduler queue and no lookahead. It does not quantize later keys, releases, Strum or Smart Chords, and it does not align to bars or time signatures.

## Compile each macro connection once

`compileRuntimePreset` resolves each `MODMATRIX` pair on the worker. A `MacroRoute` is the macro form of [RuntimeModulationRoute](../../src/synth/Modulation.h) in the same ordered table of 256 routes. It uses the existing compiled curve and stores the following facts:

| Field | Meaning |
| --- | --- |
| Source | Index 0–4 for Macro 1, Macro 2, Macro 3, X and Y |
| Destination | `RuntimeModulationDestination`, target instance and parameter index |
| Transfer | Compiled `TransferCurve` and the signed finite `weight` |
| Range | Minimum, maximum and conversion for the target in its preset units |
| Scope | Voice for a note destination, global for a shared clock or rack setting |

The [shared curve design](route-curve-compatibility.md#use-the-same-curve-for-the-graph-and-the-sound) defines the normalized points, bend coefficients and evaluator. The editor preview and macro playback use the same evaluator.

The compiler derives scope and range from the resolved destination, not from the macro number. It keeps the [pair and curve validation](../specs/MODULATION_CONNECTIONS.md#decide-what-plays), including inactive slots and inherited pairs. An unsupported current pair reports its one-based row and both endpoint IDs. A failed compile leaves the accepted processor active.

`EditorEngine::setPerformance` keeps the existing gesture edges. The plug-in writes its stable DAW parameters and the desktop writes its live values. The audio thread reads normalized values in `[0,1]` at block entry. A newer automation revision wins over a delayed preset load. The feedback timer reads bounded snapshots for the macro controls and destination markers. It never drives the sound.

For input `u`, `evaluateModulationRoute` returns `weight × curve(u)`. Each destination starts from its base and sums the macro and other offsets in document order. It applies [Keytracking and range rules](../specs/MODULATION_CONNECTIONS.md#combine-routes-and-notes) before conversion to sound units. The display scale never changes the weight. A voice destination uses that voice's other inputs. A global destination evaluates once for the instrument, even during a tail with no keys down.

Each migrated destination stops reading its old positional macro path in the same change. For example, `Macro:4` to `Effect 7:16` reaches Chorus Dry / Wet through one global route. It must not also reach the old Y setter as a second offset.

## Keep the prepared stereo rack

`RuntimeEffectChain` replaces the name `EffectRackConfig` on `RuntimePreset::effects`. It contains rack bypass, `EffectRouting` and 12 ordered `EffectSlotConfig` values. A slot has an `EffectType`, power and its typed settings, such as `ChorusConfig`. The compiler reads the active type and validates its settings. It checks the delay storage budget before `EffectRack` allocates histories off the audio thread.

The processor owns the rack and three `StereoBlock` buses. Source and filter sends join before the per-voice output gains. The rack borrows four distinct channel buffers for FX 1 and FX 2, a frame count and tempo. Dry stays outside the rack.

The rack processes slots 1–6 first. In Mixed, it adds FX 1 to FX 2 and clears FX 1 before slots 7–12. Parallel keeps the lanes separate. Rack bypass returns both lane inputs unchanged. The processor sums the resulting lanes with Dry. Performance Audio Effects process this stereo sum before Preset Level and Master.

The worker resolves the four pad assignments into a separate ordered set of typed settings in `RuntimeEffectChain`. `EffectRack` reuses its native processors in row order. The four assignments never occupy preset slots or change the lane routing. A pad acts while the module is on and the pad has contact or a latched value. Release without Hold, loss of capture or editor close ends temporary contact. A held pad keeps its last coordinates until Hold turns off. Changing the view never changes the signal path.

Each supported assignment needs two named parameter mappings, finite ranges and a prepared storage budget. A missing mapping disables the choice. A rejected change leaves the accepted assignment active. The reference labels identify the controls, not an algorithm match.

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
| MIDI | Exact input and scheduled absolute frame, kind, key, channel, origin, velocity, controller and value. Keep the native layer and serial for diagnosis. Name the first missing, extra or different event. |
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

The fixture uses 48 kHz, 120 BPM, C Major, Triad, no bass or inversion, Layer 1 only, 24 Hits, Up, straight eighth notes and a 50% gate. A strike on key 60 at frame 511 uses channel 2 and velocity 96. Notes 60, 64 and 67 start at frames 511, 12,511 and 24,511. The first release falls at 6,511. A tempo change to 60 BPM at 6,511 moves the second strike to 18,511.

The synth, host and plug-in tests repeat the timeline across splits at 511, 512 and 513. They cover simultaneous releases, channel expression during gaps, shared tones, overload, reset, bypass, a live swap and old project restore.

The fine-grid A/B fixture uses 1/128 beat at 48 kHz and 120 BPM. Full Strum starts the triad at relative frames 0, 188 and 375. The Arpeggiator adds steps at 563 and 750. At frame 375, a change to 60 BPM moves the next synchronized strike to 750. The free control uses 500 ms per beat and keeps the strike at 563. An early key release at 187 cancels both later Strum tones.

Basic Triplets gives Layer 1 strikes at 0, 8,000 and 16,000. Set Layer 2 to 12 Hits with Offset 1. Its straight sixteenth positions use a 16-position ring and give strikes at 0, 6,000 and 18,000, one octave down. Layer 3 stays silent. Repeat with equal pitches and coincident strikes. Check independent gate releases, zero Hits, Hold, Swing and restored settings. Compare the selected layer and ring in both editors before and after collapse. Verify that no view action changes an event.

The DAW grid fixture uses 48 kHz, 120 BPM, Layer 1 Rate 8 Straight and a running transport that starts at PPQ 0. A key at frame 12,000 strikes at 12,000. A key at 12,001 strikes at 24,000, and the next step follows at 36,000. The adapter repeats both cases with host blocks of 700 and 1,024 frames, so the chunk PPQ carries the line. A release at 18,000 before the line gives no strike. Key press, Free and a stopped transport each strike on the key. A plug-in state of version 5 restores Key press, and a version 6 state keeps DAW grid.

### Slice B: Macro routes

Branch `synth/performance-macros`. Replace positional reads with the compiled records. A held tone compares Macro 1 to Source Level against a zero-weight control. A second case drives Chorus Mix with Y. Inputs 0, 0.5 and 1 exercise a bent curve, both signs and a mixed-sign sum. One and three voices must give the same global value. Desktop gestures and DAW automation must reach the same block without a reload.

The curve A/B fixture holds Macro 1 at 0.5 on a Source Level route with unit weight and zero base. The straight identity control gives 0.5. A left coefficient of 0.5 gives 0.25. The trace, destination snapshot, saved coefficient and stereo level must agree with each shape. A step through `(0.5,0.25)` and `(0.5,0.75)` gives 0.25 at the tie and starts the next interval at 0.75.

### Slice C: Stereo rack

Branch `synth/performance-effects`. Reuse the typed chain and add continuous updates to the prepared rack. An asymmetric stereo impulse distinguishes channel exchange from a gain change. A mute in slot 7 cuts FX 1 in Mixed and preserves it in Parallel. Dry must match in both cases. A live mix change during a tail, cancel, reset, stale update and failed storage plan exercise the state transitions.

Compare a bypassed performance pad with direct playback. Apply Filter while Reverb stays held. Switch between Single and Multi and verify the same stereo samples. Release Filter, clear Reverb Hold and compare the twelve original slot settings and exact preset bytes.

### Slice D: Combined performance and reference replay

Branch `feat/379-performance-slice4`. A held triad drives the two macro cases through a Chorus in slot 7. The native tests compare standalone Solstice and the Solstice VST3 with no editor, and replay fixed notes in both players.

The optional `solstice_tests_host_performance_realhost` target replays the same notes through patched Studio Player 1.4.1. It checks the binary hash, preset UUID, routes and effect fields, then reads Macro 1 and Y back. It records peak, RMS, side RMS and release-tail RMS for each case. It returns 77 when `SOLSTICE_REAL_HOST` is not set or the reference binary is absent.

`SOLSTICE_PERFORMANCE_REFERENCE_PATH` can point to another reference bundle folder. The probe checks the same patched hash.

The portable tests name a wrong release frame, a missing parameter and an audio mismatch separately. They also reject a candidate without loss of accepted sound. The VST3 project stores all performance settings, but it restores no pad contact or held key.

The [scalar evidence](../../test-data/equator2-2.0.11/evidence/performance-slice4.json) records the generated fixture, fixed notes and local reference results. The native players repeat exactly. The reference comparison reports its first failed metric rather than a match.

Studio Player applies Strum before the Arpeggiator. The bounded [interaction fixture](../../test-data/equator2-2.0.11/evidence/performance-interaction-matrix.json) keeps the reference timings and the next controls in one record. The fixture uses the C Major triad, one Rate 8 Straight layer, 24 Hits and Up.

Studio Player read 100% Strum and stored `StrumTime` as 1.0. At 48 kHz, the adjacent-tone gaps at 0%, 25%, 50%, 75% and 100% were 0, 464, 4,752, 18,384 and 48,000 frames. The curve is independent of tempo. Solstice uses `1 second × abs(Strum / 100)^(10/3)`, so zero stays exact and 100% stays at one second. With the Arpeggiator active, the first three steps played C. E first appeared at frame 71,488, and G first appeared at frame 107,488.

The reference replay in that record gives the order directly. With 100% Strum and the Arpeggiator on, the steps play C until E starts at frame 52,064. The pattern then alternates C and E, and G becomes available at frame 100,096. Thus each layer can choose only the tones that Strum has started. `MidiTransformer::choices` now skips a chord tone before its Strum deadline, and `MidiTransformer::strumDeadline` gives the Strum-only path and the Arpeggiator path one deadline. A release removes the key with its pending tones, and Hold keeps the key and its deadlines. The portable test `full Strum delays each chord tone before the Arpeggiator can choose it` checks the full timeline and the reverse and 0% controls.

The first replay rendered before Studio Player applied the Arpeggiator settings, which it does on its message thread, so it played the default Rate 1/16. The probe now pumps Windows messages after it sets the controls, and the replay plays Rate 1/8. With the settings applied, the order result stays the same.

Two differences stay open, and both come from the Studio Player clock. With a stopped transport, Studio Player keeps a beat clock that starts at the first audio block that it processes, and the first step waits for the next line of that clock. The [spec](../specs/PERFORMANCE.md#start-the-pattern-on-the-daw-grid) gives the rule. Each step then plays the available tone at its clock step number modulo the number of tones, so a C Major triad starts on E, and G can wait two steps after Strum starts it. Solstice strikes at the key with the first tone and moves its cursor one tone for each hit. Solstice keeps this behavior, because the Studio Player phase depends on how long the host has processed audio.

The note tools play the native instrument. MIDI export, a pattern editor, extra DAW automation IDs and new `.equatorpreset` fields are outside this phase. The existing effect and modulation specifications own new algorithms and destination coverage beyond the named pairs. The Solstice VST3 never hosts Studio Player. All native processing uses original Solstice code.
