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
| Model Dist | 7 | 44 | Native rejects effect 1 | — |
| Flanger | 8 | 24 | Native rejects effect 1 | — |
| Phaser | 9 | 27 | Native rejects effect 1 | — |
| Noise Gate | 8 | 25 | Native rejects effect 1 | — |
| Utility Gain | 6 | 18 | Output RMS mismatch | 0.001059863289 |

The neutral EQ has the same output RMS as the empty rack in each engine. The empty rack mismatch remains after the routing fix. The other default results show differences without isolating a DSP cause.

The [Utility Gain sweep](utility-gain.jsonl) adds three cases. Both engines mute at `0`. Both increase their own RMS by 36 dB from `0.5` to `1`. Their absolute RMS differs at both nonzero values.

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

The native model interpolates between the measured mix gains. In the Pink Noise sweep, the full-mix gain relative to zero mix is `1.84` from 1.5 to 3 kHz and `0.59` from 3 to 6 kHz. The gain falls to `0.29` from 6 to 12 kHz, close to the gain of the direct path. The model filters the delay input with a 42 Hz high-pass and a fourth-order 3 kHz low-pass. Both filters use Butterworth responses. A 0.32 dB peaking filter at 2.25 kHz with Q 2 closes the fully wet band miss. The integrated source timeline uses a `1.035` full-mix endpoint.

For each channel, `f` is the filtered input. The fractional tap `v` reads the delay with `f` at the write position. The rack then stores `f + 0.2 × v`. With mix gains `a` and `b`, the output is `a × x + b × (0.300365 × x + 1.55 × v)`. See the [effect design](../../../../docs/design/full-synthesis.md#slice-g-effects) for delay and phase equations.

The comparison uses the frozen 48 kHz format, 512-frame blocks, 98304 output frames, and fixed MIDI. The reference host processes one silent block before these frames. The isolated comparison processes the same silent block before it feeds the empty Equator2 rack output to the native rack. Each comparison uses three new instances per engine. The end-to-end run takes empty-rack anchors before the sweep, after case 10, and after the sweep.

This run uses the symmetric metric definitions from `test/issue-237-symmetric-harness` at `5b2384c`. It keeps the frozen host timeline. The onset tolerance adds both repeat spreads, both anchor spreads, and 64 frames. The stochastic tolerance is `3 × sqrt(SE_eq² + SE_native²) + anchor_eq + anchor_native + q`. The floor `q` is 0.05 dB for levels and 0.25 dB for bands and ratios. The isolated comparison uses no anchor allowance. The original ledger uses both repeat spreads plus `1/32768` for unit metrics or 256 frames for onset.

To repeat the original comparison, set `SOLSTICE_EFFECT_CASE_FILTER=Chorus/`. Run `solstice_tests_host_differential --test-case="compare Equator2 and Solstice effects"`. It records the results before it reports mismatches.

All 556 frozen preset hashes match. The compiler accepts 251 cases and rejects 305. The 13 Chorus cases account for the increase from 238 accepts. The native repeats match sample for sample.

The [scalar results](chorus-after.jsonl) contain the empty control and all 13 cases. Each case records all symmetric and original metrics with the measured differences and tolerances. The table shows the number of failed metrics in each symmetric comparison. For each row, the worst end-to-end metric has the largest ratio of difference to tolerance.

| Case | Original first failure | End-to-end failures | Worst end-to-end difference / tolerance | Isolated rack failures |
| --- | --- | ---: | --- | ---: |
| Type 4, defaults | Output RMS | 3 | Onset: 128 / 64 frames | 0 |
| Depth 0 | Output RMS | 5 | Onset: 128 / 64 frames | 0 |
| Depth 0.5 | Output RMS | 4 | Onset: 128 / 64 frames | 0 |
| Depth 1 | Output RMS | 1 | Onset: 128 / 64 frames | 0 |
| Speed 0 | Output RMS | 4 | Onset: 128 / 64 frames | 0 |
| Speed 0.5 | Output RMS | 4 | Onset: 128 / 64 frames | 0 |
| Speed 1 | Output RMS | 6 | Onset: 128 / 64 frames | 0 |
| Stereo Width 0 | Output RMS | 4 | Onset: 128 / 64 frames | 0 |
| Stereo Width 0.5 | Output RMS | 3 | Onset: 128 / 64 frames | 0 |
| Stereo Width 1 | Output RMS | 4 | Onset: 128 / 64 frames | 0 |
| Dry / Wet 0 | Peak | 0 | Onset: 64 / 64 frames | 0 |
| Dry / Wet 0.5 | Output RMS | 6 | Onset: 128 / 64 frames | 0 |
| Dry / Wet 1 | Output RMS | 7 | Loud note: 2.599615 / 0.331887 dB | 1 |

The initial run passed twelve isolated cases. The fully wet case missed the 1.5 to 3 kHz band. Its normalized band level was `−7.73415022 dB` in Equator2 and `−9.92532184 dB` in the native rack. The difference was `2.19117162 dB` against a `2.04976992 dB` tolerance. The first unfiltered model missed the fully wet 6 to 12 kHz band by `12.369 dB`. Input filtering reduced that error. A smaller stereo phase offset also reduced the side-to-mid errors. The 0.32 dB peaking correction gives a 13/13 isolated pass.

The initial run passed only Dry / Wet zero across all symmetric end-to-end metrics. Its original peak error remains `0.004461839795113` against `0.000030517578125`. The 12 nonzero-mix cases failed onset because the native minimum-Attack Noise source started 128 frames early. The isolated rack receives the same empty Equator2 output and passes onset, so Chorus phase and rack latency do not cause the misses. The integrated source envelope gives a 13/13 end-to-end onset pass without a Chorus latency change. The remaining level and shape differences belong to the baseline Noise source.

## Binary Ninja observations

The Equator2 PE view has Bitcrusher and Grain Delay parameter strings. It also has the Mixed with Feedback and Parallel with Feedback labels. Symbols identify the effect lane, routing, and effect editor views. Function cross-reference lookup did not identify a DSP routine from the parameter strings. These observations give control names, not DSP equations or feedback timing. The fixed renders establish the Mixed routing behavior.

The follow-up found the Utility Pan, Utility Width, Utility Phase Shift L and R, and Utility Output Config strings. The `UtilityView` and `EffectRoutingConfigView` symbols identify editor classes. The render comparisons give the output order and gains.

The source check found the Pink, Noise Width, and Noise Density strings and the `NoiseView` editor class. It found no named DSP routine for the noise source. The held-note and width renders establish the source behavior.

The output check found a `Limiter` string and Filter Waveshaper labels. The function names did not identify an output limiter. The gain fits show no output limiting in the tested paths.
