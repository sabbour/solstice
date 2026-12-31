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

In `MacroDescriptions`, the direct children numbered 0 through 4 name Macro 1, 2, 3, X, and Y. Each name uses the case-sensitive `Value` attribute. These labels are separate from macro values and modulation endpoints. A rename replaces only the selected attribute text and escapes markup characters. An absent or empty name displays the default label.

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

Save and Save As both use this path for imported files in format 2.0.11. The [preservation rules](PRESET_EDITING.md#save-or-make-a-copy) define the result for a no-op save and for saves with edits.

An [older preset upgrade](../design/older-preset-editing.md) is a separate path. Each conversion must preserve the sound, asset references, and unknown bytes outside the format changes. If a required change discards unrecognized data, the upgrade stops. The copy must pass format `2.0.11` validation before Solstice writes it.

During an upgrade, the editor tracks the original modulation source and destination pairs in memory. Edits keep that information for unchanged pairs. The editor writes no extra fields. When you reopen a saved `2.0.11` copy, the native compiler checks all routes as current routes.

### Native import compatibility

You can play an older sound without converting the file on disk. Solstice reads the original root `version` before it interprets a field. Formats `2.0.6`, `2.0.7`, `2.0.8`, `2.0.9`, and `2.0.10` use an editable `2.0.11` copy in memory. A `2.0.11` file goes straight to current validation. Other versions have no native upgrade.

The [import design](../design/preset-import-compatibility.md) covers issues #300 through #305. A stored number supplies an explicit value, including zero. An empty string, a missing attribute, and a missing record have different meanings.

#### Stored numbers

For all six formats, a stored number in `PARAM.value` or `MODMATRIX` connection `weight` must match this entire ASCII grammar:

```text
digits   = [0-9]+
decimal  = "-"? digits ("." digits)?
number   = decimal ([eE] [+-]? digits)?
```

Spaces in the grammar separate terms. The token contains no whitespace. Examples include `0`, `-0.0`, `2.98e-8`, `-5E-1`, and `1e+0`. Invalid examples include `+1`, `.5`, `1.`, `1e`, `1e+`, `1,5`, `0x10`, `NaN`, `inf`, and `2e3x`.

Conversion uses a period in every locale. The result must fit a finite binary64 value. Overflow and a nonzero number that rounds to zero fail. Field ranges, integer and choice rules, route limits, and finite runtime storage still apply. A bad number never selects a default.

Other numeric attributes keep their existing grammar. New values and replacements use `decimal`. An unchanged value keeps its original spelling, including the exponent and signed zero.

#### Field identity and precedence

An alias is a stored ID for a current field in the same slot. Solstice matches complete, case-sensitive IDs on direct, self-closing `PARAM` children of `EQUATOR_PRESET`. It validates each record before selection. A valid current ID takes priority over its alias in either order. An invalid current value stops the load instead of exposing the alias. If neither ID exists, the original format sets the default. An absent optional record stays absent unless conversion needs an explicit value to preserve the sound.

These mappings retain the raw number except for Unison. Equator2 plays a pre-2.0.9 Bitcrusher `Blend` of 0 as fully dry, so `Blend` maps to `Dry / Wet`. The older Phaser `Mix` and Flanger `Mix` do not map: Equator2 plays the current default for them. `N` is the original source number from 1 to 6 or effect number from 1 to 12. `S` represents one exact suffix from the corresponding row.

| Original format | Stored ID | Current ID | Suffixes |
| --- | --- | --- | --- |
| `2.0.6` through `2.0.8` | `Source N Oscillator S` | `Source N Wavetable S` | `Pulse Width`, `Detune`, `Symmetry`, `Stereo Spread` |
| `2.0.6` through `2.0.8` | `Source N Oscillator Unison` | `Source N Wavetable Unison` | Multiply by `4/9` to preserve the range of one to five voices. |
| `2.0.6` through `2.0.8` | `Source N Oscillator Wavetable S` | `Source N Wavetable S` | `Position`, `Morph` |
| `2.0.6` through `2.0.8` | `Effect N Distortion S` | `Effect N Simple Distortion S` | `Drive`, `Bass`, `Tone`, `Fuzz`, `Bite`, `Blend` to `Dry / Wet`, `Level` |
| `2.0.6` through `2.0.8` | `Effect N Distortion 2 S` | `Effect N Model Distortion S` | `Drive`, `Kind`, `Low Cut`, `High Cut`, `Input Gain`, `Output Gain`, `Mix` to `Dry / Wet` |
| `2.0.6` through `2.0.8` | `Effect N Chorus S` | `Effect N Chorus S` | `Wet` to `Dry / Wet`, `Width` to `Stereo Width` |
| `2.0.6` through `2.0.8` | `Effect N Delay2 S` | `Effect N Model Delay S` | `Drive`, `Feedback`, `HPF Frequency`, `Input Gain`, `LPF Frequency`, `Mix` to `Dry / Wet`, `Model`, `Ping Pong Enabled`, `Slew`, `Tone`, `Width`, `XFeedback` to `Crossover` |
| `2.0.6` through `2.0.8` | `Effect N Reverb S` | `Effect N Room Reverb S` | `Wet` to `Dry / Wet`, `Pre Delay` to `Delay`, `Size`, `Damping` |
| `2.0.6` through `2.0.8` | `Effect N Reverb2 S` | `Effect N Big Reverb S` | `Room Size`, `Decay`, `Density`, `Damping Gain`, `Damping Frequency`, `Pre Delay`, `Early Gain`, `Late Gain`, `Stereo Width`, `Mix` to `Dry / Wet` |
| `2.0.6` through `2.0.8` | `Effect N Compressor S` | `Effect N Compressor S` | `Mix` to `Dry / Wet` |
| `2.0.6` through `2.0.8` | `Effect N Bitcrusher S` | `Effect N Bitcrusher S` | `Blend` to `Dry / Wet` |
| `2.0.6` through `2.0.9` | `Modifier N S` | `Math N S` | `Mode`, `Quantise Resolution`, `Source 1 Amount`, `Source 2 Amount`, `Scale Factor`, `Lag Amount` |

The [structural defaults](../../src/preset/StructuralDefaults.inc) and the 2.0.11 schema own each current default. Formats `2.0.6` and `2.0.7` use the following active-slot defaults instead. Format `2.0.8` uses the current defaults. A `2.0.6` or `2.0.7` upgrade inserts only these exceptions. Other absent aliases stay absent and use the current default.

| Effect type | Current field | Old default |
| --- | --- | ---: |
| `Simple Distortion` | `Bite`, `Drive`, `Fuzz`, `Level` | `0`, `0.5`, `0.6`, `0.2` |
| `Chorus` | `Dry / Wet` | `0.5` |
| `Model Delay` | `Slew`, `Tone`, `Width` | `0`, `0.1`, `0` |
| `Room Reverb` | `Damping`, `Delay`, `Size`, `Dry / Wet` | `0.5`, `0`, `0.5`, `0.5` |
| `Big Reverb` | `Decay`, `Density`, `Damping Gain`, `Damping Frequency`, `Pre Delay`, `Early Gain`, `Late Gain`, `Stereo Width`, `Dry / Wet` | `0.5` for each |
| `Compressor` | `Dry / Wet` | `0.5` |
| `Model Distortion` | `Drive`, `Input Gain`, `Kind`, `Dry / Wet`, `Output Gain` | `0.1`, `1`, `0`, `0.5`, `0.7` |

For example, `Reverb2 Mix` at zero keeps the Big Reverb output dry. A current-format field takes priority. A 2.0.10 file has no legacy field aliases. A 2.0.11 file receives no import additions and keeps its current runtime behavior. An unlisted name does not authorize a prefix substitution.

#### Repeated Math records

An older file can store an initial Math value and a later value for the same ID. The native rule keeps the **last** of two valid records in file order. For example, `0.25` followed by `0.0` selects `0.0`, even though the first value matches the control default. Equal values follow the same rule. The supported pairs are:

| Original format | Repeated IDs |
| --- | --- |
| `2.0.6`, `2.0.9` | `Math N Quantise Resolution`, where `N` is 1 through 4 |
| `2.0.9` | `Math 1 Mode`, `Math 1 Lag Amount`, `Math 1 Source 1 Amount` |

The editable copy keeps the winning record at its own position. Both records must have exactly one `id` and one `value` and no other attributes. Each listed ID can form one pair independently. A third occurrence, an unlisted collision, or a duplicate in `2.0.11` fails. A malformed number in either record invalidates the pair. This rule does not merge routes.

#### Repeated sampler offsets

[The Dark Choir Standard](https://github.com/sabbour/solstice/issues/305) in `2.0.9` repeats `Source 3 Sampler Start Offset` and `Source 4 Sampler Start Offset`. Each pair has equal numeric values. The MPE file has one record per ID. Solstice keeps the last record and removes the first record from the editable copy. Both records must contain only `id` and `value`, and each complete numeric value must be equal. A third record, another source, another format, or a conflicting value fails. The Math rule never applies to sampler offsets.

The same Standard file has one populated `EFFECT_CHAIN` followed by an exact self-closing `EFFECT_CHAIN`. The conversion removes the exact redundant line and keeps every slot in the populated block. Another duplicate shape fails.

#### Empty values in 2.0.9

Some effect settings in `2.0.9` contain `value=""`. The following exact IDs and slot types select the Solstice compatibility defaults. The [effect defaults](../../src/preset/StructuralDefaults.inc) supply the setting tokens. The empty slot stays off. The [host comparison](../design/preset-import-compatibility.md#4-empty-effect-values-303) compares these tokens with explicit zero and an omitted record.

| ID | Required `Effect N Type` in the same slot | Replacement token |
| --- | --- | --- |
| `Effect 1 Chorus Speed` | `4` (Chorus) | `0.300000011920929` |
| `Effect 1 Chorus Stereo Width` | `4` (Chorus) | `0.5` |
| `Effect 6 Enabled` | `0` (Empty) | `0.0` |
| `Effect 10 Grain Delay Feedback` | `7` (Grain Delay) | `0.1500000059604645` |

Solstice compares the numeric type even when the type record follows the setting. The upgrade fills the empty value span, including for a powered-off Chorus. A missing type, another slot, another format, or a space between the quotes fails. This table never supplies a missing `value` attribute or an empty route weight.

#### Template records without a value

The `2.0.11` FM Pluck templates use `<PARAM id="Lift Mapping Coef"/>` and twelve more records with just an `id`. The other IDs have the form `D Mapping Coef N`. `D` is `Pressure`, `Strike`, `Lift`, or `Pitch Bend`. `N` is `2`, `3`, or `4`.

The template form has all 13 distinct ID-only records, once each, in any order. The three unnumbered Pressure, Strike, and Pitch Bend fields still require numbers when present. Recognition uses the document structure so that a copy or a restored project works without the template folder. A partial set, a repeated ID, an extra attribute on a placeholder, or another valueless `PARAM` fails.

Each placeholder means an absent optional coefficient. It contributes no adjustment and never replaces an Expression curve. Solstice preserves the tag and supplies no editable value span. The ID stays occupied, so an edit cannot add a second record or supply a value. Solstice never inserts `value="0"` on save.

#### File and error contracts

**Open** and **Save** without an edit preserve the entire original file, including its version, repeated records, empty strings, and unknown bytes. An undo to the opened state gives the same result. An edited save or a new copy uses the [save rules](PRESET_EDITING.md#save-or-make-a-copy). Conversion changes the required structure and the owned compatibility spans. It keeps unrelated tokens, routes, asset references, and opaque bytes in order. If removing a record discards unknown data, conversion fails.

An error identifies the source version, stage, and first failing field or route. `invalid-number` locates the value, `invalid-param` locates a malformed or incomplete record, and `duplicate-param` locates the offending ID. Offsets count bytes from zero in the input. A route error gives its one-based position and both endpoint IDs. An unsafe conversion returns `unsupported-structure`.

Solstice never publishes a partial conversion. If compilation or [asset resolution](SYNTH_ENGINE.md#play-a-source) fails, the previous sound stays active.

### Canonical Baseline and New Preset Path

The canonical fixture is a user-created blank export. It contains no sample or wavetable payload. The test corpus keeps the fixture and its SHA-256. At build time, the schema compiler reads the fixture and the versioned document schema. It produces deterministic C++ or binary data for the complete preset format 2.0.11 baseline. A separate provenance manifest records the fixture hash and the generated baseline hash.

The baseline defines the required blocks, their exact spelling and order, and the opaque sections that the host requires. The field schema defines the supported values in those blocks. The canonical emitter builds the document from this typed data instead of embedding the fixture as a file. The runtime uses the generated data without access to the fixture, an Equator2 installation, or the user Documents folder.

The canonical emitter reproduces the fixture byte for byte. The built-in `init MPE` that Solstice opens and that **New** creates applies one wavetable edit to that output. The edit sets the Source 1 and Source 2 `WAVETABlE` slots to `id="sine" name="Sine"`. The other four slots of the fixture already use the built-in `sine` ID, and the name gives the wavetable menu a label. The fixture refers to the factory `Digital` and `Harmonic Back and Forth` wavetables in those slots, and the engine cannot resolve them without the Factory Library. The edit uses the same planner as a wavetable choice in the editor, so the other bytes stay as the baseline defines them.

Each new field or topology requires a structural fixture and a matching host acceptance record. All supported hosts must accept canonical output and preserve the expected state through load and save-back.

## UUID Rules

The root `uuid` attribute matches `^[0-9a-f]{32}$`. The writer puts a new or replacement UUID in this attribute once. [Preset editing](PRESET_EDITING.md#save-or-make-a-copy) defines the save actions that keep or replace the UUID.

The same attribute links a preset to its [Soundpack manifest](SOUNDPACK_FORMAT.md). When a user duplicates a Soundpack, Solstice generates a new pack ID and a new UUID for every copied preset. It updates all manifest references to match. Solstice rejects duplicate preset UUIDs within a Soundpack or across a selected batch.

## Modulation and Curves

An imported route keeps its position in `MODMATRIX`. The parser reads the following structure in format `2.0.11` and during the upgrade from `2.0.6` through `2.0.10`. The example shows the required attributes and one optional `coef`.

```text
<CONNECTION source="Strike 1:0" dest="Filter 1:0" weight="-0.5">
  <CURVE_STATE>
    <NODE x="0" y="0" coef="0.5"/>
    <NODE x="1" y="1"/>
  </CURVE_STATE>
</CONNECTION>
```

Each `CONNECTION` has one `CURVE_STATE`. The empty form is `<CURVE_STATE/>`. A populated curve holds self-closing `NODE` records in file order. The 20 MPE Expression blocks use the same curve grammar. A missing `coef` means zero for playback. An empty `coef` is an invalid number. The parser keeps the difference between an absent token and a stored zero.

Each endpoint has the form `name:index`. The name includes the instance where applicable, as in `Source 1:4`. The index uses unsigned decimal digits. Solstice compares the full stored IDs, including case and spaces. The [route index evidence](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) identifies settings. `No Modulation:0` identifies an empty endpoint, not a setting that the editor can select.

The parser requires `source`, `dest`, and `weight` on a connection and `x` and `y` on a node. An imported `weight` uses the [stored number grammar](#stored-numbers). The entire `x`, `y`, or `coef` token must match `-?[0-9]+(\.[0-9]+)?`. Legacy Equator 1 `Point` attributes `X`, `Y`, and `Coefficient` use the stored number grammar, including finite scientific notation. A missing required attribute, invalid number, or broken tag structure gives a parse error at the source span. An unknown endpoint or an unsupported curve shape stays in the document. The [native compiler](SYNTH_ENGINE.md#route-and-expression-curves) keeps the current grammar for current-format nodes and applies finite, range, coefficient, and point-order checks to both forms.

Each edit owns the span of one connection, one curve node, or one scalar attribute. Add and remove operations keep the order of the other connections. An amount edit keeps the curve nodes in order.

The selected-route curve replacement accepts 2 to 16 ordered points. X and Y stay in `0..1`, X can repeat, and each coefficient stays in `-1..1`. An absent coefficient means zero. The plan keeps equal stored tokens, including absent zero coefficients. It preserves the connection endpoints, weight, and every byte outside the owned curve nodes. It rejects unknown target content or a point line that cannot be removed or used for insertion. An exact empty curve can expand when it has its own line.

An upgrade keeps the complete connection and Expression bytes, including repeated coordinates, unknown attributes, and opaque blocks. It never sorts, combines, or truncates nodes. If conversion cannot keep the full list in `2.0.11`, Solstice rejects the conversion. A no-edit round trip returns the original bytes. An explicit [format upgrade on save](PRESET_EDITING.md#save-or-make-a-copy) changes the required format fields, not the curves.

### Standalone Multi-mod presets

Equator2 VST3 2.5.2 for Windows x64 writes `.equatormultimod` as UTF-8 XML. The [static reference evidence](https://github.com/sabbour/solstice/issues/720#issuecomment-8174472682) identifies the `MULTI_MOD_PRESET` root, `uuid` and `version` attributes, and the lane `CURVE_STATE` child. The Save As path collects ten settings: Mode, Trigger, Release, Level, BPM Sync, Polarity, Frequency, Loop Start, Loop End, and Sustain. The standalone `PARAM` records carry `id`, `pKind`, `pSubIndex`, and `value`. The tree builder also copies `snapMode`, `drawMode`, and `gridSize` when present. The 2.5.1 desktop executable has the same extension and root name.

The `MM_INSTANCE1`, `MM_INSTANCE2`, and `MULTI_MOD` blocks belong to the full instrument preset. The library load path passes the parameter records and curve state to separate routines for the selected lane.

In [three Equator2 2.5.1 transfers](https://github.com/sabbour/solstice/issues/720#issuecomment-8252397403), Save As on lane 1 and a second save from lane 2 differed only in root UUID. The browser applied the selection immediately and kept it on close. Both lanes wrote version `2.0.11`, kinds 216–225 and subindex 0. Loop and Sustain kept the same edited triangle. Its middle X was `0.5714285969734192`. Sustain Position stayed at `0.5` or `1.0`, independent of that node.

All 31 installed Factory Library files have ten parameters with `pSubIndex="0"`. The instrument adds `Multi-mod 1 ` or `Multi-mod 2 ` before each standalone ID. The two layouts reuse kind numbers for different settings. For example, kind 216 means Frequency in `2.0.9` and Mode in `2.0.10`.

| Standalone `id` | `pKind` in 2.0.7 and 2.0.9 | `pKind` in 2.0.10 and 2.0.11 | [Instrument default](FIELD_VALUES.md#lfos-and-multi-mod) | Files at default |
| --- | ---: | ---: | ---: | ---: |
| Mode | 210 | 216 | 2 | 28 |
| Trigger Enabled | 211 | 217 | 0 | 4 |
| Release Enabled | 212 | 218 | 0 | 28 |
| Level | 213 | 219 | 1 | 31 |
| BPM Sync Enabled | 214 | 220 | 0 | 5 |
| Polarity | 215 | 221 | 0 | 28 |
| Frequency | 216 | 222 | 0.5 | 0 |
| Loop Start Position | 217 | 223 | 0 | 31 |
| Loop End Position | 218 | 224 | 1 | 30 |
| Sustain Position | 219 | 225 | 0.5 | 20 |

`decodeMultiModSettings` matches the decoded version, ID, kind, and subindex in any record order. It requires exactly these ten settings within the instrument ranges and steps. It returns no settings for other layouts and never fills missing fields from defaults. The [lane comparison](../design/phase-292-multi-mod.md#standalone-multi-mod-file-foundation-720) shows differences in shape and settings even when UUIDs match.

The pure C++ parser keeps the original bytes and returns no output for invalid input. It requires the root and direct curve, at least ten direct parameter records, and a nonempty `id`, `pKind`, `pSubIndex`, and `value` on each. It preserves extra records and unknown attributes, text, and nested elements. It does not assign meaning to parameter IDs or to `pKind` and `pSubIndex` values. The curve uses the lane `NODE` grammar from the [Multi-mod design](../design/phase-292-multi-mod.md#compile-the-two-lanes). It checks finite numbers, coordinate ranges and order, and the coefficient range. The parser does not impose the runtime point limit on a file. It preserves optional settings on the root or direct curve when present. Synthetic examples prove only the parser and exact no-op output, not reference compatibility.

The standalone parser validates the entire XML declaration, including the order and syntax of `version`, `encoding`, and `standalone`. It accepts UTF-8 encoding without regard to case and rejects other declared encodings. It preserves other processing instructions as opaque bytes. The full preset scanner treats all processing instructions as opaque and keeps its nonstandard format behavior.

Standalone attribute spans and text keep the original spelling. Validation and parameter identity use decoded XML entities. This lets numeric entities work in known values and prevents two spellings of the same parameter from evading duplicate checks. XML names follow the standard start and continuation characters.

### Expression curve files

The Equator2 2.5.2 Windows VST3 writes expression curves as UTF-8 XML in `.equatorcurve` files. The [static evidence for #711](https://github.com/sabbour/solstice/issues/711#issuecomment-8174677523) identifies the `EQUATOR_CURVE_PRESET` root. The writer copies the selected `CURVE_STATE` nodes directly into that root, in order. The file has no `CURVE_STATE` wrapper. The nodes carry `x` and `y`, plus `coef` when the source node has a bend coefficient. The writer adds `uuid`, `version`, and `category`. It sets the gesture category to `5D`. The [#712 transfer curve evidence](https://github.com/sabbour/solstice/issues/712) establishes the same format and ordered node attributes for transfer curves, with no route identity.

The Equator2 2.5.1 transfer-curve export uses root attributes `category="Transfer Curve"`, `uuid`, and `version="2.0.11"`. It stores ordered `NODE` elements with `x`, `y`, and `coef`. It stores no route source, destination, or amount. An export from Amp Envelope to Output Routing Dry restored the same graph in Strike 1 to Amp Envelope Level. The target kept its source, destination, and amount 79.

The graph Load path passes the selected graph slot to the file controller. The reader checks the root and copies the file nodes into that slot's `CURVE_STATE`. The file does not choose the destination slot. The [Strike import](https://github.com/sabbour/solstice/issues/711#issuecomment-8204718987) and [Glide export](https://github.com/sabbour/solstice/issues/711#issuecomment-8204753086) confirm version `2.0.11` and category `5D`. Strike stayed unchanged.

The pure C++ codec accepts the observed root and ordered direct `NODE` elements for expression and transfer curves. It preserves the entire source on a valid no-op emission, including metadata, unknown attributes, and balanced unknown elements. It validates UTF-8, XML structure, and the observed decimal syntax for `x`, `y`, and optional `coef`. Numeric XML entities decode to node values, while the original bytes stay unchanged. A `NODE` inside an unknown element stays opaque. The codec does not infer missing metadata, a destination slot, or route identity. It leaves family-specific ranges, point counts, and order constraints to the caller that knows the graph. Existing expression modes can use negative coordinates. An invalid file returns diagnostics and cannot emit.

The typed Expression save writes the selected slot's known nodes, version `2.0.11`, category `5D`, and a new UUID. It can save an empty native curve. The typed apply requires that version and category. It validates 2 to 16 ordered nodes and the selected slot's ranges. Equal X values stay ordered. It rejects an empty file because it has no source domain. It preserves equal tokens and all bytes outside the selected curve. Unknown target bytes, unsupported shapes, and unsupported combinations return no edits.

For Slide, the first stored X selects the stored domain: `0` means absolute and `-1` means relative. Save preserves that stored domain. Apply validates the current points in their stored domain and the incoming points in the selected mode. It does not convert the selected target or the incoming file.

The file has no source slot. For a unipolar target, a file with negative coordinates has no proven mapping. For Glide, a file with negative coordinates stays in the bipolar domain. A nonnegative file needs a known Glide source to distinguish a same-domain shape from a cross-domain import. The caller can provide that source separately from the file. The only proven cross-domain mapping is Strike to Glide: exactly `(0,0)` and `(1,1)`, with a nonzero first coefficient and no final coefficient. It adds `(-1,-1)` with that same coefficient and puts `(0,0)` in the middle with coefficient zero. The second segment is straight. An absent coefficient means zero. The file cannot identify Strike, so an unlabelled file with exactly this shape also takes this mapping to Glide. Other cross-domain shapes and directions stay blocked.

The [curve file design](../design/phase-711-curve-file.md) connects this preset core to the existing editor buttons and choosers. The editor keeps the selected slot and document revision while a chooser is open. It never overwrites an existing file.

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

The [native import cases](../design/preset-import-compatibility.md#starting-point) use the common installed library audit. A pass requires byte-identical output without an edit, native compilation, resolution of all active assets, and finite, audible output. A new first error stays a failure. A separate render for each built-in wavetable must give a distinct waveform under identical MIDI.

## Structural blocks

Solstice learned this format from `init MPE`, which has no effects. Solstice can change which effects, routes, source types, wavetables, and Keytracking points a preset contains. For this, it needs the grammar of each structure in real files. A structure is a group of records that an edit adds, removes, or moves together. The [survey](#survey-results) of factory and Soundpack presets gives the grammar in this section. Each paragraph that follows describes one structure as it occurs in format 2.0.11.

An effect occupies two places in the file. The `EFFECT_CHAIN` block holds 12 self-closing slot tags, `EFFECT_SLOT0` through `EFFECT_SLOT11`, in that order. Each slot tag has the attributes `uuid`, `categoryId`, and `modified`. The chain tag can also have a `modified` attribute. The type, the power state, and the settings of the effect are top-level `PARAM` records, outside the slot tags.

A `PARAM` record is a one-line, self-closing tag with an `id` and a `value`, except for [template placeholders](#template-records-without-a-value). The effect records use one-based slot numbers: `Effect N Type`, `Effect N Enabled`, and `Effect N <setting>`. Thus a loaded slot adds `Effect N …` records that `init MPE` does not have. The `Effect N Type` value tells which effect is active. Some settings can stay in an empty slot, so the presence of a setting record does not tell the active type.

### Standalone effect chain format

The `.equatoreffectchain` file is separate from the `EFFECT_CHAIN` block in a full preset. The [reference evidence](https://github.com/sabbour/solstice/issues/708#issuecomment-8175102250) describes 13 installed chain files. All 13 are UTF-8 XML with a declaration, CRLF line endings, and no BOM. Equator2 2.5.1 Save writes this root and all twelve slots. The 2.5.2 VST3 identifies the same extension and root.

The root is `EQUATOR_EFFECT_CHAIN_PRESET`. It has `version`, `uuid`, and `routingKind`. The installed files use version `2.0.7` and routing values `0` and `1`. The [new 2.5.1 exports](https://github.com/sabbour/solstice/issues/708#issuecomment-8204167071) use version `2.0.11`. They identify Mixed as `0`, Mixed with feedback as `2`, and Parallel with feedback as `3`. The twelve direct children are `EFFECT_SLOT0` through `EFFECT_SLOT11`, in that order. Each slot has `category`, `categoryId`, and `enabled`. Some populated slots also have `uuid`. A populated slot can have `PARAM` children, even when `enabled="0"`. The parameters have `id`, `pKind`, `pSubIndex`, and `value`. The IDs do not include a slot number. An empty slot has `category="Empty"`, `categoryId="0"`, `enabled="0"`, and no children.

The standalone codec parses these records and keeps the original UTF-8 bytes. It accepts an optional XML declaration and BOM. It preserves unknown attributes and elements in supported locations and emits a valid no-op input byte for byte. It rejects broken XML, invalid UTF-8, missing fields, duplicate attributes or parameter identities, and missing, repeated, or out-of-order slots. It checks numeric tokens without assigning meaning to unknown versions, routing choices, or effect categories. An explicit empty slot is different from a missing slot. The [Mixed reload](https://github.com/sabbour/solstice/issues/708#issuecomment-8204680047) cleared target slot 2. Effects Bypass stayed on and FX 1 gain stayed unchanged.

`planEffectChainLoad` applies twelve explicit slots to a `2.0.11` full preset in one lossless edit plan. The target and chain must select the same routing configuration. The plan never changes routing, bypass, feedback amount, lane gains, modulation routes, or slot UUIDs. It applies the type, power, and supported settings from each populated slot, including settings on a disabled effect. An explicit empty slot removes the old type's known settings. An absent setting stays at its target value for the same type and uses the proven native default for a new type. The plan rejects unsupported setting names or identities, invalid values, and type changes that invalidate a live target route. Routes inactive for both types stay byte for byte. The public single-effect files establish the setting identities and legacy spelling; the 2.0.10 files establish current names where present.

Standalone setting values use the finite stored-number grammar. The planner expands an exponent to an equivalent decimal for a full-preset edit. It preserves the target spelling when the stored values are equal.

`emitEffectChain` writes a new standalone `2.0.11` file from a valid full preset and a supplied lowercase hexadecimal UUID. It writes the routing token, twelve slot types and power states, and all known settings of populated slots. A missing setting uses its native default. The emitter rejects values outside the setting range or step. Empty slots have no parameters. The emitter does not copy full-preset slot UUIDs or target-only fields.

The standalone codec decodes XML entities for field comparisons and retains their original spelling through source spans. It applies XML declaration grammar and XML name rules. It preserves unknown elements, including names that start with `EFFECT_SLOT` but do not end in a slot number. An empty slot has no parameter children. The full-preset parser stays separate and retains its nonstandard grammar.

The [chain design](../design/phase-708-chain-codec.md) defines the remaining reference proof. The installed files and current export contain no chain-level bypass, feedback amount, lane gains, or modulation routes. The reference proves bypass and FX 1 gain preservation in the Mixed reload. Feedback amount, target modulation routes, and loading a different routing configuration remain unproven. The planner rejects a different configuration instead of guessing.

`MODMATRIX` holds the modulation routes as ordered `CONNECTION` elements. Each connection has the attributes `source`, `dest`, and `weight`. The source and destination IDs are colon-delimited text. In the `2.0.11` survey, each connection contains a `CURVE_STATE` with two `NODE` records (`x`, `y`, `coef`), or a self-closing empty curve.

`Source N Type` selects Wavetable (`0`), Sampler (`1`), Noise (`2`), or Granular (`3`). Each type has its own `Source N …` `PARAM` records at the top level. Which of these records a preset has can differ from one preset to the next.

`WAVETABlE` has six self-closing children, `SLOT0` through `SLOT5`, one for each source. Each child has an `id` in text or hexadecimal form and an optional `name`. A `name` that is present can be empty. A wavetable reference can stay on a source after the source changes to a different type.

The parser reads only direct `SLOT` children of the top-level `WAVETABlE` block. It preserves nested lookalike tags as unknown bytes.

The `SAMPLER` block can be absent. When it is present, `MODULE0` through `MODULE5` can appear out of order. Each module contains an `INSTRUMENT` with a `uuid` and a `name`. Each module number must be unique. A source transition that needs a sample requires one selected module with a hyphenated UUID. If the block is absent, Solstice rejects the instrument selection and the source transition. It does not invent sample references. A later instrument choice replaces only the selected `uuid` and `name`.

`KEYTRACKING1` through `KEYTRACKING4` each have a `mode` and an ordered list of direct `NODE` children with `pitch` and `amount`. These nodes have no `CURVE_STATE` wrapper and no `coef`. Thus Keytracking points use a different grammar from the nodes of modulation and expression curves.

Legacy Equator 1 `KEYTRACKING` blocks use the stored number grammar for `pitch` and `amount`. Current-format Keytracking nodes keep the decimal grammar.

### Single-effect preset

Equator2 2.5.2 saves a single effect as `.equatoreffect` under `Equator2/Effects/<type>`. Version 2.5.1 uses the same suffix and root identifier. The [reference evidence](https://github.com/sabbour/solstice/issues/710#issuecomment-8175180526) identifies the standalone format, separate from a full `.equatorpreset`.

The writer emits UTF-8 XML with a declaration, CRLF line endings, and an `EQUATOR_EFFECT_PRESET` root. The root has `version` (`2.0.11`), `uuid`, `category` (the effect name), and `categoryId` (the effect type number). Bitcrusher uses `1`, and Chorus uses `4`. Each setting is a direct `PARAM` child with `id`, `value`, `pKind`, and `pSubIndex`. The writer gets settings from the selected slot and the list for its effect type.

The standalone file stores no slot power field. The reference loader uses `categoryId` to set the destination slot type before it applies settings. It then uses `pKind` and `pSubIndex` to apply each `value` to that slot. The [single-effect design](../design/phase-710-effect-codec.md) describes the editor transaction.

The [user-created Compressor export](https://github.com/sabbour/solstice/issues/710#issuecomment-8204680076) uses root `EQUATOR_EFFECT_PRESET`, version `2.0.11`, category `Compressor`, and seven parameter entries. It has no top-level `enabled` attribute. The file does not appear in a Chorus slot's Load menu.

The [Bitcrusher export](https://github.com/sabbour/solstice/issues/710#issuecomment-8217909828) has six parameters and no `enabled` attribute. Equator2 saved the effect with power on. Load changed sample-rate reduction from `0.1349431723` to `0` and bit-depth reduction from `0` to `0.020772595`. The target stayed off.

The codec preserves the original bytes on a no-op emit. It reads the known root fields and direct `PARAM` records. It keeps unknown attributes and balanced unknown elements without interpreting them. It accepts UTF-8 XML, rejects malformed structure and duplicate parameter IDs, and uses the existing finite stored-number grammar for setting values. The exact standalone UUID grammar and domains of `pKind` and `pSubIndex` remain open. The codec treats those values as opaque text. The reference gives no standalone setting identifier or value to publish, so the tests use synthetic identifiers and values.

The codec accepts self-closing and empty paired `PARAM` tags. The XML declaration uses literal values and the order version, encoding, standalone. XML text rejects U+FFFE and U+FFFF.

The codec compares parameter IDs after XML attribute normalization. Literal tabs and line endings become spaces, while whitespace from character references stays distinct. No-op emission keeps the original spelling.

`emitEffectPreset` writes one populated, one-based slot from a valid `2.0.11` full preset. It uses the chain writer's known effect categories, setting identities, ranges, steps, and native defaults for absent settings. It takes a supplied 32-character lowercase hexadecimal UUID. It writes the standalone root and direct setting records. It writes no power, slot UUID, routing, or other preset data. An empty slot or an unsupported or invalid selected setting returns no output.

`planEffectPresetLoad` applies a standalone effect to a populated slot of the same type. It reuses the chain slot planner and validates each setting identity and range. Absent settings stay at their target values. Solstice keeps the target power bytes unchanged. The planner rejects a different type, an empty target, and invalid fields without changing the preset.

### Survey results

The survey counts how real presets use each structure. `tools/schema/survey_structures.py` reads each `.equatorpreset` file in place and makes no copy. Its JSON gives element paths, attribute sets, value forms, counts, and numeric ranges. The report lists the results in the order of the input folders and groups each folder by preset version. It prints no file names and no raw asset references, so the output contains no ROLI data.

```powershell
python tools\schema\survey_structures.py `
  "C:\Users\Public\Documents\ROLI\Equator2" `
  "C:\Users\Public\Documents\ROLI\Soundpacks" test-data
```

The table gives the number of presets for each preset version in each input folder. Solstice edits only format 2.0.11. The older versions give candidate fields for the effect types that no 2.0.11 preset uses.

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

All 143 files in format 2.0.11 contain the same 12 effect slot tags in ascending order. They hold 271 loaded slots across 13 effect types. [Effect settings](FIELD_VALUES.md#observed-effect-settings) gives the types, counts, and field ranges. The survey found 276 Wavetable, 221 Sampler, 137 Noise, and 224 Granular source selections.

Each file has six wavetable references with an `id`. Of the 858 references, 194 have a nonempty `name`, 592 have an empty `name`, and 72 omit `name`. The reference identifies installed content. The survey gives no rule that makes an ID from a name, so Solstice copies each ID as it is.

The survey found 3,146 modulation connections, with 10 to 91 per file. No file repeats a source and destination pair. All but one connection have two nodes. The other contains an empty `CURVE_STATE`. Observed weights span `-1..2`. The observed `x` and `y` values span `0..1`, and each `coef` is zero.

The 572 Keytracking curves contain two to five points. The `pitch` and `amount` tokens each span `0..1`. The survey found modes `0` and `2`. In two curves, the pitch decreases from one point to the next. Solstice keeps the input order and does not sort imported curves on open or save.

## Structural Fixtures

Scalar edits show how single values change. Module activation and topology can change the structure of the document: they add, remove, or move records. The survey shows finished presets, not the change that one action makes. A structural fixture records that change. It is a pair of exports of one user-created preset, one before and one after a single controlled action in the Equator2 UI.

The byte difference between the two files shows which records the action adds, removes, reorders, or changes. Solstice uses that evidence to define the spans that a structural edit owns. An owned span is a byte range that the edit can change. The bytes outside the owned spans stay the same.

The corpus must include presets that a user created in the Equator2 UI for the transitions in the table that follows:

| Part of the preset | Transitions |
| --- | --- |
| Sources | Every transition among Wavetable, Sampler, Noise, and Granular. Record each type's default records, removed records, asset references, and routes that become unavailable. |
| Filters | Changes to the filter route topology and to enabled or disabled state |
| Effects | Empty to each effect type that Equator2 2.5.1 offers, loaded to another type, and loaded to Empty. Capture controlled exports for moves within and between lanes. Include empty and occupied destinations, a powered-off effect, and a route to an effect setting. Record the order of the slot, `PARAM`, and route records. |
| Routing | Gain combinations |
| Modulation | Add one connection to an empty or populated matrix. Remove a connection from among other routes and remove the last connection. Record the default amount and curve and the insertion position. |
| Wavetables | On one source, select a different wavetable from the base library and then one from an installed Soundpack. Compare the `id` and `name` changes. Include a slot without `name`. |
| Keytracking | Add, move, and remove an interior point. Record the boundaries, the point order, and the stored values that correspond to notes on the piano. |
| MPE Expression | Move, add, and remove points in `STRIKE0` through `LIFT3`. Record ordered nodes, optional `coef`, missing attributes, and the four Slide mode combinations. |
| Preset type | The last root tag, `5D` for MPE and `2D` for Standard, and other differences between the two types. Studio Player marks the type from this tag. See [Soundpack format](SOUNDPACK_FORMAT.md#preset-type). |

### Source type reset

Equator2 does not retain the settings of an inactive source type. Controlled fixtures prove every transition among Wavetable, Sampler, Noise, and Granular. A source switch removes the old type settings and adds the target settings at exact native defaults after the last record of the root. Wavetable has 13 settings, Sampler has 2 (`Start Offset` and `Normalisation Gain`, both `0.0`), Noise has 3, and Granular has 14. Every transition keeps the stored `WAVETABlE` and `SAMPLER` blocks byte for byte, so a later switch back finds the same wavetable and instrument. A switch to Sampler or Granular still needs a `SAMPLER` block with a selected module that has a hyphenated UUID.

The source type plan carries a `settings-reset` warning. The warning lists every setting that the plan removes or adds at a default value. The editor must show this warning before it applies the plan. The result keeps the Equator2 behavior, so hidden settings cannot return with old values. A `missing-destination` warning uses the source indexes that the target type owns. Routes to common source controls stay valid.

The [structural fixture batches](../../test-data/equator2-2.0.11/evidence/README.md#structural-fixtures) record the first results from Equator2 2.5.1. Equator2 adds new `PARAM` records after the last record of the root. It does not put them next to related records. A new effect type, a moved effect, and a new source type each add their settings there. A type change, a change to Empty, a move, and a source type switch remove the settings of the old slot or type. A source switch and a switch back reset the settings of the first type to their defaults.

A route to an effect setting uses `Effect N:<index>` as its destination. A move or a swap changes `N` and keeps the weight and the curve. The index is global. Each index from 0 to 121 names one setting of one effect type. Index 102 names no setting. The name depends on the index, not on the slot type. The [route index batch](../../test-data/equator2-2.0.11/evidence/mpe-init-route-indexes/README.md) gives the index and the Equator2 MOD MATRIX name of each setting. An index is a valid destination for slot N only when it belongs to the effect type in slot N. `tools/schema/route_indexes.py` generates the planner table from that evidence. A plan refuses an index that does not belong to the type in the slot. A move refuses a route whose index does not belong to the moved type. Equator2 does not add a new route at the end of `MODMATRIX`. It keeps the connections in destination order. A new route for the same destination goes after the existing routes for that destination. A drop on an occupied slot swaps the two effects with their settings, power states, and routes.

A route to a source setting uses `Source N:<index>`. WT Pos, the `Source N Wavetable Position` record, has index 4. A new route to `Source 1:4` goes after the route to `Source 1:1` and before the route to `Source 2:1`, so the destination order also holds inside the sources. The source indexes are also global across the source types. Indexes 0 to 3 are Level, Coarse, Fine, and Pan. Indexes 4 to 12 are Wavetable settings, 13 and 14 are Noise settings, 15 to 25 are Granular settings, and 26 is the Sampler start offset.

The route index batch gives 90 proven destinations outside the effects. It proves seven `Amp Envelope` indexes, seven `Envelope 2` indexes, three `LFO 2` indexes, five `Math 1` indexes, two `Multi-mod 1` indexes, 27 `Source 1` indexes, 10 `Filter 1` indexes, two `Filter 2` indexes, 10 `Source 1 Filter` indexes, five `Source 1 Mixer Gain` indexes, five `Ring Modulator Mixer Gain` indexes, three `Filter 1 Mixer Gain` indexes, three `Output Mixer Gain` indexes, and one `FX Routing Gain` index. The planner accepts only the read instance for `Source 1`, `LFO 2`, `Envelope 2`, `Math 1`, `Multi-mod 1`, and `Filter 2`. The evidence proves instance independence only for effect slots. The planner refuses `Math 1:5`, `Multi-mod 1:2`, and `Source 1:27` through `Source 1:29`. It also refuses `Flanger Mode` because the batch does not give an index for that destination.

The Equator2 MOD MATRIX AMOUNT shows half the stored `weight` for EQ Gain, Comb Mix, Comb Feedback, and Utility Pan. It also shows half the stored `weight` for Source Coarse, Fine, Pan, and Symmetry. Three Equator2 route names differ from the preset setting names. Index 4 shows `Wavetable Offset`, index 17 shows `Granular Grain Width`, and index 20 shows `Granular Frequency Random Depth`.

A type change can remove the setting that a route points to. Equator2 keeps that route with the same bytes at the same position. This is true for an effect type change, a change to Empty, and a switch from Wavetable to Noise. Equator2 does not remove the route and does not map it to a setting of the new type. Thus a saved preset can contain a route whose destination index does not exist for the current type. The plan carries a `missing-destination` warning that lists these routes. The [dangling route fixtures](../../test-data/equator2-2.0.11/evidence/mpe-init-dangling-routes/README.md) show each case.

The Studio Player VST3 keeps the other structures as the file gives them. The [VST3 structure readback](../../test-data/equator2-2.0.11/evidence/host-vst3-structure/README.md) shows this for three structures. A wavetable slot keeps its `id` and `name`. The `id` selects the wavetable, and the `name` does not change the sound. A missing `name` reads back as an empty `name`, and an unknown `id` makes the source silent. A Keytracking curve keeps its points in file order with their tokens, so the host does not sort the points by pitch or clamp `amount` to `0..1`. `MODMATRIX` keeps its `CONNECTION` order. The host does not sort the routes by destination, and two routes to the same destination keep their file order. Thus Solstice must write each of these structures in its final form, because the host does not correct it.

The host changes Slide curves on load. See [Load-time changes](#load-time-changes).

The 20 MPE Expression blocks follow the same ordered `CURVE_STATE` shape as the other curve sections. The parser exposes each node with exact source spans. A move changes only the owned `x` or `y` text. A point can carry `coef`; the planner keeps that token unless the user edits curvature.

An empty `<CURVE_STATE/>` shows the native linear curve in the graph. The first add expands the wrapper to the two linear end points and the new interior point. An MPE Expression curve protects its first and last points, so a host cannot reinterpret a new first point as a different Slide coordinate mode. A remove plan accepts only an interior node that has the proven two- or three-attribute line form. If the line contains an unknown attribute or another byte, the plan rejects the remove and preserves the preset.

The VST3 state keeps each Expression block with its `CURVE_STATE` nodes in file order. The readback names a node `<CURVE>.node.<i>.x`, `.y`, or `.coef`, and `<CURVE>.node.count` gives the number of nodes. An empty `<CURVE_STATE/>` reads back as zero nodes. After a point edit, Solstice expects the count and each point of the edited curve. A Slide curve expects the values after the load-time conversion. The [real-host test](../../tests/host/RealHost.cpp) proves an add, a move, and a remove on `STRIKE0`, and a converted `SLIDE0` move.

## Host-Proof Boundary

Lexical and schema tests tell us whether the document follows the format. For generated files, compatibility also means that the supported hosts accept the document and preserve the expected state. The proof uses black-box host behavior in fresh processes. Each host shows compatibility in a different way:

| Host | Expected behavior |
| --- | --- |
| Equator2 | Loads the preset, exposes every supported state value, and saves the file with all owned values and required opaque sections intact. |
| Patched Studio Player EXE | Lists, loads, and plays the preset. |
| Patched Studio Player VST3 | Accepts the derived host state, returns the expected readback, and produces the expected audio for fixed MIDI. |

A save-back test loads a file in a host and saves it again. All owned values must match the values in the file that Solstice wrote. The hashes of all required opaque sections must also match. A hash shows that the host kept those bytes, and Solstice does not need to read them.

A structural edit also adds records and sets their order. For each structural fixture that Solstice writes, the test loads it in Equator2 and saves it back. It compares the order of the owned records before and after the save. The order must also match.

The patched VST3 proof of a structural edit checks the ordered structure as well as the scalar values. It first waits for the new UUID in the readback, so it does not compare the previous preset by mistake. Then it compares the owned nodes and the attribute values, and it makes sure that removed entries are absent.

A render comparison of a structural edit uses a context in which the changed structure is audible. It compares the result with the repeat-load noise of the baseline. The repeat-load noise is the difference between two renders after two loads of the same preset.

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

### Equator and Equator2 nodes

The `Equator` node runs the older Equator 1 engine. It stores parameter IDs such as `Amp EnvelopeSustain`. If the host puts an Equator2 2.x preset into that node, the engine keeps the parameters as unknown entries. The note renders silent.

The `Equator2` node plays 2.x presets. Its decoded `stateData` has this structure:

| Part | Content |
| --- | --- |
| Bytes 0-3 | `20 00 47 FF` |
| Next | Preset uuid as UTF-8, then one null byte |
| Next | JUCE binary `ValueTree` of type `Eq2CoreState` |

`Eq2CoreState` has the boolean property `modified` and the children `EQUATOR_PRESET`, `MPEConfiguration`, `GUIState`, and `MasterClock`. `ValueTree::fromXml` converts the preset document into the `EQUATOR_PRESET` child. All attribute values stay strings.

The `Equator` node uses a separate state layout. It starts with `10 00 50 FF`, then 20 zero bytes. A null-terminated preset UUID follows. The remaining bytes are the JUCE binary `EQUATOR_PRESET` `ValueTree`. Its readback has the same preset UUID and version as the original document.

### State replacement and readback

`host/PresetStateAdapter` builds the new state from the current state. A 1.x preset replaces the engine node with `Equator`. A 2.x preset replaces it with `Equator2`. The new node keeps `graphNodeId` and omits `presetUid`. For 2.x, `Eq2CoreState` contains the edited `EQUATOR_PRESET`. When the current Equator2 core is valid, the adapter also keeps `MPEConfiguration`, `GUIState`, `MasterClock`, and any other children except the old preset. The 1.x state contains its binary `EQUATOR_PRESET` tree directly. The adapter updates both big-endian size fields and encodes the component again. When the current core state is incomplete, the adapter sends the preset as the only child.

The plugin applies state on the message thread. The host must dispatch messages and read state back until the engine node, `EQUATOR_PRESET` `uuid`, and `version` match the preset. If the startup restore replaces the state, the host sets it again. An early readback can show an empty `EQUATOR_PRESET`. A readback can also show a new `graphNodeId`, an empty UUID before `Eq2CoreState`, and engine version `2.0.16` in an Equator2 `EQUATOR_PRESET`.

Readback gives the current engine state. It is not a `.equatorpreset` export. Use it to compare the loaded state with the expected sound settings.

The plugin ignores MIDI in the first block that it processes after `prepareToPlay` or a state change. Thus the host processes one silent block before the first note.

If the host calls `setStateInformation` with raw `.equatorpreset` bytes in `IComponent`, `IEditController`, or both, the load has no effect. The readback stays byte-identical.

### Load-time changes

The plugin changes some values when it loads a format 2.0.11 preset. The readback shows the changed values. The Slide curves are one such change.

On load, the plugin compares `Slide Absolute To Relative Mode Enabled` with each of the four Slide curves, `SLIDE0` to `SLIDE3`. In `init MPE`, the flag is `1.0`, and each curve starts at `x="-1.0"`. If the flag is `0.0` and the curve starts at `x="-1.0"`, each `x` and `y` becomes `(v + 1) / 2`. If the flag is `1.0` and the curve starts at `x="0.0"`, each `x` and `y` becomes `2v - 1`. A curve that agrees with the flag keeps its points: a curve that starts at `x="0.0"` with flag `0.0`, or a curve that starts at `x="-1.0"` with flag `1.0`. For example, the `init MPE` curve `(-1, -1)`, `(0, 0)`, `(1, 1)` reads back as `(0, 0)`, `(0.5, 0.5)`, `(1, 1)` when the flag is `0.0`. Thus a flag edit that keeps the curves gets this conversion on the next load.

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
