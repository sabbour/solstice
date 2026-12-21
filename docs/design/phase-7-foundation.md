# Phase 7 design: complete the foundation sweep

Issue: [#237](https://github.com/sabbour/solstice/issues/237). Spec: [Foundation sweep](../specs/SYNTH_ENGINE.md#foundation-sweep). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

The local report lets a developer hear the same passage in Solstice and the reference after an engine change. It shows whether a difference starts with the input, the loaded state or the sound. A developer can replay a blocked row without mistaking a completed recording for a pass.

## Starting point

The [symmetric run](../../test-data/equator2-2.0.11/evidence/equator2-differential-symmetric-42.json) at `f61142b0` supplies the frozen inputs and expected case outcomes. The [integrated run](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#active-workstream) `20261215-082005Z-e258ea21e367-dirty` produced all 48 rows and 136 pairs. The totals exclude the six anchors:

| Run | Audible | Metric only | Silence | Mismatch | Blocked |
| --- | ---: | ---: | ---: | ---: | ---: |
| Symmetric reference | 28 | 13 | 1 | 0 | 0 |
| Integrated diagnostic | 25 | 15 | 1 | 0 | 1 |

`global-master-level` stopped at `reference-readback`. A metric pass there changes the totals to 25 audible, 16 metric and one silence pass. That still leaves a net loss of three audible passes. The totals do not identify the changed cases.

Compare both reports by case ID, control ID, reference hash, input hash, metric difference and tolerance. If the local diagnostic is absent, reproduce the comparison against the frozen run. Keep each unexplained change open.

## Keep the foundation inputs fixed

At `c4a391ea`, `DifferentialCampaign.cpp` contains 43 cases. The unfiltered `selectedManifest()` in `DifferentialProof.cpp` selects all of them. The extra Pink Noise case, `modulation-amp-envelope-attack-slope`, adds three pairs and moves the final anchor to position 43. The Python validator still expects the original 42.

Keep the 43-case catalog and its Amp Envelope regression. Select the foundation by the ordered IDs in `parity_run.py` and the frozen report. Give Attack Slope a separate focused selection with `modulation-amp-envelope-output` as its control. Validate both selections in C++ and Python. Both selectors must reject missing or duplicate IDs. A new catalog entry cannot enlarge the default sweep.

Each case keeps its preset UUID and SHA-256, source type, active slots, sends, routes, performance values and ordered MIDI bytes at absolute frames. Match each resolved asset by role, ID and SHA-256 before rendering. A case name cannot identify the sound. For example, `source-granular-textures` uses the controlled `t03` instrument, not the instrument that its name suggests.

| Input | Required identity |
| --- | --- |
| `source-wavetable-digital` | Table `51e4c29db49544c3970d13482978978b` and MIDI note 36 |
| Sampler and Granular | Instrument `cb273f52-b8b0-4a0b-af1f-beb53bfba576` and all 43 audio hashes per case |
| Noise | The specified White, Pink or Crackle source, its settings and an empty asset list |
| `anchor-wavetable-default` | The same default Wavetable preset, asset and velocity sequence at positions 0, 10, 20, 30, 40 and 42 |

Record the anchor inputs as well as their render hashes. Check each reference name, version and binary SHA-256 against the corresponding frozen `engines.equator2` entry. That key holds Studio Player for the master row. Use the actual plug-in name in errors and on the player.

## Read the master from the live host

The manifest lists `Master Level` in `fieldIds`. The preset has no such `PARAM`. In `readbackMatches()`, `parameterValue()` returns null and the scalar loop rejects the row before the performance check. The frozen row shows null for the preset field and 0.5 for the live value. This explains a rejection even with correct audio.

Keep `Master Level` as a non-schema label for this case. Check it through `applyPerformance()` instead of the preset lookup. Every requested preset field still needs a record and a matching readback. In particular, `global-preset-level` edits `Preset Level` to 0.5 and keeps the native master at 1.0.

For each fresh Studio Player instance, `reloadBlocking()` follows the [state contract](../specs/PRESET_FORMAT.md#state-replacement-and-readback) on the message thread. Wait for the requested UUID to survive startup restore. Then apply the five zero macros and [Volume](../specs/PRESET_FORMAT.md#public-parameters) (ID `1335647034`) at 0.5. Give the native processor the same enabled master value. The preset bytes must match `routing-direct-dry`, with `Preset Level` at 1 and `Amp Envelope:0` routed to `Output Mixer Gain:2` at weight 1.

Compare the final state on each repeat, including after a sample bank reload. Check the UUID, source, routing, ordered connections, slot power and type, tested values and context settings. Keep the existing scalar comparison and the absolute performance limit of `1e-5`. Require finite values and `masterAvailable=true` on all three master repeats. Equator2 cases without a live master record `null` and `masterAvailable=false`.

A missing, stale or different readback blocks the row. Record the first failing repeat, host, field or route, expected value and actual value. Keep completed pairs and continue with the next case.

The Equator2 Dry row shares preset bytes but uses another host. Keep `controlCaseId` empty for master. Use the observed Studio Player repeat spread and mark its anchor history unavailable. The master comparison gets no extra tolerance from Equator2 anchors. A separate Studio Player run at 1.0 and 0.5 can isolate a volume fault without changing the foundation rows.

## Compare the sound

Use the [symmetric timeline](differential-parity.md#render-both-engines-the-same-way) for each fresh pair. Both engines process stereo at 48 kHz in 512-frame blocks with stopped transport at 120 BPM in 4/4. The 4,096-frame pre-roll includes the silent first block and lower-zone MPE setup at frame 512. The 15 members use a 48-semitone bend range and the master uses two semitones. After pre-roll and each engine's reported latency, compare 98,304 frames from the 106,496-frame render. Latency outside 0 to 4,096 frames blocks the comparison.

The Wavetable and Sampler cases each need two pairs. The other 40 cases each need three. Each anchor needs two audible pairs, so the sum is `2 × 2 + 40 × 3 + 6 × 2 = 136`. Check native repeats bit for bit across the full render. Missing repeats, inconsistent silence or invalid anchors block the result. One silent engine or a different native repeat gives a mismatch.

**Close** compares the complete [feature set and repeat bounds](differential-parity.md#decide-the-case-outcome). Keep the floors of 0.05 dB for levels, 0.25 dB for shapes and ratios, and 64 frames for onset. Repeated fingerprints use the deterministic window range. Distinct independent renders contribute one aggregate each. A metric outside its bound gives a mismatch even when the other metrics pass.

An audible pass also needs a valid control from the same reference. Record the changed feature and its signed change beyond the reference bound, or the silent control. `routing-fx1-to-fx2-mixed` requires all six peaks at or below `1/32768`. A different silent row cannot replace it.

**Exact** compares both channels sample for sample, without gain correction or a search for a better alignment. Report exact native repeats separately from exact agreement between engines. A close result cannot establish exact agreement. The foundation compares independent source engines, so their waveform hashes need not match.

### Isolate a suspect effect

First compare the enabled slot at zero `Dry / Wet` with an empty rack on the same route. Keep the UUID, source, MIDI, timing, latency, gain and other settings fixed. Check both readbacks and the complete stereo input, including pre-roll, on every repeat. A transparent dry control must reproduce the empty rack samples exactly before it can supply a shared input. The zero row proves the dry path, not the wet transfer.

Some slots change the dry signal. For example, [Simple Distortion](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#rack-transfer-follow-up) applies Level after the mix. For a changed dry signal or a slot without a mix control, use the verified empty-rack input instead. If the input identity remains unknown, block the isolated comparison. Feed the exact reference input to the native rack and preserve the original end-to-end row.

Report the maximum aligned stereo residual RMS across repeats. For a close diagnostic, the limit is `max(1/32768, 0.0316 × reference RMS)`. Convert the reference output level to linear RMS with `10^(outputRmsDb / 20)`. Peak and side RMS differences must each stay within 0.5 dB. Check the direction of the audible control change.

Keep the [repeat-adjusted result](../../test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md#repeat-adjusted-close-check) separate. Neither diagnostic replaces exact input identity, the family limits or the foundation results. These controls stay outside the 136 pairs.

## Build order

### Slice A: reproduce the two harness failures

On `test/issue-237-foundation`, add portable tests for the exact ordered selection, anchor positions and separate Attack Slope control. Exercise the master row with no `Master Level` record and correct live readback. Then change one repeat, remove `Volume`, remove a real scalar and alter a route in separate tests. Each negative case must identify the failed check.

Fix the selection and live readback together. Keep host interaction in `tests/host` and state conversion in `host`, outside the audio callback. Change one sample in a dry input and check that the exact comparison fails despite a close metric result.

### Slice B: bind the report and run the sweep

In the same fix, make `parity_run.py` compare every case outcome with the frozen row. Recompute totals from the rows before comparing `statusCounts`. Join `campaign.json` and `index.json` by case or numbered anchor and repeat `1..N`. Check each engine's run count, latency, full-render hash and separate trimmed payload hash against the export. Read all 272 float WAV files to check format, length and payload hashes.

In `test_parity_report.py`, swap outcomes without changing totals. Also test a missing pair, wrong host, changed asset and corrupt payload. Reject an extra or reordered row, mixed revisions, a dirty candidate or a different runner. On failure, return nonzero and retain the local WAV report with the first error. Do not create MP3 files or a public bundle.

Run these checks from the clean x64 Release candidate:

```powershell
ctest --preset x64-release -R '^solstice_tests_(host|synth)$'
python tools\differential\test_parity_report.py
python tools\differential\parity_run.py --filter global-master-level
python tools\differential\parity_run.py
```

The focused run must show three valid live readbacks and a metric pass. The unfiltered run must satisfy the [foundation sweep](../specs/SYNTH_ENGINE.md#foundation-sweep) in one new folder. Bind the full commit, clean state, manifest SHA-256 and freshly built runner SHA-256 before and after the run. A host change also requires [local host acceptance](../../CONTRIBUTING.md#local-host-acceptance) on that commit. A skip or missing desktop result leaves host acceptance incomplete.

Commit the new scalar results, commands, hashes and ledger update separately from the frozen reference. Keep audio and listening reports local. The [field ledger](../../test-data/equator2-2.0.11/evidence/parity-ledger-symmetric-input.json) links 19 of 458 fields and proves none from case coverage. An active mutation and audible control remain separate field work. The 556 effect fixtures and the musical campaign keep their own results.

## Add the local musical listening run

The exact `--filter musical` selection builds four ordered, asset-free Sine gestures: pluck, bass, Room Reverb chord, and pad. The C++ runner uses the same preset builders, MIDI renderer, readiness check, aligned WAV export, and local report as the parity campaigns. Each first note stays active through the readiness window. The normal two-position asset-free Wavetable anchors must render audible finite audio, but the local report shows only the four listening rows.

Each row has the `Listening only` label. The validator requires the exact IDs, eight complete A/B pairs, matching WAV payload hashes, finite audible samples, and exact Solstice repeats. This mode never writes MP3 files or a `public` folder. It does not add rows to the strict case lists, status totals, field ledger, or parity gates.

```powershell
python tools\differential\parity_run.py --filter musical
```
