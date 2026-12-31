# Phase 7 design: differential parity

Issue: [#237](https://github.com/sabbour/solstice/issues/237).
Spec: [Solstice synth engine](../specs/SYNTH_ENGINE.md).
Format: [Preset format](../specs/PRESET_FORMAT.md).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

Solstice will have a repeatable comparison with Equator2 for the complete preset campaign. The comparison will show which values, structures, and playing gestures match within measured tolerance. A failing case will name the setting, the sound path, and the metric so a developer can isolate the difference.

## Starting point

`tests/host/DifferentialProof.cpp` on `synth/issue-237-differential` at `3f944b7` runs one generated preset by fixed MIDI. It compares the installed Equator2 VST3 with a fresh Solstice `PresetProcessor` through `PresetProcessorAdapter`. `DifferentialMetrics.h` measures both render pairs, and `DifferentialMetricTests.cpp` tests the comparison without the reference plug-in. The local runner builds as `solstice_tests_host_differential`. The separate Studio Player host proof still checks that compatibility path.

One mismatch in `test-data/equator2-2.0.11/evidence/equator2-differential-pink-release-strike.json` shows why the campaign needs a ledger. The Dry Pink Noise and Strike case gives output RMS of `0.040380893922913` for Equator2 and `0.041134949557517` for Solstice. Both repeat noises are zero for that metric. The difference is `0.000754055634604` against a tolerance of `0.000030517578125`. Solstice repeats exactly, but this metric fails.

## Render both engines the same way

A case `c` freezes the preset SHA-256, reference VST3 SHA-256, and SHA-256 of each resolved asset. It also freezes the ordered MIDI event bytes and absolute frames, sample rate, block size, channel count, render length, and measurement windows. The same case manifest applies to every render of both engines. The VST3 hash pins the reference for the case. The Solstice build ID pins the native processor for all of its runs. The campaign profile uses stereo at 48,000 Hz and 512 frames per processing block.

The first harness at `3f944b7` did not treat the two engines the same. Equator2 got one silent block before the MIDI, and Solstice got none. Solstice used the standard channel layout, and the plug-in used an MPE lower zone with 15 member channels. Equator2 had no play head. These differences moved the onset and the level of one engine and not the other. Thus the case results from that harness do not show parity or a parity failure.

The harness gives each render a fresh engine instance and the same timeline. Both engines process 4,096 frames of pre-roll before the case MIDI starts at its manifest frames. At frame 512, both engines get the same MPE setup. It selects a lower zone with 15 members and pitch bend ranges of 48 semitones for members and 2 semitones for the master. Equator2 gets a stopped play head at 120 BPM in 4/4 time. Solstice has no tempo input for sync cases.

The harness records the latency of each Equator2 render after processing. Solstice uses zero latency. The analysis starts after the pre-roll plus that render's latency. Both engines process 4,096 extra frames so that the analysis always covers exactly 98,304 frames. A reported latency outside the extra frames blocks the case.

Both engines use the same repeat count. A case with Wavetable or Sampler sources renders twice on each engine. A case with Noise or Granular sources renders three times on each engine because the comparison needs independent renders. The harness compares every Solstice sample bit for bit across repeats, including for Noise and Granular. This determinism check is separate from the comparison with Equator2.

For a Wavetable case that uses the built-in Sine table, both engines load the preset, process 512 frames without MIDI and load the preset again. This sequence removes the first-note gain ramp before the common pre-roll. The Sine modulation controls use a fresh table in both engines and keep the ramp.

The harness keeps the Equator2 library loaded during the batch. On Windows Arm64, repeated library reloads stalled in the Windows loader. Each render still creates and loads a fresh Equator2 instance.

The harness runs the message loop while Equator2 loads, applies state, and returns readback. While a worker thread renders reference audio, the harness blocks the message thread until the render ends or its deadline passes. Equator2 can leave a message-thread callback pending after state load. When the harness ran that callback during a render, Equator2 cut the playing voices at the next 512-frame block boundary with a 48-sample fade. The first note then stopped early or was silent, and the cut position changed the rest of the render. In a controlled A/B on `pink-noise-dry-strike`, the render with the message loop cut 5 of 6 Equator2 first notes, and the render without it cut 0 of 3. The anchors needed 22 sample-readiness retries with the message loop and none without it. One more run without the message loop stopped before its render because Equator2 did not show the preset in the 1-second readback. That state-load failure also occurred before the message loop ran during renders, so it is a separate blocker. Each render keeps its process-safe deadline and exit code 70.

### Record Factory presets after the readiness note

The separate Factory comparison plays a readiness note to check that Equator2 has loaded the sound. A long release or an effect can continue through the two seconds of silence that follow. That sound would enter the reference even though the test did not request it.

`tools/differential/factory_reference.py` sends `settle: true` to the local Equator2 reference probe. After the last readiness note, the probe resets the engine and reapplies the preset before the silent lead-in. The recorder keeps the entire output. It reports the peak before the first note and the peak of each note group. It never trims or mutes the first 4,800 frames.

Build `solstice_factory_reference` in the x64 release tree. Use the original Factory manifest and the original `capture.json`. Run one reference host at a time. Both commands require a new output folder. The first follows the process order in the fixed capture. The second starts a new host for each preset and waits for two full-level plays of Burnt Oscillators Lead.

```powershell
$probe = ".\build\x64-release\tests\host\solstice_factory_reference.exe"
python tools\differential\factory_reference.py $probe $manifest $capture $fixedFolder
python tools\differential\factory_reference.py $probe $manifest $capture $warmFolder --sentinel $burntOscillatorsLead
```

Check Airy FM Pad and We Had The Same Dream in both folders. The first 4,800 frames must be silent. The note at 0.1 seconds, the chord at 1 second and the note at 2 seconds must sound. Compare all 45 recordings with the same native audio. Keep the original limits: 1.5 dB absolute level error, 3 dB spectrum error and 4 dB envelope error. Keep the audio and local paths outside Git.

### Discriminate sample-bank load from state load

For Granular source cases, the first note must use a fresh random sequence. Even a silent note can advance the sequence before the sample bank is ready. The harness completes 18 bank reloads with empty MIDI timelines within the 30-second readiness period. It logs these cycles as `bank-prime`. A fixed 25-second wait gave 14 to 17 reloads on the failed matrix takes. All 32,768 frames of a failed Position 1 prefix were zero. After 18 reloads, the three Position 1 takes had identical reference audio. A completed reload count does not prove the bank is ready. Scan Rate 0 still lost a note after 18 reloads.

The harness sends the original MIDI prefix once and keeps it when the sustained window contains audio. If that window is silent, the harness saves the untrimmed 32,768 frames under `failed-prefixes` and blocks the case. These files are diagnostic. They do not enter the score.

The runner gives each blocked case up to three fresh workers. If one case stays blocked, the runner still attempts the others and records the completed results in the campaign and index. It reports all remaining blocks and fails the run. The audio windows, repeat count, and limits stay the same.

The OBXa sampler fixture keeps one Equator2 instance and replaces its complete preset state four times. It renders the Analog Monster fixture before and after the target fixture. It renders OBXa at note 62 and at its mapped root note 60. Each step checks the requested parameters and routes after the same state prime used by the source matrix. A silent sustained window starts the campaign readiness loop. The loop pumps messages for 250 ms, renders 32,768 frames, and resets, primes, and reapplies state and performance before the next attempt. For a Sampler or Granular source, the retry applies the default Wavetable preset before the target state. When the loop reapplied only the same state, the cold Analog Monster bank stayed silent for 30 seconds. With the default preset between attempts, both Analog Monster repeats sounded on the fourth attempt. Each probe stops after it becomes audible or reaches 30 seconds.

The final Analog Monster render must stay audible. A failed readback classifies the run as a state-load failure. Matching readbacks, audible healthy anchors, and silent OBXa renders classify it as a sample-bank failure. Audible OBXa and a silent first Analog Monster probe classify the run as `audible-after-cold-start`. The fixed output records the preset hashes, note numbers, attempts, elapsed seconds, complete peak, sustained peak, and readback result for every step. The experiment changes no metric and changes no preset bytes.

Run this discriminator after the runner is available:

```powershell
$env:SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT = Join-Path $env:USERPROFILE 'SolsticeLocal\Parity\obxa-discriminator'
.\build\x64-release\tests\host\solstice_tests_host_differential.exe `
    '--test-case=reference OBXa sample-bank load and state discriminator'
```

If it reports `sample-bank`, keep the source matrix blocked and trace the OBXa asset request before changing synth code. If it reports `state-load`, trace the complete preset state replacement first. If the healthy anchors fail, trace the shared host state and render path before either source path.

### Render Sampler references in real time

Equator2 streams Sampler audio from disk. An offline render goes many times faster than the audio plays, and the stream can then fall behind the note. In the source matrix, the Nylon Guitar release stopped at exact zero at render frame 40,448, 11,776 frames after note-off, in some repeats. Other repeats kept the full release, which matches Solstice. Slots 2, 4, 5 and 6 failed because both of their repeats stopped early, and slots 1 and 3 passed because one repeat kept the tail. A wait of 3 seconds before the rest of the render did not help: it ran the message loop, and Equator2 cut the voice in the next block. When the harness waits so that each block starts no earlier than its audio time, slot 2 gives a metric pass in two repeats. Thus the harness renders the reference for each Sampler case in real time after the sample-readiness prefix. A Sampler render then takes about 2 seconds. Other sources keep the offline speed.

The campaign runs a fixed anchor case before the first case, after every 10 cases, and after the last case. The anchor is a default Wavetable preset with the same MIDI. Equator2 loads assets, compiles code, and fills caches during a campaign, so its output can change with load history. The spread of each metric over all anchor renders measures that change for each engine.

A missing asset, rejected state, changed hash, wrong render length, or different repeat count gives a blocked case, not a metric result. This prevents a stale preset or substituted asset from counting as a match.

### Measure the sound

The harness measures in full-scale sample units after the pre-roll and the latency. For a stereo frame `i`, `M_i = (L_i + R_i) / 2` and `D_i = (L_i - R_i) / 2`. The analysis uses whole non-overlapping windows of 4,096 frames with a periodic Hann window. At 48,000 Hz, one window is 85 ms and one FFT bin is 11.7 Hz, so that the lowest band can resolve a bass note. The spectrum uses 11 octave bands with bin edges `1, 2, 4, ..., 1024, 2049` (upper edge excluded). DC is excluded. Parseval scaling makes the band sum equal to the mean square of the window.

Levels use `L(a) = 20 log10(a)`. A relative level is the difference of two levels. The harness uses `1/32768` (one step of 16-bit audio) only to classify silence by peak. It does not use that value to round or compare audible levels.

For a ratio, a component has a minimum of −80 dB relative to the larger component. For a level, the minimum is −80 dB relative to the render peak. These relative limits keep zero-power components finite without an absolute amplitude threshold.

| Metric | Feature |
| --- | --- |
| Output, mid, and side RMS | `L` of the RMS of `(M, D)`, `M`, and `D` over all windows |
| Peak | `L` of the maximum of `abs(L_i)` and `abs(R_i)` |
| Band shape | For each octave band, the band RMS relative to the RMS of all bands |
| Envelope | For each window, the window RMS relative to the loudest window |
| Gesture response | The RMS of the loud range relative to the RMS of the soft range |
| Onset | The first 64-frame hop with RMS at least 10% of the loudest hop RMS, in frames |
| Window statistics | For each window in the soft and loud ranges: the window level, the side level relative to the mid level, and each band relative to the window total |

A deterministic case compares one value per render for each metric. A noise case compares onset and window values. Window values use a statistical claim only when each repeat has a distinct render fingerprint. If the fingerprints repeat, the report labels the values as a deterministic window distribution. It uses the observed window range, not a standard error, and makes no independent-sample claim.

### Decide the case outcome

Let `a_r` be the value of a metric in render `r` of Equator2, and `b_r` the value in render `r` of Solstice. For a deterministic metric, the harness compares the means of the renders. The repeat noise of an engine is the spread of its repeats. The load history `h` of an engine is the spread of the metric over all anchor renders of that engine in the batch.

```text
μ_E = mean(a_r)                      μ_S = mean(b_r)
n_E = max(a_r) - min(a_r)            n_S = max(b_r) - min(b_r)
h_E = spread over Equator2 anchors   h_S = spread over Solstice anchors
T   = n_E + n_S + h_E + h_S + q
pass ⇔ |μ_E - μ_S| <= T
```

For an independent stochastic metric, the harness takes one window mean from each distinct render. A duplicate fingerprint blocks this statistical path. The noise term is three standard errors of the difference of the render means:

```text
se = sqrt(var(render aggregates) / count)
T  = 3 * sqrt(se_E^2 + se_S^2) + h_E + h_S + q
```

The minimum tolerance `q` is 0.05 dB for levels and gesture response, 0.25 dB for shapes and stereo ratios, and 64 frames for onset. The shape limit allows more variation in windowed measurements than in level. The level limit resolves a 0.2 dB gain change in the steady-tone regression. The onset limit is one measurement hop. A failure does not close because of a change to a tolerance after a result.

For deterministic noise, the harness takes the windows from one distinct fingerprint. The report calls these values a deterministic window distribution. The repeat term is the observed range of these values. The tolerance does not claim independent samples. One render can supply one deterministic window distribution, but it cannot supply several samples for a 3-sigma claim.

A case gets one of five outcomes. The harness checks the conditions in this order:

| Outcome | Condition |
| --- | --- |
| `blocked` | The case did not render, the repeat counts differ, repeats disagree about silence, or an anchor has no valid audible repeats. |
| `mismatch` | Solstice repeats are not sample-equal, only one engine is silent, or one metric is outside its tolerance. The report names the first failed metric. |
| `silence-pass` | All renders of both engines have a peak of at most `1/32768`. |
| `metric-pass` | All metrics are in tolerance. |
| `audible-pass` | All metrics are in tolerance, and the Equator2 control is consistently silent or differs by more than the tolerance of one metric. |

A `silence-pass` shows that both engines are silent. It does not show that a setting works. Thus a ledger row cannot get a field pass from silence-only cases. A field pass needs an `audible-pass`, which shows that the edit changes the reference sound and that Solstice follows the change. The control comparison uses only Equator2 renders, so it adds the Equator2 load history one time.

The source matrix keeps ten intentional silence checks separate from field evidence. These are Wavetable Enabled 0, Level 0 and Mute 1, Sampler Start Offset 1, and the six Wavetable no-send slots. Each case records `expectedSilence`; all reference and native repeat peaks must stay at or below `1/32768`. An unexpected silent reference fails, and a silent case or control never earns an `audible-pass`. The first audible value becomes the field control when an earlier value is intentionally silent. A field with only one audible value has no audible field proof. Other campaigns keep their own silence rules.

The frozen Pulse Width cases use the installed Digital table. It sounds the same at all three widths. The separate `active pulse width moves both engines in the same direction` host test selects the built-in `pulse` waveform and compares 25% and 50% widths. It uses the source sweep MIDI and two repeats per engine. The default Wavetable anchor runs before and after the pair. Each width must also pass the strict comparison without anchor spread because that spread can hide a pulse phase error.

The test checks direction with and without the measured load history. In each comparison, the first metric that changes in Equator2 must also change in Solstice in the same direction. This test adds no row to the frozen matrix.

The `active granular` host tests use the same checks with three takes per engine and the Granular – Textures sample set. Grain Shape compares 0.5 with 1. The change from a triangle to a narrow peak exceeds the measured window variation where the comparison with 0 does not. Grain Direction compares reverse with forward at Start Position Random Depth 0. This keeps the sample location stable as the read direction changes.

Update Grain Pitch compares off with on at Rate 0 (one launch per second). The Glide route bends both notes up one octave 3,072 frames after note-on, before the measurement windows. A grain that keeps its launch pitch then differs from one that follows the bend. Each pair changes only the field under test. These supplemental tests leave the frozen presets, source sweep, control links and matrix verdict unchanged.

### Turn a mismatch into two regressions

Each failed metric gets one focused DSP unit test and one controlled host case. The unit test uses generated inputs and isolates the failing stage. The host case holds the preset and MIDI context fixed and changes one field, structure, or gesture. Each regression must show the failure before the fix. The original case stays in the matrix so a local change cannot hide an integration regression. Neither a fitted tolerance nor a change to the probe after the result closes a failure.

## Build the campaign from the schema

The ledger has exactly one row for each of the 458 IDs in [`fields`](../../preset-schema/2.0.11.document.json). The [control matrix](../specs/CONTROL_MATRIX.md) is the generated view for readers. A row names its field ID, owner, context, baseline, required values, case IDs, expected readback or compile result, and evidence status. A validator rejects missing, duplicate, or extra IDs. UI controls enter this ledger by their schema IDs.

Each row has a baseline case. In an active context, a numeric range uses its minimum, one legal interior value, and its maximum. The interior value is the midpoint, snapped to the declared step if one exists. The lower value wins a tie. A range with no legal interior uses both endpoints. An enum or toggle uses every declared value.

A baseline that equals a tested value can share that case. If the schema gives no range or choices, the owner records the observed baseline and obtains controlled evidence before adding test values. The row stays open until the evidence establishes the role of the field. A sound control also needs a legal domain.

The context makes the field active before the single edit. A field proof requires one actual value mutation in that active context and an audible reference control. The reference mutation must move the nominated feature by more than the two reference repeat bounds plus the feature floor. The two-engine comparison then applies to each value. This prevents two engines that ignore a setting from passing its sound proof. Case coverage without this mutation and control leaves the field unproven. For a state-only field, the row links the case that proves its readback or preservation behavior.

### Exercise structures and interactions

The campaign has four source families and 17 effect slot states: 16 loaded effect families and Empty. The counts come from the schema and [field values](../specs/FIELD_VALUES.md#effects), not the survey of loaded slots. The following case groups add structure and interactions without adding rows to the 458-field ledger.

| Case group | Required coverage |
| --- | --- |
| Sources | Wavetable, Sampler, Noise, and Granular in each of the six slots. Cover each directed type transition, asset selection, default and changed type settings, slot independence, and inactive paths. |
| Routing and filters | Each source send, filter send, output bus, filter type, filter topology, and effect-lane topology. Cover off and bypass, ring modulation, feedback, and direct and filtered paths in the same case. |
| Effects | Cover Empty, Bitcrusher, Simple Dist, EQ, Chorus, Simple Delay, Model Delay, Grain Delay, and Room Reverb. Also cover Big Reverb, Filter, Compressor, Model Dist, Flanger, Phaser, Noise Gate, and Utility Gain. Cover every slot, both lanes, add, replace, remove, move, swap, power, settings, and effect destinations. Type-specific settings outside the base schema get structural case IDs. |
| Modulation and MIDI/MPE | Route add, edit, remove, ordering, and inactive destinations. Cover amp envelope, envelopes, LFOs, Multi-mod, Math, Random, macros, Keytracking, and Strike, Glide, Slide, Press, and Lift. Run all four curve slots per gesture and both Slide modes. Exercise note velocity, note-off velocity, pitch bend, CC 74, channel pressure, reset, and two simultaneous member channels. |
| Interactions | Cover sync with tempo, keytracking with sample region selection, and mute with solo. Pair filter order with nonlinear effects and feedback with slot order. Send simultaneous routes to one destination. Include a six-source preset with both filters, both effect lanes, Dry, and concurrent MPE voices. |

Each family starts with an isolated case to make a difference easy to locate. The interaction matrix then covers pairs selected from the actual signal path and preset dependencies. Each interaction case links the affected rows or structural cases. The manifest lists the exact pairs, value tuples, and MIDI sequences before the final sweep.

The 42-case campaign uses Pink Noise for the implemented effect parity rows. A separate native test feeds each implemented effect a deterministic musical note and release tail. Full effect proof requires both stimuli before a field claim. The deterministic stimulus does not replace the fixed-MIDI Equator2 comparison.

## Record facts and keep evidence portable

A family observer uses a binary analysis tool on the local reference binary for format facts, such as parameter IDs, enum values, and state layout. The observer records the binary hash and the fact in an observation record. Controlled Equator2 exports and black-box readback establish the public state. Fixed-MIDI renders establish sound. The DSP implementer receives the written behavior and controlled evidence, as defined by the [clean-room boundary](../specs/PRESET_EDITING.md#clean-room-boundary). The implementer writes original C++.

The report stores case IDs, hashes, event bytes and frames, case dimensions, readback results, and scalar measurements. Every case and anchor names its actual reference plug-in and version. The top-level provenance stores the full source revision, manifest hash, built runner hash, and dirty state. Performance evidence stores the native requested master value of 1.0 and the reference parameter readback. A reference plug-in without a master parameter records that value as unavailable. The report records the render protocol, the latency of each render, the anchor positions, and the load history of each engine. Each metric records both means, both repeat bounds or standard errors, both load histories, the minimum tolerance, the difference, and the result. An `audible-pass` records the control case, the metric, both values, the difference, and the tolerance. The case and control must use the same reference identity. Samples stay in memory for analysis and equality checks. Git gets scalar evidence and test inputs authored for Solstice, with no vendor binaries, factory presets, assets, audio captures, or decompiled code.

Every real-host campaign run exports the measured range of each render as an aligned 32-bit float WAV pair. The export applies the same trim to both engines after latency compensation, so the listener hears the frames that the metrics measure. The harness writes the pair when both reference renders are complete, before the readback checks. Thus a case that a later check blocks still has audio. A case or anchor that stops before both engines render aligned audio has no WAV pair, and its index entry keeps the exact blocker.
The campaign keeps the SHA-256 of each full render separate from the SHA-256 of each written trimmed WAV data payload. The index stores the exact run sequence from 1 through N and the pair count for each row. The report tool checks both facts and stops when a file payload hash differs from the index.

Each run writes one folder under `%USERPROFILE%\Documents\SolsticeParityWavs`. The runner names the folder `<UTC time>Z-<Git revision>`, and the suffix `-dirty` marks a worktree with uncommitted changes. `tools/differential/parity_run.py` builds the runner before it starts. A direct run of the harness is not a release proof. `SOLSTICE_DIFFERENTIAL_EXPORT_ROOT` and `SOLSTICE_DIFFERENTIAL_RUN_ID` replace the root and the folder name. If the folder exists, the harness stops before the first render, so a later run cannot overwrite earlier listening evidence. The local report path is `<run folder>\report.html`. The public report path is `<run folder>\public\index.html`. Both paths use the same run folder. The folder holds `campaign.json`, `index.json`, and one subfolder for each case or anchor. The index gives the case ID, kind, outcome, first failure, metrics, expected pair count, completed pair count, and the relative paths of each WAV pair.

The source matrix writes one bounded diagnostic checkpoint after each completed case and anchor render. Each checkpoint is atomic. It keeps the raw evidence, completed WAV paths, repeat features, tolerance, stochastic flags, source fingerprint, anchor position, exact route identity, run ID, runner hash, and reference identity. The checkpoint has no canonical status. A C++ replay loader rejects a missing, malformed, wrong-fingerprint, wrong-shard, wrong-runner, wrong-reference, wrong-anchor, or foreign input. It rejects existing canonical output and verifies every stored WAV payload hash. After a source-only watchdog timeout, Python starts a fresh worker for the same run. It starts another worker after each new timeout until three workers in a row complete no new case. The 120-second stage limit does not change. `--resume <run ID>` starts the same kind of worker for a run folder that stopped for another reason. Another process can lock the stage marker for a short time. The watchdog then keeps the last stage and its deadline. It stops only when the marker stays locked for the full stage limit. The worker returns each exact completed result without rendering it, finishes the missing positions, and runs the original full judge once with all 150 cases and all 16 anchors. Python does not synthesize evidence or judgement, and it does not perform a general or final repair. The final gates still require complete canonical output and the frozen validation.

`tools/differential/parity_report.py` joins the index with `campaign.json` and writes `report.html` in the run folder. The report has one row for each case and anchor, with the outcome, the first failed metric or the blocker, and the A and B audio links of each render. The detail pane gives synchronized Equator2 and Solstice players, waveform plots, spectrum-band plots, metric bars, and the scalar result. The plot data of each case is in an `analysis.js` file in its case folder. The report loads that file when the user selects the case, so a report with hundreds of cases opens quickly. A browser cannot use `fetch` on a file URL, so the plot data is a script. The report uses relative paths and no network service.

The players do not play the float WAV files. A 32-bit float WAV file is large, and the page must load the audio of each case quickly. Thus by default the report tool uses ffmpeg to encode a 320 kbps MP3 copy of each WAV file into the same case folder. The tool runs ffmpeg as an external program, so the repository gets no audio library dependency. If ffmpeg is not on `PATH` and `--ffmpeg PATH` does not give it, the tool stops with an error that names both options. `--no-web-audio` writes only the local report, and its players use the WAV files. The plots still use the float WAV files, so each measured value comes from the lossless audio.

The tool also writes the public-safe bundle `public/` in the run folder. A wavetable, sampler, or granular source plays ROLI factory audio, so its renders can contain proprietary audio. Thus a row goes into the bundle only when its `campaign.json` entry has an empty asset list and its source is White Noise, Pink Noise, or Crackle Noise. The bundle also leaves out a row with a different source, such as a source type that a later campaign adds, until the tool adds that source to its list of safe sources. The anchors have no asset list in `campaign.json`, so the tool cannot show that they use no asset file, and the bundle leaves them out too.

The report validates campaign provenance before it writes public files. It also validates the reference and runner identities of every row that the bundle includes. A missing or invalid identity stops public output. The tool removes an old public folder first, so stale files cannot remain after validation fails. A proof validation error in `parity_run.py` writes no MP3 copies or public folder. The local report uses the WAV files in both cases, and the run keeps every aligned WAV pair.

The bundle holds `index.html` and the `analysis.js` file and MP3 files of each included row. It has no WAV files, no JSON files, and no links to source files or to other files outside the folder. Its page gives the number of rows that it leaves out and the reason for each. The tool deletes and writes the folder again on each valid report, so a row that an earlier report included cannot stay in it. The local `report.html` keeps every row, plays the MP3 copies next to the WAV files, and keeps the WAV links and source links as local evidence. Its detail pane tells whether the bundle has the row. The WAV files, the MP3 files, and the bundle stay in the run folder outside Git and are not published.

The baseline and report fleet owns the export, the index format, and the report. Effect fleets do not add their own export code. They run `python tools\differential\parity_run.py --filter <family>`. `--filter chorus` selects the 13 frozen effect cases and requires 39 case pairs plus the anchor pairs. `--filter "Room Reverb"` selects 13 frozen Room cases and requires 39 case pairs plus the anchor pairs. Twelve Room cases prove the isolated transfer. The Room `Dry / Wet` zero case is a separate self-control. The full command validates the exact 42 case IDs, six anchor positions, status counts, runner hash, source revision, manifest hash, and 136 completed WAV pairs. Thus all fleets get the same folder layout and the same report.

## Build order

Each slice uses a separate branch and worktree for its PR. The harness and ledger owner defines the case format and field IDs first. Then the source, routing and filter, effect, and modulation agents gather observations and prepare isolated fixtures in parallel. Each agent owns the cases and ledger results for that slice. The coordinator assigns shared processor and compiler changes to one slice at a time to prevent conflicting edits.

```text
A Harness and ledger -> B Sources -> C Routing and filters -> D Effects
                                           |
                                           +----> E Modulation and MPE
D Effects -> E Effect destinations and voice coverage
D and E   -> F Full matrix
```

Submit A first, then B, then C. D and E can start from C together. Land D before E integrates effect destination and effect voice coverage. F starts from the merged family slices. Each PR includes the portable tests and the controlled host cases for its change. The local host runner uses the supported installed Equator2 VST3. CI runs the portable tests with generated audio and no ROLI software.

### Slice A: harness and ledger

Branch `test/issue-237-parity-ledger`. Adopt the differential runner and move its hard-coded inputs into a case manifest. Generate the row inventory from the schema and record the reference hashes, results, and missing prerequisites.

The portable tests exercise missing and duplicate field IDs. They also exercise one failing shape component and native sample drift that still passes the feature metrics.

### Slice B: sources

Branch `synth/issue-237-source-parity`. Prove the four source families in isolation before shared paths can change their output.

The DSP and controlled host tests cover type transitions, fixed-note renders in all six slots, asset resolution, and the per-type field sweeps.

### Slice C: routing and filters

Branch `synth/issue-237-routing-parity`. Prove the source, filter, and output paths on measured sources. Use transparent or empty effects to isolate that graph.

The DSP and controlled host tests cover all sends, filter modes, gain, bypass, feedback, and the filter and routing field sweeps.

### Slice D: effects

Branch `synth/issue-237-effects-parity`. Prove each effect on fixed inputs, then cover rack transitions and both lanes.

The DSP and controlled host tests cover each type and setting, slot order, power, moves, bypass, and feedback.

### Slice E: modulation and MPE

Branch `synth/issue-237-modulation-parity`. Prove the modulation transfer and timing on measured destinations. Add effect destination cases after D lands.

The DSP and controlled host tests cover source and destination pairs, route amounts and curves, all five gestures, voice isolation, and the modulation field sweeps.

### Slice F: full matrix acceptance

Branch `test/issue-237-full-parity`. Run the full manifest from one integrated revision against the pinned reference and assets. Publish the scalar report and ledger results. Acceptance requires 458 distinct resolved rows, passing required structural and interaction cases, and exact Solstice repeats. A missing case, incomplete run, or failed metric leaves the campaign open.

## Not in this phase

The editor layout, UI implementation, and visual parity stay in their existing issues. This phase compares the sound and preset state behind the schema controls.

## Draft follow-up issues

### Measure source parity across six slots

Prove Wavetable, Sampler, Noise, and Granular against Equator2 in each source slot. Cover all directed type transitions, asset selection, and each source field in an active context. Add DSP tests and fixed-MIDI host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on the harness and ledger slice.

### Measure routing and filter parity

Prove source sends, shared filters, output gains, Dry bypass, and lane routing against Equator2. Cover every filter type and topology, including feedback paths. Use empty effect slots to isolate routing. Add DSP tests and controlled host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on source parity.

### Measure parity for all effect types and slots

Prove all 16 loaded effect types, Empty, effect settings, and both lanes against Equator2. Cover slot order, add, replace, remove, move, swap, power, bypass, and feedback. Add DSP tests and controlled host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on routing and filter parity.

### Measure modulation and MPE parity

Prove modulation sources, destinations, amounts, and curves against Equator2. Cover Strike, Glide, Slide, Press, Lift, and simultaneous voices on separate channels. Add DSP tests and controlled host cases for differences. Record scalar results in the parity ledger. Part of #237. Depends on routing and filter parity. Effect destination cases also depend on effect parity.
