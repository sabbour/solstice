# Native preset compatibility on 2026-12-15

The [local audit](../../../CONTRIBUTING.md#local-preset-compatibility) found 2,422 presets and 12 additional factory templates on this installation. The run used `655831ff` with the audit diagnostics.

| Location under `%PUBLIC%\Documents\ROLI` | Files | Pass | Fail | Unsupported |
|---|---:|---:|---:|---:|
| `Equator2\Factory Library\Presets` | 1,835 | 142 | 1,333 | 360 |
| `Soundpacks` | 587 | 16 | 256 | 315 |
| **Factory and Soundpacks** | **2,422** | **158** | **1,589** | **675** |
| `Equator2\Factory Library\Preset Templates` | 12 | 0 | 12 | 0 |
| **All files** | **2,434** | **158** | **1,601** | **675** |

The audit counts each path once. MPE and Standard files with the same name count separately. All 675 unsupported files use 1.x formats.

Of the 1,759 files in formats 2.0.6 through 2.0.11, 142 failed during parsing or upgrade. The native compiler received the other 1,617 documents and rejected 1,459. A pass means that the compiler accepted the document and resolved the required assets. It does not measure audio parity.

## Reported routes

**Trombone Ensemble Brass** and **Triple Suns** share one cause. The compiler maps both destinations to source fine pitch, then rejects the Random source before it evaluates the curve. The 172 Random failures include both installed Trombone variants and the MPE version of Triple Suns.

| Factory preset | Format | Route | Stored source | Stored destination | First failure |
|---|---|---:|---|---|---|
| Trombone Ensemble Brass, reported case | 2.0.9 | 32 | `Note On Randomise 1:0` | `Source 3:2` | Random source |
| Trombone Ensemble Brass, MPE / Standard | 2.0.8 / 2.0.6 | 32 | `Note On Randomise 1:0` | `Source 3:2` | Random source |
| Triple Suns, MPE | 2.0.9 | 6 | `Note On Randomise 4:0` | `Source 1:2` | Random source |
| Trigger Happy, MPE / Standard | 2.0.9 | 38 | `Macro:4` | `Effect 7:3` | Nonzero route curve coefficient |

The generated 2.0.9 regression reproduces the reported `Note On Randomise 1.0` case. It adds no file to the counts. The Standard version of Triple Suns stops at a duplicate parameter before route compilation.

**Trigger Happy** stores type 5, Simple Delay, in slot 7. The current index table maps `Effect 7:3` to Bitcrusher Tone. The inherited route passes the slot check. Its curve coefficient stops compilation, not the amount or the effect type. [#283](https://github.com/sabbour/solstice/issues/283) covers the older field mapping.

## Proposed GitHub bugs

The audit groups the first error in each file into 34 diagnostic groups. The tables include templates. Each row proposes one capability or links to existing work. Later errors in the same file do not increase the totals.

| Proposed bug | Files | Example |
|---|---:|---|
| Compile active Phaser slots (type 14) | 321 | Big Trance Stack |
| Compile active Model Distortion slots (type 12) | 269 | Hybrid Bass |
| Compile active Flanger slots (type 13) | 35 | Sychronized |
| Support Keytracking route sources | 263 | Gritty Sub Bass |
| Support Note On Randomise route sources | 172 | Trombone Ensemble Brass and Triple Suns |
| Support Multi-mod route sources | 95 | Hold the Note |
| Support Note On Flip Flop route sources | 13 | Bamboo Garden Granularium |
| Handle the `No Modulation:0` destination | 2 | Hunter Killer |
| Support nonzero route curve coefficients | 49 | Trigger Happy |
| Handle expression curves without strictly increasing X coordinates | 64 | Amazon Gold Texture |
| Support Amp Envelope Attack Slope | 43 | 90s Rave Lead |
| Support Amp Envelope Repeat Type | 7 | Trombotuba |
| Support Amp Envelope BPM sync | 3 | Reverse Raver |
| Resolve named wavetable IDs | 25 | Deep 5th Pluck (`sawtooth`) |
| Resolve duplicate Math parameter IDs during upgrade | 75 | 8bit Syncovox |
| Read exponent notation in parameter values and route weights | 55 | Abyss Pad |
| Handle empty numeric fields during upgrade | 10 | Crystal EP |
| Read template parameters without a value attribute | 2 | FM Pluck |

The named wavetable IDs are `sawtooth`, `square`, `triangle`, `pulse`, and `digital_12`. The resolver accepts the built-in `sine` table and indexes file assets by UUID. These five names share one lookup problem.

### Existing route work

[#283](https://github.com/sabbour/solstice/issues/283) covers 45 inherited routes with missing destination fields. These include Wavetable Position (34), Unison (3), Symmetry (2), Granular Rate (3), and Granular Sampler Index (3).

[#274](https://github.com/sabbour/solstice/issues/274) tracks modulation parity. These 53 current-format failures need live connections between known endpoints. The counts group instances of the same source and destination.

| Live connection | Files | Example |
|---|---:|---|
| Macro to Amp Envelope Attack | 10 | Dark Tunnels |
| Press to Math Source 1 Amount | 9 | Ice Cave Pad |
| Slide to LFO Level | 7 | Granular Basic Scan |
| LFO to Source Fine | 6 | Acoustic Guitar |
| Macro to LFO Level | 6 | Myrasmic Slide |
| Macro to Amp Envelope Release | 4 | A Billion Light Years |
| Press to Amp Envelope Attack | 4 | Veridis Quo - Arpeggiator |
| Macro to Envelope Sustain | 2 | Complex Ambience |
| Macro to LFO Frequency | 2 | Grandiose Granulation Pad |
| Macro to Source Level | 2 | Percussionista |
| Macro to Multi-mod Level | 1 | Granular Piano |

Use the effect cases in [#273](https://github.com/sabbour/solstice/issues/273) and the source cases in [#271](https://github.com/sabbour/solstice/issues/271) to measure the fixes.
