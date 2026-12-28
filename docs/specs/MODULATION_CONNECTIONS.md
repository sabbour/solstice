# Modulation connections

You can use a gesture, a note, or a moving control to change a sound while you play. Each connection gives one source its own amount and curve at one destination. For example, two notes can open the same filter by different amounts. The cutoff knob still shows the setting that you saved.

## Background

The [preset format](PRESET_FORMAT.md#modulation-and-curves) stores connections in `MODMATRIX`. The [index exports](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) identify the control at each destination. A name in the matrix proves that the control exists. Playback also needs a source value, a path to the control and a sound that responds to it.

These distinctions matter for older sounds. An upgrade can keep an unsupported connection and play the rest of the preset. Even a current connection can compile without receiving its gesture. The [coverage table](#native-coverage) separates these cases from measured audio.

## Behavior

### Read the two roles

A connection uses the exact ordered pair of stored `source` and `dest` IDs. Case, spaces, instance and index matter. The colon separates a module from its index. Instance numbers start at one. Indexes start at zero. The names below use `N` for an instance and ranges for separate IDs.

The native compiler recognizes 51 source IDs. An output in this table supplies a value. For example, `Amp Envelope:0` supplies the envelope output as a source but selects Attack as a destination.

| Stored source | Instances or indexes | Value and owner |
| --- | --- | --- |
| `Amp Envelope:0`, `Envelope N:0` | N = 2–5 | Envelope output for the note |
| `LFO N:0`, `Multi-mod N:0` | LFO 1–5, Multi-mod 1–2 | Lane output, with a triggered or shared clock |
| `Math N:0` | 1–4 | Result of the selected Math operation |
| `Strike N:0`, `Glide N:0`, `Slide N:0`, `Press N:0`, `Lift N:0` | 1–4 each | Note velocity, bend, CC 74, pressure or release velocity through Expression curve N − 1 |
| `Glidetracking:0` | One | Glide pitch tracking through `GLIDE0` |
| `Keytracking N:0`, `Note On Randomise N:0` | 1–4 each | Key position or draw for the note |
| `Note On Flip Flop 1:0` | One | Alternating value for the strike |
| `Macro:0` through `Macro:4` | 0–4 | Shared Macro 1, Macro 2, Macro 3, X and Y, respectively |

The editor shows `Strike 1:0` as Strike and `Glidetracking:0` as Glide. The latter is distinct from `Glide 1:0`. The editor must not merge the two IDs or replace one with the other. `Macro:3` is X, not the third macro. `Note On Randomise 1.0` is not a stored ID.

The destination map recognizes 1,813 IDs across all slot types. Each row gives the index order within one instance. The [generated map](../../src/preset/RouteIndexes.inc) and [field lookup](../../src/preset/Structural.cpp) connect the display names to the stored parameters.

| Stored destination module | Indexes | Settings in index order |
| --- | --- | --- |
| `Amp Envelope`, `Envelope N` (2–5) | 0–6 | Attack, Decay, Sustain, Release, Level, Pluck Off Level, Pluck Off Width |
| `LFO N` (1–5) | 0–2 | Frequency, Level, Fade |
| `Multi-mod N` (1–2) | 0–1 | Frequency, Level |
| `Math N` (1–4) | 0–4 | Source 1 Amount, Source 2 Amount, Scale Factor, Quantise Resolution, Lag Amount |
| `Source N` (1–6) | 0–3 | Level, Coarse, Fine, Pan |
| `Source N` (Wavetable) | 4–12 | Position, Pulse Width, Symmetry, Unison, Detune, Stereo Spread, FM Source Amount 1 and 2, Ring Mod Amount |
| `Source N` (Noise) | 13–14 | Width, Density |
| `Source N` (Granular) | 15–25 | Rate, Position, Grain Size, Grain Tilt, Grain Shape, Pitch Random Depth, Start Position Random Depth, Stereo Width, Sampler Index, Scan Rate, Grain Direction |
| `Source N` (Sampler) | 26 | Start Offset |
| `Source N Filter` (1–6), `Filter N` (1–2) | 0–9 | Cutoff, Resonance, Drive, Comb Delay, Comb Mix, Comb Feedback, Waveshaper Bias, Waveshaper Level, Tone HPF, Tone LPF |
| `Source N Mixer Gain` (1–6), `Ring Modulator Mixer Gain` | 0–4 | Filter 1, Filter 2, FX 1, FX 2, Dry |
| `Filter N Mixer Gain` (1–2), `Output Mixer Gain` | 0–2 | FX 1, FX 2, Dry |
| `FX Routing Gain` | 0 | Effect Routing Feedback |
| `Effect N` (1–12) | 0–101, 103–121 | The 121 [type and index pairs](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/route-indexes.json) in `effectIndexes` |

For example, Wavetable Offset, Granular Grain Width and Granular Frequency Random Depth select Position, Grain Size and Pitch Random Depth. `Filter N Mixer Gain` uses `Input N` settings. `Ring Modulator Mixer Gain` uses `Ring Mod` settings. Bitcrusher Blend selects Dry / Wet. Model Delay XFeedback selects Crossover. These display names never replace endpoint text.

`Source N:12` names Ring Mod Amount and never writes Noise Width. `Source N:13` and `Source N:14` write Noise Width and Noise Density only on Noise sources. Other source types keep their stored settings for these two indexes.

The [legacy field table](PRESET_FORMAT.md#field-identity-and-precedence) resolves the base setting in the same slot. A current field takes priority over an alias such as `Oscillator Wavetable Position` or `Reverb2 Mix`. A bad current value fails. A missing value uses the rule for the original format. A field alias never changes an index or creates a new route.

### Decide what plays

The engine checks each endpoint in its own role. For example, `Source 1:0` is a destination, not a modulation source. `Macro:0` is a source, not a destination. A known module with a bad instance or index fails, including `Source 7:1`, `Effect 1:102` and `Multi-mod 1:2`.

An upgrade from `2.0.6` through `2.0.10` remembers each original pair in memory. An amount edit, a node edit or a change of position keeps the pair. A new pair, a replacement endpoint or a reopened `2.0.11` copy gets current validation. A `1.x` mapping gets no upgrade under this rule.

| Pair after validation | Native result |
| --- | --- |
| Supported pair with an active destination | Both current and inherited routes use the live path. |
| Supported pair with an inactive slot type or an effect that is off | The route stays in place without a write. The engine checks it again after a type or power change. |
| Inherited pair outside the live matrix, with known roles and a resolvable setting or slot | The connection adds nothing. Other live routes still modulate the base. |
| Inherited pair with exactly one `No Modulation:0` | The opposite endpoint must be known in its role. The slot reads no source and writes no destination. |
| New unsupported pair, unknown endpoint, two placeholders or current placeholder | The candidate fails with `UnsupportedRoute`. |

An empty slot cannot substitute zero for its source. A constant curve can return one at zero. Thus `Lift 1:0` to `No Modulation:0` and `No Modulation:0` to `Source 1:15` both stay silent, even with nonzero weights. Neither `No Modulation:1` nor `no modulation:0` identifies an empty slot.

An inactive destination keeps its identity. For example, `Effect 1:13` still names Chorus Depth after a switch to Bitcrusher. An old `PARAM` record does not activate that destination. The [type change exports](../../test-data/equator2-2.0.11/evidence/mpe-init-dangling-routes/README.md) also show this behavior for Empty and for Wavetable Position on Noise. A route to a different effect type stays silent and does not block a current preset.

### Show one route in every view

The [matrix inspector](EDITOR_UI.md#inspect-routes-in-mod-matrix), `MOD PANELS` source pop-ups, destination pop-ups and knob rings read the same ordered connections. The matrix groups by the stored source ID in order of first appearance. Each group keeps the document order of its routes. Filtering, collapsing and scrolling never change the order of evaluation or the original route numbers in errors.

`No Modulation` and `No Destination` in the add row mean that the user has not chosen both ends. The draft has no route number and takes no slot. An inherited empty slot still counts toward the limit. Never fill it from a draft or offer it as a live pair.

During an amount or curve drag, each view shows the same preview for that pair. The native player applies the preview at the next audio block to held notes. Release commits one change. Keep the preview until the accepted revision replaces it. Cancel restores the previous value. A rejected preview names the pair and restores the accepted sound. A later response for an older revision cannot replace a newer edit.

### Read a live destination

The destination knob keeps its base tick and the static range from the stored routes. A separate dot shows the current native value on supported knobs. The dot can sit on the base tick when the live offset is zero. It can reach either end of the dial. It does not move the base tick or change the preset.

The `EFFECTS` inspector uses the same dot for a routed Dry / Wet, Wet, or Mix knob. The value comes from the shared effect control, not a new per-note selection. A Simple Delay shows the left and right Wet values on their own knobs. The value follows the native voice choice and tail hold of `effectValue()`. A disabled slot, a route for another effect type, and a mix without an active source have no dot.

For a per-note destination, the dot follows the most recent voice that still renders, including its release. When that voice ends, the dot follows the next most recent voice that still renders. The dot does not average notes. A shared destination uses the value that the shared processor applies, including its release hold and effect tail.

If the preset changes, the engine resets, or current feedback is missing, the dot disappears. The base tick and static range remain. Hosted ROLI Studio Player supplies no live destination values, so its knobs stay static.

The [live destination design](../design/phase-470-live-modulation.md) and the [live source feedback design](../design/live-source-feedback.md) cover these knobs. The first covers Filter 1 and Filter 2 Cutoff, Resonance, and Drive. It also covers Cutoff, Resonance, and Drive for Source 1 to Source 6 filters. Source filter feedback appears when the compiler applies a route and the filter displays that control. Source 1 to Source 6 Level, Pan, Wavetable Position, and Wavetable Symmetry use the same marker. Routed effect Dry / Wet, Wet, and Mix controls use the same path only for the current slot type.

Source Level uses the normalized value before gain conversion. Source Pan uses the raw value before stereo gain conversion. Wavetable Position uses the normalized position that cycle selection consumes. Wavetable Symmetry uses the phase-warp value converted to dial coordinates. Disabled, unrouted, type-mismatched, and unavailable controls show no dot. The dots do not show envelope amplitude or post-fader volume.

Other routed knobs, including `ROUTING` sends, do not all show a live dot. [#237](https://github.com/sabbour/solstice/issues/237) tracks the remaining markers.

Every other routed knob must also show the dot, as in Equator2. Examples are source Coarse and Fine, envelope times and levels, LFO Rate and Level, Math and Multi-mod controls, and the other effect settings. The engine sends the current value of each route source for the most recent voice that still renders. The editor puts each value through the curve and amount of its route and adds the results in the same dial units as the static range. Thus the dot moves inside the range that the knob already shows. A bipolar source, for example a bipolar LFO or Glide, moves the dot and the range on both sides of the base. It moves during the note and its release, and it disappears when that voice ends. A source that has no value without a voice, for example a Macro, shows no dot while no note sounds. A knob that has an applied value from the list above uses that value and not the route sum.

### Apply the curve and amount

Every stored connection counts toward the limit of 256. The engine rejects a duplicate ordered pair, including a second empty slot with the same IDs. The signed `weight` must fit a finite runtime float. The [import grammar](PRESET_FORMAT.md#stored-numbers) permits an exponent on a weight. Nodes and replacement values use decimal text. The coefficient range does not restrict the amount.

| Stored data | Result |
| --- | --- |
| Empty Expression curve | Identity in the selected domain |
| Empty route curve and zero weight, including `-0.0` | Valid pair, no runtime route |
| Empty route curve and nonzero weight | `UnsupportedCurveShape` |
| Populated route curve and zero weight | Validate the pair and points. The route contributes no offset or dependency. |
| Populated route curve and nonzero weight | Validate the pair and points, then apply the playback rule for that pair. |

The [transfer rule](SYNTH_ENGINE.md#transfer-rule) applies to all 20 Expression curves and each route. A populated curve has 2–16 finite points in file order. X never decreases. Route, Strike, Press, Lift and absolute Slide coordinates span 0 to 1. Glide and relative Slide span −1 to 1. The first Slide X must be 0 or −1. [Slide conversion](PRESET_FORMAT.md#load-time-changes) changes both coordinates for playback and keeps the coefficients.

The left coefficient bends the interval. An absent `coef` means zero. Each stored coefficient must be in `[-1,1]`, including the last one. At a repeated X, the first Y wins. The next interval starts at the last Y of that run. Outside the points, the nearest end holds. This also covers repeated endpoints and an all-vertical curve.

The source first applies its Expression curve, shape or polarity. For a route curve `C`, a unipolar input `u` gives `weight × C(u)`. A bipolar input `b` gives `weight × (2 × C((b + 1) / 2) − 1)`. An identity curve thus preserves the sign. The engine applies the stored weight once.

The matrix shows `100 × weight × scale` percent. The scale is 0.5 for source Coarse, Fine, Pan and Wavetable Symmetry. It is also 0.5 for Comb Mix, Comb Feedback, EQ Gain and Utility Pan. All other indexes use 1. A 50 percent Pan edit stores 1. Playback never halves that value again.

### Combine routes and notes

The [gesture connections](EDITOR_UI.md#connect-an-mpe-gesture) use the same ordered routes as the matrix. Each `Press N:0` lane from 1 to 4 must drive `Amp Envelope:4` and `Filter 1:0`. The [shared editor tests](../design/route-curve-compatibility.md#shared-editor-tests) cover both destinations on two member channels.

At each sample, events at the same offset keep input order. A new strike captures the note values once for all six slots. Each voice reads its own Expression, envelopes, triggered lanes and note values. Inputs to a lane take effect before its output feeds another route. The current position supplies one value to all consumers before the clock advances.

The compiler orders envelopes, LFOs, Math lanes and Multi-mod lanes by their route dependencies. The processor evaluates each lane once for one voice sample. A current nonzero route cannot form a cycle. An inherited cycle keeps its stored setting and adds no runtime dependency. Glide and Press values received before Note-on start the new voice at those channel values, just as Slide captures its relative origin.

For each destination, the engine starts from the stored base, not the last sample. It sums signed offsets in file order without a limit on each addition. [Keytracking Scale and limits](MODULATION_SOURCES.md#keytracking) act on that sum before the engine adds the base. The engine limits the result to the destination range before conversion to sound units. A base of 0.8 plus 0.4 minus 0.3 gives 0.9, not 0.7. This includes mixed macro and note inputs.

Source Level and Pan precede the source filter. Source sends feed the voice mix. The two filters process that voice before its filter sends join the direct sends. For an output bus, note offsets change the normalized mixer setting before gain conversion. The Amp Envelope route then adds to the linear gain and limits it to 0–1. Each voice applies its output gains before the shared effects.

A current-format preset can have no Amp Envelope route to an output bus. Equator2 then plays each voice at the full output gain. The level is the same for each Amp Envelope stage, Amp Envelope Level and Noise velocity. The voice continues after Note-off until the engine steals it, so a held Noise sound never stops. The Equator2 init preset therefore routes the Amp Envelope to all three output buses, and Strike to Amp Envelope Level. The Solstice default Noise preset keeps these init routes, so its notes release and respond to velocity as in Equator2.

The same rule applies to each bus. When the Amp Envelope routes only to the Dry bus and the voice plays through FX 1 at a nonzero gain, the FX 1 gain does not follow the envelope. The voice then keeps playing on FX 1 after its release ends, and it stops when its output is exactly zero or through the release gate, which stops it after 20 ms below −80 dB. When the Amp Envelope routes to every bus that has a nonzero gain, the voice ends when its release ends, even if the last tick of the gain ramp has not reached zero. Equator2 renders show this cut at the end of the release. A preset with a Granular source always ends a routed voice when its release ends.

Equator 1 presets route the Amp Envelope to source levels and never to an output bus. Studio Player ends such a voice with the Amp Envelope Release, also for a source that no route connects to the envelope. The Amp Envelope does not change the output gain of the voice. Only the source level routes apply its shape and Level. In Equator2, Amp Envelope Level 0.5 gives the same level as a route weight of 0.5, and a source that Envelope 4 alone controls ignores the Amp Envelope Sustain and Level. Solstice keeps this behavior for Equator 1 presets.

Macros and free clocks belong to the instrument. A free Multi-mod clock takes Frequency from global inputs. Each voice can still change its own Level. A per-note Frequency needs a triggered clock. The shared Big Reverb uses the largest nonnegative Slide value among sounding voices. It holds the last value through the tail. No voice wins by traversal order.

Release keeps the note values until the voice ends. A stolen voice loses them. A live edit keeps the identities and compatible state of held notes. Reset, preset replacement and project restore start fresh. The [note rules](MODULATION_SOURCES.md#start-and-release-a-note) define stream boundaries. Preset and project bytes contain no live offsets, phases, draws or counters.

## Native coverage

At [c4a391ea](https://github.com/sabbour/solstice/tree/c4a391ea2115989c6c61a770d9b721fa568003c9), [RuntimePreset](../../src/synth/RuntimePreset.cpp) accepts the nonzero pairs below in at least one configuration. The [voice processor](../../src/synth/SourceProcessor.cpp) and the shared processor supply the playback paths. A pair counts once across all compatible settings. A path means that the destination reads the source. Separate audio tests measure curve response, timing and agreement with Equator2.

`S` means each `Source N` from 1 to 6. `E` means each `Effect N` from 1 to 12. `M` means both indexes of both Multi-mod lanes. The 11 note outputs are four Keytracking, four Randomise, two Multi-mod and one Flip Flop. Each source row adds the listed destinations to any earlier row for that source.

| Source | Destinations | Compiler pairs | Paths with a source read |
| --- | --- | ---: | ---: |
| `Amp Envelope:0` | `Output Mixer Gain:0–2`, `S:24` | 9 | 9 |
| `Strike 1:0` | `Amp Envelope:4`, `Envelope 2:4`, `Filter 1:0`, `S:4`, `S:18` | 15 | 15 |
| `Envelope 2:0` | `Filter 1:0`, `S:4`, `S:18` | 13 | 13 |
| `Slide 1:0` | `Filter 1:0`, `LFO 1:1`, `E:57` | 14 | 14 |
| `Press 1:0` | `S:20` | 6 | 6 |
| `Glidetracking:0`, `LFO 1:0` | `S:1` | 12 | 12 |
| All five macros | `S:1` | 30 | 30 |
| `Macro:0` | `S:0`, `Filter 2:0` | 7 | 7 |
| `Macro:1` | `S:15`, `S:17` | 12 | 12 |
| `Macro:2` | `Amp Envelope:0`, `Envelope 2:0` | 2 | 2 |
| `Macro:3`, `Macro:4` | `E:14` and `E:16`, respectively | 24 | 24 |
| Each of the 11 note outputs | `S:0,2,3,4`, all 30 source sends, three Filter 1 sends, three output gains, `Amp Envelope:4`, `Filter 1:0` | 682 | 682 |
| Nine note outputs other than Multi-mod, five macros, `Strike 1:0`, `Press 1:0` | `M` | 64 | 64 |
| `Slide 1:0` | `M` | 4 | 0 |
| **Total** | | **894** | **890** |

The source type must match each type-specific setting. Chorus uses indexes 13 to 16. Big Reverb uses 57. Both LFO paths need LFO 1 Wave Shape 4, Polarity 1, Trigger on, Sync off and Fade 0. The coarse path samples the triangle at grain launch with Update Grain Pitch off. The Slide input to LFO Level needs that downstream path to affect audio.

Envelope 2 through 5 accept live Attack, Release, Level, Pluck Off Level and Pluck Off Width from independent sources. The Amp Envelope also accepts live Decay and Pluck Off inputs. These routes use the stored envelope settings and preserve stage progress when a time changes.

Filter 1 accepts live Comb Delay, Comb Mix, Comb Feedback, Waveshaper Bias, Waveshaper Level and Tone HPF. Filter 2 accepts live Resonance, Tone HPF and Tone LPF. The three Filter 2 mixer gains also accept live routes. Each voice applies these controls before its filter output joins the buses.

LFO Fade accepts live inputs and changes the fade time of its lane. Math Scale Factor, Quantise Resolution and Lag Amount change the selected Math operation. The Amp Envelope can move Wavetable Pulse Width, Symmetry, Unison and Stereo Spread. The envelope uses the level of the current note, including its release.

Every Math operation multiplies its result by twice the Scale Factor, so the default of 0.5 gives unity. Max Threshold returns the lower input and Min Threshold returns the higher input. The names describe the limits that each operation applies.

Quantise follows the Equator2 step law. For resolution `r`, the step count is `floor(253 × r² + 2)`, so the output has that count minus one equal intervals. The input rounds half up to the nearest interval. A route to source Pan adds the route amount times the source value directly to the stored Pan, which spans −1 to 1. A Math route with amount 0.8 and an output of 1 thus moves Pan from center to 0.8. Macro, LFO, envelope and Strike routes use the same range. A route to source Fine adds 99 cents for each unit of amount times source value. The stored Fine value uses 99 cents times its cube, so a route of 0.125 matches a stored Fine of 0.5.

`FX Routing Gain:0` accepts the supported modulation sources. It changes feedback live in routing modes 2 and 3. Modes 0 and 1 keep the stored value. Rack bypass also keeps the stored value.

On a Wavetable source, `Source N:10` and `Source N:11` control FM amounts 1 and 2. Each note adds the route offsets to the stored amount and limits the result to 0 through 1. The selected modulator needs no direct send. If the amount or modulator level stays at zero, FM needs no asset for that input.

The remaining effect controls accept live routes on Model Distortion, Big Reverb, Room Reverb, all five EQ bands, Filter, Flanger, Phaser, Noise Gate and Utility Pan and Width. Each active slot keeps its own settings and history. A route to a different effect type keeps its stored destination and adds no runtime write.

`Ring Modulator Mixer Gain:0–4` accepts live routes to Filter 1, Filter 2, FX 1, FX 2 and Dry. Each voice applies its own send offsets to the Ring Modulator output before it joins the buses. The stored gain supplies the base.

Per-note routes to shared effects hold the last active voice value through the effect tail. A new note can replace that value. Big Reverb Dry / Wet uses the largest nonnegative Slide value among sounding voices and holds it after release.

When Slide 1 is the only active per-note input to Room Reverb Dry / Wet, the newest voice controls the mix. If another per-note source contributes, the voice with the largest absolute combined offset wins. This includes routes that mix Press and Slide. Global inputs add to the mix without changing voice selection.

The [note source limits](MODULATION_SOURCES.md#native-implementation-gates) also apply. Multi-mod to either Multi-mod lane fails at nonzero weight, including a self-route. A valid populated zero-weight self-route can occupy a runtime entry without a dependency. A nonzero per-note input to free Frequency fails. An inherited flag cannot repair an invalid active source rule.

**Four compiled pairs lack a source read.** Both Frequency and Level on `Multi-mod 1` and `Multi-mod 2` receive zero instead of `Slide 1:0`. A curve with a nonzero first Y can give a fixed offset. Eight more paths to these destinations read raw Strike or Press instead of their Expression results. These need a curve correction, not eight more pairs.

The current parser accepts decimal weights. Exponent input belongs to [#302](https://github.com/sabbour/solstice/issues/302). A populated zero-weight Amp output or Strike level route can select routed envelope or velocity behavior. Zero contribution and removal need separate audio comparisons. The source Level path also limits macro and note inputs separately. The mixed-sign test below requires a single final limit.

### Installed connection count

The [library audit](../../test-data/equator2-2.0.11/evidence/preset-audit.md#existing-route-work) groups 53 first failures into 11 families. Those counts describe files, not all their connections. The separate endpoint count uses all `MODMATRIX` records in the same 2,434 Factory Library and Soundpack files, including templates. It excludes the 675 `1.x` files.

The 1,759 remaining files contain 95,898 connections. Removing 22 placeholders first and then 773 zero weights leaves 95,103 records. Each row below counts distinct ordered ID pairs after that selection. A pair can occur in both format groups. The union counts it once.

| Selection | Distinct pairs | In compiler matrix | With source read | Missing source-to-destination path |
| --- | ---: | ---: | ---: | ---: |
| `2.0.6`–`2.0.10` | 6,156 | 361 | 357 | 5,799 |
| `2.0.11` | 493 | 49 | 47 | 446 |
| Union | 6,259 | 365 | 361 | 5,898 |
| Union with matching slot types | 6,157 | 364 | 360 | 5,797 |

The last row first discards records whose stored source or effect type does not own the destination index. It uses the type ranges above and `effectIndexes`. It keeps disabled slots and ignores other settings, asset availability and load failures. Thus **5,797** is the gap in type-compatible endpoint coverage, not a count of failed renders or permission to enable every pair. For example, the set includes a nonzero Multi-mod self-route. Feedback needs a measured rule before playback.

The four missing Slide paths occur in 94 records. Of these, 73 target Level, three target triggered Frequency and 18 target free Frequency. The last 18 remain blocked under the free-clock rule. The other 76 need live Slide input. A successful upgrade alone does not close that gap.

## Rules

### Keep edits lossless

The editor distinguishes a known field from a proven edit. The [route fixtures](../../test-data/equator2-2.0.11/evidence/mpe-init-effect-moves/README.md) define insertion order and the straight two-point curve. Add requires a selectable source, a proven destination instance and index, and the matching type. An existing pair gets focus instead of a duplicate. A placeholder is never a choice. Native preview checks the resulting pair separately.

The [structural planner](../design/structural-editing.md#add-or-remove-a-route) uses the observed non-effect instances, not the expanded destination map. For example, it can add `Source 1:4` but cannot infer permission for `Source 6:4`. Effect moves carry the matching routes, amounts and curves. A type change warns about missing destinations and leaves those routes in place.

An amount edit changes the weight token. A route node drag changes Y and, for an interior point, X. Expression edits keep the end positions and the stricter [interior point rules](PRESET_EDITING.md#change-the-preset-structure). A replacement pair takes the old weight and the default curve. Removal or replacement requires a fully known empty or two-node connection. Unknown attributes, extra children or more points block a destructive edit.

Open and Save without an edit and undo to the opened state return the original bytes. Upgrade and unrelated edits preserve complete connection and Expression blocks, including line endings, absent coefficients, signed zero and opaque data. No operation sorts imported ties, merges steps or writes an inheritance flag. The [host readback](../../test-data/equator2-2.0.11/evidence/host-vst3-structure/README.md#route-order) preserves both orders of tied destinations.

### Reject a damaged candidate

Missing attributes, an invalid number or a missing or duplicate curve wrapper produce a parse error at the input span. A bad Expression curve blocks playback even without a route. The desktop and Solstice VST3 identify the first failing route by its original one-based position and both IDs. They distinguish `UnsupportedRoute`, `DuplicateRoute`, `UnsupportedCurveShape`, `UnsupportedModulationRule` and `RouteLimitExceeded` at route 257.

The engine prepares the entire candidate and resolves required assets before the swap. Failure leaves the accepted sound and held voices intact. A stale or unsafe edit leaves the document unchanged. The [audio callback](../ARCHITECTURE.md#audio-engines) reads fixed data without allocation, parsing, locks or file access.

## Acceptance

1. A generated pair sweep distinguishes rejection, inherited base, inactive slot, zero contribution, live input and measured sound. Each positive case changes one input with a nonzero route and a connected audio path. A zero-weight control and a removed-route control expose any change of envelope or velocity behavior.
2. Each of the four Slide pairs moves a separate Multi-mod lane that drives cutoff or Pan. Two held member channels receive different CC 74 values at known sample offsets. Frequency changes the subsequent phase advance. Level changes the current output. A constant first Y exposes a missing read. Bent Strike and Press curves change all eight corresponding inputs. A free clock rejects per-note Frequency.
3. An input of 0.5 through Strike ending at 0.5 gives 0.25. A unit route with left `coef="0.5"` and weight 0.5 adds 0.03125. A live Filter 1 render at velocity 64 differs from the straight control. The [curve vectors](../design/route-curve-compatibility.md#b-bends-and-vertical-steps) cover both signs, 2 and 16 points, adjacent floats at a step and both Slide modes.
4. `Macro:0` and `Keytracking 1:0` to `Source 1:0` give 0.9 in either order for the mixed-sign example. Opposing inputs cancel before saturation. Held notes, release, voice reuse, reset, a live edit and different block splits preserve the stated ownership. A shared reverb tail keeps its last Slide value.
5. All five older formats preserve both placeholder forms alongside a live Glide route. Removing the placeholders leaves both channels identical. Reopen as `2.0.11`, a bad opposite role, duplicate pairs, route 257 and malformed curves each produce the specified failure. Unrelated edits and undo preserve every unowned byte.
6. The [installed tests](../../tests/host/LocalPresetTests.cpp) render both MPE and Standard variants at 48 kHz for 94 stereo blocks of 512 frames. Hunter Killer gives finite nonzero RMS and identical RMS and sample hash without placeholders. Trigger Happy and Amazon Gold Texture give finite RMS above `0.0001`. Trigger Happy route 38 targets Bitcrusher Tone on Simple Delay. The generated Filter 1 case measures the audible bend instead.
7. Each new playback claim needs a fixed-MIDI [Equator2 comparison](../design/differential-parity.md#slice-e-modulation-and-mpe). The record gives the pair, slot type, curve, amount, input timeline, destination movement, control, repeat variation and audio metric. Missing assets, skipped renders and unchanged base settings earn no live credit. Presets and audio stay local.
8. Filter two interleaved sources to a common destination. A negative amount on the second match changes only that pair. A curve preview reaches a held note without a second attack. Cancel restores the original value. Commit, undo and redo give the same value in both editors and preserve the evaluation order.

## Delivery

[#274](https://github.com/sabbour/solstice/issues/274) owns live modulation and comparison. [#283](https://github.com/sabbour/solstice/issues/283) owns legacy field resolution. [#286](https://github.com/sabbour/solstice/issues/286) tracks installed compatibility. [PR #313](https://github.com/sabbour/solstice/pull/313) covers placeholders, bends and repeated X under the [route compatibility design](../design/route-curve-compatibility.md).
