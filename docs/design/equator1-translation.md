# Design: Equator 1 translation

Issue: [#380](https://github.com/sabbour/solstice/issues/380). Spec: [Equator 1 playback](../specs/EQUATOR1_TRANSLATION.md). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

A musician can select an Equator 1 sound and play it with the native processor. The editor keeps the source file open for playback. The processor gets a separate set of values, so a translation cannot replace the original preset.

## Starting point

If a playable document has no editable upgrade, [`PresetSession`](../../src/editor/PresetSession.cpp) gives it `PlayOnly` access. [`upgradeTo2011`](../../src/preset/Upgrade.cpp) accepts `2.0.6` through `2.0.10`. Today, [`compileRuntimePreset`](../../src/synth/RuntimePreset.cpp) also sends a playable `1.x` document to this function. The version check stops playback before the compiler reads a source.

An extra entry in the upgrade list cannot fix that failure. For example, the first oscillator has a numeric `OSC 1Waveform` instead of a `WAVETABlE` slot. The oscillator level connection names `Oscillator Level:0`, but the level parameter names `OSC 1Level`. The two names need separate lookups.

## Installed documents

The local survey read the `EQUATOR_PRESET` root in every `.equatorpreset` under `C:\Users\Public\Documents\ROLI`. The XML declaration says `1.0` even in Equator2 files. The root version gives these counts, consistent with the [format survey](../specs/PRESET_FORMAT.md#survey-results):

| Version | Factory Library | Soundpacks | Paths |
| --- | ---: | ---: | ---: |
| `1.9.0` | 180 | 26 | 206 |
| `1.9.1` | 1 | 1 | 2 |
| `1.9.3` | 68 | 68 | 136 |
| `1.9.4` | 53 | 53 | 106 |
| `1.9.6` | 34 | 34 | 68 |
| `1.9.7` | 24 | 24 | 48 |
| `1.10.2` | 0 | 2 | 2 |
| `1.11.0` | 0 | 11 | 11 |
| `1.12.1` | 0 | 96 | 96 |
| **Total** | **360** | **315** | **675** |

The factory files sit under `Equator2\Factory Library\Presets\equator1`. The separate `Equator\Factory Library` contains no preset files on this machine. The pack files sit under `Soundpacks\<pack>\Equator\Presets`. The 675 paths contain 468 distinct preset UUIDs. An audit that groups by UUID loses coverage.

The following names describe the union of the nine formats. An index `i` runs from 0 to 3 for gesture curves and from 0 to 4 for macros.

| Parent | Direct records and attributes |
| --- | --- |
| `EQUATOR_PRESET` | `version`, `uuid`, `tags`, optional `description` and `soundDialIndex` |
| Root sound records | `PARAM` with `id` and optional `value`, `MODMATRIX` with `CONNECTION` children |
| `KEYTRACKING`, `KEYTRACKING2`, `KEYTRACKING3`, `KEYTRACKING4` | Optional `mode`, ordered `NODE` children with `pitch` and `amount` |
| `STRIKEi`, `BENDi`, `RISEYi`, `PRESSi`, `LIFTi` | `Point` with `X`, `Y` and optional `Coefficient` |
| `MacroToAliasState` | `MAPPING` with `MacroID` and `AliasID` |
| `MacroValues` | `Macro:i` with `Value`, sometimes `MacroDescriptions` |
| `MacroDescriptions` at the root or inside `MacroValues` | `MacroDescripton:i` or `MacroDescription:i` with `Value` |
| `SAMPLER` | `Module_0` and `Module_1`, each with `Instrument` and its `UUID` and `Name` in either order |
| `TouchDimensionsConfiguration` | `Sensitivities` with `Strike`, `Glide`, `Slide`, `Press` and `Lift` children with `Value` |
| `RISEControllerSensitivities` | `FirmwareVersion` with `Strike`, `Pressure`, `Glide`, `Slide`, `Lift` attributes or `StrikeSensitivity`, `GlideSensitivity`, `SlideSensitivity`, `PressSensitivity`, `LiftSensitivity` children with `Value` |

The files contain 245 to 291 parameters each. Across the survey, 81 IDs occur without a `value` in at least one file. No file repeats a parameter ID. None contains `CURVE_STATE`, `WAVETABlE`, `EFFECT_CHAIN` or `MULTI_MOD`.

## Keep the document separate from playback

[`preset`](../../src/preset/Preset.cpp) reads the root once with the tolerant lexer. For the nine versions in the table, it reads the legacy records into a typed view of the immutable `PresetDocument`. The view keeps source spans and borrows bytes for the lifetime of the document. It requires one balanced root and a valid UUID. It accepts records at their documented parent, so a lookalike inside an unknown block cannot set a control.

The reader uses pure C++ over bytes. It owns grammar and diagnostics, not paths, JUCE, VST3 or synth types. It keeps the exact spelling of every ID and distinguishes absent records, absent values, empty tokens and explicit zero. It parses complete finite [stored numbers](../specs/PRESET_FORMAT.md#stored-numbers) and reports the offset of a bad token or duplicate. It preserves unknown bytes without an XML round trip.

The legacy view leaves `PresetDocument::valid()` and `canUpgradeTo2011` false. A readable root alone does not validate the sound. The worker in `synth` selects the legacy compiler before the upgrade call. An unlisted `1.x` version returns an unsupported-version diagnostic. The 2.x parser still requires one curve state per connection.

The compiler builds a [`RuntimePreset`](../../src/synth/RuntimePreset.h) directly. It reuses the existing numeric conversions, route checks and asset loader where the measured behavior agrees. It never emits a synthetic `2.0.11` file. A missing setting uses a version-specific default from Studio Player readback. An invalid token cannot select a default. An active setting without a known conversion stops compilation at its original span.

The shared `editor` keeps the saved bytes and digest and rejects edit and save commands. `ui` receives the existing play-only state and typed status. Desktop `app` owns engine selection and `host` owns Studio Player. The worker prepares the entire candidate, including the asset owner. The audio callback adopts the latest accepted revision at block entry without parsing, file access, allocation or locks. The owner retains decoded assets until the old processor retires.

## Assign the six sources

The tables give the exact file spellings and the proposed runtime destinations. They distinguish the field assignment from its sound. A stored number alone cannot establish a gain law, enum order or waveform identity. The [reference cases](#compare-the-sound) establish those conversions before the compiler accepts them.

The slot number is one-based. Array indices are zero-based. Each prefix joins its suffix without an extra space.

| Fixed source | `PARAM.id` prefix | `sources` index | `config.source` | Asset selector |
| --- | --- | ---: | --- | --- |
| Oscillator 1 | `OSC 1` | 0 | `WavetableAsset` | `OSC 1Waveform` |
| Oscillator 2 | `OSC 2` | 1 | `WavetableAsset` | `OSC 2Waveform` |
| Oscillator 3 | `OSC 3` | 2 | `WavetableAsset` | `OSC 3Waveform` |
| Sampler 1 | `Sampler 1` | 3 | `Sampler` | `Module_0` |
| Sampler 2 | `Sampler 2` | 4 | `Sampler` | `Module_1` |
| Noise | `Noise` | 5 | `Noise` | `NoiseWaveform` |

Disabled sources keep their index. The compiler starts with all six sources off and sets each switch from its own record. There are no legacy solo or mute fields.

| Prefix group | Suffixes in order | Destination in `RuntimeSource` |
| --- | --- | --- |
| All six | `Enabled`, `Level` | `enabled`, `config.performance.normalizedLevel` and its linear `config.level` |
| Oscillators and samplers | `Pan`, `Coarse`, `Fine` | `config.pan`, `config.coarseValue`, `config.fineValue` |
| Oscillators | `Waveform`, `PulseWidth` | `wavetableId` and `config.wavetable`, legacy pulse width for waveforms that respond to it |
| Samplers | `Offset`, `Preset` | `config.sampleStartOffset`, original preset selector token. The instrument UUID selects the sample set. |
| Noise | `Waveform`, `Width` | `config.noiseType`, `config.noiseWidth` |
| All six | `Filter 1`, `Filter 2`, `FX`, `Reverb`, `Dry` | `sendValues[0..4]` and linear `sends[0..4]` to Filter 1, Filter 2, FX 1, FX 2 and Dry |

`Octave Shift`, `Transpose` and `Fine Tune` contribute to `config.pitchSemitones` once, along with `coarseSemitones` and `fineCents`. The first pitch comparison tests the native conversions `round(48 × Coarse)` semitones and `99 × Fine³` cents. `PresetLevel` sets `presetGain` independently of the live master. `NoiseWaveform` has values 0 and 1 and also occurs without a value. The noise comparison identifies the colors and the default.

`FMEnabled`, `FM Configuration`, `FM Depth A` and `FM Depth B` describe an oscillator network. The four observed configurations need carrier and modulator measurements. `RingModEnabled` controls a separate product with `RingModFilter 1`, `RingModFilter 2`, `RingModFX`, `RingModReverb` and `RingModDry` sends. This signal must not displace Noise. The compiler needs a measured mix rule for each active network.

The measured configuration zero is serial. Source 1 modulates Source 2 at `FM Depth A`. Source 2 then modulates Source 3 at `FM Depth B`. Each stored depth and route offset uses the native normalized FM amount.

The same Studio Player measurement isolates one carrier at a time. It removes the mixer sends of the other two oscillators and changes the pitch of each possible modulator. In configuration one, Source 2 modulates Source 1 at `FM Depth A` and Source 1 modulates Source 3 at `FM Depth B`. In configuration two, Source 1 and Source 2 both modulate Source 3, at `FM Depth A` and `FM Depth B` respectively. In configuration three, Source 1 modulates Source 2 at `FM Depth A` and Source 3 at `FM Depth B`. The compiler puts each path on the native FM modulator and amount of its carrier and moves the `FM Depth` routes with it. The depths use the same native normalized FM amount as configuration zero. The compiler rejects another configuration number with an active FM depth or route.

Pulse width also needs a dedicated control where it changes the wave. Wavetable position and symmetry have different meanings.

## Route the sources and shape each note

The prefix `Filter n` selects `filters[n-1]` for `n` equal to 1 or 2. `Sampler Filter n` selects `sources[n+2].config.filter`. `Noise Filter` selects `sources[5].config.filter`. For example, `Sampler Filter 2CutOff` controls the cutoff in slot 5.

| Exact suffix or ID | Runtime destination |
| --- | --- |
| `Type`, `Enabled`, `CutOff`, `Resonance` | `FilterConfig.type`, `enabled`, `cutoffHz`, `resonance` |
| `CombDelay`, `CombMix`, `CombFeedback` | `combDelaySeconds`, `combMix`, `combFeedback` |
| `Filter Block Configuration` | `filterRouting` for the measured serial, parallel, summed or mixed path |
| `Input n to FX`, `Input n to Reverb`, `Input n to Dry` | `filterSendValues[n-1][0..2]` and linear `filterSends` |
| `Input n to Output` | Separate input gain on the path to the output mixer |
| `Output gain to FX`, `Output gain to Reverb`, `Output gain to Dry` | `outputValues[0..2]` and `outputGains[0..2]` |

Filter types span 0 to 12 and routing codes span 0 to 3. Isolated sends distinguish these codes and locate `Input n to Output`. The current mixer has no separate field for this gain. A fixed gain can enter a compiled send where both paths have the same destination and modulation. Otherwise the mixer needs a separate path. Treating the gain as another Dry send changes the wet signal.

The envelope prefixes are `Amp Envelope` and `Envelope n` for 2 through 5. They select `ampEnvelope` and `noteSources->envelopes[n-2]`. The compiler keeps the existing `envelope2` projection consistent. `LFO n` selects `noteSources->lfos[n-1]` for 1 and 2. The same join rule gives `Amp EnvelopeAttack Slope` and `LFO 1WaveShape`.

| Prefix | Suffixes in order | Runtime settings |
| --- | --- | --- |
| Envelope | `Attack`, `Decay`, `Sustain`, `Release`, `Level` | `attackSeconds`, `decaySeconds`, `sustainLevel`, `releaseSeconds`, `level` |
| Envelope | `Attack Slope`, `Decay Slope`, `Release Slope` | `attackCurve`, `decayCurve`, `releaseCurve` |
| Envelope | `RepeatType`, `PluckOffLevel`, `PluckOffWidth`, `BPM Sync Enabled` | `repeat`, `pluckLevel`, `pluckWidthSeconds`, `sync` |
| LFO | `WaveShape`, `Trigger`, `BPM Sync Enabled`, `Polarity` | `shape`, `trigger`, `sync`, `bipolar` |
| LFO | `Frequency`, `Fade`, `Level` | `frequency`, `fadeSeconds`, `level` |

The repeat codes span 0 to 3 and the LFO shapes span 0 to 6. The reference cases compare these choices with the native envelope and LFO tables. `Voice Mode`, `Preset Polyphony`, `Mono Voice Processing Enabled` and `Mono Voice Processing Pan` need voice tests with overlapping notes. A test with 17 notes reveals which voice the engine releases at a stored polyphony of 16.

## Translate the connections

All 74,449 records in `MODMATRIX` use this self-closing form:

```text
<CONNECTION source="name:index" dest="name:index" weight="W" mapping="N"/>
```

`W` and `N` are independent signed numbers. Weights span −2 to 2. The survey found 40 distinct mappings from −1 to 1. Of the 74,449 records, 74,304 have zero mapping. The remaining 145 span 83 files and include positive and negative fractions. An integer parser loses these shapes.

The reader keeps all 45 to 178 records per file in order. `No Modulation:0` occupies 33,765 source positions. Another 227 records have zero weight. These records write nothing. The other 40,457 records contain no repeated source and destination pair within a file.

The compiler checks duplicates, cycles and the 256-route limit before publication. It reports the original one-based position even after it removes empty routes.

The source lookup uses the entire ID. An instance `n` starts at 1. The suffix after the colon is a separate index.

| `source` | Runtime input |
| --- | --- |
| `Amp Envelope:0`, `Envelope n:0` | Amp Envelope, or envelope index `n-2` for 2 through 5 |
| `LFO n:0`, `Keytracking n:0` | LFO index `n-1` for 1 and 2, or Keytracking index `n-1` for 1 through 4 |
| `Strike n:0`, `Glide n:0`, `Slide n:0`, `Press n:0`, `Lift n:0` | Gesture lane `n-1` from `STRIKE`, `BEND`, `RISEY`, `PRESS`, `LIFT` respectively |
| `Macro:i` | `macroDefaults[i]` from `Macro:i.Value`, then live Macro 1 to 5 |

`MacroToAliasState` binds indices 0 to 4 to the left, middle and right RISE faders, then the horizontal and vertical pad axes. `MAPPING` here selects a controller. It has no relation to `CONNECTION.mapping`.

For `dest`, the same numeric suffix can mean a source, a bus or a setting. The following lookup keeps these cases separate. The indexed envelope and LFO settings are the order to test against Studio Player.

| Destination family | Target and parameter |
| --- | --- |
| `Oscillator Level:i`, `Oscillator Coarse:i`, `Oscillator Fine:i`, `Oscillator Pan:i`, `Oscillator Pulse Width:i` | Source `i` for 0 to 2, corresponding level, pitch, pan or pulse width |
| `Sampler Level:i`, `Sampler Coarse:i`, `Sampler Fine:i`, `Sampler Pan:i` | Source `3+i` for 0 and 1, corresponding setting |
| `Noise Level:0`, `Noise Width:0` | Source 5 level and width |
| `Oscillator n Mixer Gain:b`, `Sampler n Mixer Gain:b`, `Noise Mixer Gain:b`, `Ring Modulator Mixer Gain:b` | Named source or ring product, send `b` in the five-bus order |
| `Filter n F:0`, `Sampler Filter F:i`, `Noise Filter F:0` | Shared filter `n-1`, sampler filter `3+i` or noise filter 5. `F` is `Cutoff`, `Resonance`, `Comb Delay`, `Comb Mix` or `Comb Feedback`. |
| `Amp Envelope:p`, `Envelope n:p` | `p` from 0 to 6 selects Attack, Decay, Sustain, Release, Level, Pluck Off Level or Pluck Off Width |
| `LFO n:p` | `p` from 0 to 2 selects Frequency, Level or Fade |
| `FM Depth A:0`, `FM Depth B:0` | Depth for the selected FM configuration |
| Named effect control with `:0` | The matching setting in the [effect table](#build-the-effect-rack) |

Each live route produces a `RuntimeModulationRoute` with source, source index, destination, target, parameter, weight and transfer curve. Zero mapping uses the identity curve. For nonzero mapping, the reference sweep measures both signs and intermediate inputs before it selects a curve law. The compiler must reject an unknown active law rather than round the number or assume a straight line.

Expression comes before the route transfer. The compiler preserves signed `Point` coordinates, point order and optional `Coefficient`. `Slide Absolute To Relative Mode Enabled` selects the slide domain.

The installed audit found 24 paths that stored valid legacy `Point` numbers in scientific notation. Twenty paths failed at `STRIKE0`, two at `PRESS0`, and two at `LIFT0`. The preset parser accepts these tokens through the stored-number grammar, but the runtime fixed-decimal parser rejected them as invalid coordinates. The Equator 1 Expression compiler now uses `parseStoredNumber` for `X`, `Y`, `Coefficient`, and the first SLIDE endpoint. Current-format `NODE` attributes keep their decimal grammar. Both paths keep the same finite, domain, coefficient, and point-order checks. Exact preset bytes remain unchanged.

The legacy families `Pressure Mapping Coef`, `Strike Mapping Coef`, `Pitch Bend Mapping Coef`, `Lift Mapping Coef` and `Slide Mapping Coef` use an unnumbered first lane. Later lanes append ` 2`, ` 3` or ` 4`. `Pitch Bend Mapping Unipolar` and `Slide Mapping Unipolar` follow the same rule. The reference sweep distinguishes an empty curve from a stored curve and tests coefficient precedence to prevent a double transform.

`KEYTRACKING` supplies lane 1. The other three blocks keep their numbers. The survey includes absent modes, modes 0 through 3 and amounts outside 0 to 1. The lane compiler accepts modes 0 through 3 with the Equator2 meanings in [Keytracking](../specs/MODULATION_SOURCES.md#keytracking).

Legacy `pitch` and `amount` values use the stored number grammar. Current-format `NODE` values keep the decimal grammar.

Studio Player evaluates each Keytracking curve in one function, at `0x1806aa9b0` in the analyzed binary. The function interpolates linearly between the stored points and then limits the result to 0 to 1. A curve with fewer than two points returns the key position itself. Club Legend route 60 confirms the empty case: the route changes at notes 36 and 84 when it is active. The compiler therefore gives an Equator 1 block with fewer than two nodes the identity curve in every mode. Current-format empty curves stay on their existing path.

Equator 1 files store amounts outside 0 to 1, such as `1.0131578445434570312` and `-0.00561797758564353`. These values come from the editor point positions. The compiler keeps each stored amount, so the slope next to such a point is the same as in Studio Player. The voice then limits the interpolated amount to 0 to 1. A point above one thus raises the slope toward it, but the lane never gives more than one. This rule applies to every mode and every destination, so the route curve stays the identity curve.

An earlier Moraz Lead control in ROLI Studio Player 1.4.1 measured RMS `0.016632834` with the full `1.0116279125213623047` amount and `0.0165957059` with the amount `1.0064934492111206055`. The difference comes from the slopes next to the point, which the interpolation rule above keeps.

A source level connection from Amp Envelope must shape the voice once. An extra automatic output envelope changes the attack and tail.

## Build the effect rack

Equator 1 stores named switches and controls instead of effect slots. The proposed layout uses the FX send for slots 1 to 5 and the Reverb send for slot 7. The other slots stay empty. Each row lists the exact switch and parameters. The slot numbers define stable route targets for the first comparison. Paired effects and separate bus renders establish the processing order and any cross-feed.

| Slot and type | Stored IDs | `effects.slots[slot-1]` settings in order |
| --- | --- | --- |
| 1 `Bitcrusher` | `BitcrusherEnabled`, `Bitcrusher Drive`, `Bitcrusher Crush`, `Bitcrusher Reduce`, `Bitcrusher Tone`, `Bitcrusher Blend`, `Bitcrusher Level` | `enabled`, then `bitcrusher` fields `drive`, `crush`, `reduce`, `tone`, `dryWet`, `level` |
| 2 `SimpleDistortion` | `DistortionEnabled`, `Distortion Drive`, `Distortion Bass`, `Distortion Tone`, `Distortion Fuzz`, `Distortion Bite`, `Distortion Blend`, `Distortion Level` | `enabled`, then `simpleDistortion` fields `drive`, `bass`, `tone`, `fuzz`, `bite`, `dryWet`, `level` |
| 3 `Equalizer` | `EQEnabled`, `EQ Frequency n`, `EQ Gain n`, `EQ Q n` for 1 to 5 | `enabled`, then `equalizer.bands[n-1]` fields `frequency`, `gain`, `q` |
| 4 `Chorus` | `ChorusEnabled`, `Chorus Speed`, `Chorus Amount`, `Chorus Width`, `Chorus Depth` | `enabled`, then `chorus` fields `speed`, `dryWet`, `stereoWidth`, `depth` |
| 5 `SimpleDelay` | `DelayEnabled`, `DelayBPMSyncEnabled`, `LRLinkEnabled`, `DelayLeft`, `DelayRight` | `enabled`, `delay.sync`, `delay.link`, `delay.length[0]`, `delay.length[1]` |
| 5 channel controls | `FeedbackLeft`, `FeedbackRight`, `LevelLeft`, `LevelRight` | `simpleDelay.feedback[0..1]`, `simpleDelay.wet[0..1]` |
| 7 `RoomReverb` | `ReverbEnabled`, `Reverb Wet`, `Reverb Pre Delay`, `Reverb Damping`, `Reverb Size` | `enabled`, then `roomReverb` fields `dryWet`, `delay`, `damping`, `size` |

`EQ Frequecny 1` through `EQ Frequecny 3` also occur beside the correctly spelled IDs. The values differ. The reader retains both and the reference test selects the effective value. The Simple Delay test uses different settings on the two sides. With Link off, the left and right echoes follow their stored times, wet levels, and feedback. With Link on, both echoes follow the stored right settings. The delay line reserves enough space for the longer echo. `Effect Modulation Mode` needs a separate test with two simultaneous notes.

Bitcrusher and Distortion destinations use their parameter names with `:0`. Chorus uses `Chorus Wet:0` for `Chorus Amount`. Reverb uses `Reverb Damp:0` and `Reverb Delay:0` for damping and pre-delay. The other Chorus and Reverb destinations use their parameter names.

`Delay Time Left:0`, `Delay Feedback Left:0` and `Delay Level Left:0` select channel 0. The `Right` forms select channel 1. The compiler needs a live destination for each audible control, including those absent from the current route enum.

## Find the assets

[`LocalAssetResolver`](../../src/synth/LocalAssetResolver.cpp) already indexes the Equator2 factory folders and the Soundpacks tree under Public Documents. The `win` module resolves the folder. The worker uses the existing catalog and decoders rather than a second scan for each preset.

| Location relative to `ROLI` | Installed files |
| --- | --- |
| `Soundpacks\<pack>\Equator\Samples\<instrument>` | 128 `.roliinstrument` files and 4,051 `.roliaudio` files across the packs, and 8 `.sfz` instruments with FLAC samples in Express your Elf and Happy |
| `Equator2\Factory Library\Samples` | 341 `.roliinstrument` files |
| `Soundpacks\<pack>\Equator2\Samples` | 109 `.roliinstrument` files and 37 `.equatorwavetable` files |
| `Equator2\Factory Library\Wavetables` | 488 `.equatorwavetable` files, including 244 under the nested `wavetables` folder |

`Instrument.UUID` is a hyphenated ID, not a file path. The resolver compares it with the compact instrument header ID and validates the decoded identity. `Instrument.Name` is a label. Each region references audio relative to its instrument. The resolver checks the canonical path and rejects escapes and reparse points. It retains note and velocity ranges, root pitch, tuning, offsets and loops.

The 1,350 module references contain 102 distinct IDs. Seven IDs have no matching installed instrument header. Six of those IDs occur in seven enabled modules across five files. This count measures header matches, not failed renders.

The compiler checks reachability after it builds the sends and modulation routes. For a missing required instrument, it reports the module and UUID.

Five Soundpack presets failed with a missing instrument, although Studio Player plays all five. Elf Chimes, Happy Bass, Happy EP and Happy Vox use an `.sfz` instrument. Its UUID is in a `.uuid` file next to it, as 32 hexadecimal digits and a NUL byte, and its samples are FLAC files in the same folder. Studio Player gives the same render when the preset names the instrument only by its UUID or only by its name, and the sampler goes silent when both are unknown. The eight installed `.sfz` files use `<group>`, `<region>` and only the opcodes `sample`, `lokey`, `hikey`, `lovel`, `hivel`, `pitch_keycenter`, `loop_start`, `loop_end` and `loop_mode=no_loop`. Choir Ahh exists both as an `.sfz` file and as a factory `.roliinstrument` with the same UUID. The ROLI converter kept each loop point value and wrote `loop_mode` 2 where the SFZ Region has loop points and no `loop_mode`. A held Happy Vox note in Studio Player sustains past the end of its sample, so the loop plays. The resolver indexes each `.sfz` file by its `.uuid` file, decodes it into the same Region values with these rules, and rejects every other header and opcode. Thus an unknown opcode reports the missing asset and never plays a changed sound.

Hammond Jazz 1 names `Hammond Jazz NoVibSlowLes` and `Hammond Jazz NoVibFASTLes`, but no installed file has either UUID. The installed `.roliinstrument` files with these file names have other UUIDs. In Studio Player the original preset and a copy with the installed UUIDs give identical renders. A copy with an unknown UUID still plays, and a copy with an unknown name loses the sampler. Studio Player therefore finds the instrument by its file name when no file has the UUID. For an Equator 1 preset, the compiler does the same: when no installed file has the UUID, it plays the first instrument in scan order whose file name without the extension equals `Instrument.Name`. An Equator2 preset still needs the exact UUID.

All three oscillator selectors together use 46 codes: 0 to 21, 23 to 34, 36 to 38 and 40 to 48. No `1.x` file supplies a wavetable path or ID. A single-oscillator comparison must associate each code with a measured built-in waveform or an exact catalog ID. The resolver never uses directory order, a guessed file name or an arbitrary sine wave. An unresolved active code reports `OSC nWaveform` and its value.

The comparison plays Oscillator 1 of Aegean Sea Dulcimera alone to Dry at 220 Hz in Studio Player. It sets each code from 0 to 48 in memory and keeps the Envelope 4 level connection, because Equator 1 gates the oscillator level with it. Repeated renders are identical. The cycle of each code is the harmonic set of the render after the best time shift. The level is the RMS of the render over the RMS of the cycle.

Codes 0 to 4 are the Pulse, Sine, Square, Triangle and Sawtooth shapes at the peak of the named tables. Studio Player plays the digital codes 6 dB louder than Equator2 does, so in Studio Player codes 0 to 4 sound at half the level of the digital codes. Solstice uses the Equator2 levels. Only code 0 changes with `PulseWidth`, and its high time follows the stored width. Code `n` from 7 upward plays the digital cycle `digital_(n-4)` where Solstice already has that cycle. Thus codes 7, 8, 12, 13, 23, 25, 26, 27 and 33 select `digital_3`, `digital_4`, `digital_8`, `digital_9`, `digital_19`, `digital_21`, `digital_22`, `digital_23` and `digital_29`. Most of the remaining digital cycles are sums of harmonic sines with amplitude `1/h`, scaled to a peak of 0.5. Codes 24, 28 and 29 use harmonics 1, 2 and 5, harmonics 1, 5 and 6, and harmonics 1, 7 and 8. Codes 30 to 32 and 34 to 39 add harmonic 32 to harmonics 1, 2, 3, 4, 5, 6, 7, 12 and 16 respectively. Code 10 uses harmonics 8 to 15. Code 14 adds equal cosines of the even harmonics from 2 to 32, at a peak of 0.5. Codes 9 and 11 give identical renders: the `1/h` sines of harmonics 4 to 8 at a gain of 0.5 without peak scaling. Code 5 is `0.25 × (sin x + 0.5 cos 14x − 0.5 cos 18x)`. Each of these cycles matches Studio Player with a shape similarity above 0.99999 and a level within 0.2 percent of the sine.

Codes 6, 15 to 22 and 40 to 48 also play `digital_(n-4)`. These cycles have dense spectra with sidebands, and no installed wavetable frame matches them. Their cycles are in the plug-in binary. In Equator2.vst3, the function that registers the `digital_` tables copies 44 tables of 1,024 floats from one block in read-only data, table `k` at `k × 0x10040` bytes from the start. The other cycles in each table are band-limited copies. Studio Player and both installed Equator2 builds hold the same 44 cycles. With table `n-4` for each of the 18 codes, the real-host comparison gives a shape similarity of at least 0.999994 and a level within 0.05 percent of the sine. These tables play at their stored level, as the existing built-in digital tables do.

Solstice does not ship these cycles. On the first request for one of the 18 codes, the resolver reads the installed Equator2 or Studio Player VST3 file under Common Files. It finds the block by the `digital_19`, `digital_21`, `digital_22` and `digital_23` cycles, which must match the built-in formulas within 0.0001 at the same table positions. It then plays table `n-4` as a 1,024-sample cycle. If no installed plug-in contains the block, these codes still report the missing asset. The `real host matches the Equator 1 oscillator waveform codes` case repeats the comparison for each code.

## Compare the sound

The desktop reference is the patched ROLI Studio Player VST3 with the original document. [`PresetStateAdapter`](../../src/host/PresetStateAdapter.cpp) currently writes an `Equator2` node. The [host contract](../specs/PRESET_FORMAT.md#equator2-node) distinguishes that node from `Equator`. The comparison records the actual node, loaded UUID and changed field readback. A stale preset, silent reference or missing asset blocks the case. The run must identify how Studio Player interprets the original before it attributes a difference to native DSP.

The local set includes every version, both libraries, each source family, both sampler modules and a mixed sound. It covers signed mappings, MPE, macro movement, missing values, filter modes, FM, ring modulation and every effect. One-control pairs isolate waveform codes, enum order, defaults, gain laws and route indices. A paired comparison changes one input in memory and leaves the installed files intact.

The sampler Keytracking candidate is `Space Piano` in `Presets\equator1\RISE` with SHA-256 `5355049d53a8ff031154a652dbd1ea1c563829542cc4a35dddfca3dbe70f1af0`. Routes 45 and 46 connect `Keytracking 1:0` to `Sampler Level:0` and `Sampler Level:1` with weight one. Both sampler modules use the installed `Space Piano` instrument. It has a velocity 100 region for note 74. The native installed audit passes this preset. The reference test keeps the original routes, then zeros both routes in memory. It compares repeat noise and route response in Studio Player and Solstice at note 74 without changing the preset or naming a wavetable alias.

The harness uses the [same render timeline](../TESTING.md#render-both-engines-the-same-way) for both engines at 48 kHz and 512 frames per block. It aligns latency and repeats each case three times with fresh instances. It records onset, pitch, envelope, spectrum, stereo levels, peak, release and gesture response. Native repeats must match sample for sample. The [strict limits](../TESTING.md#strict) use Studio Player repeat spread for the reference. The report names each mismatch, blocked case and first failed metric separately from the installed playback count.

Local evidence binds results to the source revision, host version, preset and asset hashes, MIDI and timing. Git receives aggregate counts and scalar results. Presets, asset payloads, host state, recordings and local reports stay outside Git.

## Build order

The reader and the reference cases can start together. The compiler needs both because a name establishes the target but not the sound.

```text
A  Legacy reader ────────┐
                         ├─> C  Sources and assets ─> D  Routing and modulation ─> E  Effects ─> F  Integration
B  Studio Player cases ──┘
```

### Slice A: Read the original document

Branch `preset/equator1-reader` adds the typed view and diagnostics. Synthetic fixtures cover all nine versions, optional tags, reversed module order, fractional mappings, missing values, duplicate IDs and malformed nesting. Tests compare exact bytes and reject the same curve-free connection in 2.x.

### Slice B: Establish the reference

Branch `host/equator1-reference` adds the local Studio Player comparisons. Tests reject stale readback and a wrong reference sound. The first cases establish the waveform codes, mapping law and absent-value defaults.

### Slice C: Compile the six sources

Branch `synth/equator1-sources` adds version dispatch, tuning, source controls and asset lookup. Tests isolate each slot and alternate disabled neighbors. Synthetic catalogs cover missing IDs, duplicate names, invalid paths and active references with zero initial level.

### Slice D: Connect the signal paths

Branch `synth/equator1-routing` adds filters, mixer paths, envelopes, LFOs, gestures, macros and the measured FM and ring paths. Tests distinguish instance indices from bus indices. They cover both mapping signs, empty routes, cycles, route overflow and a single envelope application.

### Slice E: Add the named effects

Branch `synth/equator1-effects` implements the measured rack order and live controls. Tests compare bypass, separate wet sends, asymmetric delay times, EQ spellings, paired effects and movement of each routed control.

### Slice F: Prove playback in the editor

Branch `editor/equator1-playback` connects the play-only document, status and engine selection. Tests cover command rejection, stale completion, asset failure, processor lifetime and explicit Studio Player selection. For Equator 1, the [audit](../../tests/editor/PresetAudit.cpp) must pass the original document to the compiler instead of requiring an upgrade in [`test::sessionDocument`](../../tests/host/LocalPreset.h).

The full run compares all 2,434 paths and hashes with the previous [#286](https://github.com/sabbour/solstice/issues/286) baseline. It reports the 675 translation results separately from the 1,759 Equator2 results. Each blocked path keeps its first cause until a new run passes the [acceptance criteria](../specs/EQUATOR1_TRANSLATION.md#acceptance).

## Not in this phase

This phase leaves Equator 1 editing, export, conversion on save and bulk migration outside the playback path. It adds no Soundpack browser, installer changes, DAW state format or new editor layout. The existing Equator2 schema and upgrade rules remain independent.
