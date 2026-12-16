# Phase 293 design: Note On Flip Flop

Issue: [#293](https://github.com/sabbour/solstice/issues/293). Spec: [Note On Flip Flop](../specs/MODULATION_SOURCES.md#note-on-flip-flop). Architecture: [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

The player can alternate Pan on successive strikes. Each note keeps its stereo position as the next note starts. Reset makes the first side predictable.

## Starting point

The [audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) identifies 13 first errors. In the installed Bamboo Garden Granularium `2.0.6`, route 42 sends `Note On Flip Flop 1:0` to `Source 3:3`. The [field context](../../preset-schema/2.0.11.field-contexts.json) uses the same source spelling.

The [modulation comparison](../../test-data/equator2-2.0.11/evidence/equator2-differential-modulation.json) instead uses `Flip Flop 1:0` in both polarity cases. `Flip Flop 1` is the setting ID. The test must use the exported source ID before its result can establish live support. Do not turn a test spelling into an alias.

## Latch one side per strike

The [worker](phase-290-keytracking.md#shared-route-compilation) accepts instance 1 and output 0. It copies the [polarity](../specs/FIELD_VALUES.md#macros-math-and-random) into the runtime settings. The [note dispatcher](phase-290-keytracking.md#shared-note-and-route-evaluation) keeps one next-side bit per stream in `PresetProcessor`. A low bit starts each sequence. The audio thread copies the bit to the note and toggles the stream bit once. It does this before any source slot selects a sample region.

An equal-offset chord takes consecutive sides in input order. All slots that play the same strike receive the same bit. A Note-off cannot toggle the bit. A stolen slot receives the new bit and loses the old one.

`adoptVoicesFrom` transfers both the next bits and the held bits. A live polarity edit remaps the held side. Reset clears both sets. Neither the editor nor the preset stores these bits.

## Apply the route to Pan

The voice maps the bit to the selected unipolar or bipolar pair. It applies the [connection curve and weight](../specs/MODULATION_SOURCES.md#apply-a-connection) before the Pan law. Pan uses the signed range `[-1,1]`. Reuse the source pan transform with the adjusted value for that voice. A change to the shared `SourceProcessorConfig` moves every held note and breaks the stereo image.

## Build order

```text
Exported ID and strike order → Voice Pan and gain → Installed comparison
```

Branch `synth/note-on-flip-flop`. Measure the first side after reset and the stream boundary with a fixed four-note sequence. Compare a repeated key, changing keys on one channel, alternating MPE members and separate Standard channels. Repeat with a local note between external strikes. Record the reference side order before assigning parity credit.

Use two slots and two destinations to expose a second toggle. Test both polarities, a negative weight, an inverted transfer curve and a zero-weight control. Hold the first voice through the second attack and release. Add same-offset events, zero velocity, channel stops, a voice steal, a settings edit and a reset inside a block. A new instance starts independently.

Use the [shared evidence](phase-290-keytracking.md#shared-evidence) for Bamboo Garden Granularium. Compare left and right energy per note and the Pan value with route 42 active and muted. The controlled case uses `Output Mixer Gain:2` and the corrected source ID. Existing Keytracking sends in the installed file remain separate live checks.

## Not in this phase

This source owns one alternating bit per stream. Randomise has separate state. A shared effect needs its own destination rule.
