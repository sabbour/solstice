# Older preset editing

Issue: [#194](https://github.com/sabbour/solstice/issues/194). Specs: [Preset editing](../specs/PRESET_EDITING.md#save-or-make-a-copy) and [Preset library](../specs/PRESET_LIBRARY.md#edit-and-save). Architecture: [Preset editing contract](../ARCHITECTURE.md#preset-editing). Visual contract: [SAVE AS](../specs/EDITOR_UI.md#save-as).

## What this phase delivers

You can use **Save As** on a supported older preset and edit the `2.0.11` copy in Solstice. The original stays playable and unchanged. The target range is `1.9.0` through `2.0.10`. Support within that range depends on the preset structure, because a version alone does not describe the changes necessary to keep its sound.

## Starting point

[`preset::parse`](../../src/preset/Preset.cpp) requires `2.0.11` for a valid edit document. It also checks root attributes and required blocks. `preset::playable` accepts older documents with a version, a valid UUID, and a complete root structure. [`PresetSession`](../../src/app/PresetSession.cpp) uses this distinction to allow audition but disable edits, **Save**, and **Save As** for older files.

The editor uses one [document schema](../../preset-schema/2.0.11.document.json). Its field rules define the value ranges, dependencies, and byte spans that each edit owns. The controlled exports and host proofs cover those rules for `2.0.11`. The tolerant parser finds spans in older files. An older format also needs field rules that explain what each span means.

### What the plugin gives back

[`PresetStateAdapter::build`](../../src/host/PresetStateAdapter.cpp) reads the original bytes with JUCE and puts an `EQUATOR_PRESET` tree into the `Equator2` node. It does not select an engine by preset version. [`PresetReload`](../../src/host/PresetReload.cpp) waits for the root UUID and checks expected fields when the caller supplies them. Startup work can replace the state or return an empty tree before it settles.

The [factory host case](../../tests/host/RealHost.cpp) looks for one preset per installed Factory Library version with a matching UUID and a non-silent render. It checks playback, not the structure of a saved copy. On this installation, the factory case spans `1.9.0` to `2.0.9`. The Soundpack versions `1.10.2`, `1.11.0`, `1.12.1`, and `2.0.10` need separate playback cases.

The [structure readback](../../test-data/equator2-2.0.11/evidence/host-vst3-structure/README.md) loads `2.0.11` fixtures and returns `version="2.0.16"` in the engine tree. It turns an absent wavetable `name` into `name=""` and adjusts Slide curves to match their mode. The [legacy mode probe](../../test-data/equator2-2.0.11/evidence/host-vst3-help-facts/README.md#modulation-legacy-mode-on-load) changes the engine state version to `2.0.01` and `2.0.02`. The first reads back Modulation Legacy Mode as On, and the second reads back Off. The missing evidence is a set of matched older files, complete engine trees, and `2.0.11` exports for the same sounds.

### What changes across file versions

The following results use the lexer in [`survey_structures.py`](../../tools/schema/survey_structures.py). The inputs are the installed Factory Library presets, installed Soundpacks, and repository `test-data`. The survey compares element names, attribute sets, and child counts. It reads files in place and reports aggregate facts.

| Observed versions | Structure in the survey |
| --- | --- |
| `1.9.0`, `1.9.1`, `1.9.3`, `1.9.4`, `1.9.6`, `1.9.7`, `1.10.2`, `1.11.0`, `1.12.1` (579 files) | Routes are self-closing `CONNECTION` tags with `source`, `dest`, `weight`, and `mapping`. No route has curve nodes. These files use `KEYTRACKING`, not `KEYTRACKING1`, and have no `EFFECT_CHAIN`, `WAVETABlE`, or `MULTI_MOD`. |
| `2.0.6` (322 files) | Files have `EFFECT_CHAIN`, `WAVETABlE`, and `KEYTRACKING1`, but lack `MM_INSTANCE1`, `MM_INSTANCE2`, and `MULTI_MOD`. Twelve files have effect slots with `uuid` as their sole attribute. Routes have two to four nodes. |
| `2.0.7` and `2.0.8` (492 files) | Files have the multi-mod blocks. Some routes have more than two nodes. One `2.0.8` file has a `uuid` on `EFFECT_CHAIN`. |
| `2.0.9` (801 files) | One file has a self-closing `EFFECT_CHAIN`. Routes include empty curves and curves with up to 12 nodes. There are 37 root tags with `soundDialIndex`. |
| `2.0.10` (66 files) | All have 12 effect slots and two nodes per route. The observed element and attribute forms match forms in the `2.0.11` survey for those structures. |
| `2.0.11` (188 files) | All have 12 effect slots and six wavetable slots. Routes have two nodes, apart from one empty curve. The multi-mod blocks are present. |

In the Factory Library, 154 files in `1.9.0` lack a `description`. All 360 factory `1.9.x` files lack the final `2D` or `5D` tag. The nine surveyed `1.x` versions use one broad layout, but their root and Keytracking attributes vary. The table is an inventory of file shapes, not a map from `mapping` to curve nodes or from older effect slots to new settings.

## Choose how to edit older presets

| Option | User result | Cost and risk |
| --- | --- | --- |
| A: Upgrade a copy with **Save As** | The original keeps its version and UUID. The user edits a new `2.0.11` file in My presets. | One editor schema. Each supported input shape needs a conversion with evidence that it preserves the sound. |
| A variant: Upgrade in place | A writable original becomes a `2.0.11` file. Factory presets still need a copy. | The original format is lost. The operation needs recovery and must protect against concurrent writes to the original. |
| B: Edit the original format | The user edits and saves an older user file in its own format. A factory copy keeps the older format. | Each supported format needs field rules, edit spans, structural writers, and host round trips. A scalar-only first pass leaves some editor controls read-only. |

Choose **Option A: upgrade a copy**. This gives users the normal editor after one explicit save. It also keeps the original available for comparison and keeps its favorite and playlist references. Option B fits a requirement to keep writing the older format. This issue needs editable sounds, and a copy meets that need without adding another editor schema.

Later use changed this decision to the in-place variant. Almost every factory and Soundpack preset uses an older format, so a copy before each edit made the editor read-only for nearly every preset that a user selects. The session now opens a preset in format 2.0.6 through 2.0.10 as its `2.0.11` form, and the editor edits that form at once. The same converter makes the form, so the sound and the kept bytes do not change. **Save** writes the `2.0.11` form to the open file and keeps its UUID, so favorites and playlists stay correct. The session keeps the SHA-256 of the file that it read, and **Save** refuses to write when another app changed the file. **Save As** still writes a copy and leaves the original unchanged. A field that the older format does not store has no value until the user sets it.

Two methods can produce an upgraded copy. An export from hosted readback needs a projection from its `2.0.16` tree to file format `2.0.11`. It also needs the original bytes for data that the engine changes or omits. `readLoadedPreset` returns the UUID, scalar `PARAM` values, and selected modulation values rather than a complete tree. A UUID match cannot identify whether the engine kept all data or whether live controls changed it.

Use deterministic conversion from the source bytes instead. Use Equator2 save-back exports to define the conversion and VST3 readback to measure the result. This keeps the input independent of the current plugin state and makes retries repeatable. The converter keeps the original bytes outside the format changes. A conversion rule covers the structure and values as well as the version.

## Convert a supported shape

Start with `2.0.10`, then cover `2.0.6` through `2.0.9` as the export pairs establish their rules. Compare the `1.x` families separately. In those families, an old `mapping` value and the old source and effect records need their own comparisons. A conversion must give each such value or asset reference an observed equivalent. A family with no supported equivalent stays play-only.

For each shape, compare an older file with a `2.0.11` save-back from Equator2 2.5.1. Record the changes to field IDs and values, route destinations and curves, slot references, root metadata, and required blocks. Use controlled changes to distinguish a default from a value derived from the source. Keep redistributable user-created fixtures and aggregate results. Keep factory files, audio, and plugin state dumps local.

`preset` owns the conversion over bytes. It selects a rule by numeric version and observed structure. The rule makes named replacements and inserts the records that the export pairs require. It preserves untouched spans, opaque sections, and wavetable and sampler IDs. If a replacement spans unknown data, or an asset or destination has no supported mapping, it returns a reason without a candidate.

For a route with more than two nodes, the converter copies the full node list byte for byte. It keeps the node order, attribute values, and node count. If the target format or a host cannot keep the list, the preset stays play-only. The converter never truncates a list. Structural removal, including removal as part of another edit, stays blocked for these routes until the editor supports it.

`preset` validates the candidate against the `2.0.11` document and field rules. It checks required structures, owned values, dependencies, and order for the changed records. Parser success alone cannot show that a default or a mapping preserves the sound. The real-host cases compare the original and the candidate before an input shape enters the supported set.

## Publish a new file

`app` uses the current `PresetSession` revision and its immutable source bytes. The same conversion rules supply **Save As** availability and validate the submitted action. A stale action cannot write a copy of another preset. The converter has no dependency on a running host. `ui` uses the existing banner and **SAVE AS** form with an upgrade message and a new-file target.

The session applies the existing name, type, and metadata rules to the candidate. It assigns one fresh UUID and validates the final bytes. It publishes the copy atomically under the selected My presets subfolder without replacing a file. A target that exists, including an alias of the source, stops the write. A target inside the Factory Library also stops the write.

After publication, the session opens the saved copy, resets edit history, refreshes the library, and requests a normal VST3 reload. If conversion or publication fails, the source stays open and its audition stays as it was. If the host reload fails after publication, the saved copy stays open and the existing VST3 error path reports the problem. All conversion and state work stays off the audio thread.

## Build order

```text
A: Export and host evidence -> B: Conversion rules -> C: Save As integration
```

### Slice A: Record export and host evidence

Branch `docs/older-preset-evidence`. Start with `2.0.10`, then add rows for the earlier shapes. Record the source version, shape, output version, and each sound-relevant change.

#### Surveyed structural and field conversion table

The table summarizes aggregate differences between `2.0.6`–`2.0.10` and `2.0.11` from the local survey of Factory Library, Soundpacks, and `test-data` files.

| Source version | Observed shape and differences from `2.0.11` | Required `2.0.11` conversion |
| --- | --- | --- |
| `2.0.10` (66 files) | Root attributes, 41 top-level blocks, 12 `EFFECT_SLOT` records, and 2-node `MODMATRIX` curves match `2.0.11`. `WAVETABlE` slots omit `name`. | Set root `version` to `"2.0.11"`. Keep `WAVETABlE` slots, `PARAM` records, and `MODMATRIX` curves unchanged. |
| `2.0.9` (801 files) | `Effects Bypass` is absent. 37 files have root `soundDialIndex`. 28 files have `RISEControllerSensitivities`. One file has a self-closing `EFFECT_CHAIN`, and one has two `EFFECT_CHAIN` blocks. Curves have 0 or 2–12 nodes. 41 legacy `PARAM` IDs (such as `Glide Duration`, `Modifier 1..4` fields, `Preset Polyphony`, and `Mono Voice Processing` fields) appear in subsets of files. | Set root `version` to `"2.0.11"`. Insert `Effects Bypass` with `"0.0"` when absent. Keep 0-node and multi-node `MODMATRIX` curves byte for byte. Preserve `Modulation Legacy Mode` and `Slide Absolute To Relative Mode Enabled`. Reject files with missing or duplicate `EFFECT_CHAIN` until structural repair is defined. |
| `2.0.8` (414 files) and `2.0.7` (78 files) | `MM_INSTANCE1`, `MM_INSTANCE2`, and `MULTI_MOD` are present. `Effects Bypass` is absent. Curves have 2–4 nodes. Source `PARAM` IDs use `Source N Oscillator *` names (`Pulse Width`, `Detune`, `Symmetry`, `Wavetable Morph`, `Stereo Spread`, `Unison`, `Wavetable Position`). Effect `PARAM` IDs use pre-`2.0.9` names (`Bitcrusher Blend`, `Chorus Wet`/`Width`, `Compressor Mix`, `Delay Left`/`Right Wet`/`Feedback`, `Delay2 *`, `Distortion *`, `Distortion 2 *`, `Flanger Mix`/`Spread`, `Granular Delay *`, `Reverb *`). | Set root `version` to `"2.0.11"` and insert `Effects Bypass` (`"0.0"`). Rename `Source N Oscillator *` and pre-`2.0.9` `Effect N *` `PARAM` IDs to their `2.0.11` equivalents once Equator2 save-back exports prove each mapping. Keep multi-node curves byte for byte. |
| `2.0.6` (322 files) | Lacks `MM_INSTANCE1`, `MM_INSTANCE2`, and `MULTI_MOD`, and instead contains `RAMP_1` and `RAMP_2`. 12 files have `EFFECT_SLOT` tags with only `uuid`. Uses the same pre-`2.0.9` source and effect `PARAM` names as `2.0.7`–`2.0.8`. Curves have 2–4 nodes. | Set root `version` to `"2.0.11"` and insert `Effects Bypass` (`"0.0"`). Supply default `MM_INSTANCE1`, `MM_INSTANCE2`, and `MULTI_MOD` blocks, complete `EFFECT_SLOT` attributes, and rename pre-`2.0.9` `PARAM` IDs once Equator2 save-back exports prove each mapping. |

#### VST3 host readback and render evidence

`solstice-vst3-probe` (`x64-release`) loaded clean `init MPE`-derived `2.0.11` candidates into `ROLI Studio Player.vst3` at 48,000 Hz with 512-sample blocks and fixed middle-C MIDI. Each probe used a fresh UUID and verified readback `version="2.0.16"`.

- **Missing `Effects Bypass`**: Omitting `Effects Bypass` from `init MPE` reads back `Effects Bypass="0.0"` and renders RMS `0.069888`.
- **Multi-node and empty curves**: Adding a 3-node `LFO 1:0 -> Filter 1:0` curve and a 0-node `LFO 2:0 -> Filter 1:1` curve reads back the exact 3 nodes and empty `CURVE_STATE` in `MODMATRIX` without truncation.
- **`Modulation Legacy Mode`**: With `Filter 1 Enabled="1.0"`, `Filter 1 Cutoff="0.3"`, and `Amp Envelope:0 -> Filter 1:0` (`weight="0.5"`), `Modulation Legacy Mode="0.0"` renders RMS `0.094936` and `Modulation Legacy Mode="1.0"` renders RMS `0.063358` (difference RMS `0.100768`). Readback preserves the flag value (`0.0` vs `1.0`).
- **Slide curves and `WAVETABlE` `name`**: [VST3 structure readback](../../test-data/equator2-2.0.11/evidence/host-vst3-structure/README.md) records the load-time Slide conversion (`(v + 1) / 2` and `2v - 1`) and shows that an omitted `WAVETABlE` `name` reads back as `name=""` with identical audio.

For each supported shape, load the original and the `2.0.11` candidate in Equator2 and in Studio Player VST3. Use the same installed content for both files. In Equator2, compare the control values and save-back exports. In the VST3, use distinct probe UUIDs and wait for stable readback. In both hosts, compare owned values, ordered curves and routes, and content references. Compare fixed MIDI renders against repeat-load variation in each host.

For Slide, include both Absolute and Relative modes. Use asymmetric points in each of `SLIDE0` through `SLIDE3`. Compare the mode flag and each ordered node list. Render an MPE Slide sweep that exercises the curve in each of the four assignments.

For Modulation Legacy Mode, include an active route that changes an audible destination, such as filter cutoff. Render a gesture that drives the route while a note sounds. Include cases for both mode values. Compare the readback flag, route, and response to the gesture. The [host-proof boundary](../specs/PRESET_FORMAT.md#host-proof-boundary) also defines the patched Studio Player EXE check.

### Slice B: Add deterministic conversion

Branch `preset/upgrade-older-presets`. Implement the rules that Slice A establishes.

Focused preset tests compare the conversion with the expected structures and preserve unknown spans. They also cover a malformed input, a version outside the range, an unrecognized structure, and missing asset mappings. Repeated conversion of the same bytes gives the same candidate before the save assigns its UUID.

A conversion test compares every node byte in a route with more than two nodes. An edit test checks that direct and indirect removal leave the preset unchanged. It also checks that an unrelated edit preserves the node list.

### Slice C: Connect Save As

Branch `app/save-older-preset-copy`. Use the existing session, file publication, and editor refresh paths. Add the user-visible Changeset with this slice.

Focused app tests cover a supported source in the Factory Library, My presets, and an external folder. They compare source hashes and check the copy UUID and editable state. They also cover cancel, a stale action, a target collision at publication, a write error, and a normal `2.0.11` save. The editor tests cover the banner message and **Save As** availability.

## Not in this phase

Direct old-format writes, batch conversion, and new Soundpack sources for the preset browser stay outside this phase.
