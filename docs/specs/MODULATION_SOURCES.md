# Note and Multi-mod sources

You can play a chord with a different sound on each key. Keytracking follows the key, Randomise varies each strike, and Flip Flop alternates between two values. Multi-mod moves a control along a shape as the note plays. The desktop engine and Solstice VST3 use the same rules.

## Background

The [library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) counts the first error in each file. An upgrade can preserve a connection and still play the destination at its stored value. For example, a fixed Pan setting loses the alternating stereo image of a Flip Flop route. A live route must change the sound.

The [Equator2 manual](https://roli.com/eu/manuals/equator2) describes the controls. [Field values](FIELD_VALUES.md#lfos-and-multi-mod) gives the stored ranges. This spec sets the Solstice playback targets. The [comparison campaign](../design/differential-parity.md) measures the reference timing, mode mappings and destination response before a pair counts as supported.

### Live connection matrix

In Granular Basic Scan, Slide controls the depth of a pitch change. Slide sets LFO Level, then the LFO moves Fine. If the second connection fails, the pitch stays fixed.

[PR #315](https://github.com/sabbour/solstice/pull/315) delivered the [four source families](#delivery) for #290 through #293. Their native outputs can drive Source Level, Fine, Pan, Wavetable Position, Amp Envelope Level and Filter 1 Cutoff. They also feed source sends, Filter 1 sends and output gains. The [mode limits](#native-implementation-gates) still apply.

[Issue #274](https://github.com/sabbour/solstice/issues/274) covers the connections between sources and destinations. The [audit](../../test-data/equator2-2.0.11/evidence/preset-audit.md#existing-route-work) counted 53 first failures in `2.0.11` files at `655831ff`. Each row gives a required family, one installed pair and the native path at [c4a391ea](https://github.com/sabbour/solstice/blob/c4a391ea2115989c6c61a770d9b721fa568003c9/src/synth/RuntimePreset.cpp). The counts describe that audit, not the number of files still blocked.

| Required connection | Files | Stored source → destination | Native path |
| --- | ---: | --- | --- |
| Macro → Amp Envelope Attack | 10 | `Macro:0` → `Amp Envelope:0` | Live |
| Press → Math Source 1 Amount | 9 | `Press 1:0` → `Math 1:0` | Live |
| Slide → LFO Level | 7 | `Slide 1:0` → `LFO 1:1` | Live |
| LFO → Source Fine | 6 | `LFO 1:0` → `Source 1:2` | Live |
| Macro → LFO Level | 6 | `Macro:0` → `LFO 2:1` | Live |
| Macro → Amp Envelope Release | 4 | `Macro:0` → `Amp Envelope:3` | Live |
| Press → Amp Envelope Attack | 4 | `Press 1:0` → `Amp Envelope:0` | Live |
| Macro → Envelope Sustain | 2 | `Macro:0` → `Envelope 4:2` | Live |
| Macro → LFO Frequency | 2 | `Macro:3` → `LFO 3:0` | Live |
| Macro → Source Level | 2 | `Macro:3` → `Source 1:0` | Live |
| Macro → Multi-mod Level | 1 | `Macro:3` → `Multi-mod 1:1` | Live |

Each row covers every combination of its named instances. Macro indexes run from 0 to 4. Press and Slide use lanes 1 to 4, LFOs 1 to 5, Math 1 to 4 and Multi-mod 1 to 2. Envelope numbers run from 2 to 5, separate from Amp Envelope. Source slots run from 1 to 6. The endpoint role matters: `LFO 3:0` supplies an output as a source and selects Frequency as a destination.

The generic route graph supplies all 11 live paths. The 22-case close campaign uses an active case and a control for each pair. Macro pairs change only the live macro value. The other pairs use zero weight for the control route. The source level, Math, envelope and Multi-mod controls keep a nonzero base so that the carrier remains audible.

## Behavior

### Start and release a note

A valid Note-on with positive velocity starts one note at its sample offset, before that sample sounds. Events at one offset keep input order. Each new strike counts once, even on the same key or when a voice replaces another voice. All six source slots and all routes receive the same note values.

The [MIDI layout](SOLSTICE_VST3.md#play-midi-and-mpe) selects the accepted channels. Local and external notes keep separate identities. A note stream comprises one input origin and one MPE zone, or one channel in Standard mode. Member channels share the sequence of strikes in a zone. Each voice keeps its own results, even on the same pitch.

Note-off and Note-on with zero velocity start release. All Notes Off releases the affected voices. All Sound Off discards them. These events, rejected messages and changes to Glide, Slide or Press never add a strike. A stolen voice loses its old values. A release tail keeps its note values until the voice ends.

### Keytracking

Each of `Keytracking 1:0` through `Keytracking 4:0` reads its own `KEYTRACKING` curve. Playback divides the MIDI note by 127 and limits the position to 0 through 1. A curve that starts to rise at 0.568 stays flat through note 72 and rises at note 73. In an Equator2 preset, Octave Shift and Transpose move the key before it selects the position, so Octave Shift 1 on key 48 gives the position of key 60. Equator 1 presets use the played key. Glide, source tuning, source Pitch Keytracking and filter Keytracking do not move that position.

The curve gives the amount at each stored pitch. Between pitches the amount changes linearly. Outside the points it holds the nearest end value. The result is then limited to 0 to 1, so an Equator 1 amount below zero or above one changes only the slope next to that point. An Equator 1 curve with fewer than two points gives the key position. The route then shapes this amount.

The mode determines how the result combines with other routes at that destination. Equator2 stores mode `0` as Add, `1` as Scale, `2` as Limit MAX and `3` as Limit MIN. Equator 1 files use the same numbers. All four modes act on the summed modulation offset, not on the stored setting. Add contributes an offset. Scale multiplies the sum of the other offsets. If no other offset reaches the destination, the Scale product itself becomes the offset. Limit MAX sets a ceiling and Limit MIN sets a floor on the summed offset. A limit with no other route gives its own value as the offset. Scale applies before the limits. A limit on one voice never restricts another voice. The Equator2 engine function at `0x1802226b0` in the analyzed Studio Player binary applies these rules.

### Note On Randomise

`Note On Randomise 1:0` through `Note On Randomise 4:0` each give one independent draw per strike. A draw stays constant through release. If two destinations use lane 4, both receive the same draw before their separate route curves. The sequence stays the same across route edits, slot mutes and audio block sizes.

`Randomise N` selects bipolar output at `0` and unipolar output at `1`. A uniform draw `u` from `[0,1)` gives `2u − 1` or `u`, respectively. After reset, the same input sequence gives the same draws. A second instrument has its own sequence state.

### Multi-mod

`Multi-mod 1:0` and `Multi-mod 2:0` each read a separate shape, rate, level and polarity. The curve gives a value `y` from 0 to 1 at the current position. Polarity `0` gives `y`. Polarity `1` gives `2y − 1`. Level multiplies this result before the route curve. The two lanes can move different controls at different rates.

The first sample reads the starting position. Each subsequent sample advances by elapsed time. With Sync off, Frequency `v` gives `40 × v` full shapes per second. Zero holds the position. With Sync on, the selected beat division sets the duration. A tempo change alters the speed without a phase jump.

Each mode determines how the position changes during a note:

| Mode | Position during a note | At release |
| --- | --- | --- |
| `0` One-Shot | Each strike starts at the first point and stops at the last. Trigger off does not change this. | Playback continues to the last point. |
| `1` Sustain | Each strike starts at the first point and holds at Sustain. | Playback continues from the current position to the end. |
| `2` Loop | Trigger on starts a separate pass per strike. Trigger off follows one free clock per lane, even through silence. The position wraps from Loop End to Loop Start. | With Release on, the voice leaves the loop at Loop End and plays the tail. Otherwise it continues to loop. |
| `3` Manual | The position control selects a point on the curve instead of a clock. | The position still controls the value. |
| `4` Node Step Seq | Each strike selects the next node in file order for that stream. The first strike selects the first node. The sequence wraps after the last node. | The voice holds its selected value. |

A completed pass holds the last value until the voice ends. A free clock continues for the other notes while a released voice plays its own tail. Manual position, step order and sync divisions require controlled exports and timed comparisons. An unknown mapping cannot substitute a free loop for the requested mode.

The [standalone Multi-mod preset format](PRESET_FORMAT.md#standalone-multi-mod-presets) is separate from these playback rules. It preserves the lane settings and curve without changing the instrument or enabling editor file actions.

### Note On Flip Flop

`Note On Flip Flop 1:0` alternates once per strike in a note stream. The first strike after reset takes the low value. The next takes the high value. A held note keeps its original value as later notes alternate. Two routes from the same strike always see the same side.

`Flip Flop 1` selects bipolar output at `0` and unipolar output at `1`. The bipolar pair is −1 and +1. The unipolar pair is 0 and 1. A negative route amount reverses the movement without changing the sequence.

### Apply a connection

Each live connection uses its own transfer curve and signed stored `weight`. For a unipolar value `u`, the offset is `weight × curve(u)`. For a bipolar value `b`, the target offset is `weight × (2 × curve((b + 1) / 2) − 1)`. A straight identity curve thus keeps the sign.

The amount display for Fine and Pan uses half scale. Playback uses the stored weight once. A zero weight removes the contribution, even for a scale or limit. It never excuses an invalid endpoint or a malformed curve. Equator 1 mode-one Keytracking is an exception. Its zero-weight Scale routes remain in the runtime because they scale all additive offsets to zero.

The engine sums additive offsets with other live modulation in preset units. Keytracking Scale and the Keytracking limits act on that sum before the engine adds the base. The engine then limits the result to the destination range and converts it to sound units. The stored setting never changes. Each sample starts from that setting, not the previous result.

Equator 1 Source Level routes usually multiply the stored level by the combined offset. The order changes when a positive envelope route and Keytracking Scale both control the same Source Level. The engine multiplies each route weight by the stored level and uses a base of zero. For example, at Level 0.6, a full envelope and a full Scale route give 0.6 × 0.6 = 0.36. Sampler Level uses the same order for Keytracking Limit MAX.

For example, a base of 0.8 with offsets +0.4 and −0.3 gives 0.9, not 0.7. A voice applies its own cutoff and mixer gains before voices mix. A shared effect needs a separate rule for simultaneous notes. It cannot use whichever voice happens to play last.

### Follow a connection through a note

The [performance controls](SOLSTICE_VST3.md#automate-performance-controls) supply Macro 1, Macro 2, Macro 3, X and Y in index order. Each value in `[0,1]` applies to all voices from the next block boundary. Master stays outside the matrix. At each sample, MIDI events update the addressed notes before the engine reads the sources.

Channel pressure drives Press and CC 74 drives Slide. Each lane applies its own [Expression curve](SYNTH_ENGINE.md#route-and-expression-curves) before the connection curve. Press and absolute Slide use `[0,1]`. Relative Slide uses `[-1,1]`. Two notes on separate member channels keep separate values, even at the same pitch.

The engine resolves all inputs to a modulator before it reads that output for the sample. All consumers share that result. The number and order of the connections cannot advance a clock twice. A nonzero cycle without a measured feedback rule blocks the candidate. A valid zero weight adds no dependency.

The [matrix](#live-connection-matrix) destinations use `[0,1]` after the sum, except Fine. The destination determines what that value changes:

| Destination | Response to the limited value `v` |
| --- | --- |
| Amp Envelope Attack and Release | The [envelope](SYNTH_ENGINE.md#amp-envelope-playback) uses the note's Attack at each rise and Release at release entry. A control change never triggers another strike. |
| Envelope Sustain | The note decays to `v` and follows `v` during sustain. Release starts at the current level. |
| Math Source 1 Amount | `v` feeds the first input before the selected Math operation. Each voice keeps its own Lag history. Source 2 and the mode keep their settings. |
| LFO and Multi-mod Level | `v` multiplies the lane output after polarity and before its outgoing curves. Unipolar output spans `[0,v]` and bipolar output spans `[-v,v]`. |
| LFO Frequency | With Sync off, the rate is `40 × v` Hz. Zero holds phase. With Sync on, the selected division and tempo set the rate. |
| Source Fine | `v` in `[-1,1]` replaces the base Fine contribution with `99 × v³` cents before pitch calculation. Coarse stays unchanged. |
| Source Level | The source gain curve converts `v` to gain before the sends. A positive offset can open a zero base. The asset must be ready before playback. |

A triggered LFO starts a phase per note. A free LFO shares one phase per lane across notes and through silence. Slide changes the level for its own voice even on a shared clock. A level, frequency or tempo change preserves phase. The clock advances after the sample. Controlled exports at two tempos must establish each sync division before playback uses it. The Random shape starts at its lowest value and holds it for the first half cycle. At each half cycle after that, it moves in a straight line to a new random value. Sample and Hold also starts at its lowest value, and it takes a new random value at the start of each later cycle. Equator2 renders of a pitch route give these shapes for triggered and free LFOs.

### Drive a pattern from the input keys

Each [pattern](PERFORMANCE.md#modulate-a-pattern) reads one set of source values per input stream. The latest key still down supplies Press through its lane curve. On release, the previous key takes over. If Hold keeps only released keys, the last one played supplies its pressure at release. At one sample, input order decides the last key. Solstice applies all input events at that sample before it reads the sources.

The first key in an empty stream starts the triggered LFOs and Multi-mod shapes. Overlapping keys and Hold keep that pass active. Free clocks keep their phase through silence. MATH uses the stream inputs and keeps its own history. All three layers read the same value at the same sample. A rest advances time like a hit. A generated note never starts a pass or supplies pressure.

Pattern routes use the native modes, polarity, level and timing of the playing sound. Their inputs can include macros and other supported pattern sources through the sound connections. If an input requires a generated voice, the pattern route shows as unavailable. The sound connection still plays on its voices.

### Edit a connection

The [matrix, pop-ups and knob rings](EDITOR_UI.md#right-click-modulation-pop-up) share one route list. The editor offers proven, writable endpoints for the active type. A known file index alone gives no live playback credit. Read-only presets disable edits. Inactive and inherited base-only routes retain their bytes and show no live movement.

A new connection starts at 50% with a linear curve. The amount range is −100% to +100%. For Fine this maps to a weight of −2 to +2. The other rows use −1 to +1. These edit ranges do not truncate imported weights.

Selecting an existing pair focuses its amount without a write. A completed edit makes one undo step. A canceled or unchanged edit preserves the bytes, dirty state and audition.

## Rules

An [upgrade](PRESET_FORMAT.md#imported-preset-path) marks the original endpoint pairs in memory. A supported active pair always plays live, even on an inherited route. A known inactive destination keeps its bytes and receives no write. Once the correct type returns, the engine checks the pair again.

An inherited pair with a known destination outside live support can keep the base setting under the [older route rule](SYNTH_ENGINE.md#load-a-preset). It contributes no offset and cannot cancel another live route. It earns no live support credit. A new unsupported pair, an unknown endpoint, a duplicate or an invalid active curve stops compilation. The error names the route number and both endpoints. The previous sound continues.

An amount or curve edit keeps the pair. Replacing an endpoint creates a current pair. A reopened `2.0.11` file has no inherited status. The [empty slot and curve rules](SYNTH_ENGINE.md#empty-endpoints-and-curves) apply to all 256 positions, including silent rows.

Playback writes no counters, draws, phases or voice values to preset or project state. Open and Save without an edit preserve every original byte, including after undo. An explicit [older format save](PRESET_EDITING.md#save-or-make-a-copy) preserves all bytes outside the format changes, including unknown data.

A processor reset, a fresh preset or a project restore clears the voices and restarts the sequences and clocks. An accepted live edit keeps the strike identities, draws, sides and compatible phases of continuing voices. A replay of a held note during that transfer is not another strike. A failed edit changes none of this state.

## Native implementation gates

Solstice supports the four Keytracking modes `0` to `3` with the rules in [Keytracking](#keytracking). Another mode value stays blocked with a named route error.

Solstice supports Multi-mod One-Shot, Sustain and Loop behavior. It blocks Manual and Node Step Seq until controlled exports define position input and step selection. With BPM Sync on, increasing Frequency shortens the cycle from 16 beats to 1/32 beat. At zero the shape holds its position. Both lanes in Hold the Note use a four-beat cycle. The first step at 18.75% of the cycle falls 375 ms after the note starts at 120 BPM and 500 ms at 90 BPM.

The native compiler keeps route curves at 16 points and Multi-mod shapes at 128 points. A shape can repeat an X position. Transfer curves keep exact file order. A zero-weight Multi-mod self-route stays valid and adds no input dependency.

Older presets can use the text wavetable IDs `digital_1`, `digital_11`, and `sawtooth`. The local asset resolver maps the first two IDs to the installed Digital wavetable. It supplies a fixed sawtooth table for `sawtooth`. The original slot bytes remain unchanged.

## Acceptance

1. Two held notes on separate member channels follow their own Keytracking curves. A point edit changes the target notes without a pitch bend.
2. All four Randomise lanes vary across repeated strikes. Two routes from one lane agree before transfer. Reset reproduces the sequence.
3. Both Multi-mod lanes reach their nodes at the expected samples. Trigger, release, tempo, polarity and level changes affect the intended lane.
4. Four successive Flip Flop strikes give low, high, low, high. A held first note stays low. A separate stream starts low.
5. A live inherited pair and the same current pair give equal sound. A zero amount gives the control sound. An unsupported replacement leaves the accepted sound intact.
6. Each design names an installed preset and a controlled comparison. A pass requires native compilation, active assets, rendered audio, live destination movement and byte preservation.

### Prove a live connection

For each pair, compare the active route with one control in Equator2 and both Solstice products. Use the same preset settings, assets and fixed MIDI. Macro pairs keep the route and change the macro from zero to its active value. Other pairs keep the source input and set the control route to zero weight. The control keeps an audible carrier. Cover positive and negative weights, a bent curve, both limits and opposing offsets in both orders. Play a chord with different Press and Slide values across frames 511 and 512. Compare release, retrigger, reset and a live edit across block splits.

Measure the destination and its audible result. Use attack and release times, sustain and source gains, pitch in cents, modulation depth and period. In Ice Cave Pad, follow Press through Math 1 Lag to Source 2 Level. In Granular Piano, follow Multi-mod 1 to Source 2 Level and Filter 1 Cutoff. Record a missing downstream route as a blocker for that preset. A controlled carrier can prove the input separately.

Run the [installed audit](../../CONTRIBUTING.md#local-preset-compatibility) again for the named examples. Link each file hash to its pair, mode, curve, amount, assets and render. Compare an upgraded pair with its current equivalent. Include an inherited fallback beside a live route, an invalid replacement and a reopened copy.

Record **strict** and **close** results separately for the same aligned repeats. Both require finite audio, identical native repeats, audible reference movement and the correct direction, timing and voice. Silence, readback and an unchanged control cannot prove movement.

**Strict** requires the [campaign's `audible-pass`](../design/differential-parity.md#decide-the-case-outcome) with every original metric in tolerance. **Close** measures the route response inside each engine. It subtracts the control value from the active value for output RMS, mid RMS, side RMS, peak and onset. It then compares the two responses.

The close limit for each level response is 4 dB plus the measured repeat spread from both engines and both cases. The onset limit is 2,048 frames plus the same measured repeat spread. Amplitude routes must change in the same direction. Pitch routes require audible response movement, but they do not use RMS direction because a pitch change can raise or lower the carrier level. This rule keeps carrier and load differences out of the route result.

Report the revision, case and control hashes, MIDI offsets, tempo, sample rate, block size, repeats, measured limits and first failure. Keep scalar results in Git and audio local. A close result leaves a strict miss visible.

## Delivery

Each issue has its own implementation design:

| Issue | Design | Installed case |
| --- | --- | --- |
| [#290](https://github.com/sabbour/solstice/issues/290) | [Keytracking and shared route evaluation](../design/phase-290-keytracking.md) | Gritty Sub Bass |
| [#291](https://github.com/sabbour/solstice/issues/291) | [Note On Randomise](../design/phase-291-note-on-randomise.md) | Trombone Ensemble Brass and Triple Suns |
| [#292](https://github.com/sabbour/solstice/issues/292) | [Multi-mod](../design/phase-292-multi-mod.md) | Hold the Note |
| [#293](https://github.com/sabbour/solstice/issues/293) | [Note On Flip Flop](../design/phase-293-note-on-flip-flop.md) | Bamboo Garden Granularium |
| [#274](https://github.com/sabbour/solstice/issues/274) | [Differential parity](../design/differential-parity.md#slice-e-modulation-and-mpe) | Eleven route pairs in the close campaign |

## Related documents

[Synth engine](SYNTH_ENGINE.md#route-and-modulate-sound) defines the signal order. [Preset format](PRESET_FORMAT.md#modulation-and-curves) defines the stored connections. [MPE piano](MPE_PIANO.md) defines the gestures.
