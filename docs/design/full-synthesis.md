# Phase 7 design: complete synthesis and feedback

Issue: [#237](https://github.com/sabbour/solstice/issues/237). Spec: [`SYNTH_ENGINE.md`](../specs/SYNTH_ENGINE.md). Format: [`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md). Architecture: [`ARCHITECTURE.md`](../ARCHITECTURE.md#vst3-host).

## What this phase delivers

Solstice will edit and play Wavetable, Sampler, Noise, and Granular sources across all six source slots. It will edit the five MPE Expression curves, show the modulation span on a destination knob, dim disabled panels, and animate the selected source waveform. Solstice will keep ROLI Studio Player VST3 as a compatibility engine and add an original, independent engine for the complete preset sound path.

The sound path will be original C++ in Solstice. Controlled Equator2 exports, installed local assets, VST3 state, and fixed-MIDI renders will define the behavior. No proprietary binary, sample, wavetable, preset, or implementation code enters the repository.

## Starting point

`PresetWiring` changes scalar and structural values. `preset/Structural.cpp` changes a source only between Wavetable and Noise. `PresetDocument` parses modulation connections, Keytracking points, wavetable slots, parameters, and top-level block spans, but it does not expose Expression curve nodes. `SourceCard` uses a fixture preview for the source waveform. `LiveAudio` owns a JUCE audio player, but it reaches the VST3 processor through `HostSession`.

The real-host proof already gives repeat-load noise, state readback, and fixed-MIDI render comparison. It proves 452 scalar fields, with remaining cases that lack a useful render context. The preset format already records source route indexes 0 to 26, sampler and granular field names, VST3 structure readback, and Slide coordinate conversion.

The newest local run reached the VST3 ready state. An earlier run recorded `Equator2 plugin state has an unknown layout.` The exact non-default edit that stops sound needs a dedicated reproduction. The design starts with that fault because every later edit depends on reliable audition.

## Isolate the silent-host path

One change path must own the rule for a failed audition. `PresetSession` commits exact bytes first. `HostService` then reloads the VST3 state. A failure currently calls `showError`, which closes audio and leaves the user without a prior sound. That behavior turns one rejected state into a full host failure.

Keep the last accepted document, accepted plugin state, and audio processor active while the next full state reload runs. A candidate VST3 instance receives the new preset state. The active instance remains untouched until the candidate reaches the required UUID and field readback. Then the driver swaps the prepared engine on the message thread at a defined audio boundary. A failed candidate leaves the accepted sound active and shows an error on the edit.

This strategy is larger than a retry loop, but it prevents a valid edit and an unstable candidate state from destroying the active host. A direct preset-writer fix remains necessary when the regression shows wrong bytes, but it does not permit another in-place full-state update that can silence the accepted engine.

The regression test uses the same preset and action as the report. It records state readback after each edit, fixed-MIDI RMS, and output status. It covers a single edit, the 350 ms edit burst path, a held note, a source switch, and preset replacement.

The editor document revision and the active audition revision are separate. Save and Undo use the editor revision, because the user owns those bytes. A candidate rejection marks that audition revision as unavailable and keeps the previous active engine. A newer edit cancels the pending candidate and gets a new revision. The rejection never rolls the document back and never cancels the newer edit.

## Complete the preset model

`PresetDocument` will expose immutable Expression curves as plain `CurvePoint` data with byte spans. The parser will read the 20 native blocks `STRIKE0` to `LIFT3`. It will preserve the line, point order, optional `coef`, and unknown attributes. A field edit plan will move or replace only the owned coordinate token. Structural add and remove operations will own whole `NODE` lines.

`planSourceType` accepts every transition among Wavetable, Sampler, Noise, and Granular. It removes the old type records, adds the target defaults, and retains common source controls, routes, and asset references. A warning lists every setting that resets and every route that points at a setting that the target type lacks. The default tables come from the controlled Equator2 fixtures in `mpe-init-sources`.

The table will also describe asset shape:

| Type | Required runtime asset | Preset reference |
| --- | --- | --- |
| Wavetable | `SLOT<N>` ID from the installed wavetable catalog | `WAVETABlE` |
| Sampler | Sample or sample-map name from `Source N` state | Current preset records or an observed sample block |
| Noise | No external asset | `Source N Noise Type` |
| Granular | Sample or sample-map name from `Source N` state | Current preset records or an observed sample block |

The sample reference is the `uuid` and `name` in `SAMPLER/MODULE<N>/INSTRUMENT`. Selecting another local instrument writes that UUID and name through an owned edit plan. The parser accepts unique modules and keeps their document order, including out-of-order module numbers. It keeps exact bytes outside the two values. A source transition requires a selected module with a hyphenated UUID. If `SAMPLER` is absent, the instrument plan and the transition stop. Solstice does not invent sample references. Asset discovery scans local `roliinstrument` headers and indexes each UUID. Solstice never stores an absolute asset path in a preset.

Controlled fixtures prove all 12 transitions on Source 1. Equator2 2.5.1 saved a chain that visits each ordered pair of types once. The exports `t01`, `t02`, and `t03` are the first results of the chain for Sampler, Noise, and Granular. Each later step gives bytes that are identical to an earlier export, so the chain needs no more files. A Sampler switch adds `Sampler Start Offset` and `Sampler Normalisation Gain` at `0.0`. A Granular switch adds 14 settings at the defaults that Equator2 writes. No switch changes `WAVETABlE` or `SAMPLER`.

`PresetWiring` sends each of the four source type choices to `planSourceType` through the same commit, history, host reload, and warning path as Wavetable and Noise. The planner writes each transition, and the result matches the Equator2 export byte for byte. A Sampler or Granular source that the preset already stores is editable. The user can choose its instrument from the local catalog and change its type-specific values. The schema export lists these values for one source only, for example the Granular values on Source 3. The editor copies each field to all six sources, but it changes only a value that the preset stores and never adds a record. This rule keeps the edit inside proven bytes until Slice C proves the defaults for each slot.

The instrument list shows each local `.roliinstrument` file first. A stored instrument with no local file follows it as unavailable, so the user can see the reference but cannot load it into another source. When an install or a recovery job installs a Soundpack, Solstice scans the wavetable and instrument catalogs again, so the new content shows without a restart. The lower workspace edits the 20 Expression curves. Curve squares 1 to 4 show the blocks `<DIMENSION>0` to `<DIMENSION>3`. The graph shows the stored range of each curve as 0 to 1: Glide uses -1 to 1, and Strike, Press, and Lift use 0 to 1. A Slide curve with points uses the range of its first stored end point, because Equator2 converts Slide points to the Slide mode only when it loads the preset ([PRESET_FORMAT.md](../specs/PRESET_FORMAT.md)). A first end point at -1 gives -1 to 1, and a first end point at 0 gives 0 to 1. Only an empty Slide curve uses the range of the Slide mode, as the planner does when it adds the first point. A move writes a new token only for the axis that it changes, so the other stored token stays byte for byte. An empty curve shows its two linear end points. When the user adds a point to an empty curve, Solstice writes the two end points and the new point. After each point edit, the VST3 reload checks the node count and every stored point of the edited curve. For a Slide curve whose first end point does not agree with the Slide mode, the check expects the values that Equator2 converts on load. Thus a reload fails when the host keeps a different curve than the one that Solstice wrote.

## Add a safe audio-engine boundary

The new `synth` module owns original DSP. The `host` module continues to own `LiveAudio`, MIDI routing, the plugin session, and output-device control. `app` chooses the active engine and translates an immutable `PresetDocument` into engine-ready data.

The two engine types share a narrow contract:

```text
prepare(configuration)
compile(preset) -> RuntimePreset
swap(RuntimePreset)
processBlock(audio, midi)
feedback() -> fixed-size snapshots
```

The VST3 adapter implements this boundary by converting the preset to state and using `HostSession`. The Solstice processor implements it with preallocated voices and buffers. The contract exists because two real engines use it, not for future extension.

Compilation and asset I/O run on a non-audio thread. `RuntimePreset` owns its values and sends and borrows decoded assets from the caller. The processor copies the region map during construction. The caller keeps the decoded asset data alive and unchanged for the life of the processor. `processBlock` changes only engine state and preallocated buffers. It does not allocate or parse.

## Build the original engine by sound stage

The first stage is a deterministic voice with one Wavetable source, an amp envelope, and output level. This stage proves the processor contract, MIDI, polyphony, sample rate, and render harness. It does not claim to cover the preset. Missing assets block compilation only when their source is enabled and sends signal. Other unresolved assets remain visible as unavailable stored references.

The next stage adds the six source slots and common source controls. Wavetable loading uses the local catalog. Sampler and Granular use one local sample resolver and one asset map. Noise uses original White, Pink, and Crackle generators. Each source type has fixed-MIDI acceptance before routing reaches it.

The route stage adds source sends, two filter lanes, FX sends, Dry output, and feedback. The filter stage implements each schema type from a small, shared biquad or state-variable primitive where the measured response supports that model.

The modulation stage adds the amp envelope, four envelopes, five LFOs, Multi-mod, Math, Random, macros, and the five MPE dimensions. The compile step resolves each route into a destination index. A destination that does not exist for the active source type produces no runtime write, even though the file keeps the route. The audio callback evaluates only preallocated source outputs and destination writes.

Route-index evidence currently proves each non-effect destination through Source 1. Before route creation in Source 2 to Source 6, controlled Equator2 fixtures will confirm that the same source index has the same field in every slot. The compiler and editor reject an unproven slot-index pair.

The effect stage adds one effect family at a time in slot order. Each effect has a state structure sized at compile time. Unsupported effect types stop compilation. They do not produce silent output.

## Prove sound behavior

`FieldProof` remains the VST3 value audit. The local render diagnostic loads Equator2 directly as a VST3. It checks the preset UUID, scalar settings, modulation routes, and Strike curve in the state readback before it measures audio. The same preset bytes go to the Solstice runtime compiler.

The harness renders both engines with the same protocol. It uses a fresh instance for each render, 4,096 frames of pre-roll, and the same repeat count. Both engines receive lower-zone MPE setup in 512-frame blocks at 48,000 Hz. The analysis starts after each render's pre-roll and reported latency. For scalar feature `f`, the difference is `abs(mean(equator2(f)) - mean(solstice(f)))`. The tolerance adds repeat noise, anchor load history, and a minimum for that metric. A feature passes when its difference is less than or equal to its tolerance. Independent noise renders use one mean per render and a standard-error tolerance. Repeated fingerprints use deterministic window distributions and observed window ranges as descriptive values. The [differential parity design](differential-parity.md#decide-the-case-outcome) gives the formulas and the five case outcomes.

The [parity ledger](../../test-data/equator2-2.0.11/evidence/parity-ledger.csv) maps every schema field to host-proof and differential-proof status. The [symmetric ledger input](../../test-data/equator2-2.0.11/evidence/parity-ledger-symmetric-input.json) links the 42-case results by exact schema ID. The current input links 19 fields and proves zero fields. The 42 cases give 28 audible passes, 13 metric-only passes, and one silence pass. They give case coverage only. A field claim needs one actual mutation and an audible reference control. Full field proof requires an isolated family sweep with the symmetric harness. The ledger records the next action and owner for each remaining case.

The Pink Noise case uses one source on Dry. It needs no local assets. Two middle C notes with different velocities exercise the Strike route to the amp envelope level. The report records the preset and VST3 SHA-256 hashes, the MIDI bytes and frames, and the audio format. It stores metrics rather than audio. A fast Lift still ends a pitch-keytracked Noise source without a release tail. A compiled Wavetable with the same route and MIDI follows the normal Amp Envelope Release stage. A focused generated test protects that source-type split without changing the frozen fixture or the parity thresholds.

The signal metrics use both channels and are levels in dB. Output RMS uses all samples. Peak is the largest absolute sample. Mid and side RMS use `(L + R) / 2` and `(L − R) / 2`. Spectrum shape uses 11 octave bands in 4,096-frame Hann windows, each relative to the total. Envelope shape uses the RMS of each 4,096-frame window relative to the loudest window. Onset is the first 64-frame hop at or above 10% of the loudest hop RMS. The Strike response is the loud RMS relative to the soft RMS from the steady parts of the two notes.

The value `1/32768` defines silence. The minimum tolerance is 0.05 dB for levels, 0.25 dB for shapes and stereo ratios, and one 64-frame hop for onset. Solstice repeats must be bit for bit equal. A `metric-pass` means that the listed features agree within tolerance for this case. An `audible-pass` also shows that the case changes the Equator2 sound relative to its control case.

The campaign manifest in `tests/host/DifferentialCampaign.cpp` owns stable case IDs, control fields, source type, routes, MIDI, and performance values. The manifest has 42 cases. It covers six source cases, 15 filters, six routing cases, five effects, Amp Envelope, five macros, Strike, Glide, Preset Level, and live master level. Pink Noise remains the frozen `pink-noise-dry-strike` case. The effect proof also runs a deterministic musical note with a release tail outside the Pink Noise campaign.

Build target `solstice_tests_host_differential` with the x64 Release preset. Run the `run the cross-family differential campaign` test case from the repository root. The [campaign results](../../test-data/equator2-2.0.11/evidence/README.md#symmetric-campaign-results) give the command and measured outcomes. The batch renders each engine two times for Wavetable and Sampler cases and three times for Noise and Granular cases. An anchor case runs first, after every 10 cases, and last. One blocked, failed, or mismatched case does not stop the later cases.

Run `python tools\differential\parity_run.py` from the repository root. The command writes each run to a new folder under `Documents\SolsticeParityWavs`. The `--root` option selects another local root. The folder contains `campaign.json`, `index.json`, `report.html`, and aligned A/B WAV pairs for each rendered case. `--filter` selects case IDs or family names. The report stores schema version 2, case status counts, and one record for each completed case. Each record stores input hashes, MIDI bytes, the audio format, and engine version data. It also stores requested and read-back controls and routes. The native master default is 1.0. The reference master readback records a value or an explicit unavailable state. The report provenance stores the source revision, manifest hash, built runner hash, and dirty state. Each render has a full-render hash and latency. Each exported WAV has its own hash. A measured render also has a peak value. Every metric stores its value, tolerance, repeat noise, and match status. The first failed stage or metric names the reason for the case status. A missing input produces a `blocked` status with the same schema. Missing or invalid public evidence writes the local WAV report but no MP3 copies or public bundle.

The scalar report feeds the 458-field ledger by `fieldIds`. A branch adds a case by extending the manifest with an ID, family, field IDs, and frozen recipe. A mismatched case gives a nonzero process result. The harness applies the same tolerance rule to each metric across cases.

The [frozen effect manifest](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/equator2-effect-fixtures.jsonl) adds 556 preset recipes across the effect rack. CTest entry `host_effect_matrix` rebuilds the presets and compares their hashes with the manifest. It reports native compile acceptance apart from render results. The 42-case run keeps its own case set and does not replace the effect sweeps.

The Room Reverb transfer proof runs 13 frozen effect cases in one filtered campaign. Twelve cases vary the effect type or one stored setting at its minimum, midpoint, and maximum. The `Dry / Wet` zero case is a separate self-control. Each valid case uses a fresh Equator2 `Dry / Wet` zero render as the exact source input for the Solstice rack. The proof requires exact repeats, one source sample identity across the 12 valid cases, complete tail level and decay metrics, and an isolated residual below `1/32768`. The shared report keeps the source revision, runner and plug-in hashes, scalar metrics, and aligned A/B WAV pairs outside Git.

The Big Reverb slice uses 31 Big Reverb cases from that frozen manifest. Each setting uses its minimum, midpoint, and maximum value. The symmetric family runner renders each Equator2 preset and the same Solstice runtime preset. It sends a fresh Equator2 Dry / Wet zero render through the isolated native rack. The paired preset has the same UUID and source settings. The proof requires exact full-render equality across all paired dry inputs. This establishes one deterministic source realization. It does not model independent stochastic seeds.

The Dry / Wet zero preset is a self-control. It does not count as a parity case. The valid matrix has 30 Big Reverb cases. Each valid case needs exact reference, dry-input, isolated-rack, and Solstice repeats. It also needs audible output and complete paired and render-level transfer metrics. Each note-off tail contributes four consecutive 4,096-frame segments, with one level and one internal decay metric per segment. For case `c`, the rack residual is `R(c) = RMS(E2(c) - Rack(E2(dry), c))`. The residual must not exceed the measured repeat-noise sum plus the silence floor. The checked mix equation is `Y(m) = Y(0) + m × (Y(1) - Y(0))`. Each deterministic repeat contributes one value and serves as a repeatability check. The report keeps scalar metrics and residuals, not the controlled audio.

The [first v1 result](../../test-data/equator2-2.0.11/evidence/equator2-differential.json) uses Equator2 2.5.2. Its output RMS difference was `0.016194631807302` at the v1 tolerance of `0.000030517578125`.

MPE tests use the same pitch, strike, glide, slide, pressure, and lift event sequence across engines. The graph and the audio test share the same normalized point model. Slide coordinate conversion happens at compile time for the Solstice engine and on load for the VST3 reference.

## Add source and modulation feedback

The `SourceCardModel` will carry a current waveform snapshot and a playback phase. A 30 Hz message-thread timer takes the latest lock-free snapshot for the selected source. The timer changes no preset and does not rebuild the full editor model. The existing `CurveGraph` draws the trace. A powered-off source uses the disabled palette and no animation.

Destination knobs receive a compact `ModulationVisual` model with base value, minimum movement, maximum movement, and an optional current movement. The existing route projection computes the span from the route amount and transfer curve. The Solstice engine supplies the selected voice's actual destination value for the optional marker. The VST3 adapter leaves the marker unset. `Knob` draws the span as a token-colored arc and marker. It uses the same control state and focus path as the current dial.

UI creation and layout work goes to a Claude Opus 5.5 agent. The work updates the source, expression, and modulation pop-up specs, the matching `.impeccable/mocks` views, and one gallery capture for each changed state.

## Build order

```text
A silence regression -> B engine contract -> C source fixture proof -> D source edits
                                 |                              |
                                 v                              v
                           E engine DSP -> F modulation -> G effects -> H UI feedback
```

### Slice A: sound-loss reproduction

Branch `fix/non-default-sound-loss`. Add the smallest real-host reproduction, then fix the reload owner and accepted-sound behavior. The slice cannot claim that all non-default edits work until its sweep and held-note cases pass.

### Slice B: preset and engine specification

Branch `docs/full-synthesis`. Land this spec, the product behavior, and the measured acceptance contract. This slice adds no sound code.

### Slice C: Sampler and Granular format proof

Branch `preset/source-all-types`. Add controlled fixtures for every source transition, sample reference, type-specific default, and Expression curve. Add readback and render proof before edit support.

### Slice D: source and Expression editing

Branch `app/source-all-types`. Add parser data, edit plans, asset catalogs, `PresetWiring`, history, warning UI, and Expression graph actions. The slice keeps exact bytes and unknown structures.

The app and UI part of this slice shows all four source types in the source card and the type menu, dims a powered-off source panel, and keeps its stored values editable. It edits the stored Sampler and Granular values, lists local instruments, writes the instrument choice, and edits Expression points. It adds no sound code and no source animation.

Issue [#231](https://github.com/sabbour/solstice/issues/231) completes the Expression part. The real-host test adds, moves, and removes a `STRIKE0` point on a Strike route to the Filter 1 cutoff. It reads the points back from the VST3 state and compares a half-velocity render with the linear curve. A move on the stored Relative `SLIDE0` points with the Absolute flag proves that the readback expects the converted values. The Solstice engine test renders the same planned `STRIKE0` edit and shows that the Strike route output changes.

### Slice E: Solstice source engine

Branch `synth/source-engine`. Add the engine boundary, runtime compiler, deterministic render API, and the four source types across six slots. Add local assets only through runtime fixtures.

The standalone source processor borrows immutable decoded data from its caller. Configuration prepares the sample regions before the audio callback. Sampler and Granular both select the first valid region that matches the MIDI note and velocity.

The Wavetable source interpolates within cycles and between adjacent cycles. Symmetry maps the cycle phase through two lines with a knee at `(0.5 + 0.3s, 0.5 - 0.3s)` for Symmetry `s`. Pulse Width leaves stored cycles unchanged.

The editor shows up to ten Unison voices. The old Oscillator control used one to five voices. The upgrade scales its value by `4/9` to keep that count on the current control.

Playback starts up to five oscillators in phase. Stereo Spread pans them from left to right in the order that Equator2 adds them. The first stays at the root pitch. Each pair adds a higher pitch and its reciprocal below the root. The [synth specification](../specs/SYNTH_ENGINE.md) gives the measured frequency ratios.

The Sampler plays from a region-relative offset at a rate set by the root note, pitch, and decoded sample rate. It interpolates across the loop boundary while the voice plays. The Sampler keeps the Amp Envelope Release stage after note-off. This rule stays in effect when Lift meets or exceeds Strike and Strike drives Amp Envelope Level. The d7e306cc Analog Monster render proves the `48` and `64` velocity case with exact repeats. A generated sampler test gives a portable proof with Release `0.2`. The Granular source follows the same rule. In Equator2, Dreaming of Bali keeps a release tail at Lift `100`, and its `Lift 2:0` to Release route changes that tail.

The Granular source shortens each grain window to fit the frames available at its selected pitch. The window fades to zero before the sample read position leaves the region. Each voice frees finished grains before it starts new ones and skips a launch when all eight slots stay in use. A separate random sequence varies each grain start within the part of the region that fits the grain. Tests use generated audio to check playback, timing, repeatability, and callback allocation.

`PresetProcessor` renders six sources into separate stereo blocks of 512 frames. Each source feeds its five sends, and each filter feeds its three output sends. The filters and effects pass the signals through. The processor adds the FX 1, FX 2, and Dry buses to produce stereo output. The compiler requires assets for sources with power, nonzero level, and a path to that output.

The first graph uses the stored source and filter sends. Filter topology, filter processing, and effects enter in later slices. The Granular compiler maps the stored rate to 1 to 100 Hz. A grain lasts 0.1 to 16 launch intervals before pitch and region limits apply.

### Slice F: routing and modulation

Branch `synth/routing-modulation`. Add filters, source and FX routing, LFOs, envelopes, macros, MPE dimensions, curves, and Math. Add fixed-MIDI comparison for each route family.

### Slice G: effects

Branch `synth/effects`. Add the 12-slot effect chain, one family at a time, with compile failures for unsupported types. The first slice implements Utility Gain level, Mixed and Parallel lane routing, output VCAs, and Dry bypass. The [isolated rack measurements](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#rack-transfer-follow-up) give the Width, Phase Shift, and Output Config rules. [Utility Gain](phase-323-utility-gain.md) adds the full Pan curve and tests all six settings. Both feedback modes stay blocked.

Chorus reads the four normalized settings from its slot. The defaults for Depth, Speed, Stereo Width, and Dry / Wet are `0.3`, `0.3`, `0.5`, and `0.25`. The rack prepares one stereo delay buffer for each enabled Chorus slot. Audio processing uses the same buffer across blocks. A reset clears the buffer and filter history. It sets the write position, delay ramp, and modulation phase to zero.

The Chorus model reads three taps from each channel at phases 120 degrees apart. Speed sets the modulation rate to `0.1 + 0.9 × Speed` Hz. Stereo Width advances the right phase by `π/3 × Stereo Width²`. At zero Stereo Width, both channels use the same timing. The channels keep their input signals separate at all widths.

The measured delay in frames follows `(sample rate / 1.02) × (0.015 + (0.001 + 0.004 × Depth) × sin(phase))`. The center delay and both oscillator components use a 100 ms time constant. This lets a live Width change rotate the oscillator without a reset. Each tap uses linear interpolation. A 72 Hz high-pass filter and a resonant 2092 Hz low-pass filter feed the delay. The integrated active-mix gain is `1.07 + 0.05 × Dry / Wet`. A 2.5 percent first-difference shelf trims the direct path above 12 kHz.

The [Chorus evidence](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#chorus) separates the measured mix from the modeled delay. The fixture test keeps all 556 input hashes and renders all 13 Chorus cases through the native processor. The installed reference run requires all 13 isolated and end-to-end metric sets to pass with exact native repeats.

#### Simple Delay

Simple Delay uses a stereo ring in each active slot. The rack reserves storage before audio starts. It tracks how many frames each ring contains, so reset discards its history without clearing a large buffer. One ring stores at most 12,288,003 stereo frames. The full rack has the same total limit, which is the smallest range that covers 16 beats at 30 BPM and 384 kHz. The compiler and processor reject a larger plan before any delay allocation.

The rack reads the DAW tempo at block entry. Without a host clock, it uses 120 BPM. It uses 30 BPM as the lower bound for delay storage. The compiler copies the stored values and defaults into each slot. The audio path uses those copied values and never reads the preset.

The [Simple Delay ledger](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#simple-delay) links 23 frozen cases, three asymmetric Link-off cases, and 35 control renders. The matrix keeps its original floors and hosts both engines at 120 BPM.

The proof rejects a base row count other than 23 or a base WAV count other than 92. It also rejects a blocked case, a metric mismatch, or an aligned residual mismatch. Each case uses a 98,304-frame aligned range. The residual tolerance adds the two repeat residuals and `1/32768`. The unfiltered run writes the 23 base pairs, three Link-off pairs, and two dry-input renders. `index.json` records full and payload WAV hashes, the reference plugin, preset and input hashes, the full source commit, the dirty state, the executable hash, and each DSP, compiler, and host source hash.

The host proof requires the target and dry renders to report the same latency. It requires every source and routing readback value to match. It also validates the tested field, the effect type, and every context field. The proof fails if either engine renders from a different input state.

#### Model and Grain Delay

Model Delay uses the stored Link rule for its times. It adds input drive, filters, stereo feedback, and three models. Grain Delay reads overlapping windows from a delay line and gives the dry and wet paths separate gains.

The [Model and Grain ledger](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#model-and-grain-delay) links 46 Model cases and 36 Grain cases. The proof keeps the same source, routing, and latency checks as the Simple Delay proof. It keeps every case row and A/B render.

The unfiltered proof selects exactly 82 cases. It rejects a different case count, a blocked case, or a metric and residual mismatch. Each case uses a 98,304-frame aligned range. The run writes 328 case WAV files and two dry-input WAV files.

The host proof requires the target and dry renders to report the same latency. It requires every source and routing readback value to match. It also validates the tested field, the effect type, and every context field. The proof fails if either engine renders from a different input state.

### Slice H: source and modulation feedback

Branch `ui/source-feedback`. Add dimmed disabled panels, animated source waveforms, and knob modulation spans. Update the visual contract and snapshots.

The [live destination design](phase-470-live-modulation.md) defines the handoff from the native engine to the existing knob marker. The [live source feedback design](live-source-feedback.md) adds a trace for each source and the marker on every routed knob.

## Not in this phase

PRISM sound matching stays in its own 0.2.0 feature. User-supplied effect or source plug-ins stay outside this engine. Sample editing, time stretching, and a new proprietary asset format stay outside this phase. The first independent engine release does not claim sample-for-sample identity with Equator2.
