# PRISM design

Issue: [#68](https://github.com/sabbour/solstice/issues/68). Release: 0.2.0. Spec: [PRISM](../specs/PRISM.md). Architecture: [runtime threading](../ARCHITECTURE.md#runtime-threading). Visual contract: [mock gallery](../../.impeccable/mocks/README.md), PRISM mocks 30–34.

## What this phase delivers

PRISM turns a synth sound from a song into a playable Equator2 preset. Mark short clips in one panel beside the editor. Solstice isolates the sound, finds its notes, and updates the editor as the match improves. The panel lists the changed controls and the reason for each change. You can play, edit, or save the candidate to **My presets**.

## Starting point

[`HostSession`](../../src/host/HostSession.h) renders timed MIDI offline at 48 kHz in blocks of 512 samples. `PresetStateAdapter` builds the state, and `PresetReload` checks the UUID and expected fields after a reload. `reloadBlocking` pumps Windows messages between polls. It is useful for tests, but its waits do not belong on the app message thread.

[`HostService`](../../src/app/HostService.h) owns the live session, drives reloads on a timer, and connects `LiveAudio` to the device and MIDI inputs. [Phase 4](phase-4-preset-wiring.md#give-each-editable-field-evidence) uses VST3 readback, clamp, and render checks to gate edits. PRISM reads the same generated editability rules as the editor. Solstice has no source audio library, stem separator, note detector, or offline search loop.

## Bring in audio and models without a second app runtime

Solstice implements PRISM in C++. It uses JUCE audio formats to decode files, JUCE DSP for analysis, and ONNX Runtime for separation and Basic Pitch. Mizan already runs HTDemucs in ONNX. The [Mizan separator](https://github.com/sabbour/mizan/blob/main/host/mizan/engine/separation.py#L64-L115) supplies an ONNX separator reference and chunking contract. The [Mizan Python package](https://github.com/sabbour/mizan/blob/main/host/pyproject.toml#L11-L35) brings other features that PRISM does not use.

The [root CMake file](../../CMakeLists.txt) pins JUCE and doctest with `FetchContent`. The PRISM target follows that pattern for source dependencies. CMake fetches versioned Windows x64 ONNX Runtime archives with SHA-256 checks and packages their runtime files. CMake does not fetch model weights. Model and runtime versions are separate so a runtime update does not force a new model download.

PRISM ships manifests for the [Basic Pitch ONNX model](https://github.com/spotify/basic-pitch/tree/v0.4.0/basic_pitch/saved_models/icassp_2022) and the separation model. Both models download on first use. Each manifest pins the URL, revision, hash, tensor contract, and license. The job validates the hash before it publishes the model file. Later jobs can use both models without a network connection.

HTDemucs remains the development baseline. [DeFormer](https://huggingface.co/facebook/DeFormer) is an optional evaluation candidate for Solstice because Solstice is a noncommercial project. Its small and medium PyTorch checkpoints contain 46 million and 152.5 million parameters. The model separates 12 stems, including piano and other keys. Its model card gives the weights the CC BY-NC 4.0 license. A separate local weight download would need the model-card attribution and terms. A benchmark-superiority claim requires measured results from the separator evaluation.

The separator evaluation compares keys isolation, runtime, peak memory, and audio alignment on Windows x64 and Windows ARM64 emulation. It also compares the model's native PyTorch path with an ONNX export that fits a C++ runtime. Solstice chooses the default only after those tests pass with one fixed, licensed clip set. The final model must expose a stable stem order and tensor contract. The evidence records the model revision, weight hash, provider, precision, and machine. The Jobs and cache slice stays model-neutral and adds no model, download, or inference dependency.

CPU output is the inference baseline. On Windows, PRISM uses DirectML for a model if the provider is present and the model passes parity and end-to-end speed tests. If provider creation or inference fails, PRISM creates a CPU session and retries the affected clip. The result records its provider. The [DirectML contract](https://onnxruntime.ai/docs/execution-providers/DirectML-ExecutionProvider.html) requires sequential execution and disabled memory patterns. A session gets one `Run` call at a time.

### Download from YouTube

Solstice runs the official Windows x64 `yt-dlp.exe` in a child process. It sends a fixed argument list without a shell and ignores external yt-dlp settings. It uses flat `ytsearch` JSON for search and a fixed progress template for downloads. The selection resolves to a validated video ID and a single watch URL. This ports the behavior from [Mizan's URL handling](https://github.com/sabbour/mizan/blob/main/host/mizan/youtube.py) and [download service](https://github.com/sabbour/mizan/blob/main/host/mizan/engine/media.py), without embedding Python.

On an explicit first YouTube request, a job can install a pinned executable and a supported Deno release to the private Solstice tools folder. The official executable contains EJS scripts, but YouTube extraction also needs the [JavaScript runtime](https://github.com/yt-dlp/yt-dlp/wiki/EJS). Solstice passes the full path to Deno. App releases update the tool manifest, including supported versions and hashes. A job verifies every asset and executable before it activates the generation. A failed update leaves the active generation intact.

PRISM prefers a single audio stream that JUCE can decode. If yt-dlp needs to convert a stream or use an external downloader, the same tool manifest supplies a pinned FFmpeg build on demand. yt-dlp then produces WAV for JUCE. Local files always use JUCE and never need the YouTube tools.

The tracked [tool manifest](../../tools/prism/youtube-tools.json) pins one
Windows x64 release asset and extracted executable for yt-dlp, Deno, and
FFmpeg. Each pin records the publisher checksum, installed file checksum,
license, source commit, and reproducible build source. Each archive pin also
records one exact entry path. The FFmpeg pin uses the LGPL static build.
yt-dlp can inspect audio with FFmpeg when FFprobe is absent, so the converter
does not require an FFprobe pin. The manifest loader accepts only explicitly
installed files with exact names and hashes. The worker rejects every
incomplete or mismatched pin.

The current network helper in `UpdateCheck.cpp` serves small GitHub API
responses. It cannot stream large release assets, so this slice does not
extend that client. It accepts a local bundle only after explicit user or job
authorization. The importer checks the exact asset digest, extracts only the
manifest entry, and checks the executable digest. It publishes each file with
the Windows atomic helpers into an inactive generation. It then publishes one
active-generation marker. A future downloader must use the exact pinned URL,
reject redirects, disable credentials and cookies, cap each read and the total
size, enforce a deadline, and preserve the same generation boundary.
Before staging, a retry validates the active generation against the same
manifest. A complete match returns that generation without file or marker
writes. Different old generations stay while workers can still borrow their
executables. Cleanup needs generation lifetime tracking, not unconditional
deletion after activation.
The fixed process arguments reject media longer than 600 seconds, cap the
converted WAV at 1 GiB, and fail a capped or truncated conversion.

If YouTube requires sign-in, the **Sign in to YouTube** action imports a Netscape cookie file. The app follows [Mizan's cookie checks](https://github.com/sabbour/mizan/blob/main/host/mizan/youtube_auth.py) and stores the accepted file with Windows user-bound protection. A job gives yt-dlp a separate cookie file in a private working directory. It removes that file after use and on restart after interruption. Job messages, logs, and cache records contain no cookie data. Sign-out deletes the stored copy.

## Give PRISM and the app distinct jobs

`src/prism/` owns source records, clip separation, note and feature analysis, and render-and-score search. It uses `preset` for typed edits and the `host` offline client for renders. It uses `win` for durable writes and process calls. No feature module or feature header depends on `app`. The app submits feature operations and maps their results to `ui`. No UI component calls a service.

Each PRISM operation is a function or a small class. It takes owned inputs and optional progress and cancellation callbacks. The caller runs it on a background thread. The feature headers have no scheduler, job ID, or app type. The feature interfaces pass these values:

```text
SourceRecord  { sourceId, metadata, audioKey }
ClipSelection { clipId, sourceId, firstFrame, endFrame, revision }
StemSet       { clipId, processedRange, sixStemKeys }
StemChoice    { clipSetRevision, stemKind, automatic, evidence }
ClipAnalysis  { clipId, stemKey, notes, features, reliability }
MatchRequest  { clips, reviewedNotes, startingDocument, allowedFields,
                pins, budget }
MatchSnapshot { candidateDocument, objective, score, clipRenders, changes }
```

Each public header names the owner, valid calling threads, and the error result. Jobs hold immutable snapshots or cache keys. They do not hold pointers to components, the live session, or a mutable editor document.

## Run long work without blocking the editor

`JobRunner` is private to `app` and owns the bounded worker pool. The app submits source imports and downloads, tool and model downloads, separation, note analysis, and matching. The app also submits the [preset library scan (#57)](https://github.com/sabbour/solstice/issues/57) and [Soundpack install (#7)](https://github.com/sabbour/solstice/issues/7). Soundpack install keeps its own transaction journal and recovery rules.

The pool uses `max(1, min(4, logicalCpuCount - 2))` workers, with one worker if the CPU count is unknown. One heavy slot admits separation, model inference, or a match at a time. If the match uses a second offline process, it consumes a second pool slot. A pool with three or more slots keeps one slot available for other jobs during a match.

CPU inference uses at most two intra-operation threads and sequential graph execution. On machines with fewer than six logical CPUs, it uses one inference thread. Render workers run at below-normal priority. These limits leave time for live audio and the editor.

Enqueue, cancel, and retry return immediately. App pool threads handle job files, transfers, ONNX, audio analysis, and IPC to the offline render processes. They do not call the plugin. The app adds job ID, source ID, revisions, and sequence number to each posted result. Its message thread drains a bounded batch of updates per turn. It never waits for job I/O, model startup, an IPC reply, or a worker join.

Progress carries a stage, a completed fraction if known, and a time estimate when the job has enough observations. A download uses bytes, separation uses completed chunks, and matching uses elapsed time and completed rounds. The tray shows **Cancelling** as soon as you cancel. Transfers check between reads and stop their child process trees. Separation and Basic Pitch stop between inference calls, and ONNX can request termination of an active call. Matching stops scheduling between rounds and checks for cancellation between render blocks. A Soundpack install stops at a point its own journal can recover.

Results arrive before the job ends. Separation commits the six stems for each clip as soon as that clip finishes. Analysis publishes the stem choice and note chips as they become available. Each match round posts the best candidate, score, and changed controls. The runner coalesces progress messages, but it retains committed results and terminal states. Closing the panel does not stop a job.

The shell tray shows queued, running, and finished jobs. It offers **Cancel**, **Retry**, and links to completed results. The app applies a result to the active view if its owner, revision, and sequence still match. A job with old inputs can keep its own cache entry and tray row. It cannot replace results for the new selection. A retry gets a new job ID and reads the recorded inputs.

On quit, the app requests cancellation and stops delivering updates to the views. A shutdown coordinator drains the work while the app message loop stays active. On restart, the tray marks unfinished jobs **Interrupted** and gives them a retry action. It never restarts them on its own.

## Cache work at the point where it can be reused

The cache lives under `%LOCALAPPDATA%\Solstice\prism`. Each source has a stable ID and a `source.json` record. Its `audio/` folder holds the imported working copy and decode metadata. Its `clips/` folder holds frame bounds and separation results. `analysis/` holds notes, features, and reliability. `matches/` holds completed candidate documents, renders, and explanations. The `models/`, `tools/`, and job records live outside the source folders.

Each cache entry records the inputs that affect its output:

| Entry | Key inputs |
| --- | --- |
| Source audio | Content hash and decode format version |
| Stems | Source hash, exact clip and context frames, model hash, chunking version, provider, and precision |
| Analysis | Stem hash, analysis range, gate mode, note model, and analysis version |
| Match | Selected analysis, reviewed notes, starting bytes, allowed fields, pins, plugin identity, loss version, and budget |

Jobs stage files beside their destination. Once a clip has all six valid stems, the job publishes one completed entry with an atomic rename. A reader ignores staging files and incomplete manifests. A cancel or crash leaves completed clips available. On restart, cleanup removes staging files, and retry reuses every completed entry with the same inputs.

A note correction invalidates the comparison, not the stems. Choosing another stem keeps the six-stem entry.

Removing a source marks it deleted with a tombstone. The app hides the source, disables **Retry** for its jobs, and cancels its queued and running work. The cache checks the tombstone before it publishes job output. The app waits for terminal job updates without blocking a pool slot. A worker saves the tombstone outside the source folder before cleanup.

After the drain, the deletion job removes the source job records, renders, analysis, stems, working audio, and source folder. It removes the tombstone last. On restart, Solstice finishes tombstoned deletions before it restores the tray or source list. The original local file and saved presets stay intact.

## Separate clips before analysis

A clip is a half-open range of frames at the source rate. Waveform positions and source audio share that frame index. Clips can cover one note or a phrase up to four seconds.

PRISM records the expanded processing range with each clip. It adds up to 0.75 s of neighboring audio at each end from the same source. Near a file edge, it takes the available audio. The context gives the model real transitions while keeping a four-second clip within one inference window. Disjoint clips stay separate, so a cut between unrelated passages cannot become a model input event.

PRISM ports [Mizan's overlap-add](https://github.com/sabbour/mizan/blob/main/host/mizan/engine/separation.py#L64-L115). It resamples to 44.1 kHz stereo and duplicates mono input. It maps the clip to a half-open output range by rounding its start down and its end up, then clamps both bounds to the output length. This keeps a positive source clip positive when its boundaries fall inside one output frame. Each inference takes 343,980 samples per channel (7.8 s). The hop is 257,985 samples, with a 25% linear crossfade. PRISM zero-pads short input, uses unity weights at the outer edges, and divides the sum by the accumulated weights. It trims away the context, restores the source rate and frame count, and writes six lossless WAV files. The model output order is Drums, Bass, Other, Vocals, Guitar, and Piano.

One job thread lazily creates and reuses the separation session. The [model publisher](https://huggingface.co/StemSplitio/htdemucs-6s-onnx/blob/49df9b6989cf2150840ea65b0bef77a2e471b678/README.md) reports 1.6 s per window and about 1.1 GB RAM on an Apple M4 Pro CPU. Three clips that fit in one window each need three calls. A three-minute song needs 31 calls at the same hop size. The Windows CPU planning range is 5–25 s for three warm calls. First-use download and model startup have separate progress states.

## Pick the stem before finding the exact notes

The user marks the target sound on the source waveform. After separation, a job estimates the main pitches in that range from the source mix. It uses stable harmonic peaks and accepts more than one pitch in a frame. This first estimate locates frequency bands for stem selection. It does not set note timing for the render.

The job measures energy near those pitches in each of the six stems. It excludes frames without stable pitch evidence and averages the energy per clip. Then it sums the clip averages and chooses the stem with the highest total. This gives each clip a say and prevents a long clip from deciding by duration alone. If there are no stable pitches, PRISM starts with **Other** and marks the choice as an estimate.

PRISM shows one stem choice for the clip set. A change to the stem chip replaces that choice and starts a new analysis and match. It leaves the six-stem cache intact. The stem choice follows the current clip selection, so a different instrument can use a different stem from the same source.

## Measure a sound before naming its controls

Note analysis takes an isolated stem and clip range. V1 uses a small YIN or pYIN implementation in the repository with onset detection, confidence filtering, and simple pitch-track smoothing for single notes. This implementation keeps Solstice code permissive and the single-note path small.

PRISM uses the full Basic Pitch ONNX graph for the first note-analysis slice. It ports the [note decoding](https://github.com/spotify/basic-pitch/blob/v0.4.0/basic_pitch/note_creation.py). [NeuralNote v1.1.0](https://github.com/DamRsn/NeuralNote/tree/v1.1.0) provides a C++ reference for windowing and postprocessing. The warm target is less than one second for a four-second clip on the reference Windows machine.

A light spectral gate reduces quiet bleed. It uses a soft, smoothed mask based on a quiet section of the stem. If the clip lacks a quiet section, analysis uses the original stem. Tail measurements always use the original stem.

PRISM computes the same features on the stem and the complete candidate render. It never treats the reference as separate oscillator, filter, or effect output. A source waveform and a filter can change the same harmonics, as the [inverse synthesis study](https://arxiv.org/html/2603.15905v1#S2.SS3) explains. The measurement and the candidate control therefore stay separate.

| Feature group | Measurements | Evidence for the measurement |
| --- | --- | --- |
| **SOURCE** | Stable-frame harmonic ratios, even/odd balance, noise energy, and nearby partials that beat across harmonics. | Clear harmonic balance needs steady, confidently pitched frames. Beating is an estimate. A short or blended note gives too little evidence for voice count. |
| **FILTER** | Harmonic envelope, rolloff, and brightness over time. Compare with plausible source templates at several pitches. | Rolloff can be clear. Cutoff and slope are estimates that depend on the source. Sparse harmonics near the rolloff weaken the measurement. |
| **AMP ENV** | Fit attack, decay, sustain, and an audible tail to a smoothed RMS curve. | An isolated attack and dry decay give clear shapes. Overlap, reverb, or an unknown note-off makes the fitted times estimates. |
| **LFO and modulation** | Remove note transitions and drift from pitch in cents. Remove the slow RMS envelope from log level. Measure the rate and depth of periodic pitch and level changes. | Several stable cycles can give clear vibrato. Beating and bleed make tremolo or shape an estimate. The sound does not identify the modulation route. |
| **FX** | Fit log-energy decay above the noise floor on the ungated tail. Compare late/early energy and stereo decay. Look for consistent echo lags with onset autocorrelation and similar spectra. | Release and reverb share the same tail. Repeated notes can imitate echoes. Show an estimate if several repeats or usable decay support it. |

The [blind decay study](https://ar5iv.labs.arxiv.org/html/2010.11167) distinguishes decay estimates from a room response measurement. PRISM shows audible tail length and slope. It does not show RT60 as a property of the recording.

## Search by sound, then refine the controls together

PRISM freezes the selected clips, reviewed notes, and starting document in the match request. Note-on and note-off use the reviewed times and fixed velocity. Each candidate plays at the reference pitch. PRISM aligns a small onset offset and limits gain adjustment per clip. It does not stretch time to improve the match.

The first prototype objective uses up to four proportional Hann-windowed spectral magnitudes at 512, 1024, and 2048 samples. The positions include the first and last windows, so notes and timbres at the clip edges remain visible. It averages the symmetric relative magnitude error across stereo channels, windows, and resolutions. This removes waveform polarity and constant phase reversal from the score while it keeps frequency evidence. The four-window cap bounds scoring work for each trial without changing the render count. A 512-frame RMS envelope term uses all channels and `abs(reference - candidate) / max(reference, candidate, floor)`, which bounds each window contribution. The combined loss gives the spectral term 75 percent and the envelope term 25 percent. The broader objective will add log magnitude, low-bass resolution, overlap, and a small pitch-normalized harmonic term after this prototype. The [DDSP spectral loss](https://github.com/magenta/ddsp/blob/main/ddsp/losses.py#L132-L175) gives the multi-resolution direction.

Initialization tries a short list of discrete choices: Wavetable or Noise source, built-in wavetable family, filter type, and LFO shape. It tries a choice if the schema owns the edit and its dependencies are active. If the source or wavetable field is read-only, compatible preset fingerprints can suggest a starting preset before the search. They do not replace read-only values in the chosen document. An LFO shape needs an audible route. An FX or unison measurement can still explain audio if there is no editable control for it.

The search keeps several source and filter combinations, because one can compensate for the other. It uses the measured envelope and modulation as starting values. Then it jointly refines the active continuous fields of the best two structures. [libcmaes v0.10.2](https://github.com/CMA-ES/libcmaes/tree/v0.10.2) gives bounded, derivative-free covariance matrix adaptation (CMA-ES). It works with rendered audio and needs no gradient from the plugin. PRISM starts with four to eight dimensions and uses schema transforms or validated raw units.

Every trial uses the preset edit plan. It preserves the starting bytes outside owned spans. The worker waits for the trial UUID, active field values, and pins in state readback before it renders. If readback differs, the worker rejects the trial. Known linked writes use the schema's dependency and readback rules. For example, [Amp Envelope Attack](../specs/FIELD_VALUES.md#envelopes) can change the effective Decay value. A field stays out of the search if its linked writes conflict with a pin.

Quick comparisons use representative note attacks and steady parts to choose finalists. The full objective evaluates finalists across all selected clips, including their tails. Only full evaluations can replace the current best. Rerender finalists to detect variation from free-running oscillators and check that state from an earlier trial does not leak into the next.

The search ranks candidates by audio loss until a full comparison reaches the near-match threshold. After that point, candidates must stay within the threshold. The search then favors fewer and smaller edits to the starting preset. It includes trials that move a changed control back toward its original value.

The edit distance is the number of changed controls plus `0.25` times the sum of their normalized changes. A numeric change uses the absolute difference in search coordinates divided by the range. A discrete change counts as `1` in the sum. The distance ignores user pins and counts visible controls, not file spans. If edit distances tie, the lower audio loss wins.

### Keep offline renders apart from live audio

The app keeps `HostService` and its live plugin instance. Each offline instance belongs to `solstice-render-worker.exe`, a small C++ process with its own JUCE message loop. Its JUCE message thread loads the plugin, applies and reads state, and destroys the `HostSession`. A dedicated thread in that process renders notes. State calls and rendering never overlap on one instance, as the [host thread contract](../../src/host/HostSession.h) requires.

The `host` client owns a CPU-sized pool of these processes for each match. It starts with one process. If the app pool has at least three slots, it can use two processes after Slice E proves the benefit. Each process holds one plugin instance across trials. It has no audio device or `LiveAudio`. The live audio callback stays allocation-free and parse-free.

The client and process use local pipes with bounded messages and request IDs. The protocol has four commands: `LoadState` accepts a preset and expected fields, `ReadState` returns the current UUID and readback fields, `RenderNotes` returns PCM, and `Cancel` targets the active request. Each process accepts one trial at a time. The pipe reader can receive cancellation during a trial. The reload timer checks it between polls, and the render thread checks it between blocks.

Each process waits through the first-load settle check once. Later trials use `PresetReload` with a poll interval set by the host tests. The worker resets note and tail state and primes one block before an offline render. Readback, render, and scoring errors reject the trial and leave the last complete candidate intact.

If cancellation gets no reply within 2 s, the client terminates the worker process. A broken pipe or process exit fails the in-flight trial. The editor and its live audio stay active. If the match has time left after a crash, the client starts a fresh process for the next trial. A failed replacement stops the search and preserves the last completed result.

The search offers 30, 60, and 120 s, with 60 s as the default. The clock starts after worker warm-up and excludes separation and analysis. The runner reserves time for full evaluations and stops issuing trials before the deadline. At the deadline or on **Stop**, it keeps the best completed full evaluation that respects the current pins. If none exists yet, it keeps the editor copy with the pinned values.

A committed user edit pins the field. The app advances the pin revision and passes the new value to the worker. At the next safe point, the worker discards incompatible trials and starts the next round from the edited copy. An older pin revision cannot replace the edit. [Leaving the candidate](#save-or-leave-the-candidate) detaches the match from the editor.

The search sizes each round for 1–10 candidates per second for about two seconds of audio. More clips add render work, so a subset is useful for initialization. The host slice measures 100 warm candidates for each of light, medium, and heavy presets. It records median and p95 for reload, readback, render, and comparison. If two workers increase throughput, keep independent state, and add no audio dropouts, larger pools can use two.

## Show the overall score and explain changes

The panel shows one score from 0 to 100. A versioned loss scale `s` maps the full-audio loss `L` to `floor(100 / (1 + L / s))`. Set `s` to nine times the median loss of a separate set of known near-matches. An exact match scores 100. The near-match threshold is `L <= s / 9`, which corresponds to a score of at least 90.

The score and **Changes** list describe the same completed render. After the search reaches the near-match threshold, the score can decrease within that band if a candidate needs fewer or smaller edits. The score does not include edit distance. If a clip, stem, or pin changes, the app clears the score until it has a full comparison for the new inputs.

The worker lists the controls that differ from the starting preset due to matching. Each entry has a target field ID, old and new values, a short reason, and the reliability of its reference measurement. The app uses the editor schema for the Equator2 label and units. Pinned fields get their own help text instead of a reason that credits PRISM for the edit.

The `clear` label means that the needed frames, cycles, or decay range pass the evidence checks. The `estimate` label marks weaker evidence, such as a partly masked tail. If evidence is sparse, the reason describes the search choice without assigning an original control value. A measured feature with no editable field gets a status line, not a change entry.

Reason templates use the reference measurement and the change from the starting value. For example: “Cut 1.0 kHz → 3.2 kHz: highs fall away above 2–3 kHz in the reference.” Short, noisy, and overlapping fixtures test the evidence rules. Reasons and reliability labels do not affect the rank.

## Save or leave the candidate

The app holds the pre-PRISM document and tracks the candidate's editor session revision. Changes to clips and stems do not replace that document. The session revision identifies the open document and does not advance with each edit.

**Discard** asks before it removes pinned edits from a current candidate. If the user declines, the candidate and match stay active. After consent, the app checks the session revision again. It cancels and detaches the match. It restores the pre-PRISM document if the candidate still owns the current session. If another session is current, Discard leaves that document untouched.

Opening another preset uses the normal [unsaved-changes prompt](../specs/PRESET_LIBRARY.md#play-a-preset). The app detaches the match before it opens the other preset. If the user cancels the prompt, the editor stays on the candidate.

**Save As** detaches the match, advances its attachment revision, and freezes the candidate in one message-thread operation. This operation invalidates pending snapshots before the save starts. The [preset library](../specs/PRESET_LIBRARY.md#edit-and-save) writes a copy with a new UUID. The target path must differ from the starting preset and the pre-PRISM preset. If the write fails, the candidate stays unchanged and unsaved. The match stays detached.

## Keep the workflow beside the real editor

The **PRISM** top bar action toggles one `AppShell` panel beside the active editor page. The panel reserves width on the right. At the narrow breakpoint it becomes a bottom sheet. It uses the existing theme tokens and editor pages. It has no copy of a synth control.

The top of the panel contains an audio drop target, YouTube search, and recent sources. The source waveform below it uses worker-generated display data. Its playhead and clip handles use source frame indices. The component sends preview updates during a drag. It sends a clip commit on release or after a keyboard edit. This keeps an unfinished selection from starting a job.

The app queues separation on each valid clip commit. It then queues stem choice, note analysis, and matching as results arrive. The app dispatches this sequence through revision-tagged updates without waiting for workers to finish. The panel shows the current stage, progress bar, **Cancel**, the stem chip, and note and frequency chips. The same panel shows errors and retries.

Each clip commit or stem change advances the input revision and cancels the old job sequence. Completed stems stay in the cache. If a clip has no detected notes, the panel asks for a different clip or stem before the search continues. **Cancel** during matching has the same effect as **Stop**.

The app records the editor session revision at clip commit. If that session is still active when matching starts, the app attaches an unsaved candidate copy. On first attachment, the app retains the current document, including edits made during separation. The editor stays on the open page. Each accepted best snapshot updates the real controls and queues a live reload through `HostService`. The app checks session, attachment, input, and pin revisions and the result sequence before it applies a snapshot.

The bottom of the panel holds score, **Reference** and **Solstice** A/B, **Loop**, the four note audition actions, and **Changes**. Both A/B buffers share a playback position and use matched levels. The app prepares the buffers on a worker and hands them to the audio path without allocations. **Root** uses the first detected note in the active clip. The other actions add 4, 7, or 12 semitones.

The app supplies typed view models and receives typed actions:

```text
PrismPanelViewModel { sources, search, waveform, playhead, clips,
                      stemChoice, notes, progress, comparison, changes }
PrismControlMarker  { fieldId, changedByPrism, pinned, reason }
JobTrayViewModel    { jobs }
PrismAction        = TogglePanel | DropAudio | SearchYouTube | SelectSource
                   | Scrub | PreviewClip | CommitClips | SetStem
                   | Cancel | Retry | Compare | SetLoop | Audition
                   | HighlightControl | Stop | SaveAs | Discard
```

A **Changes** line sends `HighlightControl` with the field ID. The app opens the owning page, expands the section, scrolls the control into view, and gives it normal keyboard focus. If the bottom sheet covers the control, the app collapses the sheet. The control uses the regular focus ring and a PRISM marker.

The marker extends the existing tooltip and [Help strip](../specs/HELP.md#learn-how-the-control-fits) with the same reason as the list. When the user edits a control, the app replaces its automatic marker state with the pinned state. Its help reads “You set this. PRISM keeps it.” The real controls and the Help strip still work after the panel closes.

## Distribute the dependencies with their notices

Solstice code uses the MIT License. Binary releases link JUCE under the AGPLv3 and offer the complete corresponding source. [ONNX Runtime](https://github.com/microsoft/onnxruntime/blob/main/LICENSE) and the pinned [HTDemucs weights](https://github.com/sabbour/mizan/blob/main/licenses/model-htdemucs-6s.txt) use MIT. [Basic Pitch](https://github.com/spotify/basic-pitch/blob/v0.4.0/LICENSE) and the Apache-2.0 option of [libcmaes](https://github.com/CMA-ES/libcmaes/blob/v0.10.2/LICENSE) use Apache-2.0.

PRISM runs the pinned `yt-dlp.exe` as a separate process. The [yt-dlp source](https://github.com/yt-dlp/yt-dlp/blob/master/README.md#license) uses the Unlicense. The distribution notices record the actual executable, its bundled EJS components, Deno, and their license terms. It uses a pinned LGPL FFmpeg build if the tool needs it. The DirectML provider uses the Windows system runtime where available. The release package records the terms of each redistributable that it includes.

The installer and first-use tool and model manifests list versions, origins, license texts, and applicable source links. The release includes the corresponding license notices and source distribution required by each artifact. It includes no ROLI binaries or factory assets. Users supply their installed host and choose audio that they have permission to use.

## Test the sound and the job boundaries

Generated signals cover pitch and octave errors, onset timing, harmonic rolloff, RMS attack and decay, vibrato, tremolo, beating, and echo lag. Add short, noisy, and overlapping samples to test the evidence boundaries. Verify that a gate changes the analysis copy but preserves the stem and the ungated tail measure.

The `realhost` acceptance renders two pitches from a known Wavetable preset with an active low-pass filter. The renders feed the matcher directly so separation artifacts cannot shift the target. The match starts from different `Cut` and `R` values. The result must score at least 90 and change no more than two controls. It must recover `Cut` within 10% in Hz and `R` within 50 ms.

The separation smoke test uses a short licensed clip and expects six aligned stems at the correct length. Treat the CPU output as the reference for each DirectML stem. If a CPU stem has RMS of at least −60 dBFS, require at least 40 dB SI-SDR and an RMS difference of at most 0.5 dB. For quieter stems, the RMS of the sample difference must be at most −60 dBFS. If a stem fails, use CPU inference for that model.

The job tests cover cancellation during separation, reuse after restart, and stale results after a newer request. Delete a source while its jobs run, then restart during cleanup. No result or retry can restore that source. Test **Discard** with pinned edits, a newer preset, and a declined prompt. Force a **Save As** write error and deliver a pending match snapshot. The candidate stays unchanged and detached.

An app test pumps the real JUCE message loop during simulated long downloads, model startup, inference, and rendering. Each job update callback must finish within 16.7 ms in that test. The Windows acceptance run posts a heartbeat every 16.7 ms from a separate thread during real separation and a 120 s match. Measure from the post to the start of its message-thread callback. The maximum delay is 50 ms. The audio device must report zero underruns while playing MIDI during the match.

## Build order

The jobs, offline host, and two UI slices can start together. The importer and separator share a source record, but the separator can use a local fixture before YouTube works. The analysis slice starts its DSP tests with synthetic signals. It needs the model slice for its Basic Pitch integration. Each slice has its own branch, worktree, and pull request.

```text
A Jobs and cache ──> B Source import
A Jobs and cache ──> C ONNX and separation ──> D Analysis
D Analysis + E Offline host ──> F Match
B Source import + F Match + G Panel + H Editor markers ──> I App integration
```

### Slice A: Jobs and cache

Branch `app/prism-jobs`. Add the bounded runner, progress messages, resource limits, restart state, and source cache. Route the preset library scan and Soundpack install through the runner as those workflows land. Keep recovery local to each workflow.

Tests: Cancel and restart, tombstone recovery, stale revision, worker limits, atomic cache writes, and the message-thread frame budget.

The first local foundation adds a bounded `PrismJobRunner` and atomic `PrismCache` writes. It limits heavy jobs to one concurrent worker and leaves completed entries unchanged. The next change adds persisted job records, interrupted-job restoration, and cancellation progress for the app tray. That change will define the tombstone and stale-revision records from a concrete integration test.

### Slice B: Source import

Branch `prism/source-import`. Depends on A. Add JUCE import, waveform data, YouTube process handling, sign-in cookies, and pinned tool updates.

Tests: Retry after a failed update, no cookie data in job records, and download process tree cancellation. A local source reopens without another import.

### Slice C: ONNX and clip separation

Branch `prism/clip-separation`. Depends on A. Package ONNX Runtime and add model installation, clipped input, overlap-add, and six-stem publication.

Tests: One-window and overlap boundaries, output alignment on a licensed clip, provider parity and CPU fallback, cancel during a clip, and reuse on retry.

### Slice D: Notes and measurements

Branch `prism/audio-analysis`. Depends on C for ONNX integration. Add automatic stem choice, note analysis, the gate, and the reference measurements.

Tests: Target pitch energy selects the right stem even when another stem is louder. Add synthetic pitches, onsets, Basic Pitch chords, and cases with weak evidence. Check that the gate preserves the ungated tail.

The first local slice runs one selected cached stem through the pinned Basic
Pitch CPU model. The result stores start and end times, MIDI pitch, frequency,
confidence, and exact stem and model hashes. The cache path uses both hashes and
the analysis version. Cancellation stops the active ONNX call at the next graph
node. A real smoke test checks a synthetic A4 stem and cache identity. The
tenth playable slice adds the automatic stem choice. The gate and the
reference measurements stay in later slices.

### Slice E: Offline host workers

Branch `host/prism-offline`. Depends on the Phase 4 readback contract. Add `solstice-render-worker.exe`, the IPC client, and the process pool without changing the live host.

Tests: Load, reload, render, cancel, and destroy a worker with the real plugin. Terminate a worker during a real render. The editor and live audio stay active, and a new worker renders the next trial. Check that two workers keep distinct states. Record timings and audio underruns with one and two workers. Slice F starts after these real-host tests pass.

### Slice F: Match, score, and changes

Branch `prism/render-match`. Depends on D and E. Add staged initialization, CMA-ES refinement, audio loss, the edit-distance objective, score calibration, and change reasons.

Tests: A subset result cannot replace a full result. After a near-match, a smaller edit wins if it stays within the threshold. Pins survive later rounds, and **Stop** retains the best completed result. The known-preset fixture passes the score, change count, and field targets.

### Slice G: PRISM panel

Branch `ui/prism-panel`. A Claude Opus 5.5 agent builds the top bar entry, right dock, bottom sheet, and the single panel. It uses fixture view models and the PRISM mocks: `30-prism-empty.png`, `31-prism-clips.png`, `32-prism-matching.png`, `33-prism-done.png`, and `34-prism-states.png`.

Tests: Toggle the panel without changing the editor page. Commit clips, switch the stem with one action, compare audio, and show inline progress. Capture normal and narrow gallery states.

The first playable slice connects the panel to the local WAV importer from Slice B. `PrismPanel` in `ui` shows a typed `PrismPanelModel` and sends `PrismAction` values. It has the drop target, **Open file**, the import row with **Cancel**, the error banner, the source waveform, and **RECENT SOURCES**. `PrismController` in `app` owns the cache, the job runner, and the importer. It drains results with a 33 ms timer, so the message thread never waits for a file read. On the first open it lists the newest cached source folders and reopens their records on workers. A recent row reopens the cached copy, so it needs no new import. `AppShell::setSidePanel` adds the panel at the right edge. The fixed canvas grows by the panel width, because each editor page uses measured canvas rectangles and a narrower page would break them. The panel takes the full canvas height, beside the top bar. The bottom sheet, YouTube search, clips, and the job tray come in later slices.

The second playable slice adds YouTube to the same panel. The installed app has no repository checkout, so the build and the installer copy the tracked tool manifest to `prism\youtube-tools.json` next to `Solstice.exe`. `PrismController` reads it on a worker to list the release file names, versions, licenses, and links. It opens a link only if the manifest has it. The user downloads the files and chooses their folder. That choice is the authorization for `provisionPrismYouTubeToolsFromLocalBundle`, which installs the tools below `LocalAppData\Solstice\prism\tools`. Each search and import first loads the active generation again, so a removed or changed executable never starts. Search, tool install, and YouTube import use the panel activity row and **Cancel**, like a local import. Only one such job runs at a time, and each worker result carries a token. The controller applies a result only if its token matches the current job, so a late or cancelled result cannot replace newer state. The runner does not call a job that was cancelled in the queue, and it catches a thrown failure. For those jobs, the terminal runner update ends the job in the panel. The import needs a selected result and an explicit permission checkbox, and a new selection clears the permission. The imported WAV goes through the existing cache importer, so it reopens from **RECENT SOURCES** like a local file. Recent rows that do not fit above the footer stay hidden, because the panel has no scroll area yet. Tests use a fake process runner and a synthetic tool bundle, so no real yt-dlp or network call runs. Sign-in, download progress, and the job tray stay in later slices.

The third playable slice connects one marked clip to the CPU separator from Slice C, so the panel shows real stems before notes and matching exist. The waveform turns a drag into a half-open range of source frames and limits it to four seconds, the length that fits one HTDemucs window with its context. It shows the range during the drag and sends `MarkClip` only on release, or on Return after arrow-key edits, because each commit starts a heavy job and an unfinished drag must not start one. `PrismController` checks the range again against the open source, then submits the separation as a heavy job through the same activity row, token, and **Cancel** as the import jobs. The controller receives the separator as a function, like the YouTube process runner. The app gives it `separatePrismClip` with the shipped `prism\separation-model.json`, and the tests give a fake, so the job flow tests need no model or network. A late result can replace nothing, because only the current token applies. While the job runs, the waveform, the stem chips, and the recent rows send no actions, so the clip cannot change under the job. A new clip or a new source clears the stem list. On success the panel lists the six stems in model output order, and a stem chip selects one of the cached files without a new separation. No stem is selected first, because the automatic choice needs the pitch analysis of Slice D.

One inference call takes seconds, and the job cannot check its cancellation inside the call. A helper thread polls the job cancellation during the call and sets the ONNX Runtime terminate flag, which stops the call at the next graph node. The WAV encoding and publication after the call also take time, so the output step checks the cancellation before each stem and before the completion marker. A cancel at any of these points returns Cancelled without the marker, so readers ignore the clip and no complete entry appears after the panel reports the cancel. The cache never replaces a file, so an earlier complete entry stays unchanged, and a retry reuses the stems that the cancelled job already wrote. The runner destructor cancels the job and waits for it, and the controller declares the cache before the runner, so the cache outlives every worker. The smoke test cancels a real inference call and checks that it stops in less than three seconds and leaves no stem files. Several clips per job, the stem choice, notes, and the job tray stay in later slices.

The fourth playable slice shows the notes from Slice D in the same panel, so the user can check the pitches before matching exists. A stem chip starts the note analysis through the same activity row, token, and **Cancel**. `PrismPanelModel` carries the note result as numbers: the MIDI note, the frequency, and the start and end in source seconds. The controller adds the clip start to the clip-relative Basic Pitch times, so the note times use the same clock as the waveform and the clip caption. The panel turns each note into one line of static text, for example "A4, 440.0 Hz, 0:12.05 to 0:12.62", so a screen reader reads the same words that the user sees. Each line is static text and not a chip, because a note has no action until matching and audition exist. The panel shows six lines, which fit above **RECENT SOURCES** on the fixed canvas, and the caption gives the total. A notes state separates three cases that an empty list cannot tell apart: no result yet, a result with no notes, and a cancelled analysis. The no-notes case uses the amber message banner from mock 35, and a cancelled analysis shows a caption that asks the user to select the stem again. The model notes come only from the current analysis result. A stem change, a clip commit, and a source change clear them before the next job starts, and the token check drops a late result, so the panel cannot show notes from other audio. A real smoke test runs Basic Pitch through the controller on a synthetic A4 and E5 stem and a silent stem and checks the panel lines and the no-notes message.

The fifth playable slice connects those notes to a real match, so the user sees a score for real audio before the full search exists. It uses the scoring function and the bounded step that the match proof verified. The match starts when the analysis of the selected stem returns notes, as the spec asks. `PrismController` takes a snapshot of the editor preset through a function that the app gives, and the job reads the cached stem as a 48 kHz stereo reference. The render length is the full clip, so the tail after the last note uses the clip audio and no length is invented. The job renders the snapshot once for the starting score. It then tests active **Filter 1 Cutoff** and the **Level** of the first active source. It moves each field up and down by 20, 10, and 5 percent of its range through `runPrismMatchStep`, and it halves the step when neither direction is better. Eight candidate renders form the total limit, which keeps a four-second clip at a few seconds of CPU time. It keeps one field only when its loss is strictly below the starting loss, and the controller shows and saves that exact document. This local pattern search is not the CMA-ES search of Slice F. It proves the job flow, the render path, and the panel result with the smallest search that can find a real improvement. `init MPE` has Filter 1 off and Source 1 on, so the match skips cutoff and searches Source 1 Level. The match checks `synth::runtimeFilterEnabled`, which uses the same filter rule as the runtime compiler. It also follows enabled, mute, and solo for one active source. If every candidate field is inactive, the match renders nothing and the panel asks for an active control. The match leaves the control state unchanged. The focused proof keeps the fixed render count, rejects same-level timbre changes away from the center, and checks the same cutoff and level searches with the spectral score.

The renders use the native synth engine through `compilePresetEngine` in the job, with a fixed velocity on the first MPE member channel. They do not use the live audio engine, the hosted plugin, or the render worker process, so a match cannot interrupt live playback, and the shared reference runner stays with [#271](https://github.com/sabbour/solstice/issues/271). Each step renders its own inputs, so no cache needs a key yet. The candidate is a new document. The controller keeps it in its match result and shows the old and new display values with the editor formatter, but it never sends the candidate to the editor. The editor preset, the stem file, and the source file keep their bytes, and an end-to-end test checks all three.

Two checks keep a late result from looking current. The job compares a shared revision with its own at each safe point of `runPrismMatchStep`. A clip, stem, or source change advances that revision, and so does the drain timer when the document generation of the editor preset changes. The controller checks the generation again when it applies the result, because an edit can come after the last check of the job. The score and change describe one starting preset, so a later edit also makes a shown result old. The drain timer keeps running while the panel shows a result and drops it when the generation changes. A stale result shows a caption and no candidate. **Cancel** stops the render between 512-frame blocks and shows a caption. Selecting the same stem again runs the match again with the same notes and no new analysis. The panel shows a **MATCH** section below **NOTES** with the score line, the change line, and a caption that says the editor preset did not change. Mock 43 shows the four result states. More fields, pins, and A/B come in later slices.

The sixth playable slice lets the user keep a better candidate. Without it, a match can only be read, and the user must type the new cutoff into the editor by hand. **Save As** beside the score line writes the candidate as a new preset to **My presets**. It does not put the candidate in the editor, because the editor preset can have unsaved edits, and a replacement would need the unsaved-changes prompt and the **Discard** rules that come with the full match. The save reuses the existing **SAVE AS** panel and its name, type, tag, and description fields. `registerSaveAs` gets a second entry, `openCandidateSaveAs`, which takes the candidate document and a check function from PRISM. The write goes through `saveCandidateAs`, which loads the candidate into a separate `PresetSession` and calls its `saveAs`. That gives the candidate the same rules as every other copy: a new UUID, root tags and description from the panel, no Factory Library target, and unknown bytes kept. The open session and its document generation stay unchanged, so the shown match stays current after the save. The first name is the open preset name with " PRISM" after it. The candidate is always a new file. A name that exists, also the name of the open preset, makes the panel show an error, so the candidate never replaces the starting preset or another preset.

A candidate belongs to one starting preset and one stem. The controller keeps the stem file of each match next to its starting generation. When the user selects **Save As**, and again when the user submits the panel, the check compares the current editor generation and the selected stem with those of the match and confirms that the match still holds the same candidate. If either check fails, nothing is written. At the click, the panel shows the result as old. In the panel, the error asks the user to match again. **Cancel** writes nothing, and the candidate stays in **MATCH** so the user can save it later. After a save, the caption names the new preset. Mock 44 shows **Save As** before and after a save. The controller holds only a weak reference in the callbacks, so a late callback after the controller goes away does nothing.

The seventh playable slice lets the user hear the candidate next to the reference, because a score alone does not show whether the sound is right. **Play Reference**, **Play Candidate**, and **Stop** show below the change line of an Improved result. The match job renders the candidate once more after the search, because `runPrismFieldMatch` keeps only scores. The render uses the same notes, rate, and length as the match, which the result now carries in `render`. The job then sets the candidate and the stem copy to the same RMS level, so the comparison is about sound and not loudness. The extra render runs only when an audition output exists, so the match tests without one keep their render counts. Nothing plays automatically. The audio never leaves the computer and no render worker process runs.

The audio goes through a new `LivePreviewPlayer` in `LiveAudio`. After the live engine processes a block, the player writes the clip over the device output. The engine still receives its MIDI and keeps its held notes, so the live engine keeps note ownership. The live sound comes back at the next block after the clip stops. This is the pause that the spec asks for, and it needs no new device, mixer, or engine swap. The control thread owns each clip. The audio callback reads one packed atomic command and acknowledges it. The control thread frees an older clip only after the callback acknowledged the newest command, so the callback never reads freed memory and never allocates. At most three clips can wait. If the callback has not taken two earlier commands, play returns an error. A clip at a rate other than the device rate stops at once. The clip follows the output level of the user. The live engine applies that level before the preview writes its block, so the player applies `liveMasterGain` of the same level to the clip only, which is 2 × `mixerGain` of the level, as in the native engine. A level of zero gives silence, and the live output does not get the gain twice. `HostService` sets the level when the user changes it, before each play, and at each status poll, so a change during playback applies at the next block. The callback publishes the start frame of a new clip before it acknowledges the command, so a switch never reports the frame of the old clip. `makePrismAuditionOutput` resamples the 48 kHz render to the device rate with a Lagrange interpolator before it calls `HostService::playPreview`. Closed live audio gives the error "Audio output is off". The controller polls the player state with its drain timer and shows the stopped state when a clip ends or the device closes. Stop, Save As, closing the panel, a new clip, stem, or source, and a stale result all stop playback, so playback never continues for a result that the panel does not show. A switch between the two sounds reads the player position and starts the other sound at that frame. Mock 48 shows A/B before and during playback.

**Loop** is a flag of the play command, so the clip and its start frame reach the callback in the same atomic step. With the flag, the callback reads the clip from its first frame again after the last frame, also more than once in one block, and the position never reaches the end, so the stop rules above still end it. The controller keeps the Loop setting for the panel and sends it with each play. A change of Loop during playback plays the same sound again from the frame that the player reports. This is the same step as a switch, so the change needs no second atomic value and no new callback state.

The note audition actions let the user hear the candidate on other pitches, because one clip shows the sound at only a few notes, and a preset that matches one note can sound wrong a fifth or an octave higher. **Root**, **+3rd**, **+5th**, and **+Oct** show on a row below the A/B buttons when the result has A/B audio. `PrismMatchModel` carries the MIDI note of the first detected note of the clip in `rootNote`, and the panel adds 0, 4, 7, or 12 semitones from `prismNoteOffsets`. A note above MIDI 127 has no MIDI number, so its button is disabled, and the controller refuses it again. The A/B buffers hold only the clip notes, so a note needs its own render. `makePrismNoteRequest` builds it from the `render` request of the match: one note at frame 0 with the length of the first detected note between 0.25 s and 2 s, 1 s more for the release, and the seed and rate of the match. A note audition is therefore at most three seconds long, shorter than one match render. The job renders the note with the renderer of the match and the candidate document of the shown result, the same document that A/B and **Save As** use. It does not render the starting preset, because the action plays the candidate. The render uses the heavy job, the activity row, its token, and **Cancel**, like the match, so the stem, clip, and source cannot change while it runs. The job keeps the peak at or below 0.98. It does not match the level of the reference, because the reference has no note at that pitch.

The finished note plays through the same `PrismAuditionOutput` with the loop flag off and from frame 0, so it is a one-shot also when **Loop** is on, and a change of Loop does not start it again. The player replaces the A/B audio in the same atomic step as a switch, and live preview comes back after the note ends, as after any clip. When the note interrupts A/B, the controller stores the A/B frame, and the next **Play Reference** or **Play Candidate** starts there, so the note does not move the A/B position. **Stop** and every other stop rule clear that frame. A note that is still rendering must not play after the panel moved on. The controller therefore keeps the token of the note that waits to play. **Stop**, **Cancel**, closing the panel, a stale result, and every other stop rule clear that token and cancel the job, and the result plays only if its token and its candidate document are still current. A preset edit during the render makes the result old through the drain check, as for A/B. The output gives the same errors as A/B, for example when the audio output is off, and a device rate change stops the note in the player. Mock 48 shows the note row before and during a note.

The eighth playable slice lets one source keep two clips, because the spec asks for two nonadjacent clips of the same synth and the user must be able to compare their results. The panel model gets a list of clip slots and the index of the selected slot. `clipStart` and `clipEnd` stay the range of the selected clip, so the waveform keyboard path, the note times, and the single-clip flow keep their code. **Add clip** adds the second slot after the first clip is marked, and a clip chip selects a slot. A drag or Return sends `MarkClip` for the selected slot. The controller refuses a range that overlaps or touches the other clip and shows the reason, because HTDemucs and Basic Pitch must never see two passages as one input. Each clip still runs its own separation, analysis, and match with its own stem and notes, so the controller does not concatenate audio or notes and the match request keeps its one-clip shape.

The controller keeps the live state of the selected clip in the same members as before. A switch copies that state into the slot record and copies the state of the new slot back. The copy holds the stem paths, the selected stem, the note result, the match result with its candidate, its starting preset generation and stem, the leveled A/B audio, and the panel match model. This keeps the single-clip code paths unchanged and needs no job framework. A switch needs an idle panel, like the waveform and the stem chips, so one heavy worker stays active and every job result belongs to the selected clip when it arrives. **Cancel** therefore stops only the job of the selected clip, and the other clip keeps its results. The switch stops playback first, so audio from one clip never plays while the panel shows the other clip. A shown result of a slot that is not selected can become old when the user edits the editor preset. The controller compares the starting generation again when it restores the slot and shows the stale state. The Save As check already compares the candidate document of the selected match, so an open Save As refuses the write after a switch. A late save callback finds the slot that owns the candidate and stores the saved name there. The disk cache already keys stems by the exact clip frames and note analysis by the stem hash, so a new mark of the same range reuses the stem files. Mock 49 shows two clips and the empty second slot. The combined match over both clips, the automatic stem choice for the clip set, and a way to remove a slot come in later steps.

The ninth playable slice lets one match change two controls, because the acceptance preset differs from the reference in **Cut** and **R**, and the single-field match can change only one of them. A synthetic proof with the native renderer showed the order of the search. A note at C4 from 0.10 s to 0.45 s in a two-second clip comes from a preset with Filter 1 on, **Cut** at raw 0.60 (1061.86 Hz), and **R** at raw 0.11 (392.14 ms). The match starts from **Cut** at raw 0.25 (104.66 Hz) and **R** at raw 0.01 (8.20 ms). The existing **Cut** search followed by the existing **R** search from its result scores 98. A second **Cut** search from that candidate recovers both raw values exactly and scores 100. The second **Cut** search is necessary because a longer release adds filtered energy after note-off, so the best **Cut** depends on **R**. `runPrismFieldMatch` therefore runs the same pattern search three times: **Cut** from the starting preset, **R** from the best **Cut**, and **Cut** again from that candidate. Each search has the eight candidate renders of the single-field match. The second **Cut** search runs only when **R** improved, because without a new **R** it starts from the same candidate. This is the same pattern search, and it is not the CMA-ES search of Slice F.

The release changes only the sound after note-off. If the clip ends at the note, every **R** value sounds the same in the clip, and a change of **R** would be a guess. The match searches **R** only when the clip continues for at least `prismMinimumReleaseTailFrames`, 100 ms, after the last note. That length holds several 512-frame envelope windows of the tail. A shorter clip keeps the single-field search of **Cut** and the active source **Level** with eight renders, so the clip never gets an **R** change. The Cut and R candidate never changes **Level**, but a reference can differ from the preset only in level. The active source **Level** therefore searches alone from the starting document with the four renders that it had in the single-field match. It replaces the Cut and R candidate only if its loss is strictly lower, so a candidate changes at most two controls and never mixes **Level** with **Cut** and **R**. A Cut and R match thus has at most 29 renders: the starting render and `prismMaximumCutReleaseCandidateRenders`, which is 28. On the development machine, the 29 renders of a two-second clip take about six seconds of CPU time, and a four-second clip takes twice as long. If the best search reports a lower loss with no changed value, which only an inconsistent renderer can cause, the result is NoImprovement and has no candidate. Filter 1 off, as in `init MPE`, keeps the **Level** search. Each trial still goes through `runPrismMatchStep`, so a cancel or a stale revision in any of the four searches returns no candidate, as before.

The result lists the changed controls in `changes`, **Cut** first. `fieldId`, `startValue`, and `value` keep the first change, so the existing callers and the stale and save checks need no change. `PrismMatchModel` gets a second control with its old and new display values, and the panel shows it as a second change line with the same text style, below the first. The controller formats both values with the editor formatter from the starting preset and the candidate. The A/B render, the panel, and **Save As** all use the one candidate document of the result, so the audio that the user hears is the preset that the user saves. Mock 43 adds this state. The focused test renders the proof fixture and checks a score of at least 90, **Cut** within 10 percent in Hz, **R** within 50 ms, exactly two changed fields, and unchanged starting bytes. It also checks that a clip that ends 20 ms after the note gets no **R** change. A long-tail clip with Filter 1 on that differs only in **Level** gets a **Level** change and no **Cut** or **R** change. The `realhost` acceptance with two pitches stays with the full match.

The tenth playable slice chooses the stem, because the user should not have to guess which of six stems holds the synth before notes and matching can start. When a separation finishes, also from the cache, the controller starts one more heavy job with the same activity row, token, and **Cancel**. The job gets its work as a `PrismStemChooser` function, like the separator and the note analyzer, so the controller tests need no model. The app gives `choosePrismStemForClip`. It decodes the marked range of the source mix with `preparePrismSeparationInput`, the same reader that separation uses, and publishes that range without its context as `mix.wav` below the clip folder. The existing Basic Pitch analyzer then finds the notes of the mix. Basic Pitch accepts more than one pitch in a frame, and its note decoder keeps only pitches that stay above its frame threshold for at least 11 frames, about 128 ms. It therefore gives the stable pitches that this section asks for without a second pitch tracker. The cache keys the mix notes by the mix hash, so a second mark of the same range reuses the mix and its notes.

`choosePrismStem` reads the six stems with `readPrismReference`, the decoder of the match, and measures each channel of each stem in 4096-frame Hann windows with a hop of 1024 frames. It averages the band energy of the channels and not the waveforms, because a pitch in opposite polarity on the two channels sums to silence and would lose to a weaker stem. A window counts only when a mix note of at least 50 ms covers its center, so frames without stable pitch evidence do not count. For each active pitch, it adds the energy of the bins within a quarter tone of the pitch, and always the nearest bin, because the band of a low pitch can be narrower than one bin. It averages the energy over the counted windows and chooses the stem with the highest average. A loud stem without a stable pitch, such as noise or a glide, adds little energy in these bands, so a quiet stem at the target pitch wins. A louder stem with its own stable pitch is also one of the main pitches of the mix, so it can win. The chip then selects the stem that the user wants, and the combined choice over several clips gives the target more evidence. If no window counts, or no stem has energy at the pitches, the result is **Other** as an estimate. The panel keeps this difference in `PrismStemChoiceState`, and the stem caption says either that PRISM chose the stem by its energy at the clip pitches or that the choice is an estimate. The measure uses only the band of each pitch and not its harmonics, because that band separates the target from louder off-pitch stems in the tests, and harmonics of one stem can fall on the pitch of another.

The controller selects the chosen stem and starts the note analysis, so the match follows without another action. A chip click replaces the automatic choice. It sets the state to none, reuses the six cached stems, and runs no separation, as before. A cancel during the choice leaves the stems with no selection, so the user selects one. If the chooser fails, for example because the note model did not download, the error banner gives the reason, and the stems stay for a manual choice. A late result cannot replace newer state, because only the current token applies, and the controller also checks that the stems of the result are the stems that the panel shows. Each clip slot keeps its own choice, because the eighth slice never joins two clips. The design above sums the clip averages over the clip set. That step comes with the combined match, because each clip still has its own stems, notes, and match. The focused tests put a quiet A4 in Piano beside louder noise in Drums and a louder E♭4 in Guitar, which the test does not give as a mix pitch, and check that Piano wins. A stereo test gives Piano a strong A4 with the right channel inverted and Guitar a weaker A4 in phase, and checks that Piano wins with sixteen times the band energy. They also check the Other estimate without notes and with a note that is too short, cancellation, an unreadable stem, the controller flow from separation to notes, a chip that replaces the choice, a second mark of the same range, and a failed choice. A smoke test with the real Basic Pitch model imports a mix of a quiet A4, louder noise, and a louder glide, and the choice selects the A4 stem. In that run, Basic Pitch also reported a short A3 during the glide, and the A4 stem still had about four times the energy of the glide stem. Mock 41 shows the caption of the automatic choice.

The eleventh playable slice shows the PRISM job in the shell while the panel is closed, because the spec lets the user edit the preset during a job and the panel takes 390 pixels of the canvas. Without it, a closed panel hides whether a separation still runs, and the user must open the panel again to stop it. The tray is the smallest part of the full design that solves this. It shows the one active job of the controller and the result of the last job that ended. It does not add a job list, restart state, **Retry**, or progress bars, because the runner has no persisted records yet and those parts need them.

`PrismJobTray` in `ui` shows a typed `PrismJobTrayModel` with an optional current row and an optional last row, and it sends `PrismAction` values: `Cancel` and the new `CloseJobs`. The tray reuses `ListRow`, `ActionButton`, `IconButton`, and `TextLine`, so it needs no new primitive or token. `AppShell::setJobTray` puts the tray below the top bar and the preset banner at the right edge of the editor area, above the page and below a modal and Help. The shell shows it only while the PRISM button shows and no side panel shows, so the tray and the panel never cover each other. `AppShell::setPrismJobCount` shows a `StatusBadge` with the number of running jobs beside the PRISM button. The badge shows only the number, because the right top bar group has little free width. Its tooltip and accessible help say "1 PRISM job is running". If Select VST3 takes the room, the badge gets no area, and the tray header still shows the count. The tray width is `tokens::canvas::sidePanelWidth`, so it lines up with the panel that it replaces.

`PrismController` builds the tray model from the same `activeJob_` that drives the panel activity row, and it publishes the tray and the badge in the same step as the panel. One source of truth means that the badge, the tray, and the panel cannot disagree about which job runs. **Cancel** in the tray sends `Cancel` with the job ID. The controller cancels only when the ID matches the active job, through the same path as the panel **Cancel**. This matters because the controller starts the stem choice, the note analysis, and the match as soon as the earlier job ends. A click that arrives after the end would otherwise stop the next job. A mouse click on the tray **Cancel** sends the ID of the job that showed when the button went down, because a job can end and the next one can start while the user holds the button. A key press or an accessibility press has no mouse down, so it sends the ID of the job that shows. The panel **Cancel** sends no ID and keeps its behavior. The last result comes only from the terminal outcome of the current token in `applyOutcome`, or from the active local import in `apply`, so a late or dropped result never replaces a newer one. The controller classifies the result after its stop rules. A note failure that waited in the inbox after **Stop**, **Cancel**, or closing the panel is therefore **Stopped**, and a note failure that the user did not stop is **Failed** with its reason. Closing the panel does not cancel a job. Closing the panel still stops a note that renders for playback, and the tray shows that note as **Cancelling** and then **Stopped**. The close button of the tray sets a flag that the next job start or job end clears, so the user can hide the tray without losing the next result. The result stays in memory only, so a restart shows no tray. The focused test holds a fake separation, closes and opens the panel, checks that the job runs, cancels it from the tray, and checks that a Cancel with the old ID does not stop the next job. It also checks a completion and a failure while the panel is closed. Mock 75 shows the running and the cancelling states with the badge.

The twelfth playable slice opens a completed candidate in the editor, because the user wants to play and adjust the candidate with the real controls before a save, and the sixth slice could only save it unseen. **Open Candidate** beside **Save As** sends `OpenCandidate`. The controller runs the same `candidateCurrent` check as **Save As**, so a result from an older editor preset or from another stem never opens. The app gives the controller a `PrismCandidateEditor` with three functions that `EditorController` implements, so the controller does not use the editor session directly.

The editor must give the earlier preset back exactly. `restoreDocument` cannot do that, because it keeps only one document and a digest. A preset with unsaved edits loses its saved bytes, and an upgraded older file loses the exact bytes that an unedited Save writes back. `PresetSession::snapshot` therefore copies the document and the full file state: the path, the source, the saved bytes and digest, and the exact bytes and version of an upgraded older file. `restoreSnapshot` puts all of it back. It advances the session revision and the document generation like every other replacement, and it never sets an older revision again, so an old edit plan or an old PRISM result cannot match the restored document. `PresetCandidate` in `PresetSave` keeps the snapshot, the session revision of the draft, and the document generation right after the open. It opens the candidate with `newFromTemplate`, which makes a pathless draft. An edit keeps the revision, so the candidate owns the editor while the revision matches. Every other replacement, such as Open, New, a browser load, or a host restore, changes the revision and ends the ownership. While a candidate owns the editor, a second open is refused, and the editor asks the user to save or discard the first candidate. A replacement would lose the edits of the first candidate without a prompt, for example after the user matches another clip.

Each open gives an attachment number, and the panel keeps it with the result of its clip. **Discard** sends that number, and `discardCandidate` restores the earlier preset only while that attachment owns the editor. If the document generation changed after the open, the user edited the candidate, and a prompt asks first. The check runs again after the prompt, because a navigation can happen while the prompt shows. The drain timer asks the editor if the attachment still owns it, and the panel shows the result as old when it does not. **Discard** therefore never shows for a candidate that the user saved or left. The open candidate gets no match updates, pins, or job records in this slice.

Save and navigation reuse the existing editor flows, so the candidate needs no second save path or prompt. While the candidate owns the editor, **SAVE AS** in the top bar and Save of the pathless draft open the same panel with the earlier preset name and " PRISM". The panel treats the draft like the candidate of the sixth slice and refuses a name that exists, also the name of the earlier preset, so it writes a new file only. The write goes through `saveCandidateAs` with the current edited document, which writes it from a separate session with a new UUID. `PresetCandidate` restores the earlier preset only after the write succeeds, so a failed write keeps the draft and its edits. `continueAfterUnsaved` asks about the candidate first. **Save** and **Discard** go back to the earlier preset, and the navigation then runs through the normal check of that preset, so its unsaved edits are never lost. **Cancel** keeps the candidate. Mock 76 shows **Open Candidate** and the opened state.

The focused tests cover an edited earlier file that keeps its outside-change check after the restore, an edited candidate with refused and successful writes, an unedited older preset that keeps its exact bytes, a late restore after a navigation, the unsaved dialog with Cancel, Discard, and Save, **SAVE AS** of the draft, and the controller gate and **Discard** for the current attachment only.

### Slice H: Editor markers and help

Branch `ui/prism-editor-markers`. A Claude Opus 5.5 agent adds changed and pinned markers to the real controls. It connects the tooltip and Help strip to the new reason source and adds the typed focus target.

Tests: Select a change on another page and focus its control. Keep a manual value pinned across updates. Check that the tooltip and Help strip show the same reason.

### Slice I: App integration and acceptance

Branch `app/prism-workflow`. Depends on B, F, G, H, and the [preset library save flow](../specs/PRESET_LIBRARY.md#edit-and-save). Connect the panel and editor to the job sequence. Add the architecture entry and Changeset.

Tests: Mark clips to start the full job sequence. Change the stem during analysis and reject results from the old choice. Cover local import, permitted YouTube download, and live editing during a job. Stop or discard a match, and save a result. Check offline replay, cache deletion, and the original file hashes.

## Not in this release

PRISM 0.2.0 matches short clips with built-in Wavetable and Noise sources. A later phase can add Sampler and Granular sources, external assets, and expression capture. Neural preset prediction, full-song separation, cloud processing, and an in-app YouTube browser are outside this release.
