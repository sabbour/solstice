# Fixed MIDI effect ledger

The historical v1 matrix compares two fresh Equator2 renders and two fresh Solstice renders for each preset that both engines accept. The record contains no audio. The current `host_effect_matrix` CTest entry rebuilds the 556 presets from the same recipes and compares their hashes. It reports native compile acceptance apart from render results.

Each row identifies the preset by UUID and SHA-256. It records the slot order, power, routing, setting overrides, MIDI, and render format. All rows use the built-in Pink Noise source and no assets. Most rows use two notes of different velocities. The effect modulation mode rows add an overlapping note on another channel.

The [setting ranges](../vst3-effect-readback/readback.json) and the [routing ranges](../../../../preset-schema/2.0.11.field-values.json) give the case values. The matrix samples continuous ranges at the minimum, midpoint, and maximum. It tests each value in a stepped range. Sixteen reference effect types contribute 146 setting rows, including five EQ type settings that Equator2 reads but does not export.

The [differential design](../../../../docs/design/full-synthesis.md#prove-sound-behavior) defines the metrics and tolerance. A native compile rejection has no comparison result. A reference state or render error identifies the point that prevented comparison. Both outcomes differ from an audio mismatch.

## Mixed routing

The [before](mixed-routing-before.json) and [after](mixed-routing-after.json) reports isolate routing with a signal in FX 1 and no signal in FX 2. Each report uses the same four presets.

With an empty rack, Equator2 RMS is `0.036297994034` in both routing modes. Before the fix, Solstice Mixed RMS was `0.074136843532`, twice its Parallel RMS of `0.037068421766`. With Utility Gain set to zero in slot 7, Equator2 Mixed goes silent. Before the fix, Solstice Mixed still gave `0.037068421766`.

Solstice now clears the direct FX 1 output in Mixed mode. Both engines return silence with slot 7 muted. The empty rack still has an RMS difference of `0.000770427732` against a tolerance of `0.000030517578125`.

## Family results

The [frozen input manifest](equator2-effect-fixtures.jsonl) lists all 556 cases and their native compile results. The [default renders](family-defaults.json) record the first result for each family. Each RMS mismatch has a tolerance of `0.000030517578125`.

### Active workstream

Updated from the integrated `synth/issue-237-integration` build on 2026-12-15. Each local render writes `index.json`, `report.html`, and aligned A/B WAV files outside Git. The report command regenerates the same report from the local run.

Each family follows one cycle: select a representative and a control, confirm or reject one cause, make one supported change, run the focused proof, run the family sweep, record pass or mismatch or blocked, and advance. Producer tracing runs only for one named unresolved mechanism. It stops as producer found or producer unresolved. It does not repeat a confirmed common route writer.

| Area | Cases | Pass | Mismatch | Blocked | State | Audio and report | Plan and next step |
| --- | ---: | ---: | ---: | ---: | --- | --- | --- |
| Foundation | 42 + 6 anchors | 25 audible, 15 metric, 1 silence | 0 | 1 | Held on reference readback | Fresh integrated report: 48 rows, 136 pairs in `20261215-082005Z-e258ea21e367-dirty`. | Remove the global-master block, then restore the zero-block gate. |
| Chorus | 13 | 13 | 0 | 0 | Merged #279 | 39 case pairs plus anchors. Run `python tools\differential\parity_run.py --filter chorus`. | Hold. Trace only on regression. |
| Simple Delay | 23 + 3 Link-off | 26 | 0 | 0 | Merged #280 | 104 A/B WAV files plus 2 dry inputs. Run the isolated Simple Delay campaign. | Hold. |
| Room Reverb | 12 + 1 self-control | 13 | 0 | 0 | Merged #281 | 45 pairs, 90 WAV files. Run `python tools\differential\parity_run.py --filter "Room Reverb"`. | Hold. |
| Model Delay | 46 | 36 strict | 10 | 0 | 45 original and 46 repeat-adjusted close passes | [Tape delay](#model-2-tape-delay) covers the 82-case replay. | Report the reference gap for each new Model 2 pair. |
| Grain Delay | 36 | 36 strict | 0 | 0 | Merged #317, 36 close passes | The 82-row run on `f022eeaf` gives a maximum residual RMS of `2.12e-8`. The run at `04c09f2f` keeps all 36 sample hashes. | Hold. Run the 82-row campaign after a change to the grain path. |
| Big Reverb | 30 + 1 self-control | 31 | 0 | 0 | All isolated cases pass | 93 A/B pairs. The maximum residual is `0.000013894885889`. | Run the [Big Reverb proof](#big-reverb-parity) after a change to either path. |
| Compressor | 22 | 22 | 0 | 0 | All isolated cases pass | 88 case WAV files and 2 dry inputs. See [Compressor transfer](#compressor-transfer). | Run the isolated campaign after a change to the detector or wet path. |
| Model Distortion | 44 | 42 metric, 2 silence | 0 | 0 | 37 strict and 5 close end-to-end cases | 264 isolated case WAV files and 300 end-to-end WAV files. See [Model Distortion transfer](#model-distortion-transfer). | Run both families after a change to oversampling, a Kind response, the filter path, or the mix path. |
| Flanger | 24 + 24 end-to-end | 24 strict, 24 end-to-end, 8 controls | 0 | 0 | Complete | Three fresh renders per engine. The maximum isolated residual is `0.000017404618`. | Hold. Re-run the [Flanger proof](#flanger-transfer) after a change to the delay, clock, feedback, or mix path. |
| Noise Gate | 25 + 2 active Hold rows | 27 close, 8 audible controls | 1 strict | 0 | Isolated proof passes | 165 WAV files. See [Noise Gate transfer](#noise-gate-transfer). | Run the isolated campaign after a change to the gate path. |
| Phaser | 27 isolated + 27 end-to-end | 27 close, 18 metric, 9 audible | 0 | 0 | Complete close proof | 243 isolated and 178 end-to-end WAV files. See [Phaser transfer](#phaser-transfer). | Hold. Re-run after a change to the allpass, sweep, reset, mix, or proof path. |
| Field ledger | 458 | 0 proven | — | 439 unlinked | Diagnostic | `python tools/schema/parity_ledger.py --summary`; no A/B audio in the ledger. | Prove active mutations with generated or owned assets. |
| Musical campaign | Not started | — | — | — | Queued | Local report only after implementation. | Add generated tones, chord, pad, bass, pluck, and tails. |

The report stays outside Git. Do not copy WAV, MP3, or public report bundles into the repository. The committed ledger stores scalar evidence, source and runner hashes, and local report commands.

The base compiler accepts 231 cases and rejects 325 cases. The rejected cases include 304 active effects from unimplemented families and nine non-neutral Utility settings. Eight cases select an unimplemented feedback routing mode. Four cases use the unsupported Strike route to Utility Gain.

| Family | Settings | Cases | First result | RMS difference |
| --- | ---: | ---: | --- | ---: |
| Bitcrusher | 6 | 19 | Output RMS mismatch | 0.004898461290 |
| Simple Dist | 7 | 22 | Output RMS mismatch | 0.103348038757 |
| EQ | 20 | 61 | Output RMS mismatch | 0.000770427732 |
| Chorus | 4 | 13 | Native rejects effect 1 | — |
| Simple Delay | 8 | 23 | Native rejects effect 1 | — |
| Model Delay | 16 | 46 | Native rejects effect 1 | — |
| Grain Delay | 12 | 36 | Native rejects effect 1 | — |
| Room Reverb | 4 | 13 | Native rejects effect 1 | — |
| Big Reverb | 10 | 31 | Native rejects effect 1 | — |
| Filter | 14 | 53 | Output RMS mismatch | 0.006286246261 |
| Compressor | 7 | 22 | Native rejects effect 1 | — |
| Model Dist | 7 | 44 | 42 metric, 2 silence | `0.0003798408501` maximum isolated residual |
| Flanger | 8 | 24 | All strict isolated cases pass | 0.000017404618 |
| Phaser | 9 | 27 | 27 close passes | `0.000088099474133` maximum residual |
| Noise Gate | 8 | 25 | 25 close transfer rows | — |
| Utility Gain | 6 | 18 | Output RMS mismatch | 0.001059863289 |

The neutral EQ has the same output RMS as the empty rack in each engine. The empty rack mismatch remains after the routing fix. The other default results show differences without isolating a DSP cause.

## Flanger transfer

Run `python tools\differential\parity_run.py --isolated --no-web-audio` from the repository root. The command runs each of the 24 frozen Flanger IDs in a fresh process. Each process renders the default type and eight settings with three fresh Equator2 and Solstice repeats. The paired Dry / Wet zero render supplies the complete pre-roll and note timeline to the native rack.

All 24 rows pass the fixed metrics and the strict residual limit. Solstice repeats match sample for sample. The maximum residual is `0.000017404617787` at `Flanger Feedback/1`. The strict limit is `1/32768`. The close limit for that row is `0.001259536827852`.

The maximum peak difference is `0.000839418688129` dB at `Flanger Feedback/1`. The maximum side RMS difference is `0.000405578125793` dB in the same row. The zero-mix row matches the empty rack. No row has a first failure.

Run `python tools\differential\parity_run.py --filter flanger --no-web-audio` for the end-to-end proof. All 24 rows pass. Sixteen rows are metric passes and eight are audible passes. There are no blocked rows and no mismatches. The audible control residuals range from `0.00214882830514` for Stereo Width to `0.0364342782989` for Dry / Wet. The limit is `3.0517578125e-5`.

The 24 end-to-end cases and all controls use three fresh renders per engine. Native repeats match sample for sample. The proof checks type 13, enabled state, rack bypass, lane routing, every frozen value, source readback, latency, and preset identity. The local run writes sharded `campaign.json` and `index.json` files outside Git.

The frozen input manifest SHA-256 is `BBC19E939892CFF2580EB8055C182EC9CDD2E0C80E129DAF3DC904794C5DED06`. The Equator2 2.5.2 SHA-256 is `CE44F48D4A9FDE9272E8AF87702786659A3354F55AF9BB3F4F6DF3DAD1233280`. The x64 Release runner SHA-256 is `8A25452CE83FBBBC6CDDC4757BC301CDB483CAABFFEC72F2764AAA57CE0A1D27`.

| File | SHA-256 |
| --- | --- |
| `EffectRack.cpp` | `BF086EB878A9F7AADC74A086CB9517F0252BA22C25E3346A2D468A96CD022C6E` |
| `EffectRack.h` | `AF3DEF261374E2CF883D78AD3074DD21E86D6C2B3D2CECAB75CF2A253E851A4E` |
| `RuntimePreset.cpp` | `D3DDFE1155FFEB5C2D9D907D351541A6DE5985BABE2160511D40403E25528C34` |

The installed `Sychronized.equatorpreset` format 2.0.9 audit passes compilation and asset resolution. The release render is finite and audible with RMS `0.021014504779157`. The audit scans the installed path and keeps the report local.

## Noise Gate transfer

Run the following command. Set `SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT` to a
local report folder. Clear `SOLSTICE_DIFFERENTIAL_FILTER` for the campaign.

```powershell
.\build\x64-release\tests\host\solstice_tests_host_differential.exe '--test-case=run isolated Noise Gate transfer campaign'
```

The clean run at `e1bb685a` processes all 25 frozen cases and two active Hold
rows. Every row uses three fresh reference and native renders. The source,
route, effect state, latency, and slot power match before each comparison.

The frozen family has 25 close passes and 24 strict passes. Release at zero has
the one strict miss. Its residual is `0.000060576079617`, above the strict
`0.000030517578125` floor and below its close limit.

The two active Hold rows pass strict and close proof. Their control uses
Release zero, Hysteresis one, Dry / Wet one, and Threshold `0.5`. The frozen
context masks Hold, so this active pair supplies the audible Hold proof.

All eight fields have an audible result in the same direction in Equator2 and
Solstice. The runner stores the 25 frozen rows in
[noise-gate-matrix.jsonl](noise-gate-matrix.jsonl) and the eight controls in
[noise-gate-controls.jsonl](noise-gate-controls.jsonl).

The historical manifest marks slot 1 off and slot 6 on. The transfer runner
rebuilds the active type 15 preset and checks `Effect 1 Enabled` in the
document, native compiler, and reference readback. That power state is true
for every Noise Gate row.

The source commit is `e1bb685aa65a2d9b91975e6abca7230101e52c23`. The runner
hash is `2B1AFECA7DD09F8794A29794DD74D2AF1C3642410F95F971A621E0EB4D5AA11E`.
The clean run is `noise-gate-isolated-20261216T120433_026-0800`.

## Compressor transfer

Run `.\build\x64-release\tests\host\solstice_tests_host_differential.exe '--test-case=run isolated Compressor transfer campaign'` with `SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT` set to the local report directory. Clear `SOLSTICE_DIFFERENTIAL_FILTER` for the full family.

The campaign tests the default slot and three values for each of seven settings. Both engines use the same input from an empty Equator2 rack. Each case has two reference renders and two native rack renders. The test checks parameter readback, repeat equality, 42 metrics per case, and the residual between the stereo waveforms.

In `compressor-isolated-20261215T132132_932-0800`, all 924 metrics and all 22 residuals passed. The largest residual RMS was `1.34816857e-7` at maximum In Gain and maximum Out Gain in separate cases. The limit was `3.0517578125e-5`. The EffectRack source hash was `C888D798C46D3A89BCFE08B18CD80239A4A9E39C705D3561CF8F34806703B816`. The runner hash was `C2BB37FA51889D61B9DF82492084B4C58250BB917FF4637A80B2D0797ADDBE06`.

The default signal stays below Threshold. Separate captures at a lower threshold drove the detector through Attack and Release. The detector follows the absolute stereo average before In Gain. Its attack and release times set the time to halve the difference between the detector and the input level.

## Model Distortion transfer

Run `python tools\differential\parity_run.py --filter "Model Dist" --no-web-audio` for the clean end-to-end campaign. Run `.\build\x64-release\tests\host\solstice_tests_host_differential.exe '--test-case=run isolated Model Distortion transfer campaign'` with a local `SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT` for the isolated transfer campaign. Clear `SOLSTICE_DIFFERENTIAL_FILTER` for all 44 cases.

The isolated campaign uses three fresh Equator2 renders and three fresh native renders for every frozen row. Forty-two rows pass the metric gate. Input Gain 0 and Output Gain 0 pass the silence gate. Thirty-eight rows pass the strict residual limit. The zero-mix row passes a separate sample-exact transparency check, so 39 rows pass strict residual or transparency proof. The maximum wet residual is `0.0003798408501` at Kind 24. The measured close limit is `0.001161464079444`. The 44 rows produce 264 case WAV files and three dry inputs outside Git.

The clean end-to-end run uses the preset, native Pink Noise, and native routing. It has 42 metric rows, two silence rows, no mismatch, and no blocked row. Each of the 44 rows and six anchors has three exact native repeats. The zero-mix row matches the native empty rack sample for sample. All seven controls change output in the same direction as Equator2.

Thirty-seven rows pass every end-to-end metric. Five rows pass the documented close gate. Kind 6 has one side-to-mid difference of 1.449043 dB. Low Cut 0 has one onset difference of 1,728 frames. Low Cut 0.5 has one soft-level difference of 1.242393 dB. High Cut 0.5 has one side-to-mid difference of 2.340128 dB. High Cut 1 has a 2.324040 dB side-to-mid difference and a 0.317626 dB soft-level difference. The close limits are 3 dB for side to mid, 1.5 dB for soft level, and 2,048 frames for onset. Each close row keeps at least 36 strict metrics.

The clean end-to-end run completed 150 A/B pairs and 300 WAV files from source revision `8d66518394d713b347d3d3428a1a80ce57a2b8b2`. Its source tree was clean.

| File | SHA-256 |
| --- | --- |
| `EffectRack.cpp` | `7130B3E6F599E1A3665AF85EC363DF5F449AFB1F01ABA8F995CC327B5C7C7DC5` |
| `solstice_tests_host_differential.exe` | `FE0FBD125CC13FD121C0627CB15C813B38208865FAE5B007C8B35EA48C6180B7` |
| `Equator2.vst3` | `CE44F48D4A9FDE9272E8AF87702786659A3354F55AF9BB3F4F6DF3DAD1233280` |

## Phaser transfer

The clean run `phaser-isolated-20261216T144658_501-0800` renders all 27 frozen
rows three times per engine. All 27 rows pass the close residual limit. The
zero-mix row passes sample for sample. Native repeats match sample for sample.
The maximum residual RMS is `0.000088062113509`.

The run uses commit `266d65621e632b0e5cfb668d24cb53da0c6a1201`. The runner
SHA-256 is
`8CFA84000B4C8D00F30F82092A7E2075DF49CC9DE4930CF2BAD062E783D6B17E`.
It writes 162 case WAV files, 78 paired-dry WAV files, and three common
dry-input WAV files. The manifest SHA-256 and every preset UUID and hash stay
frozen.

The clean run `20261216-150159Z-457e9557d1aa` renders the full native path
three times per engine. It writes 89 A/B pairs and 178 WAV files for 27 cases
and four anchors. Eighteen rows are metric passes and nine are audible
passes. There are no mismatches or blocked rows.

Eleven rows use the close onset limit. Each has a 128-frame difference against
the fixed 64-frame metric and the documented 2,048-frame close limit. No row
uses a side-to-mid or soft-level close exception. Exact native repeats pass in
all 27 rows. The zero-mix row matches the native empty rack exactly.

All nine controls move in the same reference direction. The measured output
RMS changes in Equator2 and Solstice are:

| Control | Equator2 dB | Solstice dB | Direction |
| --- | ---: | ---: | --- |
| Pitch | 0.073335287440361 | 0.155715611783190 | Higher |
| Resonance | 12.793818991179798 | 12.067424696643890 | Higher |
| Depth | -1.107999782628518 | -0.087004506074152 | Lower |
| Rate | 0.484185844257151 | 0.046435267887649 | Higher |
| Phase Offset | -0.123694929426200 | -0.015703890683383 | Lower |
| Dry / Wet | 0.514880647821091 | 0.408045679738784 | Higher |
| Sync | 0.006032718781693 | 0.007304517653598 | Higher |
| Feedback | -2.183352208163996 | -2.671778617814610 | Lower |
| Stages | -1.027335293848424 | -0.616692427378542 | Lower |

The end-to-end run uses commit
`457e9557d1aaa1833049a93af76459522c939d16`. Its runner SHA-256 is
`345F13B16803F1F104DC03C38F62885F07D9003F11C37FEF670C03BC3666BE90`.

The installed audit renders **Big Trance Stack** for 81,920 frames. Both
channels stay finite. The peaks are `0.375389844179153` and
`0.417429685592651`. The unedited in-memory save is byte-identical.

## Room Reverb transfer

The [Room Reverb matrix](room-reverb-matrix.json) records 12 strict isolated transfer cases and one separate `Dry / Wet` zero self-control. Each valid case uses a fresh Equator2 `Dry / Wet` zero render as the exact input to the Solstice rack. All 12 valid cases and the self-control pass. All 13 Solstice renders repeat sample for sample. All 12 paired dry inputs match the source identity anchor.

The proof contains all tail level and decay metrics. The mean isolated residual RMS is `0.000000141613`. The maximum is `0.000000383445`, below the `1/32768` bound. The report records the source revision, plug-in identity, runner hash, and dirty state.

Run `python tools\differential\parity_run.py --filter "Room Reverb" --no-web-audio` from the repository root. The local run has one A/B WAV pair for each of three repeats per case and each anchor repeat. The 13-case report contains 45 completed pairs, `campaign.json`, `index.json`, and `report.html`. WAV files and the report stay outside Git.

## Big Reverb parity

The [Big Reverb report](reverb-family-matrix.json) records 30 strict isolated passes and one separate Dry / Wet zero self-control pass. Each case uses three fresh Equator2 and Solstice renders. The preset hashes and paired dry render hashes match the original 31 cases.

The Big matrix contains one type case, Room Size, Decay, Density, Damping Gain, Damping Frequency, Pre Delay, Early Gain, Late Gain, and Stereo Width at `0`, `0.5`, and `1`, plus Dry / Wet at `0.5` and `1`.

Each valid case uses a fresh Equator2 Dry / Wet zero render as the rack input. Its preset keeps the wet case UUID and all upstream source settings. All 30 paired dry inputs are full-render sample-equal across the matrix. Each reference, paired dry, isolated rack, and Solstice render has exact repeats. This scope is one deterministic source realization. Independent stochastic seeds remain outside this proof.

For case `c`, the isolated rack residual is `R(c) = RMS(E2(c) - Rack(E2(dry), c))`. A valid case must be audible, complete every paired and render-level transfer metric, and match every metric. Each note-off tail has four consecutive 4,096-frame segments. Each segment records level and decay from its first half to its second half. The residual must not exceed the measured repeat-noise sum plus the silence floor. The resulting bound is `0.000030517578125`.

Late Gain zero isolates 16 stereo reflection pairs. At 48 kHz, the first pair arrives 6,345 and 6,802 frames after the input. Early Gain zero isolates the direct signal and the late feedback loop. The first two returns span frames 1,580–1,581 and 1,724–1,725. At minimum Density, each return has 0.09 times the direct mono gain. At maximum Density, the ratio is 0.49. Two modulated allpass filters in each stage account for this gain and the later echoes.

All 2,250 isolated transfer metrics pass, including 600 tail metrics. Maximum Decay gives the largest residual in both the focused run and the full run. The end-to-end comparison uses the native noise source and remains a separate mismatch.

| Family | Valid cases | Strict passes | Mean residual | Maximum residual | Maximum residual ratio |
| --- | ---: | ---: | ---: | ---: | ---: |
| Big Reverb | 30 | 30 | 0.000002942167329 | 0.000013894885889 | 0.000512249461266 |

The local run `big-proof-389483baae8648b98ce1e4f53000ccff-reverb` contains 93 A/B pairs. The x64 Release runner used Equator2 2.5.2.

| File | SHA-256 |
| --- | --- |
| `EffectRack.cpp` | `2FD9BB4DAB8243998C9091378F7F615299ABE207FAB1916AA2E5C64FCD3BCC9E` |
| `solstice_tests_host_differential.exe` | `3A6B2BFADFDD5755735D718BE96A90E05C3053825606DCD1E7BE892E63DCCE18` |
| `Equator2.vst3` | `CE44F48D4A9FDE9272E8AF87702786659A3354F55AF9BB3F4F6DF3DAD1233280` |

Run the maximum Decay case and its control first. Then clear the filter for the full family.

```powershell
$env:SOLSTICE_REAL_HOST = '1'
$runner = '.\build\x64-release\tests\host\solstice_tests_host_differential.exe'
$env:SOLSTICE_DIFFERENTIAL_FILTER = 'Big Reverb Decay/1'
& $runner '--test-case=Big Reverb family matrix diagnostic'
Remove-Item Env:\SOLSTICE_DIFFERENTIAL_FILTER
& $runner '--test-case=Big Reverb family matrix diagnostic'
```

The [Utility Gain sweep](utility-gain.jsonl) adds three cases. Both engines mute at `0`. Both increase their own RMS by 36 dB from `0.5` to `1`. Their absolute RMS differs at both nonzero values.

### Utility Gain completion

Revision `f5c75a7d05e4a1acc605f228e04df1c2433ba2d4` passes all 18 frozen Utility Gain cases. The three-repeat run uses five clean case groups. It records one silence pass, seven metric passes and 10 audible passes.

Every isolated transfer passes the original close gate. The maximum residual RMS is `0.000000449855`. The maximum peak difference is `0.000004118 dB`. The maximum side RMS difference is `0.000003669 dB`.

All 11 one-field controls pass. The signed residual for channel copies, swaps and inversions is zero. Every case has exact reference, paired-input, isolated and Solstice repeats. All 18 paired inputs have the same samples.

The full native source path remains separate from the isolated transfer. Gain zero passes there. The other 17 cases retain the Pink Noise source mismatch. The maximum end-to-end residual RMS is `3.259123938`.

Run the five groups with `SOLSTICE_DIFFERENTIAL_FILTER` set to `Utility Gain Gain`, `Utility Gain Pan`, `Utility Gain Width`, `Utility Gain Phase` and `Utility Gain Output`. Keep each group in a new local run folder.

The focused run has 24 cases. It records two silence matches, 11 audio mismatches, and 11 native rejections. The remaining 218 cases that compile have no audio result.

## Rack transfer follow-up

The original effect matrix starts with a Pink Noise source mismatch. The empty rack differs in output RMS by `0.000770427732` against a tolerance of `0.000030517578125`. The isolated comparison sends the empty Equator2 rack render to the Solstice rack in memory. It applies the matrix tolerances and measures the residual between the two rack outputs.

All 11 [isolated cases](rack-transfer-after.json) match. The largest residual RMS is `0.000000408497`. The end-to-end comparison still finds the empty rack mismatch.

The reference bypass and flat EQ pass the empty rack signal unchanged. Bitcrusher and Filter also pass it with Dry / Wet set to zero. At fully wet, the Bitcrusher Level midpoint scales output by `0.33387048`. In Simple Distortion, Dry / Wet zero with the default Level scales the dry output by `0.24750067`. Both ratios follow the Source Level curve. The non-neutral Bitcrusher, Simple Distortion, and Filter responses still differ.

At centered Pan, Utility Gain at `0.4`, `0.5`, and `0.6` gives gains of `0.335190`, `0.992025`, and `2.61651` relative to the empty rack. Width changes the side gain. The Output Config switches channel selection after Width. Phase Shift then inverts its output channel. The combined render uses different input channels to distinguish this order.

All 556 fixture hashes match the frozen input manifest. The compiler accepts 238 cases and rejects 318. The seven new cases cover two Width values, two polarity switches, and three Output Config values. The matrix covers 146 settings. The synthesis campaign ledger retains its 28 effect field blockers.

In the reference, both feedback modes change an empty rack signal with stored feedback at zero. The fitted left gain is `0.999379`, and the left fit residual RMS is `0.000012167`. The compiler retains both feedback rejections. Non-centered Utility Pan also stays blocked. The two midpoint Pan measurements differ from a sine and cosine pan curve.

## Empty rack source

The empty rack receives the same Pink Noise source in both routing modes. To isolate the source, leave all effects off and sweep Noise Width at 0, 25, 50, 75, and 100 percent. Use the same MIDI and preset values for each width. Fit each output as a sum of the two full-width outputs. Both White and Pink Noise use the coefficients in this table. The fit uses both channels and gives a residual RMS below `0.000000074`.

| Width | Own channel | Other channel |
| ---: | ---: | ---: |
| 0% | 0.707107 | 0.707107 |
| 25% | 0.780330 | 0.530330 |
| 50% | 0.853553 | 0.353553 |
| 75% | 0.926777 | 0.176777 |
| 100% | 1.000000 | 0.000000 |

Separate held-note renders measure the source level and stereo balance. Set Send to FX 1 to 1 and Noise Width to 1. Use one middle C note at velocity 48 from frame 1024 to frame 96000. Five held windows of 16384 frames give a reference Pink to White RMS ratio of about `0.174`. The previous native ratio was `0.203`. Reference Pink channel correlation ranges from `0.203` to `0.248` across those windows. White has correlation near zero. The native pinking filter now lowers the Pink gain and moves power from the side to the mid signal.

With the FX 1 output base gain set to 1, repeat the held test at pitches 48, 60, and 72. Use velocities 112, 48, and 80, respectively. Measure frames 8192 to 90112. The reference Pink Noise RMS is `0.0702404` in each held region. The initial native stereo correction gives `0.0703819`, `0.0700719`, and `0.0695342`. Pool these three RMS values before setting the final Pink gain. The gain comes from full-width held notes, not the half-width effect matrix input.

The two Pink render streams differ across engines. At full width, the correlation between the reference and native left channels is `-0.00207` in the held control. Setting the FX 1 output base gain to 1 gives a saturated control for the routed amp envelope. The reference minimum Attack first rises to the base envelope level, then reaches the full Strike level near frame 1472. The single native ramp reaches full level within its first 16 frames. These differences remain separate from the rack transfer.

The [new empty-rack result](empty-rack-source-after.json) reduces the output RMS error from `0.000770427732` to `0.000009250063`. All three non-silent routing controls now pass the RMS check. The first failing metric is peak, with a difference of `0.004461824894`. The unit tolerance stays at `0.000030517578125`.

The seven end-to-end cases still give two silence matches and five mismatches. Utility Gain at `0.5` passes the RMS check. At `1`, it amplifies the remaining input RMS error. The rerun of all 556 fixtures gives 238 compiler accepts and 318 rejections. All preset hashes match the frozen manifest. The ledger retains 28 field blockers.

## Peak and output transfer

The v1 peak diagnostic at `b83dddd` fits one gain from each engine's own empty-rack render to each output. It measures the gain difference and the peak sample error after the fit. The tolerance is `0.000030517578125`.

| Path | Equator2 gain | Solstice gain | Equator2 peak |
| --- | ---: | ---: | ---: |
| Empty, Preset Level 0.5 | 0.333870451 | 0.333870481 | 0.063600734 |
| Empty, Preset Level 0.75 | 0.609986788 | 0.609986788 | 0.116199583 |
| Utility Gain midpoint | 0.992025277 | 0.992024779 | 0.188976079 |
| Utility midpoint, Preset Level 0.5 | 0.331207927 | 0.331207691 | 0.063093536 |
| Bypass, Utility Gain zero | 1.000000000 | 1.000000000 | 0.190495238 |
| Utility Gain maximum | 62.592574 | 62.592564 | 11.9235868 |
| Utility maximum, Preset Level 0.5 | 20.897811 | 20.897809 | 3.98093319 |

Utility bypass returns the same samples as the empty rack. The largest peak residual after the gain fit is `0.000001706`. The reference output exceeds 1 at maximum Utility Gain and still follows the same linear fit. The gain stages do not clip or reshape the signal at the tested levels.

The two engines peak at different times. Equator2 peaks at frame 62044 on the left. Solstice peaks at frame 77192 on the right. The empty-rack peak-to-RMS ratios are 5.2481 and 5.3724. Neither the preset fader nor Utility changes these ratios.

In the held source check, set the FX 1 output base gain to 1 and hold middle C from frame 1024 to frame 96000. This keeps the output gate at full gain around the measured peaks. The full-width Pink peaks are `0.289919913` and `0.321596086`. At zero width the order reverses: `0.339389235` and `0.324370027`. The peak gap is present without an active effect or envelope transition. Adding a common output waveshaper would not match both widths.

The seven real-host cases still yield two silence matches and five mismatches. The empty rack passes RMS at `0.000009250063` error. Its first mismatch is still peak at `0.004461824894`. All 556 frozen fixture hashes match. The compiler still accepts 238 and rejects 318. This check changes no DSP or matrix tolerance.

## Chorus

Chorus is type `4`. The four settings are normalized from `0` to `1`. The frozen matrix contains the default and three values per setting. The preset hashes, MIDI, and audio format stay fixed.

| Stored suffix | Default | Frozen values |
| --- | ---: | --- |
| `Chorus Depth` | `0.300000011920929` | `0`, `0.5`, `1` |
| `Chorus Speed` | `0.300000011920929` | `0`, `0.5`, `1` |
| `Chorus Stereo Width` | `0.5` | `0`, `0.5`, `1` |
| `Chorus Dry / Wet` | `0.25` | `0`, `0.5`, `1` |

The Equator2 PE view has strings for these four settings. It has no function names with `Chorus`. The strings confirm the control labels. The installed VST3 SHA-256 is `CE44F48D4A9FDE9272E8AF87702786659A3354F55AF9BB3F4F6DF3DAD1233280`.

To isolate the transfer, send full-width White Noise to FX 1. Hold middle C from frame 1024. Render Dry / Wet at `0` and `1`. Fit each intermediate render as the sum of those two outputs with separate gains. The RMS fit residual stays below `0.000003`. The zero-mix render differs from the empty rack by `0.0000000361` RMS.

| Dry / Wet | Gain of zero-mix output | Gain of full-mix output |
| ---: | ---: | ---: |
| 0.125 | 0.939963 | 0.158058 |
| 0.25 | 0.855100 | 0.316152 |
| 0.5 | 0.621729 | 0.610870 |
| 0.75 | 0.325794 | 0.847538 |
| 0.875 | 0.164320 | 0.935520 |

The pulse probe sends one-frame notes every 2048 frames with minimum Release. Each dry pulse has signal through frame 434 after its Note-on. The fully wet output keeps a direct gain of about `0.300365`. With minimum Depth and Speed, its first delayed signal above `0.005` begins 252 frames after the first Note-on. At the Note-on in frame 35840, it begins after 693 frames. At the same Note-on, Depth `0.3` and `1` move the start to frames 648 and 543.

The native model interpolates between the measured mix gains. The isolated transfer uses a `1.035` full-mix endpoint. The integrated active-mix gain is `1.07 + 0.05 × mix`. A 2.5 percent first-difference shelf trims the direct path above 12 kHz.

The `modulation-398-slot-chorus-width` pair sends Macro 1 to `Effect 1:15` with weight `0.5` and base Width `0.25`. The disabled slot at both Macro values matched the empty slot across 106496 stereo frames at zero latency. The routed output matched fixed Width `0.75` at both zero and full mix. Zero mix retained a small width-dependent signal, so the isolation test used the empty slot.

On the second note, the right channel led the left by about 1352 frames at Width `0.25` and 12165 frames at `0.75`. The ninefold increase identifies a quadratic phase advance. The harmonic response shows three taps 120 degrees apart. The rack filters each input once and sums the three taps as `v`. With direct shelf output `d` and mix gains `a` and `b`, the output is `a × x + b × (0.300365 × d + 0.9524 × v)`. See the [effect design](../../../../docs/design/full-synthesis.md#slice-g-effects) for the delay and phase equations.

For aligned frames 8192 through 20479, the reference side level rose by 11.489 dB. The native response rose from 2.507 dB to 11.507 dB. The full pair passed the modulation CLOSE check with 0.006 dB side error. Both strict comparisons first differed at `band01Db`.

The comparison uses the frozen 48 kHz format, 512-frame blocks, 98304 output frames, and fixed MIDI. The reference host processes one silent block before these frames. The isolated comparison feeds the empty Equator2 rack output to the native rack. Each comparison uses three fresh Equator2 renders and three native renders. The Chorus test has no load-history anchors.

In the #398 check, cold Pink Noise renders lost the first note at Depth `0` and Speed `0.5`. The runner now checks for sustained sound before it accepts the first note. It keeps the accepted samples in the measured timeline. All 13 cases passed the isolated, end-to-end and onset comparisons with the original limits.

This run uses the integrated symmetric metric definitions. It keeps the frozen host timeline. The onset tolerance adds both repeat spreads and 64 frames. The stochastic window tolerance is `3 × sqrt(SE_eq² + SE_native²) + q`. The floor `q` is 0.05 dB for levels and 0.25 dB for bands and ratios. Pooled windows do not count as independent repeats. The Chorus test requires every isolated and end-to-end metric to match.

Set `SOLSTICE_CHORUS_EVIDENCE_OUTPUT` to the tracked JSONL path. Run `solstice_tests_host_differential --test-case="compare Chorus with symmetric metrics"`. Then run `python tools/schema/update_chorus_evidence.py <jsonl> test-data/equator2-2.0.11/evidence/equator2-differential-effects/README.md`.

Run `python tools\differential\parity_run.py --filter chorus` to create the local listening report with the shared runner. The proof requires all 13 case rows and 39 full-case A/B pairs. It writes the report under `Documents\SolsticeParityWavs`.

All 556 frozen preset hashes match. The compiler accepts 251 cases and rejects 305. The 13 Chorus cases account for the increase from 238 accepts. The native repeats match sample for sample.

<!-- BEGIN GENERATED CHORUS EVIDENCE -->
The [scalar results](chorus-after.jsonl) contain all 13 frozen Chorus cases.
Each row records the complete isolated and end-to-end symmetric metrics from the same generated run.

| Case | Isolated failures | End-to-end onset | End-to-end metric failures | Worst end-to-end metric |
| --- | ---: | --- | ---: | --- |
| Type 4, defaults | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Depth 0 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Depth 0.5 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Depth 1 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Speed 0 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Speed 0.5 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Speed 1 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Stereo Width 0 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Stereo Width 0.5 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Stereo Width 1 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Dry / Wet 0 | 0 | pass | 0 | softLevelDb: 0.422599 / 1.189271 dB |
| Dry / Wet 0.5 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |
| Dry / Wet 1 | 0 | pass | 0 | Onset: 64.000000 / 64.000000 frames |

The generated run passes 13/13 isolated cases and 13/13 end-to-end cases. Onset passes 13/13.
The full end-to-end metric set contains 0 baseline source misses.
The stochastic window metrics use pooled render windows. The test does not treat those windows as independent repeats.
<!-- END GENERATED CHORUS EVIDENCE -->

## Binary analysis observations

The Equator2 PE view has Bitcrusher and Grain Delay parameter strings. It also has the Mixed with Feedback and Parallel with Feedback labels. Symbols identify the effect lane, routing, and effect editor views. Function cross-reference lookup did not identify a DSP routine from the parameter strings. These observations give control names, not DSP equations or feedback timing. The fixed renders establish the Mixed routing behavior.

The follow-up found the Utility Pan, Utility Width, Utility Phase Shift L and R, and Utility Output Config strings. The `UtilityView` and `EffectRoutingConfigView` symbols identify editor classes. The render comparisons give the output order and gains.

The source check found the Pink, Noise Width, and Noise Density strings and the `NoiseView` editor class. It found no named DSP routine for the noise source. The held-note and width renders establish the source behavior.

The output check found a `Limiter` string and Filter Waveshaper labels. The function names did not identify an output limiter. The gain fits show no output limiting in the tested paths.

## Simple Delay

The frozen manifest gives one type case and 22 setting cases. The eight settings cover Left and Right Length, BPM Sync, LR Link, Left and Right Feedback, and Left and Right Wet.

The [35 control renders](simple-delay-controls.jsonl) measure timing, gain, feedback, and linked state. They use one generated White Noise note and keep the audio in memory. At 48 kHz, free times from `0.125` through `1` follow `2 * setting * sampleRate + 1` frames. Wet gain and feedback follow their stored values. The dry gain stays at 1.

With sync on at 120 BPM, settings `0.25` and `0.5` give taps at 3001 and 16001 frames. Equator2 produces an unstable tail at free time zero. Solstice uses a one-frame minimum. The three highest sync settings produce no wet signal in the 393,216-frame probe.

In these Equator2-format fixtures, Simple Delay uses the right time, wet level, and feedback on both channels. The compiler and processor model this load state with Link on or off. Link off keeps the original left value in the preset and uses the right value for audio. The [Equator 1 translation](../../../../docs/design/equator1-translation.md#build-the-effect-rack) has a separate rule for Link off.

The compiler and processor cap each ring at 12,288,003 stereo frames. They cap total Simple Delay ring storage at the same count. This range covers 16 beats at 30 BPM and 384 kHz. Both paths reject a larger rack before delay allocation.

The isolated rack uses the Equator2 empty-rack render as input. It compares the exact same source frames, readback state, and latency pairing. Its residual is `max(RMS(r1 - n1), RMS(r2 - n2))`. The tolerance is `RMS(r1 - r2) + RMS(n1 - n2) + 1/32768`.

Run the 23 cases from the Release build:

```powershell
$env:SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT = Join-Path (Get-Location) 'build\x64-release\differential-artifacts'
& .\build\x64-release\tests\host\solstice_tests_host_differential.exe '--test-case=run isolated Simple Delay transfer campaign'
```

The runner creates a new time-stamped folder. It keeps every Equator2 and Solstice WAV repeat. `report.html` has one A/B row for each base case and three asymmetric Link-off cases. The Link-off rows keep unequal left and right Length, Feedback, and Wet values in the preset.

An unfiltered `index.json` binds 23 base rows and 92 base case WAV files. It also binds the three Link-off rows and their 12 case WAV files. Two dry-input WAV files remain separate. Each WAV has a file hash and a trimmed payload hash. The index records the exact reference plugin, every preset hash, input hashes, the full source commit, dirty state, executable hash, and source hashes.

The [Simple Delay matrix](simple-delay-matrix.jsonl) records all 23 cases. Every preset hash matches the frozen manifest. All 23 isolated cases pass every metric and the aligned residual. The end-to-end source comparison remains separate, because the empty-rack source has its own measured difference.

The default isolated residual is `5.13319503268759e-8`. The largest isolated residual is `9.777332541885733e-8` at Right Feedback `0`. The tolerance is `0.000030517578125`.

## Model and Grain Delay

### Model 2 tape delay

Model 2 used to start at the selected delay divided by π. An impulse at frame 5120 returned at frame 12759 for both Slew 0 and 0.5. A bounded Equator2 2.5.2 trace showed that the tape head starts at zero. The target stayed at 24049.4375 frames in one render and 24055.8359375 in another.

The tape head advances in steps of 0.001 frame. It updates its speed at block entry and on each 32nd frame. At 48 kHz and Slew 0.5, the time constants for longer and shorter delays are 501 and 1001 ms. This rule reproduced the four measured tap positions of 507.211, 12400.735, 22453.726 and 23714.697 frames.

Solstice uses a fixed 1.25 ms offset near the median of 18 reference renders. The tape path raises high frequencies before the delay and lowers them after the read. The two 500 Hz shelf filters use opposite gains of 6 dB. A four-point read preserves high frequencies between samples. The return filters and shared DC removal follow the moving tap.

The unfiltered run `model-grain-delay-isolated-20261216T004453_060-0800` at `358e2bb0` completed all 46 Model cases and 15 Grain cases before the host stalled. The two dry WAVs and all 240 case WAVs outside Model 2 matched `a7812fab`. The offline replay used those 61 reference pairs and the other 21 Grain pairs from `a7812fab`. All 330 baseline WAV hashes matched their index.

The replay compiled each preset and rendered both native repeats for all 82 cases from the same dry input. It used `renderRack`, `measure`, `judgeCase` and the aligned residual checks. All 82 preset hashes matched. All 36 Grain cases kept their strict passes and sample hashes. The other 45 Model cases kept their metrics and sample hashes. Model 2 passed the strict check in this replay. The Model totals were 36 strict, 45 original close and 46 repeat-adjusted close.

| Model 2 reference pair | Reference gap | Native RMS error | Adjusted limit | Peak difference | Side RMS difference |
| --- | ---: | ---: | ---: | ---: | ---: |
| `04c09f2f` | 0.014290038484 | 0.014693834109 | 0.015033773927 | 0.291147 dB | 0.007162 dB |
| `a7812fab` | 0.011421784263 | 0.009958402122 | 0.012165999701 | 0.357787 dB | 0.026351 dB |
| `358e2bb0` unfiltered | 0.012578859478 | 0.011613034298 | 0.013322822399 | 0.157102 dB | 0.023088 dB |
| Separate focused run | 0.005363164130 | 0.014399676595 | 0.006107256080 | 0.006521 dB | 0.007484 dB |

The unfiltered reference echoes started at aligned frames 13547 and 13540. The native echo started at 13544. The separate focused pair started at 13558 and 13560. That pair missed the adjusted RMS limit because both echoes shifted together. The native samples matched across the runs. The comparison uses each pair's own gap and does not shift the audio.

### Model Delay tap and input clock

The isolated run at `583b4aa1` passed 34 of 46 strict checks and 36 of 46 close checks. The ten close failures split into three groups.

| Cases | Observation |
| --- | --- |
| Model 1, Slew 0, 0.5 and 1, Tone 0, 0.5 and 1 | The first return moves with Slew. Tone changes which input frames enter the delay. |
| Right Length 0 and BPM Sync Enabled 1 | The tap moves from startup to the selected time. At short times, the read uses samples from the preceding block. |
| Model 2 | Repeated reference renders differ. The two native renders are identical. |

The close check compares the larger aligned RMS error with `max(1/32768, 0.0316 * referenceRms)`. The reference RMS comes from `10^(outputRmsDb.equator2/20)`. Peak and side RMS differences must each be at most 0.5 dB. The strict check uses the original metric and repeat limits.

At 48 kHz, Model 1 samples the input and feedback every `floor(32 / (1 + 15 * Tone))` frames. Tone values 0, 0.5 and 1 give intervals of 32, 3 and 2 frames. Eleven additional Tone settings from 0.01 to 0.9 gave the same rule. The measured transfer combines a held sample and a linear ramp in equal parts. The return has a 10 kHz low-pass filter.

The tap moves by a fraction of the remaining distance each frame. The fitted step rounds up to a thousandth of a frame. At 48 kHz, the divisor for Model 0 is 1229. The fit for Model 1 is `81 + 16 * floor(624 * Slew)`. Additional Slew probes at 0.65, 0.75 and 0.9 distinguish the stepped response from a continuous slope.

The Model 0 return has its largest correlation with the input at lags of 241, 241, 385, 481, 961 and 1921 frames. The corresponding Right Length values are 0, 0.001, 0.004, 0.005, 0.01 and 0.02. These measurements include the filter delay. The 5 ms minimum replaces the gain adjustment at zero length and half mix.

The `583b4aa1` Model 2 reference pair differs by `0.01218546` RMS. For identical native repeats, at least one error must reach half that difference. The lower bound of `0.00609273` exceeds the close limit of `0.00074441`.

### Result at `04c09f2f`

The clean run `model-grain-delay-isolated-20261215T222917_338-0800` contains all 82 cases, 328 case WAV files and two dry inputs. Its evidence SHA-256 is `99EF41928E9FBB940C413E4D2040D790D840F834CCF680F74D9BD09741708473`. The runner SHA-256 is `D0CE51F42B1952080E1FEDAC3FFF57B768212F37004E1FCCC4BF18332FD77EF3`.

All 36 previous Model Delay close passes remain. The seven Model 1 cases and both Model 0 timing cases now pass the close check. Slew 0 also passes the strict check. The totals are 45 close passes and 35 strict passes. Every strict pass also passes the close check. All 36 Grain Delay cases keep their previous metrics, status and sample hashes for both engines.

At Slew 0, 0.5 and 1, both engines start the left return at aligned frames 25027, 24951 and 23482. The measurement subtracts half the dry input and uses a wet threshold of `0.000001`. As Tone increases, the RMS of successive wet sample differences increases in both engines.

Model 2 has an RMS error of `0.021353323` against a limit of `0.000743735`. The reference repeats differ by `0.014290038` RMS. The lower bound for identical native repeats is `0.007145019` RMS. The peak and side differences are `0.365595` dB and `0.030687` dB.

### Repeat-adjusted close check

The repeat-adjusted check adds the full reference gap to the original RMS limit. It keeps the 0.5 dB peak and side limits and the control direction checks. The runner adds both repeat gaps and `1/32768` to get `residualTolerance`. For identical native repeats, `residualTolerance - 1/32768` gives the reference gap. The adjustment uses this measured gap once.

The two Model 2 errors are `0.021347174721` and `0.021353323024`. The larger error exceeds `0.014290038484 + 0.000743735443 = 0.015033773927` by `0.006319549097`. The midpoint of the reference waveforms gives the smallest possible maximum error for a deterministic output. The native waveform differs from that midpoint by `0.020119190749` RMS. Thus the measured reference variation does not account for the full difference.

The adjusted result stays at 45 of 46. The separate Model 2 run also exceeds its adjusted limit: `0.021369389586` against `0.014798783318`. Its peak difference is `0.732579` dB. The native sample hashes match across the baseline, focused and full runs.

Run `python tools\differential\delay_close.py <run-folder>` to compare the original and adjusted metrics. Use the folder that contains `index.json` and `evidence.jsonl`. The control direction measurements appear in the full run result.

### Original matrix

The frozen matrix has 46 Model Delay cases and 36 Grain Delay cases. It keeps the control renders that prove the fixed source and routing state.

The Model Delay cases cover its model, Ping Pong, filters, Input Gain, Drive, Slew, Feedback, Crossover, Tone, Width, Dry / Wet, times, Sync, and Link. The Grain Delay cases cover Time, Rate, Density, Tilt, Spread, Detune, Pitch, Width, Dry, Wet, Feedback, and Sync.

The isolated proof renders both engines from the same dry-input WAV samples. It requires equal target and input latency. It requires every source and routing readback value to match. Every case keeps both Equator2 and Solstice WAV repeats. The run writes 328 case WAV files and two dry-input WAV files.

The proof uses an aligned residual of `max(RMS(r1 - n1), RMS(r2 - n2))`. The tolerance adds the two repeat residuals and `1/32768`. The strict result requires every metric and the residual to pass.

The clean run at `281bcbf` renders all 82 cases and keeps 328 case WAV files and two dry-input WAV files. Model Delay passes 1541 of 1932 scalar metrics and two of 46 cases. Grain Delay passes 874 of 1512 scalar metrics and three of 36 cases. The Grain result and every Grain WAV are exact.

Three isolated Input Gain `1` repeats give the same 37 of 42 scalar passes and the same `0.030484229245142 dB` peak difference. The Model 2 peak changes across reference renders. Four clean or isolated runs give six, seven, six, and seven scalar passes for that case. The native Model 2 output stays sample-equal across the isolated repeats.

The matched wet route subtracts the shared dry-input render from Ping Pong `1`. Three isolated repeats keep the same Equator2 and Solstice WAV hashes. The side RMS difference falls from `0.781958315234995 dB` to `0.029959556528034 dB` against a `0.05 dB` tolerance. The right-from-left and left-from-right gains keep the two-way product at `2.25`. Both wet channels peak in correlation at zero sample offset, so the test adds no phase shift.

The Model misses group around 28 `band00Db` cases, eight `band01Db` cases, and seven residual cases. The Grain misses group around 28 `band00Db` cases and four window or stereo cases. The strict proof data in [delay-matrix.jsonl](delay-matrix.jsonl) keeps the first failed metric, residual, pairing state, and scalar metrics for each case.
