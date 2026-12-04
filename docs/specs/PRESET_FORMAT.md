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

The XML `IComponent` text uses JUCE base64 encoding. It starts with the
decimal byte count and `.`, followed by six-bit characters from
`.ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+`.
Each character holds six bits, least significant bit first. The XML has
no `IEditController` child.

The decoded component state is a VST2-style bank:

| Offset | Size | Field |
| ---: | ---: | --- |
| `0x00` | 4 | `VstW` |
| `0x04` | 12 | Big-endian 8, 1, and 0 |
| `0x10` | 4 | `CcnK` |
| `0x14` | 4 | Big-endian byte count after offset `0x18` |
| `0x18` | 4 | `FBCh` |
| `0x1C` | 4 | Big-endian bank version 2 |
| `0x20` | 4 | Plugin ID `RSMe` |
| `0x24` | 4 | Big-endian plugin version |
| `0x28` | 4 | Big-endian program count 0 |
| `0x2C` | 128 | Zero bytes |
| `0xAC` | 4 | Big-endian chunk size |
| `0xB0` | chunk size | Chunk |

The chunk starts with a JUCE binary `ValueTree` of type
`RoliStudioPlayer`. Other bytes follow the tree and must stay unchanged.
The tree has this shape:

```text
RoliStudioPlayer version="1.2.0"
  PluginGraph
    MidiInspector, StudioChordGenerator, StudioArpeggiator, MidiInspector,
    Equator or Equator2, Fused x4, Volume
  BlocksClient
  GUIState
```

Each `PluginGraph` node has an integer `graphNodeId` and a `stateData`
string. `stateData` is the JUCE base64 text of that node's own state.
A node can also have a `presetUid` string for a library preset.

The plugin builds the graph on the message thread after it loads. If
the host does not dispatch messages, `getStateInformation` returns a
5,388-byte state, and the graph nodes have no properties. After about one
second of message dispatch, the nodes have `graphNodeId` and `stateData`.
Later, often three to four seconds after load, the plugin can restore a
startup preset. This restore replaces a state that the host set before it.
In some runs the restore does not occur.

### Equator2 node

The `Equator` node runs the older Equator 1 engine. It stores parameter
IDs such as `Amp EnvelopeSustain`. It does not play Equator2 2.x
presets. It keeps their parameters as unknown entries, and the note
renders silent.

The `Equator2` node plays 2.x presets. Its decoded `stateData` has this
structure:

| Part | Content |
| --- | --- |
| Bytes 0-3 | `20 00 47 FF` |
| Next | Preset uuid as UTF-8, then one null byte |
| Next | JUCE binary `ValueTree` of type `Eq2CoreState` |

`Eq2CoreState` has the boolean property `modified` and the children
`EQUATOR_PRESET`, `MPEConfiguration`, `GUIState`, and `MasterClock`.
`EQUATOR_PRESET` is the preset document converted with
`ValueTree::fromXml`. All attribute values stay strings.

To load a preset, the host takes the current state and replaces the
`Equator` or `Equator2` graph node with an `Equator2` node. The new node
keeps `graphNodeId`, drops `presetUid`, and has `stateData` with only the
`EQUATOR_PRESET` child in `Eq2CoreState`. The plugin adds the other
children itself. The host then updates both big-endian size fields and
encodes the component again. `host/PresetStateAdapter` implements this
contract.

The plugin applies state on the message thread. The host must dispatch
messages and read the state back until the `EQUATOR_PRESET` `uuid` in the
`Equator2` node matches the preset. If the startup restore replaced the
state, the host sets it again. A readback taken too early can show an
empty `EQUATOR_PRESET`. A readback can show a new `graphNodeId`, an empty
uuid before `Eq2CoreState`, and engine version `2.0.16` in
`EQUATOR_PRESET`.

The plugin ignores MIDI in the first block that it processes after
`prepareToPlay` or a state change. The host processes one silent block
before the first note.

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

A direct `setStateInformation` load of raw `.equatorpreset` bytes in
`IComponent`, `IEditController`, or both has no effect. The readback
stays byte-identical.

The proof loads the fixture as preset A. It loads a copy with `Preset
Level` set to 0.2 as preset B. It then loads preset A again in the same
plugin instance. Each readback holds the uuid and `Preset Level` of the
loaded preset. The render uses middle C at velocity 100 on MIDI channel 1.
The note lasts one second. The render lasts two seconds at 48,000 Hz with
512-sample blocks:

| Preset | RMS |
| --- | ---: |
| A | 0.0698899 |
| B | 0.0148883 |
| A again | 0.0698899 |
