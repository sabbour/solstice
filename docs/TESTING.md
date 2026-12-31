# How Solstice tests and proves behavior

This page explains how Solstice shows that a change works, from a unit test on a developer computer to a sound comparison with Equator2 on a real host. It tells you which layer proves which claim, which numbers decide a result, where the evidence goes, and when an issue can close. The feature specs and phase designs own the detailed contracts. This page connects them into one path and links to each owner.

## Why the proof has layers

Solstice makes three different kinds of claim. A preset claim says that Solstice reads and writes the exact Equator2 bytes. A host claim says that the patched ROLI Studio Player VST3 accepts a preset and plays it. A sound claim says that the native Solstice engine plays a preset like Equator2. Each claim needs different evidence, and one kind cannot replace another.

The layers go from fast and portable to slow and local. Unit tests run on every pull request with generated inputs and no ROLI software. Frozen fixtures pin the exact inputs of every comparison. Real-host runs use the installed ROLI plug-ins on one computer and record scalar results in Git. The audio of those runs stays on that computer.

| Layer | What it proves | Where it runs |
| --- | --- | --- |
| Unit and CTest | Parser, compiler, DSP stage, UI contract, recovery, and report logic | CI and every developer computer |
| Frozen fixtures | The exact preset bytes, MIDI, and settings of each case | CI checks the hashes |
| Differential campaign | Native sound against Equator2 for the same case | Local computer with Equator2 |
| Real-host field proof | Readback, clamp, and audible change for each editable field | Local computer with Studio Player |
| Host acceptance | The complete host path on a clean checkout | Local computer with both ROLI apps |
| Installed preset audit | Native load, bytes, assets, and render of installed presets | Local computer with the ROLI library |

## Unit and CTest tests

Each module has one doctest executable that `solstice_add_test` adds in `tests/<module>/CMakeLists.txt`. The modules are `app`, `editor`, `host`, `plugin`, `preset`, `setup`, `soundpacks`, `synth`, `ui`, and `win`. CTest runs each executable as one entry with the same name as its target.

These tests use generated inputs and project fixtures. The `preset` tests prove byte-identical no-op saves, one-span edits, and rejection of invalid input. The `synth` tests feed generated pulses and notes to each DSP stage. They compare a fresh rack with a reset rack, compare irregular block splits with one continuous timeline, and require finite output with no callback allocation. The [testing section of the architecture](ARCHITECTURE.md#testing-and-ci) lists the coverage for each module.

The comparison logic has its own portable tests. `DifferentialMetricTests.cpp`, `DifferentialCampaignTests.cpp`, and `DifferentialArtifactTests.cpp` run inside `solstice_tests_host` without the reference plug-in. They prove that a changed sample, a missing repeat, or a wrong case order fails the comparison. The Python tests `test_parity_report.py`, `test_parity_ledger.py`, and `test_preset_audit.py` do the same for the report, the ledger, and the audit tools.

Some entries need local software. CTest skips an entry labeled `realhost` unless `SOLSTICE_REAL_HOST=1`. The `localassets` entries also skip when the ROLI assets are absent. A skipped executable returns 77. Tests that open desktop windows run only when `SOLSTICE_DESKTOP_TESTS=1`. CI sets that variable and reports the `realhost` entries as skips.

The `GLOBAL scrim shows the dialog topic on a deterministic pointer move` case uses a deterministic pointer peer. It does not move the cursor or depend on other desktop windows. The `GLOBAL scrim handles a native Windows pointer move` case is a separate real-pointer check. With `SOLSTICE_DESKTOP_TESTS=1`, set `SOLSTICE_NATIVE_POINTER_TESTS=1` to run it. Without that opt-in, doctest reports the check as skipped. Do not pass `--no-skip` to the ordinary desktop suite because that option runs the skipped native case without the opt-in. An explicit native run needs an unlocked and unobstructed desktop. It fails with a precondition message if `WindowFromPoint` does not return the exact test window.

Two executables are not CTest entries. `solstice_tests_ui_gallery` compares UI snapshots during development. `solstice_tests_host_differential` runs the real-host campaigns. CTest runs only its frozen fixture check, as the `host_effect_matrix` entry.

## Frozen preset fixtures

The synth audit plays all 121 presets saved by Equator2 with generated assets. The four generated route-index files are separate parser inputs. The audit plays MIDI note 60 at velocity 100 for 8,192 frames, then renders 4,096 release frames at 48 kHz. Only the Source 1 off and minimum level presets must be silent. For `r03-slot2-chorus-to-empty`, the audit sets the inactive `LFO 1:0` to `Effect 2:13` route weight to zero. Both channels must match the original samples exactly.

A comparison means nothing if its input can change after the result. Thus every differential case starts from a frozen fixture. The fixture records the preset UUID and SHA-256, the slot order, power, routing, setting values, MIDI, and render format.

The [effect manifest](../test-data/equator2-2.0.11/evidence/equator2-differential-effects/equator2-effect-fixtures.jsonl) holds 556 cases: 477 family cases and 79 rack cases across 146 settings. Each effect case uses the built-in Pink Noise source and no asset file. The `host_effect_matrix` CTest entry rebuilds all 556 presets from their recipes and compares each hash with the manifest. A recipe change that alters one byte fails CI.

The [42-case foundation report](../test-data/equator2-2.0.11/evidence/equator2-differential-symmetric-42.json) freezes the outcome of each foundation case. The [export batches and structural fixtures](../test-data/equator2-2.0.11/evidence/README.md) freeze the Equator2 exports that prove the bytes of each field and each structural edit. `tools/repo/checks.ps1` checks each structural fact against the export bytes.

The native compiler accepts some frozen cases and rejects others. A compile result is not a sound result. A rejected case has no comparison, and an accepted case still needs its render proof.

## Render both engines the same way

The [differential parity design](design/differential-parity.md#render-both-engines-the-same-way) owns the render contract. Both engines get the same timeline, so a difference in the result comes from the sound and not from the harness.

Each render uses a fresh engine instance. Both engines process stereo audio at 48,000 Hz in blocks of 512 frames. Both process 4,096 frames of pre-roll before the case MIDI starts. At frame 512, both get the same MPE setup: a lower zone with 15 members, a 48-semitone member bend range, and a 2-semitone master range. Equator2 gets a stopped play head at 120 BPM in 4/4 time.

The harness records the latency of each Equator2 render. Solstice has zero latency. The analysis starts after the pre-roll and that latency, and it always covers 98,304 frames. A latency outside 0 to 4,096 frames blocks the case.

A full campaign also renders a fixed Wavetable anchor before the first case, after every 10 cases, and after the last case. Equator2 loads assets and fills caches during a batch, so its output can change with load history. The spread of each metric across the anchors measures that change and enters the tolerance.

A case is `blocked` when the harness cannot compare it. A missing asset, a rejected state, a changed hash, a wrong render length, a stale readback, or different repeat counts block a case. A blocked case is not a match and not a mismatch.

## Isolate one stage with the same input

An end-to-end comparison sends the native Pink Noise source through the native routing and rack. The two noise sources are independent, so a small source difference reaches every effect case. An isolated comparison removes that difference and tests one effect stage alone.

The isolated proof renders Equator2 with the effect at zero `Dry / Wet`, or with an empty rack. It feeds those exact samples to the native rack. Before the comparison, the harness requires equal latency, matching source and routing readback, and a dry input that matches the empty-rack control exactly. If the input identity is unknown, the isolated comparison is blocked.

The zero-mix row proves the dry path. It must match the native empty rack sample for sample. The wet rows prove the transfer of each setting. The residual of a wet row is the largest stereo RMS of the aligned Equator2 output minus the Solstice output across all repeat pairs.

An isolated pass and a filtered pass do not replace the end-to-end run or the full foundation sweep. The [foundation design](design/phase-7-foundation.md#isolate-a-suspect-effect) owns this rule.

## Repeat each render three times

The current family gate renders every case three times on each engine. Each repeat uses a fresh instance. The earlier Compressor and Simple Delay runs used two repeats. The foundation sweep uses two pairs for the Wavetable and Sampler cases, three pairs for each other case, and two pairs for each anchor.

Solstice must repeat exactly. The harness compares every native sample of the full render across the repeats, including noise and granular sources. One different sample fails determinism and gives a `mismatch`, whatever the metrics show.

Equator2 does not always repeat exactly. The repeat gap of an engine is the largest stereo RMS difference between its first render and each later render. The reference gap measures the real variation of Equator2. The strict tolerance adds both gaps, so a noisy reference does not count against Solstice.

## Decide a result

The harness measures a fixed feature set for each case: output, mid, and side RMS, peak, octave band shape, envelope, gesture response, onset, and window statistics. The [outcome rules](design/differential-parity.md#decide-the-case-outcome) give the formulas. The levels are in dB, and onset is in frames.

### Strict

A strict result requires each metric to stay inside its tolerance. The tolerance adds the repeat spread of both engines, the load history of both engines, and a fixed floor. The floor is 0.05 dB for levels and gesture response, 0.25 dB for shapes and stereo ratios, and 64 frames for onset. An isolated strict result also requires a residual of at most `1/32768` plus the two repeat gaps.

### Close

The close check is the current acceptance gate for an effect family. It accepts the small differences that two independent DSP implementations make, and it still rejects a wrong sound. A close result requires all of these conditions:

- The isolated residual `R` is at most `max(1/32768, 0.0316 × A)`, where `A = 10^(outputRmsDb.equator2 / 20)`. The factor `0.0316` is −30 dB relative to the reference RMS.
- The absolute `peakDb` difference is at most 0.5 dB.
- The absolute `sideRmsDb` difference is at most 0.5 dB.
- Each audible control moves the Solstice output in the same direction as Equator2.
- Every measurement is present and finite. A NaN, an infinite value, or a missing value blocks the result.
- Native repeats are sample-equal, and the zero-mix row matches the native empty rack exactly.

The close limit has no repeat multiplier and no override for one case ID. The end-to-end run has one more close rule. A row can still close when at most two fixed metrics fail and each failure stays inside a measured native-source limit. The limits are 2,048 frames for `onsetFrame`, 3 dB for `sideToMidDb`, and 1.5 dB for `softLevelDb`. The row keeps a record of each failed metric.

The report keeps the strict result next to the close result. A strict miss stays visible as scalar evidence even when the family passes close. The [Phaser acceptance](design/phase-286-effects.md#phaser-acceptance) and [Noise Gate design](design/phase-320-noise-gate.md) show both results for each row.

### Exact

An exact result compares both channels sample for sample, with no gain correction and no search for a better alignment. Solstice repeats must be exact. Agreement between the two engines is exact only for transparent rows, such as zero mix against the empty rack. A close result never establishes exact agreement.

### Case outcomes

The harness gives each case one outcome and checks the conditions in this order:

| Outcome | Meaning |
| --- | --- |
| `blocked` | The case did not produce a valid comparison. |
| `mismatch` | Native repeats differ, only one engine is silent, or a metric is outside its tolerance. The report names the first failed metric. |
| `silence-pass` | Both engines are silent in every render. |
| `metric-pass` | All metrics are in tolerance. |
| `audible-pass` | All metrics are in tolerance, and an Equator2 control case shows that the edit changes the sound. |

A `silence-pass` shows only that both engines are silent. It gives no credit to a field. A `metric-pass` shows a match without proof that the setting does something. Only an `audible-pass`, or a close row with a same-direction audible control, proves that Solstice follows a setting.

The tolerances and limits are fixed before a run. A failure does not close because of a change to a tolerance or to the probe after the result.

## Prove each editable field on a real host

The 458 field IDs in the preset schema have one row each in the [parity ledger](../test-data/equator2-2.0.11/evidence/parity-ledger.csv). `tools/schema/parity_ledger.py` generates the ledger and rejects a missing, duplicate, or unknown row. Case coverage alone leaves a field unproven. A field claim needs one actual value change in an active context and an audible reference control that moves for that change.

The current `host-vst3.json` comes from PR #355 at merge commit `c77c6b025fb0ad78fd0cdfed43ca11285ea684e4`. It covers the same 452 field IDs and ROLI Studio Player VST3 identity as the predecessor run. The predecessor run at `c77c6b02^` reports 420 passed fields and 32 failed fields. It used the older probe and contexts. The current run reports 451 passed fields, one excluded field, and zero failed fields. Treat the older 420/32 result as historical only. The ledger keeps both fields and evidence status at the result of the current run.

The `real host proves all editable fields` test in `tests/host/RealHost.cpp` checks the editable fields against the patched Studio Player VST3. It reads the field ranges from `preset-schema/2.0.11.field-values.json` and the render contexts from `preset-schema/2.0.11.field-contexts.json`. `src/host/FieldProof.cpp` then runs three checks for each field.

Readback writes the minimum, the maximum, a legal interior value, and each choice, and it requires the host to return each value. Clamp writes one step above the maximum and requires the host to return the maximum. Render loads a context that makes the field active and renders the field at its minimum and at its maximum. The stereo difference between the two renders must exceed four times the repeat-load noise of that context. Two loads of the same context measure that noise.

[#219](https://github.com/sabbour/solstice/issues/219) tracks the fields without an audible render result. A field that passes readback and clamp but has no render change stays open. It needs a context in which the reference sound changes.

### Measure hosted portamento

`solstice-vst3-probe` uses 512 frames per block by default. To compare callback sizes, run the same command with `--block-size 128`, `--block-size 256` and `--block-size 512`. Use separate state and WAV paths for each run. Keep the preset, tempo and absolute `--note` frames fixed. The block size applies to all loads in one process. `--render-frames` sets the total WAV length.

Run `python tools\vst3-probe\global_controls.py --work <new-folder>` with the Release probe. Use a folder outside the repository. The probe checks both mono modes with overlapping notes 60 and 72. A positive tempo sets a stopped playhead. By default, each case starts a new process.

Add `--clock-sequence` to measure tempo changes in one Studio Player instance after the voice checks. Each step reloads the same Mono Legato settings with a new UUID. The first step has no playhead and expects 120 BPM. The probe supplies 93.5 BPM, removes the playhead, supplies 145.25 BPM, removes the playhead again and restores 93.5 BPM. Each step without a playhead after a valid tempo must keep the previous rate.

Use `--running-clock-sequence` instead to keep one playhead and one preset throughout the six glides. The stopped playhead starts without a tempo, then supplies 93.5 BPM. Playback starts at 93.5 BPM, changes to 145.25 BPM, loses the tempo and returns to 93.5 BPM. Check `running-clock.steps` in `summary.json`. The first glide must match 120 BPM. The glide after tempo loss must keep 145.25 BPM.

For a custom sequence, repeat `--transport FRAME running|stopped BPM|none` on one probe render instead of `--tempo`. Start at frame zero and use increasing block boundaries. `none` clears the VST3 tempo flag. Sample time continues, and the host omits the beat position throughout the sequence.

In `summary.json`, `rampSeconds` measures the octave time from the slope between MIDI pitches 63 and 69. `rampOffsetSeconds` gives the time where that line crosses pitch 60, relative to note-on. The actual pitch starts to change before that point. The probe compares the slope with the [free or synced duration](specs/SYNTH_ENGINE.md) to within one 10 ms measurement step. At zero Duration, the pitch must settle within half a pitch window.

### Global control reference

For #692, compare the init MPE variants in `global_controls.py` with Equator2 VST3 2.5.2 at 48 kHz and 512 frames per block. Check the preset UUID, parameter values and modulation connection in the component state before each render. The stored values matched readback in these cases. The table gives the measured octave ramp in milliseconds, except for FX MOD.

| Control | Stored value and readback | Equator2 | Solstice |
| --- | --- | ---: | ---: |
| Portamento | Mono Retrigger, Duration 0.25 then 0.5, Sync off | 157.453 / 1249.991 | 157.200 / 1249.993 |
| TIME SYNC | Duration 0.5, Sync 0 then 1 at 120 BPM | 1249.991 / 333.360 | 1249.993 / 333.357 |
| TEMPO | Sync 1, host 60 then 120 BPM. `MasterClock` kept Mode 1 and UserBpm 120. | 666.647 / 333.360 | 666.667 / 333.357 |
| FX MOD | Effect Modulation Mode 0, 1, 2, 3 | 2.759 / 0.614 / 11.165 / 2.840 | 2.803 / 0.617 / 11.209 / 2.864 |

The FX MOD values are raw float RMS before clipping. Route `Strike 1:0` to `Effect 1:118` with weight 0.5 and use the three `FX_NOTES` strikes. The signal exceeds full scale. Do not compare these numbers with a 16-bit WAV.

For the Retrigger fade, set Duration to `0.18420157493201936` and turn Sync off. Play notes 60 and 72 at frames 4800 and 28800. Shift each note independently by 0 or 256 frames. First confirm that a repeated render matches. With the second note fixed, changing the first note changed the first 48 frames of the transition in both engines. The samples within each engine then matched through 200 ms. This checks the outgoing voice, not the onset of the new attack.

In the four shifted pairs, the first nonzero sample of the incoming attack was at frame 128 after the key change in both engines. The RMS error over frames 48–255 fell from 0.061465 to 0.000057. Change the glide time to 64 and 65 frames to check the transition from a 64-frame wait to a 128-frame wait. Repeat with the same pitch and with zero glide time. Neither control should add the glide wait.

### Equator2 clock reference

For #717, use the same six glides in Equator2 VST3 2.5.2. The component stores `MasterClock` beside `EQUATOR_PRESET` in `Eq2CoreState`. Set `Mode` to `0` and `UserBpm` to `101.0` once. Run the sequence. Change only `Mode` to `1`, repeat the sequence, then return to `0` and repeat it. Save each mode after the render. Open each state in a separate fresh instance and repeat the sequence without changing the clock.

At 48 kHz with 512-frame blocks, mode `0` used 101 BPM throughout (396.110 ms per octave). Mode `1` followed the host. It kept 145.25 BPM during tempo loss (275.430 ms) and recovered to 93.5 BPM (427.852 ms). On the same instance it already had 93.5 BPM from the preceding run. In a fresh instance it started at 120 BPM (333.381 ms). Both saved states restored byte for byte, including `UserBpm` at 101. The saved user tempo does not report the current external rate. Check the displayed rate separately in the editor.

## Run host acceptance

Host acceptance proves the complete host path on one computer before a host change merges. Run `./tools/host-acceptance.ps1` from a clean tracked checkout. The script examines the ROLI binaries and their backups, builds the CMake preset, and runs the two `realhost` CTest entries in one process. It then asks for the Equator2 result and the patched Studio Player result.

The report status is `pass` only when every prerequisite, every test, and both desktop app checks pass. A missing prerequisite, a skipped test, or a missing app result gives `incomplete`. A change to a tracked file during the run fails acceptance. The [build section of the contributor guide](../CONTRIBUTING.md#local-host-acceptance) gives the parameters.

## Audit the installed presets

A frozen fixture proves one generated preset. The installed audit proves the native path on the real Factory Library and Soundpacks under Public Documents. [Build the native runner](../CONTRIBUTING.md#local-preset-compatibility), then run `python tools\preset_audit.py`.

The audit upgrades older formats in memory. It compares the clean session bytes and digest with the installed file before compilation and active asset resolution. The audit never writes to an installed file.

The native processor plays MIDI note 60 at velocity 100 on channel 1 at 48 kHz. Note-off occurs at frame 48,000. The audit measures 96,000 stereo frames, including the last 256 frames of the release. Every sample must be finite. The peak and RMS must exceed zero. If no sample of the base render exceeds one 16-bit step (1/32768), the audit plays the note again with Press and Slide at 64 from the note-on. A plain note of Crickets FX is silent in Studio Player too, and Press and Slide make it sound in both engines. If that render is also below the step, the audit repeats the plain note with all five performance controls at 0.5. Each row records the input that made the sound in `renderInput`. The report rejects incomplete results and keeps the first failure for each path.

An effect issue names the installed presets that must pass, such as **Big Trance Stack** for Phaser and **Sychronized** for Flanger. `--render-name` audits one exact name. The audit counts files, not unique names. The [audit summary](../test-data/equator2-2.0.11/evidence/preset-audit.md) records the first failures by cause.

## Bind each result to its inputs

A result is valid only for the exact source, runner, reference, and inputs that made it. Each campaign run records the full source revision, the dirty state, the manifest hash, and the SHA-256 of the built runner. Each case and anchor records the reference plug-in, its version, and its SHA-256. Each case also records the preset hash, each asset hash, the MIDI bytes and frames, and the latency of each render.

Each render has two hashes. The full-render hash covers the complete output. The payload hash covers the trimmed WAV data that a listener hears. The index records the run sequence from 1 through N and the pair count of each row. `parity_report.py` checks each payload hash and each count, and it stops at the first difference.

An acceptance run requires a clean source tree. A run from a tree with uncommitted changes gets the `-dirty` suffix, and the validators reject it as proof. A proof validation error writes no MP3 copy and no public bundle, but it keeps the local WAV report with the first error.

## Keep the audio local

Git keeps scalar evidence, hashes, commands, and report counts. Audio, reports, and debugger captures stay on the local computer, outside Git. Do not commit, upload, or publish a WAV file, an MP3 file, or a `public` bundle.

`parity_run.py` writes each run to a new folder `<UTC time>Z-<Git revision>` under `%USERPROFILE%\Documents\SolsticeParityWavs`. If the folder exists, the run stops before the first render. Thus a later run cannot overwrite earlier evidence. The folder holds `campaign.json`, `index.json`, `report.html`, and one subfolder for each case or anchor with its aligned 32-bit float WAV pairs.

ffmpeg writes a 320 kbps MP3 copy of each WAV file for the report players. The plots and every measured value come from the float WAV files. The `public` folder holds only generated noise rows with no asset file. It is safe to show, but it stays local too.

Other tools use their own local roots. The isolated transfer campaigns write under `SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT`. The `solstice-dsp-parity` skill writes under `~\SolsticeLocal\Parity`, and the `vst3-dsp-trace` skill writes under `~\SolsticeLocal\Blocks`. Host acceptance writes to `build\<preset>\host-acceptance`, and the audit writes to `build\x64-release\preset-audit`.

## Prove that PRISM works offline

PRISM keeps audio on the computer, and it must work without a network after its models download. Spec acceptance 10 asks for proof of both rules. `tools\prism\offline-check.ps1` gives that proof with the opt-in smoke test `PRISM separates, finds notes, matches, and plays a local file from the cached models` in `solstice_tests_prism_note_analysis_smoke`.

Accept the [MuScriptor Small terms](https://huggingface.co/MuScriptor/muscriptor-small) and save a Hugging Face read token in Settings. Enable Windows Sandbox. The first run downloads HTDemucs and MuScriptor Small. The script lists the remote TCP addresses of the test process and its worker. Each download uses an HTTPS GET without a request body.

The script copies the models and CPU runtime to a new cache. It runs the test again in Windows Sandbox with networking disabled. That run imports a local WAV file, separates it, chooses the stem, and finds the notes. The native field matcher starts from the init preset because the sandbox has no factory library. If the score improves, the test plays the reference and candidate. It also checks that the source file and the starting preset keep their bytes. The run folder stays under `%USERPROFILE%\SolsticeLocal\prism-offline`.

```powershell
.\tools\prism\offline-check.ps1 -Preset x64-release
```

## Read the #237 status table

[#237](https://github.com/sabbour/solstice/issues/237) keeps one status comment for the parity work. Its effect table has one row for each family:

| Column | Meaning |
| --- | --- |
| Frozen cases | The number of family cases in the frozen manifest. |
| Pass | The rows that pass the family gate in the latest full family run. Some rows split isolated and end-to-end counts. |
| Mismatch | The rows that fail a metric or determinism in that run. |
| Blocked | The rows without a valid comparison in that run. |
| State and next step | The merged pull request, the closed issue, and the next action. |

A dash means that no full family result exists. A focused pass on one case leaves the family unproven, so its row keeps the dash. Each case records `close-pass`, `close-fail`, or `blocked`. The table counts only full family runs from a clean revision.

The Foundation and Field ledger rows have the same rule. The Foundation row needs one clean run with 48 rows and 136 pairs. The Field ledger row counts real-host render checks, not linked cases.

## When an issue closes

An effect family issue closes when one clean run of the merged code meets every condition in its design. In the current families, these conditions are:

- Every frozen case passes the close gate in the isolated run, and native repeats are exact.
- The zero-mix row matches the native empty rack exactly.
- If the design requires an end-to-end run, that run has no mismatch and no blocked row.
- Each sound setting has an audible control that moves Solstice in the same direction as Equator2.
- The named installed presets pass the audit.
- The lane, reset, block-split, and allocation unit tests pass.

An issue stays open for a focused pass, a mismatch, a blocked row, a dirty run, a missing control, or a missing installed result. It also stays open when it passes only after a change to a tolerance. Use `Part of #<issue>` in a pull request that adds evidence without meeting every condition. Use `Closes #<issue>` only when the pull request meets them all.

#237 closes only after the source, routing and filter, effect, and modulation trackers ([#271](https://github.com/sabbour/solstice/issues/271) to [#274](https://github.com/sabbour/solstice/issues/274)) meet acceptance. The installed preset tracker [#286](https://github.com/sabbour/solstice/issues/286) and the field proof in #219 must also pass. The Foundation sweep needs one clean run with 28 audible passes, 13 metric passes, one silence pass, no mismatch, and no block.

If you find a problem outside the current slice, open a separate bug issue. Do not hide it in a status count.

## Reproduce the representative commands

Run these commands from the repository root. The real-host commands need the x64 Release build and the installed ROLI software.

Build and run the portable tests:

```powershell
./tools/dev.ps1 all -Preset x64-debug
./tools/repo/checks.ps1 -Base origin/main
```

Run the synth, host, and frozen fixture tests on the Release build:

```powershell
./tools/dev.ps1 configure -Preset x64-release
./tools/dev.ps1 build -Preset x64-release
ctest --preset x64-release -R '^(solstice_tests_(synth|host)|host_effect_matrix)$'
```

Run the full foundation campaign, then one effect family:

```powershell
python tools\differential\parity_run.py
python tools\differential\parity_run.py --filter "Room Reverb" --no-web-audio
```

Run all 11 modulation route pairs and check their close responses:

```powershell
python tools\differential\parity_run.py --filter modulation-274 --no-web-audio
python tools\differential\modulation_close.py <run folder>
```

Compare the same zero-depth FM preset at Macro 1 values 0 and 1. Source 2 modulates Source 1 without a direct send.

```powershell
python tools\differential\parity_run.py --filter modulation-398-group-fm-zero --no-web-audio
```

The `modulation-398-route-*` pairs give one Equator2 control and active pair for each #398 route group that had only native tests. Run one pair at a time. In a run of all 11 pairs, two Equator2 renders were 3.5 dB louder than the same pairs in their own runs.

```powershell
python tools\differential\parity_run.py --filter modulation-398-route-envelope2-attack --no-web-audio
```

The `modulation-629-*` cases play the four envelope modes, ADS-R, ADR, ADADR, and ADS-PR, with Pluck Off Level and Pluck Off Width. The `amp-*` cases use the Amp Envelope. The `env2-*` cases route Envelope 2 to Source 1 Level. Each mode uses the ADS-R case of its envelope as its control. Equator2 sometimes renders the same case 1.8 dB louder with a wider spectrum. Check that both Equator2 repeats have the same peak before you compare a run.

```powershell
python tools\differential\parity_run.py --filter modulation-629 --no-web-audio
python tools\differential\modulation_close.py <run folder>
```

Run the isolated Flanger transfer proof and its end-to-end proof:

```powershell
python tools\differential\parity_run.py --isolated --no-web-audio
python tools\differential\parity_run.py --filter flanger --no-web-audio
```

Run one isolated transfer campaign directly, then validate an isolated Phaser run:

```powershell
$env:SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT = Join-Path $env:USERPROFILE 'SolsticeLocal\Parity'
Remove-Item Env:\SOLSTICE_DIFFERENTIAL_FILTER -ErrorAction SilentlyContinue
.\build\x64-release\tests\host\solstice_tests_host_differential.exe '--test-case=run isolated Noise Gate transfer campaign'
python tools\differential\parity_run.py --validate-phaser-isolated <run folder>
```

Write the report again for a run folder, or compare the delay close limits:

```powershell
python tools\differential\parity_report.py <run folder>
python tools\differential\delay_close.py <run folder>
```

Check the field ledger and run the real-host field proof:

```powershell
python tools/schema/parity_ledger.py --check
python tools/schema/parity_ledger.py --summary
$env:SOLSTICE_REAL_HOST = '1'
.\build\x64-release\tests\host\solstice_tests_host_realhost.exe '--test-case=real host proves all editable fields'
```

Run host acceptance and the installed audit:

```powershell
./tools/host-acceptance.ps1 -Preset x64-debug
python tools\preset_audit.py
python tools\preset_audit.py --render-name Sychronized
```

For a Model or Grain Delay change, use the [delay parity skill](../.github/skills/solstice-dsp-parity/SKILL.md). It runs one filtered case and its first-echo, waveform, peak, and side checks before the 82-case regression. For a writer trace of one effect block, use the [DSP trace skill](../.github/skills/vst3-dsp-trace/SKILL.md).
