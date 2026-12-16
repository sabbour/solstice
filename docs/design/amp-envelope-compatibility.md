# Amp Envelope compatibility

Issues: [#297](https://github.com/sabbour/solstice/issues/297), [#298](https://github.com/sabbour/solstice/issues/298) and [#299](https://github.com/sabbour/solstice/issues/299).
Spec: [Amp Envelope playback](../specs/SYNTH_ENGINE.md#amp-envelope-playback).
Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

You can play a preset with a curved attack, a repeating envelope or a beat clock in both native players. The same settings must give the same sound after an older preset becomes an editable copy.

## Starting point

The [library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) reports 43 Attack Slope, seven Repeat Type and three BPM sync failures. It counts the first error per file. Another error can hide an envelope setting.

The [control matrix](../specs/CONTROL_MATRIX.md#amp-envelope) already marks all three fields editable. In [RuntimePreset.cpp](../../src/synth/RuntimePreset.cpp), `compileEnvelope` rejects every nonzero value for them. It also compiles Envelope 2. That envelope has a separate evaluator, so a change to the shared parser must not silently enable unsupported Envelope 2 settings.

`PresetProcessor` mixes six [source processors](../../src/synth/SourceProcessor.cpp) by voice slot and serial. Each source holds a copy of the Amp Envelope settings and advances its own voice once per frame. A repeat must keep those copies in step. A second envelope on the mixed signal shapes the gain twice and joins unrelated notes.

## Read the original fields

A local survey used `elements` from [survey_structures.py](../../tools/schema/survey_structures.py) on the Factory Library Presets and Soundpacks folders. It counted distinct `Amp Envelope ` parameter IDs at the root of each document. All 1,681 older files stored the same 12 IDs as format 2.0.11. The counts below include files that fail elsewhere and exclude templates.

| Original version | Files | Nonzero Attack Slope | Nonzero Repeat Type | Sync on |
| --- | ---: | ---: | ---: | ---: |
| 2.0.6 | 322 | 2 | 2 | 0 |
| 2.0.7 | 78 | 0 | 1 | 0 |
| 2.0.8 | 414 | 5 | 5 | 0 |
| 2.0.9 | 801 | 130 | 1 | 4 |
| 2.0.10 | 66 | 2 | 0 | 0 |

All nine nonzero Repeat Type values were `3`. An implementation that accepts the number but plays ADS-R loses the Pluck at note-off.

For each version in the table and 2.0.11, the full ID is `Amp Envelope ` plus the exact suffix below. The mapping is one to one. The last column gives native defaults for absent fields, separate from values in an exported preset.

| Stored suffix | Runtime meaning and valid input | Absent |
| --- | --- | --- |
| `Attack Slope` | Signed rise slope, −1 through 1 | 0 |
| `Repeat Type` | Integer mode 0 through 3 in [spec order](../specs/SYNTH_ENGINE.md#amp-envelope-playback) | 0 |
| `BPM Sync Enabled` | 0 for seconds or 1 for divisions | 0 |
| `Pluck Off Level`, `Pluck Off Width` | Pluck target and raw duration, each 0 through 1 | 1 and 0.1 |
| `Attack`, `Decay`, `Release` | Raw duration, 0 through 1 | 0 each |
| `Decay Slope`, `Release Slope` | Signed fall slopes, −1 through 1 | 0 each |
| `Sustain`, `Level` | Stage target and output scale, each 0 through 1 | 1 each |

The last three rows preserve the existing compiler defaults. The survey proves presence, not host defaults. Before accepting an omission in an older format, compare a generated omission with its explicit default in Equator2. If the host differs, record the original version and its measured default in the [compatibility map](https://github.com/sabbour/solstice/issues/283) before conversion.

An exact current ID wins over a proven alias. The survey gives no reason to add another spelling. An empty, invalid, nonfinite or out-of-range value is not an omission. A failure names the first offending ID and value instead of inferring a slope error from another field. A rejected candidate keeps the accepted processor and document bytes intact.

The worker resolves the values before it publishes `RuntimePreset`. It retains raw times for modulation and copies the mode, curves, Pluck settings and time units into each active source. Runtime defaults never create tokens. The [upgrade path](../specs/PRESET_FORMAT.md#imported-preset-path) keeps the original bytes apart from the editable revision.

## Shape the rise

The [Studio Player measurements](../../test-data/equator2-2.0.11/evidence/host-vst3-help-facts/README.md#envelope-times-and-slopes) put the midpoint near 0.01, 0.51 and 0.99 for slopes −1, 0 and 1. The rising segment needs the opposite exponent sign from a falling segment. The graph currently uses `t^(4^s)` for the rise. That gives the wrong direction for positive slopes.

Use the existing [EnvelopeCurve](../../src/synth/Modulation.cpp) with `−s` for Attack and `s` for Decay and Release. For elapsed fraction `t` in `[0,1]`, the proposed interpolation is:

```text
P(k, t) = t                                  for |k| <= 1e-12
        = expm1(10 × k × t) / expm1(10 × k)  otherwise
gain    = start + (target − start) × P(k, t)
```

The worker prepares the coefficient and scale. Each stage ends exactly at its target. A note starts at zero and rises to one. Decay goes to Sustain. Release captures the current unscaled gain and ends at zero.

The direct path, output routes and Granular Scan Rate read the same envelope after Level and Strike. The existing velocity rule still applies to the output.

Keep the [routed timing rules](../specs/SYNTH_ENGINE.md#route-and-modulate-sound) separate from slope. A minimum attack uses `t²` as the input to the rise. A longer routed attack keeps its initial hold. At zero slope, both paths must match their original samples. Compare the proposed curve with Equator2 at intermediate slopes and short times before accepting it.

## Keep each note independent

The voice holds its stage, stage start, target, progress, gate and serial in fixed storage. Events at a frame run in input order before that frame. The evaluator emits the current level, then advances toward the next frame. At a boundary, it enters the next stage once. A stage shorter than one frame takes one frame. This bounds work even in the shortest loop.

The [mode table](../specs/SYNTH_ENGINE.md#amp-envelope-playback) follows the [Equator2 envelope modes](https://roli.com/uk/manuals/equator2). The following transitions need separate tests because a gate and a silent level describe different states:

| Boundary | Next state |
| --- | --- |
| Decay ends with the gate open | Modes 0 and 3 hold Sustain. Mode 1 enters Release once. Mode 2 starts another Attack from the decay endpoint without a new note or onset hold. |
| Note-off during Attack, Decay or Sustain | Close the gate and capture the current level. Mode 3 enters Pluck even from zero. Other modes enter Release. A simultaneous loop boundary cannot reopen the gate. |
| Pluck | Move from the captured level to Pluck Off Level and back over Pluck Off Width. Release starts at the final Pluck level. |
| Note-off during Pluck or Release | Close a held ADR gate and record Lift once. Do not restart either stage. |
| Release ends | Set gain to zero and free the voice. A held ADR key cannot start another cycle. |

The manual describes the modes but does not give a numerical Pluck curve. Test the return level, rise and fall times, early ADR note-off and loop restart level with isolated renders. These transitions are design targets until the renders establish the exact behavior. Keep an unproven mode blocked rather than substituting ADS-R.

Note-on first selects a matching voice in Attack, Decay or Sustain by channel, note and local or host origin. Otherwise it selects a free slot, then the oldest serial. A retrigger or steal clears the slot before `startVoice` assigns a new serial. This clears Pluck, loop phase, release delay, expression, filter history and any pending transition.

An old note-off with a different identity cannot release the replacement. A new note of the same identity owns subsequent note-offs, even during the previous tail. Velocity-zero Note-on follows Note-off. All Notes Off releases the held notes on its channel. All Sound Off clears that channel immediately.

`reset` clears all voices and timing residues. A compatible live edit keeps the serial, stage and fractional progress. A mode change applies to the next note. `adoptPresetVoices` must never restart a Pluck or Release as a held note. Envelope 2 follows the actual key gate, not the Amp Envelope stage. Otherwise an automatic ADR release or a delayed Pluck changes another modulation source.

## Use one block clock

The [plug-in](../../src/plugin/SolsticeAudioProcessor.cpp) already reads host BPM into `PerformanceSnapshot::tempoBpm`. The adapter forwards that snapshot to every chunk. `PresetProcessor::processBlock` passes tempo to the effects but sends just five performance values to `beginPresetBlock`. Pass the same block tempo to the source as well. An absent, nonfinite or nonpositive tempo selects 120 BPM. A stopped transport with a valid tempo still supplies the clock.

With Sync off, use the [seconds formulas](../specs/FIELD_VALUES.md#envelopes), including the separate Pluck width range. Apply a supported Attack route to the normalized value before time conversion. With Sync on, map the resulting value to a measured quarter-note count `b`. For positive `b`, a stage takes `60 × b / BPM` seconds. At sample rate `F`, each frame advances its nominal fraction by `BPM / (60 × b × F)`. A zero duration uses the one-frame minimum without division.

The [export batch](../../test-data/equator2-2.0.11/evidence/mpe-init-amp-env/README.md) covers Sync off. The measured sweeps show the same division table for Attack and Decay. Release and Pluck Off Width keep their free seconds at 60 and 120 BPM. Record the raw interval, endpoint ownership, display label and beat fraction at each Attack or Decay change. Measure both sides of each boundary at two tempos. Do not borrow the delay division table. An unmeasured mapping blocks the affected setting.

The worker prepares the division data. A live route uses a bounded lookup in that data. The callback applies a tempo change at the first frame of the new host block. It keeps the current level, fractional progress and remaining routed hold or release delay. The next increment uses the new tempo.

Fractional frame remainders carry across repeating stages to prevent drift. A 512-frame chunk boundary never restarts a stage.

The callback changes preallocated voice state and buffers. It does no parsing, allocation, locking, file access, UI work or lookup by field name. A failed compile cannot publish partial settings.

## Editing

The shared [EnvelopeEditor](../../src/ui/panels/EnvelopeEditor.cpp) uses schema controls and typed actions. The graph and knobs must agree on the rise and the units of the active time controls. Pluck settings affect mode 3. Switching modes keeps both tokens. A missing field stays unset until an explicit supported edit. A read-only document disables edits.

An edit replaces the owned span and keeps adjacent values, aliases and unknown bytes. A Sync toggle does not rewrite the time tokens. Undo restores their original spelling. A no-op round trip is byte-exact. An explicit upgrade or **Save As** follows the [library rules](../specs/PRESET_LIBRARY.md#edit-and-save).

## Build order and tests

The slope slice establishes stage interpolation. Repeat uses that interpolation for each new rise. Sync then covers the full state machine, including Pluck.

| Slice | Focused proof |
| --- | --- |
| [#297](https://github.com/sabbour/solstice/issues/297) | Replace the valid-slope rejection in `SourceProcessorTests.cpp` with a constant-source gain test. Compare slopes −1, −0.5, 0, 0.5 and 1 at quarter points, endpoints and early release. Cover the routed minimum, hold, release grid and all six slots. |
| [#298](https://github.com/sabbour/solstice/issues/298) | Render each mode with Sustain at zero and at an intermediate value. Count at least three loops. Vary Pluck level and width independently. Release before, on and after each boundary. Retrigger during a tail, fill the voice pool, steal a note and reset during Pluck. Compare the next note with a fresh processor. |
| [#299](https://github.com/sabbour/solstice/issues/299) | Replace the valid-sync rejection with division boundary tests. At 48 kHz, change a one-beat stage from 120 to 60 BPM after 12,000 frames. The remaining half takes 24,000 frames before routing adjustments. Exercise changes in every timed stage, invalid clocks, a long loop and an unsynced control. |

Use generated documents for each source version. Compare explicit and absent fields, a current ID beside an unknown spelling, invalid modes, fractional toggles and invalid slopes. Exercise edit, undo, no-op save and upgrade with an opaque sentinel. Keep the Envelope 2 rejection tests.

Run the event cases on two MPE channels and both input origins at 44.1, 48 and 96 kHz. Split the same timeline across irregular blocks and offsets 511, 512 and 513. The native stage boundaries and samples must agree for the same rate and clock timeline. Include a curved, synced loop with a tempo step and a stolen voice. Check that the callback allocates no memory.

## Acceptance evidence

Use the [symmetric comparison](differential-parity.md#render-both-engines-the-same-way) with a steady Dry tone and an audible one-field control. Both engines receive identical assets, MIDI, pre-roll and tempo steps. Extend the fixed-tempo timeline for this comparison. Check readback, onset, quarter-stage levels, peak, loop periods, Pluck timing and release end.

Native repeats must match bit for bit. Apply the [metric limits](differential-parity.md#decide-the-case-outcome) and require the expected stage order and count. Use the onset hop for measured stage times and the shape tolerance for relative levels. A blocked, silent or metric-only case cannot prove an audible change.

Run the [common audit](https://github.com/sabbour/solstice/pull/284) on the installed library and templates. Match cases by original version and field values, including settings behind another first error. The initial report stops at compile and asset resolution. Require a fixed-MIDI render with finite, audible output and unchanged unknown bytes for each compatibility pass. Report the next blocking field separately.

Keep installed content and renders local. Record scalar results and the first failed metric in the parity evidence.

## Not in this phase

[#274](https://github.com/sabbour/solstice/issues/274) owns new modulation destinations and the other envelopes. [#283](https://github.com/sabbour/solstice/issues/283) owns the wider legacy map. These three slices change the Amp Envelope without extending the supported file versions.
