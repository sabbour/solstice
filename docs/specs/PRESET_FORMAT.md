# Clean-Room Equator2 Preset Design

## Goal

Solstice writes preset format 2.0.11 `.equatorpreset` files for Equator2 2.5.1 and patched ROLI Studio Player 1.4.1. An imported file keeps its original layout. A new file needs the exact tags, values, and order that the hosts accept. This document defines the grammar and the host tests for both paths. [Preset editing](PRESET_EDITING.md) describes the user workflow and the clean-room boundary.

## Separation of Work

The [clean-room boundary](PRESET_EDITING.md#clean-room-boundary) defines the sources for format observations. An observation record names the UI action, both exports, the Equator2 version, the preset type, and the host result. These records define the grammar and the schema that the parser and emitter use.

The acceptance tests load generated files and edited files in Equator2, patched Studio Player EXE, and patched Studio Player VST3. They record save-back state and rendered audio. The separate binary patch subsystem supplies the patch script and the supported hashes.

## Observed preset format 2.0.11 document

The preset is a line-oriented UTF-8 text document. The root contains numeric `PARAM` records, nested modulation curves and connections, wavetable slots, effect slots, and opaque sections. These elements appear in this outer structure:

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

The `init MPE` fixture contains 458 `<PARAM>` records. Their values are all decimal strings, but their display meanings differ. The fixture also contains five `MacroDescription:N` records. A tag such as `<MacroDescription:0 .../>` makes the document invalid as standard XML. Solstice uses a tolerant lexer and preserves the original text instead of writing it through an XML serializer.

## Components

### `PresetDocument`

The parser returns an immutable `PresetDocument`. It holds the original UTF-8 bytes and the source version. It also holds typed values and spans for root metadata, module blocks, and unresolved or unknown text. A span gives the byte offsets of a part of the original document. Parser diagnostics use these offsets to locate errors.

The parser and validator keep the original line endings, whitespace, attribute order, tag spelling, and unknown blocks. Edits use the stored spans to locate the exact bytes that they replace.

### Tolerant Lexer

The lexer reads the XML declaration, the `EQUATOR_PRESET` start and end tags, and the start and end tags of known blocks. It recognizes self-closing `PARAM` tags, nonstandard tags with numeric suffixes, and double-quoted attribute values. It keeps opaque text and blocks as byte spans. If it finds a structural error, it stops at the error span. It preserves unknown input that fits the document structure.

### Field State

The schema classifies each observed parameter as `editable`, `read-only`, or `out-of-scope`. An `editable` field needs a native type, a range or enum, a display transform, dependencies, a writer, and host evidence. Solstice keeps `read-only` fields and `out-of-scope` fields as bytes. [Preset editing](PRESET_EDITING.md#edit-the-sound) describes what each classification shows in the editor. The generated [control matrix](CONTROL_MATRIX.md) lists the observed parameters across all three classifications.

### Versioned Document Schema

[`preset-schema/2.0.11.document.json`](../../preset-schema/2.0.11.document.json) is separate from the parser code. It defines the document contract before Solstice implements the controls. At the text level, it records UTF-8 encoding, the BOM rule, the newline form, and the final newline. The `init MPE` fixture has no BOM, uses CRLF, and ends with a newline.

The root is `EQUATOR_PRESET`. Its attributes are `version`, `uuid`, `tags`, and `description`, in that order. The supported preset format is `2.0.11`. The schema gives the required and optional blocks, their counts, their nesting, and their order. It also defines the order of child tags and repeated records. For each opaque section, the schema states whether Solstice preserves, copies, or generates it.

The lexical rules define attribute names, quoting, order, value forms, and escaping. For numeric tokens, the schema defines forms, precision, signed zero, and exponent policy. It also defines how the parser handles duplicate IDs and duplicate tags. Solstice rejects `"`, `&`, `<`, carriage return, and newline in metadata edits because the format observations give no escape rule for those characters.

### Field Schema

The [field values spec](FIELD_VALUES.md) explains the meaning of each stored value.

Each supported field has one machine-readable entry. The entry for `Filter 1 Cutoff` shows how a field links a raw value to a display transform and a writer:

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

For each V1 control, the schema records the native parameter ID, raw type, raw default, and accepted range, enum, or boolean form. The display transform and unit relate that raw value to the control. The schema also identifies the source or destination module and the dependencies on other fields. The writer names the text spans that the edit can replace. Each entry records its classification, fixture coverage, and host evidence.

An editable V1 field requires an observed default, range or enum, and a host round-trip test. Solstice treats fields it does not recognize as read-only raw data.

### `EditPlan`

A model edit produces an immutable `EditPlan` for one source revision. Each edit in the plan names its field and describes a replacement:

```text
EditPlan {
  start: byte offset
  end: byte offset
  replacement: UTF-8 bytes
  fieldId: stable ID
  expectedOriginal: bytes
}
```

The schema declares each span that a control owns. Before Solstice applies a plan, it rejects a stale revision, a mismatch in `expectedOriginal`, or overlapping edits. It then applies the replacements from the highest byte offset to the lowest. This order keeps earlier offsets valid as the length of the document changes. Solstice parses and validates the whole result before it returns the next revision.

### Imported Preset Path

Solstice parses the original bytes and validates the version, UUID, supported fields, and required blocks. It loads the typed values into the UI model. Each control change creates an edit plan for the original bytes. After the replacements, Solstice validates the whole document again and saves it atomically.

Save and Save As both use this path for imported files. The [preservation rules](PRESET_EDITING.md#save-or-make-a-copy) define the result for a no-op save and for saves with edits.

### Canonical Baseline and New Preset Path

The canonical fixture is a user-created blank export. It contains no sample or wavetable payload. The test corpus keeps the fixture and its SHA-256. At build time, the schema compiler reads the fixture and the versioned document schema. It produces deterministic C++ or binary data for the complete preset format 2.0.11 baseline. A separate provenance manifest records the fixture hash and the generated baseline hash.

The baseline defines the required blocks, their exact spelling and order, and the opaque sections that the host requires. The field schema defines the supported values in those blocks. The canonical emitter builds the document from this typed data instead of embedding the fixture as a file. The runtime uses the generated data without access to the fixture, an Equator2 installation, or the user Documents folder.

Each new field or topology requires a structural fixture and a matching host acceptance record. All supported hosts must accept canonical output and preserve the expected state through load and save-back.

## UUID Rules

The root `uuid` attribute matches `^[0-9a-f]{32}$`. The writer puts a new or replacement UUID in this attribute once. [Preset editing](PRESET_EDITING.md#save-or-make-a-copy) defines the save actions that keep or replace the UUID.

The same attribute links a preset to its [Soundpack manifest](SOUNDPACK_FORMAT.md). When a user duplicates a Soundpack, Solstice generates a new pack ID and a new UUID for every copied preset. It updates all manifest references to match. Solstice rejects duplicate preset UUIDs within a Soundpack or across a selected batch.

## Modulation and Curves

The parser reads `MODMATRIX` as connections and curves. Each connection has `source` and `dest` strings, a `weight` value, and an ordered sequence of curve nodes. Each node has `x`, `y`, and `coef` values. The parser reads `coef` as optional. In the preset format 2.0.11 fixture, each `MODMATRIX` node has `coef`. But the last node of each `CURVE_STATE` outside `MODMATRIX` omits it, for example in `GLIDE0` and `MM_INSTANCE1`. Solstice keeps unknown connection attributes and blocks as raw bytes.

Each edit owns the span of one connection, one curve node, or one scalar attribute. Add and remove operations keep the order of the other connections. An amount edit keeps the curve nodes in order.

## Non-Parameter Sections

`MODMATRIX` is one of several sections that contain data outside `PARAM` records. The initial clean-room support matrix records these sections before implementation. This inventory groups them by purpose. The schema defines their exact order.

| Group | Sections |
| --- | --- |
| Root | Root attributes |
| Modulation | `MODMATRIX` |
| Keytracking | `KEYTRACKING1` to `KEYTRACKING4` |
| Macros | `MacroToAliasState`, `MacroValues` |
| Touch dimensions | `TouchDimensionsConfiguration`, `STRIKE0` to `STRIKE3`, `GLIDE0` to `GLIDE3`, `SLIDE0` to `SLIDE3`, `PRESS0` to `PRESS3`, `LIFT0` to `LIFT3` |
| Sources | `SAMPLER`, `WAVETABlE` |
| Effects | `EFFECT_CHAIN` |
| Multi-mod | `MM_INSTANCE1`, `MM_INSTANCE2`, `MULTI_MOD` |

If a host requires a section but Solstice does not own its fields, Solstice keeps the section opaque. An open and save preserves its bytes.

## Controlled Mutation Protocol

One controlled change shows which bytes and behavior belong to one schema field. For each field, export or save the baseline preset. Change one Equator2 control by a known amount. Export the preset again. Record exactly which bytes and behavior change. Load the changed preset in each supported host.

The evidence record for `Filter 1 Cutoff` links the UI action to the changed span and the hosts:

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

Phase 0 and Phase 4 require golden fixtures, single-field edits, deterministic randomized valid edits, and host loads. These tests compare each operation with its expected result:

| Operation | Expected result |
| --- | --- |
| Parse and re-emit `init MPE`. | The output matches every source byte. |
| Edit one `PARAM`. | The result contains one replacement at the expected value span. |
| Edit each V1 control family. | Every result loads in all supported hosts. |
| Generate a canonical New preset with no runtime input file. | The preset loads in all supported hosts. |
| Edit a preset with unsupported blocks. | The unsupported blocks keep their original bytes. |
| Submit an unsupported version, duplicate owned IDs, invalid numbers, invalid UUIDs, broken required blocks, or overlapping edits. | Solstice rejects the invalid document or edit. |
| Make deterministic valid edits across ranges and enum values. | Each edit produces the expected change. |
| Load two deterministic generated fixtures in the same VST3 instance. | The state and rendered output differ as expected. |
| Use Save As with no metadata edits. | The UUID and file name change. The other bytes stay the same. |

## Structural blocks

The structural survey found effect settings in root-level `PARAM` records, not inside the effect slots. A loaded slot can have new `Effect N …` records that `init MPE` does not have. The slot type identifies the active effect. Some settings can remain in an empty slot, so the presence of a record does not identify the active type.

| Structure | Observed grammar in format 2.0.11 |
| --- | --- |
| Effects | Root `PARAM` records use `Effect N Type`, `Effect N Enabled`, and `Effect N <setting>` for one-based slots. `EFFECT_CHAIN` contains self-closing `EFFECT_SLOT0` through `EFFECT_SLOT11` in that order. Each slot has `uuid`, `categoryId`, and `modified`. The chain also occurs with a `modified` attribute. |
| Modulation | `MODMATRIX` contains ordered `CONNECTION` elements with `source`, `dest`, and `weight`. The two IDs use colon-delimited text. Each connection contains `CURVE_STATE`, with two `NODE` records (`x`, `y`, `coef`) or a self-closing empty curve. |
| Sources | `Source N Type` selects Wavetable (`0`), Sampler (`1`), Noise (`2`), or Granular (`3`). Type-specific `Source N …` `PARAM` records sit at the root. The presence of these records can differ between presets. |
| Wavetable reference | `WAVETABlE` has six self-closing children `SLOT0` through `SLOT5`, one for each source. Each has a text or hexadecimal `id`, and an optional `name`. A present name can be empty. The record can remain on a source of a different type. |
| Sample reference | `SAMPLER` can be absent. Where present, `MODULE0` through `MODULE5` contain an `INSTRUMENT` with `uuid` and `name`. Sampler and Granular fields and references stay opaque for these edits. |
| Keytracking | `KEYTRACKING1` through `KEYTRACKING4` each have a `mode` and direct, ordered `NODE` children with `pitch` and `amount`. These nodes have no `CURVE_STATE` wrapper or `coef`. Modulation and expression curves use a different node grammar. |

### Survey results

`tools/schema/survey_structures.py` reads each `.equatorpreset` in place. Its JSON gives element paths, attribute sets, value forms, counts, and numeric ranges. The report gives the results in input-folder order and groups each folder by preset version. It prints no file names or raw asset references.

```powershell
python tools\schema\survey_structures.py `
  "C:\Users\Public\Documents\ROLI\Equator2" `
  "C:\Users\Public\Documents\ROLI\Soundpacks" test-data
```

| Preset version | Factory Library | Soundpacks | Test data |
| --- | ---: | ---: | ---: |
| 1.9.0 | 180 | 26 | 0 |
| 1.9.1 | 1 | 1 | 0 |
| 1.9.3 | 68 | 68 | 0 |
| 1.9.4 | 53 | 53 | 0 |
| 1.9.6 | 34 | 34 | 0 |
| 1.9.7 | 24 | 24 | 0 |
| 1.10.2 | 0 | 2 | 0 |
| 1.11.0 | 0 | 11 | 0 |
| 1.12.1 | 0 | 96 | 0 |
| 2.0.6 | 286 | 36 | 0 |
| 2.0.7 | 71 | 7 | 0 |
| 2.0.8 | 390 | 24 | 0 |
| 2.0.9 | 728 | 73 | 0 |
| 2.0.10 | 0 | 66 | 0 |
| **2.0.11** | **12** | **66** | **65** |
| Total | 1,847 | 587 | 65 |

All 143 files in format 2.0.11 contain the same 12 effect slot tags in ascending order. There are 271 loaded slots across 13 effect types. [Effect settings](FIELD_VALUES.md#observed-effect-settings) gives the types, counts, and field ranges. The survey found 276 Wavetable, 221 Sampler, 137 Noise, and 224 Granular source selections.

Each file has six wavetable references with an `id`. Of the 858 references, 194 have a nonempty `name`, 592 have an empty `name`, and 72 omit `name`. The reference identifies installed content. The survey gives no rule for creating an ID from a name.

The survey found 3,146 modulation connections, with 10 to 91 per file. No file repeats a source and destination pair. All but one connection have two nodes. The other contains an empty `CURVE_STATE`. Observed weights span `-1..2`. The observed `x` and `y` values span `0..1`, and each `coef` is zero.

The 572 Keytracking curves contain two to five points. The `pitch` and `amount` tokens each span `0..1`. The survey found modes `0` and `2`. Two curves have a decrease in pitch between adjacent points. Solstice preserves the input order and does not sort imported curves on open or save.

## Structural Fixtures

Scalar edits establish how individual values change. Module activation and topology can change the structure of the document. Presets in the survey show individual states, not which changes result from an edit. A fixture pair from a user-created preset records the differences for one controlled action. Solstice uses that evidence to define which spans a structural edit owns.

The corpus must include presets created in the Equator2 UI for these transitions:

| Part of the preset | Transitions |
| --- | --- |
| Sources | Wavetable to Noise and back, with retained type-specific settings and references |
| Filters | Changes to the filter route topology and to enabled or disabled state |
| Effects | Empty to each effect type that Equator2 2.5.1 offers, loaded to another type, and loaded to Empty. Capture controlled exports for moves within and between lanes. Include empty and occupied destinations, a powered-off effect, and a route to an effect setting. Record the order of the slot, `PARAM`, and route records. |
| Routing | Gain combinations |
| Modulation | Add one connection to an empty or populated matrix. Remove a connection from among other routes and remove the last connection. Record the default amount and curve and the insertion position. |
| Wavetables | On one source, select a different wavetable from the base library and then one from an installed Soundpack. Compare the `id` and `name` changes. Include a slot without `name`. |
| Keytracking | Add, move, and remove an interior point. Record the boundaries, the point order, and the stored values that correspond to notes on the piano. |
| Preset type | The last root tag, `5D` for MPE and `2D` for Standard, and other differences between the two types. Studio Player marks the type from this tag. See [Soundpack format](SOUNDPACK_FORMAT.md#preset-type). |

## Host-Proof Boundary

Lexical and schema tests tell us whether the document follows the format. For generated files, compatibility also means that the supported hosts accept the document and preserve the expected state. The proof uses black-box host behavior in fresh processes. Each host shows compatibility in a different way:

| Host | Expected behavior |
| --- | --- |
| Equator2 | Loads the preset, exposes every supported state value, and saves the file with all owned values and required opaque sections intact. |
| Patched Studio Player EXE | Lists, loads, and plays the preset. |
| Patched Studio Player VST3 | Accepts the derived host state, returns the expected readback, and produces the expected audio for fixed MIDI. |

For every host save-back, compare all owned values and the hashes of all required opaque sections. The values and hashes must match. For every structural fixture that Solstice writes, load it in Equator2 and save it back. Compare the order of the owned records before and after the save. The order must also match.

For structural edits, the patched VST3 proof checks the ordered structure as well as scalar values. It matches the new UUID before it compares owned nodes, attribute values, and the absence of removed entries. A render comparison uses a context that makes the changed structure audible and compares its result with the repeat-load noise of the baseline.

For render comparisons, record the sample rate, block size, MIDI stream, random-seed controls, and expected output bands.

## VST3 state contract

The host loads a preset into the synth node of the current plugin graph. A component bank holds that graph, and JUCE wraps the bank in its public plugin state.

The observations use JUCE 8.0.10, `ROLI Studio Player.vst3`, 48,000 Hz, and a block size of 512 samples. The x86_64 VST3 exposes 2,152 parameters.

### Public host state

`getStateInformation` returns the public host state as a JUCE XML binary blob. The header and XML have this layout:

| Part | Observed value |
| --- | --- |
| Bytes 0-3 | Little-endian magic `0x21324356` |
| Bytes 4-7 | Little-endian XML length |
| Remaining bytes | UTF-8 XML, then one null byte |
| XML root | `VST3PluginState` |
| XML child | `IComponent` |

The XML has no `IEditController` child. The `IComponent` text uses JUCE base64 encoding. It starts with the decimal byte count and `.`. The remaining characters come from `.ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+`. Each character holds six bits, least significant bit first.

### Component bank

The decoded component state is a VST2-style bank. The wrapper and bank headers lead to the chunk at `0xB0`:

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

The chunk starts with a JUCE binary `ValueTree` of type `RoliStudioPlayer`. When the host changes the tree, it keeps all bytes after the tree unchanged. The tree has this structure:

```text
RoliStudioPlayer version="1.2.0"
  PluginGraph
    MidiInspector, StudioChordGenerator, StudioArpeggiator, MidiInspector,
    Equator or Equator2, Fused x4, Volume
  BlocksClient
  GUIState
```

Each `PluginGraph` node has an integer `graphNodeId` and a `stateData` string. `stateData` is the JUCE base64 text of the state for that node. A node can also have a `presetUid` string for a library preset.

The plugin builds the graph on the message thread after it loads. If the host does not dispatch messages, `getStateInformation` returns a 5,388-byte state, and the graph nodes have no properties. After about one second of message dispatch, the nodes have `graphNodeId` and `stateData`.

The plugin can restore a startup preset later. This restore often occurs three to four seconds after load. It replaces a state that the host set before the restore. Some runs have no startup restore.

### Equator2 node

The `Equator` node runs the older Equator 1 engine. It stores parameter IDs such as `Amp EnvelopeSustain`. If the host puts an Equator2 2.x preset into that node, the engine keeps the parameters as unknown entries. The note renders silent.

The `Equator2` node plays 2.x presets. Its decoded `stateData` has this structure:

| Part | Content |
| --- | --- |
| Bytes 0-3 | `20 00 47 FF` |
| Next | Preset uuid as UTF-8, then one null byte |
| Next | JUCE binary `ValueTree` of type `Eq2CoreState` |

`Eq2CoreState` has the boolean property `modified` and the children `EQUATOR_PRESET`, `MPEConfiguration`, `GUIState`, and `MasterClock`. `ValueTree::fromXml` converts the preset document into the `EQUATOR_PRESET` child. All attribute values stay strings.

### State replacement and readback

`host/PresetStateAdapter` builds the new state from the current state. It replaces the `Equator` or `Equator2` graph node with an `Equator2` node. The new node keeps `graphNodeId` and omits `presetUid`. In its `stateData`, `Eq2CoreState` has one child, `EQUATOR_PRESET`. The adapter updates both big-endian size fields and encodes the component again. When the plugin applies the state, it adds the other children.

The plugin applies state on the message thread. The host must dispatch messages and read state back until the `EQUATOR_PRESET` `uuid` in the `Equator2` node matches the preset. If the startup restore replaces the state, the host sets it again. An early readback can show an empty `EQUATOR_PRESET`. A readback can also show a new `graphNodeId`, an empty UUID before `Eq2CoreState`, and engine version `2.0.16` in `EQUATOR_PRESET`.

The plugin ignores MIDI in the first block that it processes after `prepareToPlay` or a state change. Thus the host processes one silent block before the first note.

If the host calls `setStateInformation` with raw `.equatorpreset` bytes in `IComponent`, `IEditController`, or both, the load has no effect. The readback stays byte-identical.

### Public parameters

The public parameters have these IDs and names:

| ID | Name |
| ---: | --- |
| 659925057 | Synth Macro 1 |
| 659925058 | Synth Macro 2 |
| 659925059 | Synth Macro 3 |
| 659925060 | Synth Macro 4 |
| 659925061 | Synth Macro 5 |
| 1335647034 | Volume |

The host does not expose parameters with the names X or Y.

### Same-instance render

The test loads the fixture as preset A. It loads a copy with `Preset Level` set to 0.2 as preset B. Then it loads preset A again in the same plugin instance. After each load, the readback has the UUID and `Preset Level` of that preset.

Each render uses middle C at velocity 100 on MIDI channel 1. The note lasts one second. The render lasts two seconds at 48,000 Hz with 512-sample blocks. The RMS values show the level change and the return to preset A:

| Preset | RMS |
| --- | ---: |
| A | 0.0698899 |
| B | 0.0148883 |
| A again | 0.0698899 |
