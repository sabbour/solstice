# Phase 1063 design: Smart Chord gestures

Issue: #1063. Spec: [Performance](../specs/PERFORMANCE.md#play-a-melody-inside-a-chord). Architecture: [Native performance](../ARCHITECTURE.md#native-performance).

## What this phase delivers

A player can move the melody of one chord while the other notes keep their attacks. Dreamy gives the player a sound and a starting chord on which to try each gesture.

## Starting point

`MidiTransformer` stores the pitches and expression of each key. It shares a direct tone between keys with the same pitch, channel, origin and tuning. The [Chord Repeat scheduler](phase-1057-chord-repeat.md) selects eligible pitches at each hit. A settings rebuild releases the old notes and starts the clocks again. A finger movement needs neither operation.

## Keep the original melody

Keep the original voicing on the key after Auto Invert. Derive each new voicing from that copy. This keeps Glide on the original highest chord tone even after Press or Slide puts another note above it. Press adds the seventh once. Slide raises the inner voice by an octave. Ignore duplicate pitches and pitches outside MIDI range. Bass, four shape notes and one seventh need six slots per key, or 96 across 16 keys.

Use separate thresholds to enter and leave each gesture. Press and Slide turn on at 96 and return at 80. Glide uses the member bend range to measure distance from center. Select the adjacent scale note at one semitone and return below half a semitone. Keep small bends for vibrato. Center the bend for a note change so the instrument does not transpose the chord twice.

Compare the new pitches with the direct tones. Keep the serial and deadline of each common tone. Release a missing pitch after its last owner leaves. Start new pitches on the gesture sample. For the Arpeggiator, update the choices instead. The current hit keeps its gate and the next hit reads the new choices.

## Time attacks and releases

Strike uses the existing Strum deadline. At zero Strum, velocity sets a delay of up to 30 ms between notes. With a manual Strum, velocity scales its time and keeps its direction. Lift delays the direct melody release by up to 200 ms according to release velocity. Store its deadline with the tone. A restrike replaces a pending release. The Arpeggiator keeps its own gate. Reset clears all deadlines. Fixed storage keeps this work off the allocator.

## Show the gestures in Smart Chords

The desktop app and VST3 share one row of switches below the degree faders. Press, Glide, Slide, Strike and Lift each have a short help message. The row leaves the held degree marks visible. Add Bass, Auto Invert and Strum keep their positions.

## Build order

Branch `feature/1063-chord-gestures` adds `SmartChordConfig::gestures` with five booleans: `press`, `glide`, `slide`, `strike` and `lift`. `synth::dreamySmartChords()` returns the example settings. The editor copies the switches both ways. Project state appends the switches after the [pattern routes](phase-1059-pattern-routes.md). Missing fields in earlier versions mean off.

Native tests compare note identities, gesture boundaries, overlapping fingers, timed releases and Chord Repeat across block sizes. State tests cover individual switches and older projects. The controls and Dreamy example use the same settings after the core lands. The demo shows the gesture sequence with the saved sound.

## Bundle Dreamy in both players

Branch `feature/1063-dreamy-example` follows the gesture core. `TopBarRegistration` builds the same New preset list in both products. Place Dreamy after `init Standard`, before the files from `findPresetTemplates`. The selection identifies the built-in template, so a file with the same name cannot change the performance settings.

Generate the document from `preset::emitInitMpe` with a fresh UUID. The approved sound differs from the clean baseline in its two sampler slots, filters, amplitude envelope, effect and metadata. Apply these settings with the preset edit plans. Select the installed instruments by UUID. The binaries carry the recipe, so neither product needs a preset file beside its executable.

Build the document before the unsaved prompt. After the player accepts the replacement, open it as a template and apply `synth::dreamySmartChords()` with the Arpeggiator off. Keep unrelated settings. The usual engine status reports missing samples. Project restore reads the saved switches instead of applying the template again.

Use the shared editor tests to exercise both profiles without a template folder. Check cancel, fresh UUIDs, instrument references and performance recall. The plug-in state test reopens the generated sound after a switch change.

## Not in this phase

The switches belong to performance settings. The Equator preset grammar stays the same.
