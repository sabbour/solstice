# Fixed MIDI effect ledger

The matrix compares two fresh Equator2 renders and two fresh Solstice renders for each preset that both engines accept. The record contains no audio.

Each row identifies the preset by UUID and SHA-256. It records the slot order, power, routing, setting overrides, MIDI, and render format. All rows use the built-in Pink Noise source and no assets. Most rows use two notes of different velocities. The effect modulation mode rows add an overlapping note on another channel.

The [setting ranges](../vst3-effect-readback/readback.json) and the [routing ranges](../../../../preset-schema/2.0.11.field-values.json) give the case values. The matrix samples continuous ranges at the minimum, midpoint, and maximum. It tests each value in a stepped range. Sixteen reference effect types contribute 146 setting rows, including five EQ type settings that Equator2 reads but does not export.

The [differential design](../../../../docs/design/full-synthesis.md#prove-sound-behavior) defines the metrics and tolerance. A native compile rejection has no comparison result. A reference state or render error identifies the point that prevented comparison. Both outcomes differ from an audio mismatch.

## Mixed routing

The [before](mixed-routing-before.json) and [after](mixed-routing-after.json) reports isolate routing with a signal in FX 1 and no signal in FX 2. Each report uses the same four presets.

With an empty rack, Equator2 RMS is `0.036297994034` in both routing modes. Before the fix, Solstice Mixed RMS was `0.074136843532`, twice its Parallel RMS of `0.037068421766`. With Utility Gain set to zero in slot 7, Equator2 Mixed goes silent. Before the fix, Solstice Mixed still gave `0.037068421766`.

Solstice now clears the direct FX 1 output in Mixed mode. Both engines return silence with slot 7 muted. The empty rack still has an RMS difference of `0.000770427732` against a tolerance of `0.000030517578125`.

## Family results

The [frozen input manifest](equator2-effect-fixtures.jsonl) lists all 556 cases and their native compile results. The [default renders](family-defaults.json) record the first result for each family. Each RMS mismatch has a tolerance of `0.000030517578125`.

Solstice accepts 231 cases and rejects 325 cases. The rejected cases include 304 active effects from unimplemented families and nine non-neutral Utility settings. Eight cases select an unimplemented feedback routing mode. Four cases use the unsupported Strike route to Utility Gain.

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

## Binary Ninja observations

The Equator2 PE view has Bitcrusher and Grain Delay parameter strings. It also has the Mixed with Feedback and Parallel with Feedback labels. Symbols identify the effect lane, routing, and effect editor views. Function cross-reference lookup did not identify a DSP routine from the parameter strings. These observations give control names, not DSP equations or feedback timing. The fixed renders establish the Mixed routing behavior.
