# Performance layers

You can hold one key to play a chord, turn the chord into a timed pattern and change the sound as it plays. The desktop application and Solstice VST3 play the same performance. Neither the editor refresh rate nor the audio buffer size changes the timing.

## Background

The [MPE piano](MPE_PIANO.md) and MIDI instruments supply notes and gestures. A preset tells the [synth engine](SYNTH_ENGINE.md) how to turn each note into sound. Smart Chords and the Arpeggiator change which notes reach that sound. Macros change the response of the preset. Effects process the resulting stereo mix.

For example, a pressure change belongs to the finger that holds a chord. The mix setting of a shared Chorus stays the same as you add keys.

## Behavior

### High-fidelity performance view

The main editor shows the same controls in the desktop application and Solstice VST3. Use the supplied Studio Player screenshot with **A Minor**, **Basic Triplets**, **24 Hits** and four Audio Effects rows as the visual reference. The [design](../design/performance-layers.md#reference-evidence) separates the screenshot from the live control readings.

The PERFORM view shares the SEABOARD tab with the [Seaboard Block page](EDITOR_UI.md#seaboard-block-page). A `Seaboard` and `Perform` switch sits at the same top-left place on both views, so one click or one arrow key moves between the instrument and its performance settings. The SEABOARD tab stays selected in both views. The instrument surface shows no performance control. The settings apply to every note that the instrument plays, from the surface, the piano or MIDI. This switch is the current link between the two views. The [design](../design/performance-layers.md#connect-perform-to-the-seaboard-tab) compares it with a compact strip under the instrument.

The **Tuning** button beside the switch opens [live tuning controls](MAQAM_TUNING.md#change-tuning-from-the-playing-view) between **Scale** and **Clock**. The piano and performance controls stay accessible.

Keep the three macro faders and their X/Y pad beside the performance controls. Put Smart Chords below the key and scale selectors. Put the Multi-Layer Arpeggiator beside it below the clock. Audio Effects spans the width of both modules below them. The piano stays available. Each module has its own power control. An inactive module dims its controls and keeps their values.

In Solstice, a separate disclosure button collapses the Arpeggiator to its header, preset name and activity indicator. Expand it to restore the selected layer and its controls. Collapsing the view never stops a pattern. The reference header arrow has a hardware assignment label.

The view shows what the instrument plays, from the engine and not from a clock of its own. The ring outlines the current step of each running layer. The piano marks each note that Smart Chords or the Arpeggiator sounds, when it sounds, so a strummed tone lights at its own time. A short bar marks the scale degree of each held key. The collapsed Arpeggiator shows `Playing` while a layer runs. These marks jump to each new report and do not fade.

Tab and Shift+Tab move focus in reading order. Space toggles a switch. Arrow keys select a layer, step a fader or move a pad on its two axes. Enter opens a selector and accepts a highlighted choice. Escape cancels the choice. A collapsed group skips hidden controls and returns focus to its disclosure button. Announce the control name, layer or slot, value and state. For example, announce `Layer 2 Hits, 0, silent` and `Reverb Hold, off`. Show selected tabs with an underline and text. Show values without relying on color.

Both editors read one `PerformanceConfig`. Its `SmartChordConfig` describes the scale and chord shapes. Three `ArpLayer` values describe the patterns. Swing and Hold apply to all three layers. Four effect assignments keep separate pad values and Hold switches. Switching tabs or views changes no performance value.

### Play a chord

Smart Chords and the Arpeggiator start off. With both off, notes and gestures play unchanged. With Smart Chords on, select a root and scale. In A Minor, seven vertical faders show A, B, C, D, E, F and G. Each shows its own chord shape below the handle. Changing B leaves A and C through G unchanged.

The live scale selector steps through `Major`, `Minor`, `Harmonic Minor`, `Pentatonic Neutral`, `Pentatonic Major`, `Pentatonic Minor`, `Blues`, `Dorian`, `Phrygian`, `Lydian`, `Mixolydian`, `Locrian`, `Whole Tone`, `Arabic (a)`, `Arabic (b)`, `Japanese`, `Ryukyu`, `8-Tone Spanish` and `Chromatic`. The first native fixtures use Major and Minor. A scale without a native interval table stays disabled with a reason.

Each degree fader steps through `Off`, `5th`, `Triad`, `Sus4`, `6th`, `7th`, `9th`, `11th` and `5+12`. `Off` plays the held key unchanged. The other shapes count scale degrees up from the held degree, so every tone stays in the scale. `5th` adds the fifth degree. `Triad` adds the third and fifth. `Sus4` replaces the third with the fourth. `6th`, `7th`, `9th` and `11th` add that degree to the triad. A 9th or 11th adds only one tone, so the chord has no seventh. For example, on key 60 in C Major, the triad plays 60, 64 and 67, the 7th plays 60, 64, 67 and 71, the 9th plays 60, 64, 67 and 74 and the 11th plays 60, 64, 67 and 77. An A Minor triad on key 57 plays 57, 60 and 64. Studio Player gave these notes for all 98 held chords on the seven degrees of C Major and A Minor. A key outside the scale plays its own note. Add Bass adds a note one octave below the chord root. Auto Invert selects a nearby voicing for the next chord on the same note stream. It changes only `Triad` chords. `Sus4`, `6th`, `7th`, `9th` and `11th` keep the measured root-position voicing with Auto Invert on, because the live evidence does not show how Studio Player inverts them. Solstice omits pitches outside MIDI 0–127.

The Solstice shape `5+12` plays the root, its scale fifth and the same fifth one octave higher. In E Minor with Add Bass off, E3 plays E3, B3 and B4.

Strum is a horizontal slider. At the center, 0%, all tones start together. Move right for low to high or left for high to low. At either end, successive tones start one second apart. The gap is `1 second × abs(Strum)^(10/3)`, with Strum in the range 0 to 1. At 48 kHz, the Studio Player gaps at 0%, 25%, 50%, 75% and 100% were 0, 464, 4,752, 18,384 and 48,000 frames. The gap is independent of host tempo and Subdivision. Double-click to switch Strum off at 0%. An early release cancels tones that have not started.

Each tone takes the strike velocity and channel of its key. Glide, Slide and Press affect the tones on that channel together. A second finger on another MPE member channel keeps its own expression, even at the same pitch. The piano still shows the keys that you hold.

When you release a key, its tones take the release velocity for Lift. Two chords on the same input and channel can share a tone. That tone sounds once and ends with the last key that holds it. A new strike on the same key replaces the previous strike.

### Play a melody inside a chord

Smart Chords has five independent switches below the degree faders in the desktop app and VST3. Each starts off, including in older projects. A switch adds a response to a chord, not to an `Off` degree or a key outside the scale. Each MPE finger controls its own chord.

Hold C in C Major with `Triad` selected. Press adds the scale seventh, B. Ease the pressure to remove B. Glide changes the original melody note G to F on the left or A on the right. Return to the center for G. Small movements give vibrato. A larger movement selects a note without bending the whole chord. A small reversal near a boundary keeps the current note.

Slide up to move the middle note E up an octave. Slide down to restore E. Even with Slide and Press active, Glide still moves the original G. Notes common to both voicings keep sounding without another attack.

Strike rolls the chord from low to high. A harder strike shortens the roll. Lift lets the melody ring briefly after release. A faster release gives a longer hold. A release cancels notes that have not started. With Chord Repeat, changes enter on the next hit. The gate and beat keep their timing. Stop clears the notes, pending attacks and held melody.

In the desktop app or Solstice VST3, choose **NEW → TEMPLATES → Dreamy → Create**. Dreamy layers `Rhodes - Sustain` with `VP330 - Strings` and adds Big Reverb. Both instruments must be installed for playback. The template is part of Solstice and stays available without a factory preset folder.

Dreamy opens an editable MPE preset with a new UUID. It selects C Major triads, enables all five gestures and turns off Add Bass and the Arpeggiator. Cancel keeps the previous sound and settings. Other templates and presets keep the current performance settings. A DAW project saves the sound and switches together. An exported `.equatorpreset` contains the sound. Meet Solstice shows Dreamy between Sandstorm and PRISM.

### Play a multi-layer pattern

Select an Arpeggiator preset above the `Layer 1`, `Layer 2` and `Layer 3` tabs. `Basic Triplets` gives these settings. A change to a layer adds `*` to the pattern name. This mark belongs to the pattern, not the sound preset.

| Layer | Hits | Offset | Rate | Octave | Feel | Order |
| --- | ---: | ---: | ---: | ---: | --- | --- |
| 1 | 24 | 0 | 8 | 1 | Triplet | As played |
| 2 | 0 | 0 | 16 | 1 | Straight | Up |
| 3 | 0 | 0 | 16 | 1 | Straight | Up |

The selected layer shows Hits and Offset on the left, Rate and Octave on the right. A ring between them shows the pattern, current step and hit count. The ring has 24 positions for a triplet rate and 16 positions for every other rate, as in Studio Player. Hits and Offset go from 0 to 32. Hits spreads its hits over the ring, so position `p` strikes when `p × Hits` modulo the ring length is less than Hits. Hits at or above the ring length plays every position. At Rate 8 Straight, 5 Hits strike on positions 0, 4, 7, 10 and 13 of 16, and 8 Hits strike on every second position. A hit starts a note. An empty position takes the same time without a strike. Offset moves the pattern later by that number of positions and wraps at the ring length. Zero Hits silences that layer. The ring starts at the first step of the layer. Selecting a tab neither mutes nor solos a layer.

Rate sets the note duration. Rate 8 means eighth notes and Rate 16 means sixteenth notes. The two selectors below the ring set feel and order. Choose `Straight`, `Dotted` or `Triplet`. The order choices are `As played`, `Up`, `Down`, `Up Down`, `Down Up`, `Up Up Down`, `Down Down Up`, `Random` and `Chord Repeat`. Octave 1 uses the original pitches. Higher settings extend the pattern up by octaves. As in Studio Player, Layer 2 plays its pattern one octave down and Layer 3 plays it one octave up. So key 60 with Octave 2 gives 48 and 60 on Layer 2 and 72 and 84 on Layer 3.

Select `Chord Repeat` on one layer to strike all held notes together on each hit. With Smart Chords on, the hit includes all tones that Strum has started. Shared tones on the same channel and tuning sound once until the last key releases them or the gate ends. Octave 2 alternates the whole chord between its starting octave and the next octave. Rests advance the ring but keep the next octave. The piano shows all sounding pitches. Other layers keep their own orders.

Each layer independently plays the held notes of each [note stream](MODULATION_SOURCES.md#start-and-release-a-note). Smart Chords supplies the chord through Strum. A strummed tone joins the pattern when its Strum time comes, so full Strum on a C Major triad repeats C until E arrives and adds G after E. At 0% Strum the full chord is available at once. `As played` follows strike order. `Up` on a C Major triad plays C, E, G, then C again. Each hit uses the strike velocity and current gestures of its key. Two layers can strike the same pitch together. Ending one layer leaves the other sounding.

With the default [`Arp start`](#start-the-pattern-on-the-daw-grid), the first key starts all three clocks at position zero at that sample. Other keys join at the next hit. Hold keeps released keys in the pattern. Switch Hold off to remove released keys while physically held notes continue. Without Hold, the last release stops the pattern. The next key starts a new pattern.

Swing works on a sixteenth-note grid, as in Studio Player. The grid counts from the first step of the layer, and Key press puts that step on an even line. A step that falls on an odd sixteenth line starts later by Swing × 1/12 beat. At 100%, the delayed sixteenth sits at the triplet position of its eighth-note pair. Other steps stay on their lines. So Swing changes Rate 16, Rate 32 and Dotted patterns, and Rate 2, 4 and 8 and Triplet patterns stay straight. For example, at 120 BPM, Rate 16 at 50% Swing strikes at 0, 7,000, 12,000 and 19,000 samples. A step shorter than the Swing delay plays straight, so the steps keep their order.

The gate sets the part of each step that sounds, from 1% to 100%. At 100%, the old note ends before the next strike at the same sample. A gate that ends before key release uses zero Lift. The envelope and effects can still produce a tail. Studio Player has no Gate control, but its state stores a note length for each layer. With its hidden legato switch off, Studio Player ends each note after that fraction of the step, which is the Solstice gate. With legato on, its default, each note ends 0.015 beat before the next strike.

All Notes Off releases the affected notes and removes their keys from the pattern. All Sound Off stops those voices immediately. Reset clears all keys, patterns, voices and effect tails. These actions also cancel future strikes from the affected keys.

### Set the subdivision

Each Arpeggiator layer uses one of 17 exact [beat divisions](../design/performance-layers.md#use-one-rational-grid). One beat is a quarter note. Rate 8 with Straight gives 1/2 beat. Triplet gives 1/3 beat and Dotted gives 3/4 beat. A fine subdivision sets the interval directly, from 1/128 beat to 2 beats. Double-click Subdivision to restore 1/2 beat.

In Sync, the BPM control beside Clock uses the same internal tempo as GLOBAL in the desktop Solstice engine and Solstice VST3. The tempo starts at 120 BPM. The buttons and arrow keys change it by one BPM from 30 to 240. A double-click on the value restores 120 BPM. Both views show whole BPM and keep fractional tempo for playback. The tempo belongs to the player, not the preset. With the [external clock](SOLSTICE_VST3.md#play-midi-and-mpe), BPM reads `DAW` and follows the last valid DAW tempo.

In Free, the BPM control shows the equivalent tempo. Free beat replaces Arp start and sets the saved duration from 50 to 2,000 milliseconds. For example, 750 ms gives 80 BPM. Changes to the desktop or DAW tempo have no effect in Free. Both modes place each event at the first sample at or after its deadline. Short steps retain fractional samples, so the pattern stays in time.

A tempo change keeps the elapsed fraction of the step. A change to timing, gate or order starts at the next interval. A manual change to zero Hits with no active Hits route releases that layer at the next block. Changing an active chord shape or switching either note tool releases the old outputs. The held keys start again at the next audio block.

### Modulate a pattern

Select a layer and turn on **Routes** in the Arpeggiator header. Each row shows the source, signed amount, bypass switch and route state. **Base** shows the saved value. **Now** shows the value at the last step start. To clear a route, select **Remove** in its source menu. Turn off **Routes** to see the ring and edit the base values.

Each layer has one route for each of Rate, Gate, Hits and Offset. Select MATH 1–4, LFO 1–5, Multi-mod 1–2 or Press 1–4 from the playing preset. Set a signed amount in the units below. To change a route, select another source or edit its amount. Bypass keeps both settings. Remove clears the route. A bypassed, unavailable or zero-amount route gives the base value.

At each step, Solstice multiplies the [source output](MODULATION_SOURCES.md#drive-a-pattern-from-the-input-keys) by the amount. It rounds the result to the nearest integer, with ties away from zero. It adds that change to the base and limits the result:

| Destination | Amount | Result |
| --- | --- | --- |
| Rate | −16 to +16 positions | Positive moves toward longer steps. Plain rates run from 128 to 1 by factors of two and keep Feel. Fine rates stay on the 17 subdivisions in duration order. Each list stops at its ends. |
| Gate | −99 to +99 percentage points | 1% to 100% |
| Hits and Offset | −32 to +32 positions | 0 to 32 each. Offset wraps on the resulting ring. |

The base Rate sets the first DAW grid line. At that line or the first key start, Solstice reads all four values before the hit test. Each later step uses the same rule. Rate sets the interval from that step to the next one. Gate uses that interval for every note of the hit. A route change cannot move a release or the next start that the current step already set.

Even with zero Hits, the clock advances and reads the sources at the next step. A route can bring a silent layer back without another key press. The ring shows the current step and pattern for the most recent step start on that layer. A tie uses the lowest stream index. The controls identify the source, amount, route state, base and current values. When playback ends, they show the base values.

For six short hits and a longer seventh, load [SixPlusOne](../../examples/SixPlusOne.equatormultimod) into Multi-mod 1. Set Rate 16 Straight, Gate 50%, Hits 16, Offset 0 and Swing 0. Route Multi-mod 1 to Rate at +1 and Gate at +25. Hold one key. The loop changes both values on the seventh step, then starts again after two beats.

### Start the pattern on the DAW grid

`Arp start` sits beside Clock and sets where the first step of a new pattern falls. `Key press` is the default and starts the three layer clocks at the sample of the first key, as described above. `DAW grid` lets a pattern that you play during DAW playback land on the beat grid of the song, so it lines up with the recorded parts.

With `DAW grid`, Sync on and a running DAW transport, each layer plays its first step on the first line of its own subdivision at or after the first key. The lines are whole multiples of the layer interval, counted from beat 0 of the DAW timeline. A key exactly on a line starts at once. A key after a line waits for the next line, so the first step is never before the key. For example, at 48 kHz and 120 BPM, Rate 8 Straight has a line every 12,000 samples. A key at beat 0.25 starts the pattern at beat 0.5, 6,000 samples later. A layer with another rate follows its own lines, so two layers can start at different samples. Swing counts its sixteenth lines from beat 0 of the DAW timeline here. A first step on an odd sixteenth line starts later by the Swing delay, which keeps it after the key. After the first step, each layer steps, gates, holds and joins new keys as with `Key press`. Sync still sets the tempo.

If you release the key before the first step and Hold is off, the pattern ends and plays no note. With Hold on, the pattern starts on the line. A setting change that starts the pattern again for held keys, such as Arpeggiator power, waits for the next line in the same way. If the DAW position jumps before the first step, the start moves to the next line after the new position. If the transport stops before the first step, the pattern starts at once.

With Free, a stopped transport, a DAW that reports no position or the desktop application, `DAW grid` plays as `Key press`. Studio Player can play its first step a few samples before the key in the same host block. Solstice never plays a step before its key.

With a stopped transport, Studio Player does not start at the key. Its Arpeggiator keeps a beat clock that starts at the first audio block that the plug-in processes. The clock starts 512 samples at 120 BPM ahead of that block. Then it adds 512 samples at the host tempo for each processed block, also for a shorter block. The first step waits for the next line of the layer on that clock. At 48 kHz and 120 BPM with 512-sample blocks, Rate 8 Straight plays its first step at sample 11,488 of the first render, for a key at 4,352 or at 8,576. So the first step depends on how long the host has processed audio, and a key can wait for almost one full step. Solstice keeps the key-press start here, so a pattern starts when you play it.

### Shape the sound with macros

The [macro dials, faders and X/Y pad](EDITOR_UI.md#lower-workspace) control five values from 0 to 1. X and Y control Macro 4 and Macro 5. A drag or [DAW automation](SOLSTICE_VST3.md#automate-performance-controls) changes the same value at the next audio block. The editor follows the current value. Master controls the final level separately.

The three faders and the two pad axes show the macro names that the playing preset stores, as the [SYNTH macros](EDITOR_UI.md#lower-workspace) do. A preset that names Macro 1 `Rhythm Mod` shows `Rhythm Mod` on the first fader, so the same macro has the same name on each page. A macro without a stored name, or with an empty name, shows its default label, such as `Macro 1` or `Macro X`. A preset change replaces all five labels, so no name of the previous preset stays. The names change only the labels. The automation IDs `Synth Macro 1` to `Synth Macro 5`, the routes and the preset bytes stay the same.

One macro can reach several destinations. Each [connection](MODULATION_CONNECTIONS.md#apply-the-curve-and-amount) uses the [transfer curve](EDITOR_UI.md#edit-a-transfer-curve) and signed amount from the shared editor. A positive amount raises the destination from its base. A negative amount lowers it. The destination combines the offsets before it limits the result to its range.

Each voice combines the macro with its own gestures and note values. A shared destination receives the macro once for the whole instrument. The destination knob keeps its base mark and shows the movement span and current native value. A held note responds without another strike.

### Play Audio Effects

In Multi, four X/Y pads form a square beside four selector rows. Each row shows its effect family, preset and Hold button. In Single, select a row with its arrow. One large pad shows that row's two axis names. Switching views keeps every assignment and held effect.

| Family | Preset | X | Y |
| --- | --- | --- | --- |
| Filter | Low-pass | Cutoff | Resonance |
| Reverb | Variverb | Decay | Damping |
| Delay | Fragments | Brightness | Speed |
| Chorus | Emulsion | Intensity | Vintage |

Drag a pad to apply the effect. Release bypasses that effect unless its Hold is on. Switch Hold off to release a latched pad. The four Hold switches are independent of Arpeggiator Hold. Turning Audio Effects off bypasses all four pads. Their assignments never replace an effect in the sound preset. A reference name without a supported native mapping stays unavailable with a reason.

### Change a preset effect

The [EFFECTS inspector](EDITOR_UI.md#effects) controls the same slots that you hear. For example, you can change Chorus Speed or Dry / Wet during a held chord. A live change keeps the sweep position and the sound of earlier notes. Cancel restores the previous base. A committed edit changes the preset. A macro movement leaves the base intact.

Slots 1 through 6 process FX 1. Slots 7 through 12 process FX 2. In Mixed, FX 1 feeds FX 2. In Parallel, both lanes reach the mix independently. Dry bypasses both lanes. Empty and powered-off slots pass both channels unchanged. The [engine rules](SYNTH_ENGINE.md#process-voices-and-effects) define rack bypass, gain and tails.

### Compare a performance

The native players work without ROLI Studio Player. On the desktop, you can select the [patched Studio Player VST3](VST3_HOST.md) for comparison or to hear a preset that the native player rejects. Solstice keeps the last accepted sound until the selected engine is ready. It never switches engines on its own.

The reference receives the same preset and performance inputs for a comparison. Its controls follow the [host rules](VST3_HOST.md#play-and-hear-changes). Native note tools are unavailable during reference playback. A comparison can replay the same written notes through both instruments to isolate the sound from the note pattern.

## Rules

The performance settings belong to the instrument instance. They survive a preset change, but the old keys and pattern end. A DAW project restores the settings with no held notes or fingers on pads. Older projects start with all three modules off, so their notes play as recorded. A project saved before `Arp start` opens with `Key press`, so its patterns start as before.

Playing notes, changing the performance settings and moving a macro leave the preset and its unsaved marker unchanged. Pattern routes belong to those settings. They follow the same lane numbers across sounds. A missing or unsupported lane shows as unavailable until a compatible sound plays. Sound route and preset effect edits use the [preset edit rules](PRESET_EDITING.md). A save without edits preserves every byte, including unknown data.

An invalid setting or unsupported edit identifies the affected control, route or slot. The accepted sound stays active. If the instrument cannot track another key, it refuses that key and reports the limit. Every key that it accepts must still stop.

## Acceptance

1. At 48 kHz and 120 BPM, ascending eighth notes on a major triad start 12,000 samples apart. Key 60 gives notes 60, 64 and 67. A 50% gate ends each note after 6,000 samples. Both native players give the same result across block boundaries.
2. Two member channels play the same key at different velocities. Pressure and release on one channel leave the other chord unchanged. A shared tone on one channel lasts until its last key ends.
3. A tempo change halfway through a step preserves its position. Reset during a step leaves no later strike or tail. With both tools off, the original event sequence and native audio match direct playback.
4. A macro moves a voice setting and a shared effect during a chord. The effect value stays the same with one or three voices. Opposing offsets of +0.4 and −0.3 on a base of 0.8 give 0.9.
5. A live effect change preserves the tail in both lane modes. A rejected slot change preserves the sound. Cancel restores the base and an unedited save returns the original bytes.
6. A restored project repeats the pattern from the first new key with the saved settings. Closing the editor leaves DAW notes and automation active.
7. Native playback works without the reference. A comparison distinguishes the notes sent, the values read back and the sound measured. An unavailable reference gives a reason instead of a match.
8. At 48 kHz, full Strum places a triad at offsets 0, 48,000 and 96,000. The same offsets survive DAW tempo and Subdivision changes. At 25%, 50% and 75%, the adjacent gaps match 464, 4,752 and 18,384 frames within 16 frames.
9. A macro at 0.5 drives Source Level through the [shared curve](MODULATION_CONNECTIONS.md#apply-the-curve-and-amount). With zero base and unit weight, a rising identity line gives 0.5. A bend coefficient of 0.5 gives 0.25 in both native players.
10. In A Minor, set A to Triad and leave B through G at `5th`. With Add Bass on and Auto Invert off, key 57 plays 45, 57, 60 and 64. Reverse Strum to reverse the attacks. Center it to start all four together.
11. With Basic Triplets at 48 kHz and 120 BPM, Layer 1 strikes every 8,000 samples. Layers 2 and 3 stay silent. Add hits to Layer 2. Both layers continue when you change tabs, collapse the view or close the editor. Hold keeps the pattern after release. Switching Hold off stops it.
12. Hold Reverb in Multi. Select Filter in Single, move its pad and release. Filter stops and Reverb continues. Return to Multi and release Reverb. The twelve preset slots and saved bytes stay unchanged.
13. In both editors, compare the expanded controls, ring, selected tab, four rows and dimmed state with the reference. Reach the same settings by keyboard. Check the spoken names of both Hold controls and each selected layer.
14. Load a preset that names Macro 1 and Macro Y and leaves Macro 2 empty. The first fader and the vertical pad axis show the two names, and the other controls show their default labels. Load a preset without names. All five controls show `Macro 1`, `Macro 2`, `Macro 3`, `Macro X` and `Macro Y`. Both files keep their bytes.
15. Hold each of the seven degrees of C Major and A Minor with each shape from `5th` to `11th`. Every one of the 98 chords plays the notes that Studio Player gave. On key 60 in C Major, the 9th plays 60, 64, 67 and 74 in both native players, with no seventh. A project saved with `Triad` restores `Triad`.
16. In Solstice VST3 at 48 kHz and 120 BPM, play Rate 8 Straight with the transport running and `DAW grid` selected. A key exactly on beat 0.5 strikes at that sample. A key 1 sample after it strikes 11,999 samples later, on beat 1.0. Both results stay the same across 512-sample chunks and any host block size. A key released before the line plays no note. With `Key press`, Free or a stopped transport, the first strike is on the key. A project saved without `Arp start` restores `Key press`, and a project saved with `DAW grid` restores `DAW grid`.
17. Set 48 kHz and 120 BPM with Swing off. Select Rate 16 Straight, 16 Hits, Offset 0 and Gate 50%. Route a triggered, unipolar Multi-mod loop at full level to Rate with amount +1. Route the same source to Gate with amount +25 percentage points. Use a two-beat loop with value zero through phase 0.65, one from 0.70 through 0.85 and zero from 0.90. Hold one key. Six hits start 6,000 samples apart and last 3,000 samples each. Hit seven starts at 36,000 and lasts 9,000 samples. The phrase repeats at 48,000 without a control change.
18. In both players, run that phrase with Chord Repeat and a second layer at a fixed rate. Compare all note starts, releases and ring positions across block sizes. A Press route can shorten the next gate without cutting the current chord. An LFO can raise Hits from a zero base after a rest. A MATH route can rotate the pattern with Offset. Stop or reset leaves no sounding note.

19. Hold key 60 on two member channels with the Dreamy settings. After the roll, each channel plays 60, 64 and 67. Press on one channel adds 71. Slide replaces 64 with 76. Glide replaces 67 with 65 or 69. Check that 60 and the other channel keep their original attacks. Release during a roll and stop during Lift. No delayed note starts or stays on.
20. At 48 kHz and 120 BPM, play Chord Repeat at Rate 8 Straight. Move right halfway through the first interval. The next hit replaces G with A at sample 12,000. Save and restore each switch independently. Older projects keep the original expression and timing.
21. Open **NEW** in each player with an empty template folder. Select Dreamy, then cancel. Create it twice and compare UUIDs. Check both instrument references, the five switches and the first chord. Reopen the DAW project and play the chord again.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Native performance | [#237](https://github.com/sabbour/solstice/issues/237) | [Performance layers](../design/performance-layers.md) | Shared note timing, live macro routes, stereo effects and comparison fixtures. |
| Native note scheduling | [#379](https://github.com/sabbour/solstice/issues/379) | [Slice A](../design/performance-layers.md#slice-a-note-schedule) | Smart Chords and three independent arpeggiator clocks in the shared synth processor. |
| Chord gestures | [#1063](https://github.com/sabbour/solstice/issues/1063) | [Chord gestures](../design/phase-1063-chord-gestures.md) | Five independent ways to change a chord with one finger. |
| Pattern modulation | [#1059](https://github.com/sabbour/solstice/issues/1059) | [Pattern routes](../design/phase-1059-pattern-routes.md) | Four rhythm controls per layer that follow the input keys and preset sources. |
| Live macro routes | [#379](https://github.com/sabbour/solstice/issues/379) | [Slice B](../design/performance-layers.md#slice-b-macro-routes) | Compiled macro scope and ranges, held-note response, and shared effect routes without a host reload. |
| Macro names | [#480](https://github.com/sabbour/solstice/issues/480) | [Show the stored macro names](../design/performance-layers.md#show-the-stored-macro-names) | The stored names of the playing preset on the PERFORM faders, the pad axes and the browser macro knobs. |
| Stereo effect rack | [#379](https://github.com/sabbour/solstice/issues/379) | [Slice C](../design/performance-layers.md#slice-c-stereo-rack) | Independent stereo pad processing and live preset effect previews that keep matching rack histories. |
| Combined replay | [#379](https://github.com/sabbour/solstice/issues/379) | [Slice D](../design/performance-layers.md#slice-d-combined-performance-and-reference-replay) | Held-chord and fixed-note comparison in both native players, and optional Studio Player reference replay. |

## Related documents

[Solstice VST3](SOLSTICE_VST3.md) owns project state and the DAW controls. [Modulation connections](MODULATION_CONNECTIONS.md) defines supported pairs and their ranges. [Preset format](PRESET_FORMAT.md) defines the stored connections and the reference state.
