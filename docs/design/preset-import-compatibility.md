# Native preset import and built-in wavetables

Issues: [#300](https://github.com/sabbour/solstice/issues/300), [#301](https://github.com/sabbour/solstice/issues/301), [#302](https://github.com/sabbour/solstice/issues/302), [#303](https://github.com/sabbour/solstice/issues/303), [#304](https://github.com/sabbour/solstice/issues/304), and [#305](https://github.com/sabbour/solstice/issues/305). Specs: [Native import compatibility](../specs/PRESET_FORMAT.md#native-import-compatibility) and [Play a source](../specs/SYNTH_ENGINE.md#play-a-source). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing) and [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

The desktop editor and Solstice VST3 can play an older preset with the same field values and wavetable selection. The user can try the sound and save without an edit. The original file stays intact. A real edit saves a current document that preserves the selected values after the user opens it again.

## Starting point

[PR #309](https://github.com/sabbour/solstice/pull/309) defined the import rules. [PR #318](https://github.com/sabbour/solstice/pull/318) delivered six named tables and completed #300. The remaining work separates file preservation from each new form that the parser accepts.

The [installed library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) counts the first failure per path. A second survey of the same 1,759 supported-format files counted every affected record. Six files in the exponent group also contain repeated IDs. Removing the first error in a file can expose the next one.

| Issue | First failures | Installed case | What the survey adds |
| --- | ---: | --- | --- |
| #300 | 25 | Deep 5th Pluck | Other named references also occur in stored slots. An inactive slot does not require a table. |
| #301 | 75 | 8bit Syncovox | 81 files have repeated IDs. Some Math pairs disagree, including `0.25` followed by `0.0`. |
| #302 | 55 | Abyss Pad | 23 parameter values and 36 connection weights contain exponents. |
| #303 | 10 | Crystal EP | Four effect IDs account for 28 empty strings. Some slots have power on. |
| #304 | 2 | FM Pluck | Both `2.0.11` templates have the same 13 ID-only records. |
| #305 | Hidden | The Dark Choir Standard | Another error occurs before two repeated sampler offsets in `2.0.9`. |

[`Preset.cpp`](../../src/preset/Preset.cpp) rejects exponents, every repeated ID, and every missing or empty numeric value. [`Upgrade.cpp`](../../src/preset/Upgrade.cpp) stops at those diagnostics before it can make the [older preset conversion](older-preset-editing.md). A template already has the current version, so it never reaches conversion. Fixing the upgrader alone also leaves [`RuntimePreset.cpp`](../../src/synth/RuntimePreset.cpp) with fixed-point parsing. Its scalar reader can substitute a fallback for a valid exponent.

## Read once and select by source format

`preset` owns the grammar and source spans. The lexer keeps each direct record in file order, with the ID, tag span, and optional value span. Two quotes with nothing between them give a present, zero-length span. A missing attribute has no span. A nested lookalike in an opaque block cannot supply a field or collide with one. Repeated attributes are malformed, even when both values agree.

The [stored number grammar](../specs/PRESET_FORMAT.md#stored-numbers) needs one locale-independent reader in `preset`. Match the grammar before `std::from_chars` with `std::chars_format::general`, then check the error, end pointer, and finite result. Use this reader for imported parameter values and weights in the parser, structural readers, editor projection, and native compiler. Keep the decimal policy for new tokens. An equal-value control commit must return an empty edit before the writer checks the old spelling. Otherwise a control can reject its own exponent token.

Collect the records before the version checks so that the order of an effect type and its setting cannot change the result. For `2.0.11`, the parser recognizes the [template shape](../specs/PRESET_FORMAT.md#template-records-without-a-value) in the bytes. It reserves those IDs for duplicate detection but omits the placeholders from numeric lookup. The top-level spans preserve the records. A value planner cannot replace a nonexistent span or add a second record for that ID.

For older input, `upgradeTo2011` handles the [approved pairs](../specs/PRESET_FORMAT.md#repeated-math-records) and [empty fields](../specs/PRESET_FORMAT.md#empty-values-in-209) before current validation. The original still fails the current version check. Match each repair to the exact record and source version. Ignoring every `duplicate-param` or `invalid-number` diagnostic also hides unrelated damage. `canUpgradeTo2011` must use the same conversion.

The upgrade selects the last valid Math record after it validates both values. This makes a later explicit zero effective and removes dependence on map insertion order. Remove the first tag from the copy by its exact span. Preserve neighboring text and unknown bytes. Fill an approved empty string between its original quotes. Do not remove the record, because the editor needs a real value span for the next edit.

The [existing Reverb2 conversion](../specs/PRESET_EDITING.md#save-or-make-a-copy) copies the value token to a missing Big Reverb record. It keeps the old record intact. [#283](https://github.com/sabbour/solstice/issues/283) owns the remaining [aliases](../specs/PRESET_FORMAT.md#field-identity-and-precedence) and defaults for absent records. A missing record never enters the empty string repair.

Apply all conversion edits in one revision-checked `EditPlan` with expected bytes. Combine insertions at the same offset. Retain the existing repairs for missing blocks, slot attributes, and `Effects Bypass`. Reparse the result as `2.0.11` and keep inherited route pairs in memory as before. Any remaining error returns a null upgrade document. No caller retries by replacing the version string alone.

## Keep the source separate from the editable copy

[`PresetSession`](../../src/editor/PresetSession.cpp) already compares the editable copy with its saved baseline and checks the disk file against a separate digest. Today `save()` publishes the converted bytes even when `unsaved()` is false. Retain the immutable input bytes beside the baseline for an upgraded document. After the path and conflict checks, an unchanged save keeps the existing file and its source digest. If the file disappeared, restore the original bytes. A new draft still needs a first save.

An edited save publishes the validated copy atomically and resets the baseline after success. **Save As** uses the copy and a fresh UUID. A failed write keeps the original bytes, edits, and digest. A clean older project stores the original requested bytes with their matching digest so that restore can rebuild the same copy. A dirty project retains its edited requested bytes. The plug-in keeps the last accepted sound separate from the request.

## Resolve named tables before file lookup

[`LocalAssetResolver`](../../src/synth/LocalAssetResolver.cpp) owns one immutable `DecodedWavetable` per [built-in ID](../specs/SYNTH_ENGINE.md#play-a-source). It prepares each 2,048-sample cycle off the audio thread. Square has equal half cycles. Pulse has unequal high and low intervals. The `digital_12` shape comes from measured harmonic ratios in a controlled single-source render.

An exact built-in match returns the same stable table on repeated calls, even with empty catalog roots. Other IDs use the existing exact UUID path or return null. File lookup still checks the root and decoded identity. The compiler uses its existing signal-path test, including sources that modulation can make audible. It reports `MissingAsset` with the one-based source and exact ID for each unresolved active source. It never substitutes sine or bypasses the wavetable processor.

For `digital_12`, the resolver adds sine waves at the measured harmonic ratios and normalizes the cycle to a peak of 1.

| Harmonic | 1 | 2 | 3 | 4 | 7 | 8 | 9 | 10 | 12 | 13 | 14 | 15 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Ratio | 0.670 | 0.195 | 0.035 | 0.003 | 0.003 | 0.017 | 0.184 | 0.874 | 1.000 | 0.162 | 0.017 | 0.003 |

`RuntimePreset` copies values and borrows the tables. Built-in storage lives for the process. The owner of each candidate keeps the resolver alive until its processor stops and the control thread retires it. The audio callback adopts a complete candidate at block entry. It never parses, resolves, initializes a table, allocates, or destroys a candidate.

## Report the first remaining error

The parser and upgrader retain the [source diagnostics](../specs/PRESET_FORMAT.md#file-and-error-contracts) in record order. A repair consumes its own diagnostic, not the next error. Map a failure in the converted copy back to the original record or insertion point. `compileRuntimePreset` returns no runtime preset on failure. For `InvalidDocument`, carry the first cause through the desktop, plug-in, and audit instead of losing it behind a generic compile error.

The [common audit](../../CONTRIBUTING.md#local-preset-compatibility) currently stops after compilation and asset lookup. `scanLibrary` supplies each Factory Library, template, and Soundpack path once. The audit reads the original without writing to it. It uses the editor conversion, a shared catalog, and a resolver for each candidate.

The local report records the source format, path, failed stage, diagnostic code, and affected field, route, or asset. The native result supplies the source offset. A second parser in Python can mistake an earlier repaired record for the cause. A play-only open still requires a conversion result for native playback.

The audit compares the input with the exact bytes that **Save** selects and checks the saved digest. After compilation and active asset resolution, `PresetProcessor` renders note 60 at velocity 100 on channel 1 at 48 kHz. Note-off occurs at frame 48,000. A one-second release gives 96,000 frames per channel, including the last 256 frames after 187 full blocks of 512.

A pass requires success at each stage. Both channels must contain finite samples. The peak and RMS must be finite and above zero. A missing result fails that stage. An earlier error takes priority over a missing later result. Unsupported versions have a separate count.

## Build order

Each numbered slice is one pull request. Save comes first because a newly editable preset must not lose its original bytes. The audit then measures the same save path before any parser change. The numeric reader precedes the older repairs because a single file can contain both errors.

```text
0 Save -> 1 Audit -> 2 Stored numbers -> 3 Math -> 4 Empty values -> 5 Templates -> 6 Sampler
```

This order keeps edits to `Preset.cpp`, `Upgrade.cpp`, and `PresetParserTests.cpp` separate. Host comparisons can start together. A missing comparison blocks its own repair, not the template work. Each slice starts from the latest merged code.

### 0: Unedited saves

Branch `editor/keep-import-source`, part of #286. `PresetSession` selects the bytes for both **Save** and the read-only audit. `EditorState` and `PresetWiring` carry the clean source to `PluginEditorEngine`. `SolsticeAudioProcessor` restores the requested bytes through the same conversion and reads macros from the validated copy. A preview must use its temporary edit instead of the original.

`PresetSessionTests`, `SaveAsRegistrationTests`, `PresetWiringTests`, and `PluginEditorTests` cover the five older versions and a current control file. Compare real saves on generated files after open, preview cancellation, undo, and clean project restore. Exercise a changed file, a missing file, a failed write, and a new draft. Reopen an edited file and a **Save As** copy. Check UUIDs, dirty state, source digest, unknown fields, and the requested and accepted sounds after a failed restore.

### 1: Installed audit

Branch `test/import-compatibility-audit`, part of #286. Extend [PresetAudit.cpp](../../tests/editor/PresetAudit.cpp) and [preset_audit.py](../../tools/preset_audit.py). Keep the route details even after a compile failure. Carry the first document error through `RuntimePreset` and exercise it in `LiveAudioEngineTests`. Run `solstice_tests_preset_audit` through `python tools\preset_audit.py` for a baseline. Include Deep 5th Pluck as a regression for #300.

Run `python tools\test_preset_audit.py` with generated rows for byte mismatch, compile failure, missing assets, missing renders, silence, nonfinite audio, and success. Include a short render, an unsupported version and a repaired record before a real error. Check totals for two paths with the same name. A filter with no matching paths supplies no evidence.

### 2: Stored numbers (#302)

Branch `preset/import-exponents`. Restrict the new reader to imported parameter values and connection weights. `Structural.cpp` also reads endpoint indexes, curve coordinates and proposed edits. Its general helper must keep those fields free of exponents. Keep the merged curve checks and the decimal writer.

In [PresetParserTests](../../tests/preset/PresetParserTests.cpp), replace the parser rejection of `1e2` with a malformed exponent. Keep the writer rejection. Exercise both fields in all six formats, signed exponents, signed zero, overflow, nonzero underflow, nonfinite text, whitespace, and trailing bytes. Reject exponents on nodes and in new tokens. Compare the scalar, route weight, editor value, plug-in macro, and render with decimal equivalents. An equal commit changes nothing. An unrelated edit keeps the tokens intact. Audit Abyss Pad and the files with both exponents and repeated IDs.

### 3: Math precedence (#301)

Branch `preset/math-pairs`. Add exact tag and ID spans in `Preset.h` and `Preset.cpp`. `Upgrade.cpp` removes the losing tag, never the line. Test each [listed pair](../specs/PRESET_FORMAT.md#repeated-math-records) with equal values and conflicting values in both orders. Compare the effective host value with each single-record control under fixed MIDI. The [readback map](../../src/host/PresetStateAdapter.cpp) overwrites repeated keys, so its last entry alone cannot establish host precedence. Compare Equator2 save-back and an audible route that distinguishes the controls.

Generate multiple pairs, an exponent and a later zero in one file. Reject a malformed loser or winner, extra attributes, near-match IDs, a third occurrence, and unlisted versions. Include a nested lookalike and unknown text on the same line. Compare both 8bit Syncovox paths in the audit.

### 4: Empty effect values (#303)

Branch `preset/empty-effect-values`. The [four rows](../specs/PRESET_FORMAT.md#empty-values-in-209) from #309 and an all-zero conversion disagree for Chorus Speed, Chorus Stereo Width, and Grain Delay Feedback. Both select zero for `Effect 6 Enabled`. Compare an empty token, an omitted record, explicit zero, and the listed token in separate host loads. Record save-back, readback, and fixed-MIDI differences with the effect active. For the empty slot, check the disabled state. If the controls disagree with #309, update the affected row with the evidence before enabling that repair. A native render alone cannot select the default.

`Upgrade.cpp` fills the zero-length value span. Exercise each row in both record orders, including a disabled Chorus and an exponent in the type. Reject a missing or repeated type, wrong type, slot or version, missing attribute, space, empty weight, and unrelated invalid field. An explicit zero stays zero. Compare the converted sound with the explicit control after reopen. Audit Crystal EP in the Factory Library and Soundpacks.

### 5: Template coefficients (#304)

Branch `preset/template-coefficients`. `Preset.cpp` recognizes the [complete set](../specs/PRESET_FORMAT.md#template-records-without-a-value) before numeric lookup. Reserve each ID for duplicate checks and `planParamAdd` in `Structural.cpp`. Both add and replace must refuse a placeholder. Compare a generated set in reverse order with a file without those records. Require equal runtime values, Expression curves, and renders.

Test a renamed copy, project restore, and an unrelated edit. Reject a partial set, one repeated or valued collision, extra attributes, `value=""`, the wrong version, and an unrelated ID-only record. Audit the MPE and Standard FM Pluck templates by exact path. FM Plucksynth is a different preset.

### 6: Sampler offsets (#305)

Branch `preset/sampler-offset-pairs`. The [reported pairs](../specs/PRESET_FORMAT.md#repeated-sampler-offsets) need their own comparison. Generate the `2.0.9` Standard shape and a single-record control with identical sample references. Compare Equator2 save-back, readback, and sample starts for sources 3 and 4 separately. Use distinct start offsets to make the control sensitive to an ignored value. Keep the MPE file as a control.

Until those results agree, the upgrader rejects the collision. Record the proven shape and retained tag in the format spec before adding a narrow rule to `Upgrade.cpp`. Test both equal pairs together and each pair alone against that shape. Reject conflicting values, a third tag, extra attributes, other sources or versions, and malformed values. Keep the `SAMPLER` block, routes and instrument IDs byte-exact. Audit The Dark Choir Standard by exact path to include the file despite earlier errors.

## Evidence and issue closure

Each repair needs a generated regression in `PresetParserTests`. Check the first remaining diagnostic and its original byte offset. Compare two conversions, `canUpgradeTo2011`, an unedited save, and an edited copy after reopen. Keep unknown attributes, nested blocks, adjacent whitespace, line endings and inherited routes intact. A failed conversion returns no copy. The previous sound stays active.

Use `Part of` for the design, shared work, and each incomplete issue. For #301 through #305, compare the affected paths before and after the repair with the common audit. Include overlaps even after the first failure changes. Close each issue after its tests, required host comparisons and affected installed paths pass. Report the next failed stage and owner for each blocked path. Keep [#286](https://github.com/sabbour/solstice/issues/286) open for the full library comparison. Keep installed files, per-path reports and audio local.

The earlier combined experiment exposed these next failures. They identify cases to repeat on the merged code, not passes for a parser change.

| Issue | Installed case | Next result to check |
| --- | --- | --- |
| #301 | 8bit Syncovox, both files | Slot 2 requires [Phaser](https://github.com/sabbour/solstice/issues/287). |
| #302 | Abyss Pad | Source 1 requests `digital_1`. Neither `digital_11` nor `digital_12` supplies that ID. |
| #303 | Crystal EP | Four paths rendered with the zero conversion. The host comparison still decides the tokens. |
| #304 | FM Pluck | Route 2 uses `Slide 1:0` to `Envelope 2:2` in MPE and `Strike 1:0` to `Envelope 3:1` in Standard. |
| #305 | The Dark Choir Standard | The host comparison must establish a supported pair before the audit can test the converted sound. |
