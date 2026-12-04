# Clean-Room Equator2 Preset Design

## Goal

Solstice must read, edit, and generate the exact `.equatorpreset` format accepted by Equator2 2.0.11 and ROLI Studio Player 1.4.1. Solstice does not define a private preset format and does not use a translation layer.

The repository contains no Equator2 or Studio Player code and no proprietary data. The format description comes from user-created UI exports, controlled UI mutations, installed manifests, and black-box load and save results.

## Separation of Work

1. **Observation:** Record a preset before and after one change made in Equator2. Store the action, original file, changed file, Equator2 version, preset type, and host result.
2. **Specification:** Convert observed changes into `docs/specs/PRESET_FORMAT.md` and a machine-readable field schema. The specification contains no proprietary implementation details.
3. **Implementation:** Build the parser and emitter from the written format description and exported fixtures. Do not copy proprietary code or data into the repository.
4. **Acceptance:** Load generated and mutated files in Equator2, patched Studio Player EXE, and patched Studio Player VST3. Record save-back state and rendered audio behavior.

The binary patch remains a separate subsystem and supplies only the verified patch script and supported hashes.

## Observed Version 2.0.11 Document

The file is a UTF-8 text document with this outer shape:

```text
<EQUATOR_PRESET version="2.0.11" uuid="<32 hex>" tags="..." description="...">
  <MODMATRIX> ... </MODMATRIX>
  <PARAM id="..." value="..."/>
  ...
  <WAVETABlE> ... </WAVETABlE>
  <MacroDescriptions> ... </MacroDescriptions>
  <EFFECT_CHAIN> ... </EFFECT_CHAIN>
  ...
</EQUATOR_PRESET>
```

The `init MPE` observation contains 458 `<PARAM>` records. Its values are all decimal numeric strings, but their display meanings differ. The document is not standard XML because Equator2 emits tags such as `<MacroDescription:0 .../>`. A standard XML parser or serializer must not be used for owned-file round trips.

## Components

### `PresetDocument`

An immutable source document stores:

- original UTF-8 bytes;
- root metadata and its source spans;
- parsed typed values;
- module blocks and source spans;
- unresolved or unknown spans;
- source version;
- parser diagnostics.

Open and validation never normalize line endings, whitespace, attribute order, spelling, or unknown blocks.

### Tolerant Lexer

The lexer works by byte offsets. It recognizes:

- the `EQUATOR_PRESET` root start and end tags;
- self-closing `PARAM` tags;
- known block start/end tags;
- nonstandard numeric-suffix tags;
- quoted attribute values;
- opaque text and blocks.

The lexer must stop at an error span instead of reserializing the file through a DOM. Unknown input remains readable only when it is still structurally safe to preserve.

### Field State

Every observed parameter has one state:

- `editable`: the native type, range or enum, display transform, dependencies, writer, and host evidence are complete.
- `read-only`: Solstice displays and preserves the value. V1 does not expose an editor control for this field.
- `out-of-scope`: the field belongs to Sampler, Granular, or another deferred subsystem and remains byte-preserved.

The `CONTROL_MATRIX.md` inventory includes observed fields for completeness, but UI generation uses only `editable` fields. Advanced views show `read-only` values without editing them. Out-of-scope fields do not generate controls.

### Versioned Document Schema

`preset-schema/2.0.11.document.json` defines the full document contract before control fields are implemented. It records:

- UTF-8 encoding, optional BOM decision, newline form, and final newline;
- exact root tag spelling and attribute order;
- every required and optional block;
- block cardinality, nesting, and ordering;
- child tag ordering and repeated-record order;
- attribute names, quoting, ordering, lexical forms, and escaping;
- numeric token forms, precision, signed zero, and exponent policy;
- duplicate-ID and duplicate-tag behavior;
- opaque sections and whether they must be preserved, copied, or generated.

Until metadata escaping for `"`, `&`, `<`, carriage return, or newline is observed, Solstice rejects those characters instead of inventing an escaping rule.

### Field Schema

Each supported field has one machine-readable entry:

```json
{
  "id": "Filter 1 Cutoff",
  "kind": "float",
  "group": "Filter 1",
  "rawDefault": "0.591397849462366",
  "rawMin": 0.0,
  "rawMax": 1.0,
  "display": { "kind": "frequency", "unit": "Hz" },
  "dependencies": [],
  "writer": "replace-value-attribute"
}
```

The schema owns these facts for every V1 control:

- exact native parameter ID;
- raw type and raw default;
- accepted range, enum, or boolean form;
- display transform and unit;
- source or destination module;
- dependencies on other fields;
- writer strategy;
- observed fixture coverage.

Unknown schema fields are read-only raw data. A field without an observed default, range, or host round-trip test cannot appear as an editable V1 control.

### `EditPlan`

A model edit produces an immutable patch plan:

```text
EditPlan {
  start: byte offset
  end: byte offset
  replacement: UTF-8 bytes
  fieldId: stable ID
  expectedOriginal: bytes
}
```

Before application, Solstice checks that each expected original still matches. Plans cannot overlap. Solstice applies edits from the highest offset to the lowest. One control can own several spans, but every owned span must be declared in the schema.

### Imported Preset Path

1. Parse the original bytes.
2. Validate version, UUID, supported fields, and required blocks.
3. Load typed values into the UI model.
4. Build an edit plan for control changes.
5. Apply only the owned spans.
6. Validate the complete text again.
7. Save atomically.

No-op Open and Save must be byte-identical. A single-field edit must change only that field's declared spans, except required metadata defined by Save, Save As, or New.

### Canonical Baseline and New Preset Path

A user-created blank export is the canonical evidence fixture. Record its SHA-256 and preserve it in the test corpus. It is not a factory Soundpack preset and contains no sample or wavetable payload.

At build time, a schema-compiler reads the fixture and the versioned document schema, then emits deterministic C++/binary data for the complete Equator2 2.0.11 baseline. The runtime does not read the fixture and does not depend on an Equator2 installation or user Documents folder. A separate provenance manifest records the fixture hash and generated baseline hash.

The baseline owns every required block, exact spelling, block order, and opaque section that the host requires. The field schema owns supported values within that baseline. New fields or new topologies cannot be generated until a structural observation fixture and matching host acceptance record exist.

Canonical output is valid only after all supported hosts accept it and preserve the expected state through load and save-back.

## UUID Rules

- New: generate one 32-character lowercase hexadecimal UUID and write it once in root metadata.
- Open: preserve the existing UUID.
- Normal Save: preserve the existing UUID.
- Save As: generate one new UUID.
- Soundpack Duplicate: generate a new pack ID and a new UUID for every copied preset, then update all manifest references.
- Reject duplicate preset UUIDs in one Soundpack and across a selected batch.

## Modulation and Curves

`MODMATRIX` is parsed as structured data with raw preservation:

- connection source string;
- destination string;
- weight;
- ordered curve nodes;
- each node's `x`, `y`, and `coef` values;
- unknown connection attributes and blocks.

An edit owns only one connection, curve node, or scalar attribute span. Reordering is not part of V1.

## Non-Parameter Sections

The initial clean-room support matrix must record these sections before implementation:

- root attributes;
- `MODMATRIX`;
- `KEYTRACKING1` to `KEYTRACKING4`;
- `MacroToAliasState`;
- `MacroValues`;
- `TouchDimensionsConfiguration`;
- `STRIKE0` to `STRIKE3`;
- `GLIDE0` to `GLIDE3`;
- `SLIDE0` to `SLIDE3`;
- `PRESS0` to `PRESS3`;
- `LIFT0` to `LIFT3`;
- `SAMPLER`;
- `WAVETABlE`;
- `EFFECT_CHAIN`;
- `MM_INSTANCE1`;
- `MM_INSTANCE2`;
- `MULTI_MOD`.

Sections that are required but not semantically owned stay opaque and round-trip unchanged.

## Controlled Mutation Protocol

For every schema field, collect an observation pair:

1. Export or save the baseline preset.
2. Change one control by one known amount in Equator2.
3. Export again.
4. Record the only expected byte and behavior changes.
5. Load the changed preset in each supported host.

The evidence record stores:

```json
{
  "fieldId": "Filter 1 Cutoff",
  "rawBefore": "0.591397849462366",
  "rawAfter": "0.6500000000000000",
  "uiAction": "Set cutoff to 6.4 kHz",
  "changedSpans": ["PARAM.Filter 1 Cutoff.value"],
  "fixtures": ["before.equatorpreset", "after.equatorpreset"],
  "hosts": ["equator2", "studio-player-exe", "studio-player-vst3"]
}
```

## Validation Tests

Phase 0 and Phase 4 require these tests:

1. Parse and re-emit `init MPE` with zero output differences.
2. Edit one `PARAM` and verify one expected replacement.
3. Edit each V1 control family and load every result in all supported hosts.
4. Generate a canonical New preset with no runtime input file and load it in all supported hosts.
5. Preserve unsupported blocks through edits.
6. Reject unsupported versions, duplicate owned IDs, invalid numbers, invalid UUIDs, broken required blocks, and overlapping edits.
7. Run deterministic valid mutations across ranges and enum values.
8. Load two deterministic generated fixtures through the same VST3 instance and verify distinct state and rendered output.
9. Save As changes only the UUID and file name unless the user also changed preset metadata.

## Structural Fixtures

Scalar mutation does not cover module activation or topology. The corpus must include UI-created fixtures for:

- source type changes among supported Wavetable and Noise paths;
- filter route topology and enabled/disabled state;
- effects insertion, removal, and chain order;
- routing gain combinations;
- modulation connection insertion, removal, and curve-node edits;
- wavetable-slot and name changes;
- MPE versus Standard root or metadata differences.

Each transition records whether Equator2 inserts, removes, reorders, or only changes blocks and parameters. Structural transitions remain unsupported until we have a matching fixture.

## Host-Proof Boundary

A lexical or schema test is not enough for compatibility. The main proof is black-box host behavior in fresh processes:

- Equator2 loads the preset, exposes every supported state value, saves it, and preserves an exhaustive inventory of owned values and required opaque sections.
- Patched Studio Player EXE lists, loads, and plays the preset.
- Patched Studio Player VST3 accepts the derived host state, reports expected state after readback, and produces expected audio for fixed MIDI.
- Every host save-back compares all owned values and hashes every required opaque section. A host must not silently normalize or remove state.

These checks define Equator2 compatibility for generated files. For render comparison, record sample rate, block size, MIDI stream, random-seed controls, and expected output bands.

## VST3 state contract

The observations use JUCE 8.0.10, `ROLI Studio Player.vst3`, 48,000 Hz,
and a block size of 512 samples. The x86_64 VST3 exposes 2,152 parameters.

The public host state from `getStateInformation` is a JUCE XML binary
blob:

| Part | Observed value |
| --- | --- |
| Bytes 0-3 | Little-endian magic `0x21324356` |
| Bytes 4-7 | Little-endian XML length |
| Remaining bytes | UTF-8 XML, then one null byte |
| XML root | `VST3PluginState` |
| XML child | `IComponent` |

The observed XML `IComponent` text uses JUCE binary encoding. It starts
with the decimal byte count and `.`, followed by six-bit characters from
`.ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+`.
The decoded component state is 3,956 bytes. The complete host blob is
5,388 bytes. The XML contains no `IEditController` child.

The relevant public parameter IDs and names are:

| ID | Name |
| ---: | --- |
| 659925057 | Synth Macro 1 |
| 659925058 | Synth Macro 2 |
| 659925059 | Synth Macro 3 |
| 659925060 | Synth Macro 4 |
| 659925061 | Synth Macro 5 |
| 1335647034 | Volume |

The host does not expose parameters with the names X or Y.

The fixture `init-mpe.equatorpreset` is 32,649 bytes. Solstice loaded
the fixture bytes directly in `IComponent`, `IEditController`, or both.
These calls did not change the 3,956-byte component state from
`getStateInformation`. Every readback matched the initial state.
The host returned no synchronous error. The current evidence does not
define a mapping from an `.equatorpreset` document to an accepted VST3
state blob.
