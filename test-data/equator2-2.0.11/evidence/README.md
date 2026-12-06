# Equator2 2.0.11 field evidence

These batches give export evidence for the first V1 scalar fields. Each batch is a set of user-created exports from Equator2 2.0.11 and a `confirmed.json` file. The [Phase 4 design](../../../docs/design/phase-4-preset-wiring.md#confirm-the-field-facts-in-equator2) defines the method. The [Controlled Mutation Protocol](../../../docs/specs/PRESET_FORMAT.md#controlled-mutation-protocol) defines one change for each export.

All exports start from the user preset `init MPE`. Its bytes match `../init-mpe.equatorpreset`. The exports contain no samples, wavetables, or factory presets.

| Batch | Start preset | Fields | Exports |
| --- | --- | --- | --- |
| [mpe-init](mpe-init/README.md) | `init MPE` | Shared baseline and unchanged re-export | 2 |
| [mpe-init-filter-1](mpe-init-filter-1/README.md) | `mpe-init/00-baseline` | `Filter 1 Enabled` | 1 |
| [mpe-filter-1-on](mpe-filter-1-on/README.md) | `mpe-init-filter-1/02-filter-1-enabled-on` | `Filter 1 Cutoff`, `Filter 1 Type` | 19 |
| [mpe-init-amp-env](mpe-init-amp-env/README.md) | `mpe-init/00-baseline` | `Amp Envelope Attack`, `Decay`, `Sustain`, `Release` | 15 |
| [mpe-init-lfo-1](mpe-init-lfo-1/README.md) | `mpe-init/00-baseline` | `LFO 1 Frequency`, `LFO 1 Wave Shape` | 10 |
| [mpe-init-source-1](mpe-init-source-1/README.md) | `mpe-init/00-baseline` | `Source 1 Enabled`, `Level`, `Coarse`, `Fine`, `Pan` | 17 |

In every changed export, the changed bytes are the root `uuid` and the value tokens of the named fields. All other bytes match the start preset. The Attack exports also change the `Amp Envelope Decay` token.

The records give raw ranges, enum indexes, UI labels, and defaults. The records do not give the value text with a unit. Equator2 does not show that text in a form that the automation can read. The `hosts` list names only Equator2, which saved each export.

FX 1, the global settings, and the modulation weight are not in these batches yet.
