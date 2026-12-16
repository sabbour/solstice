# Native preset import and built-in wavetables

Issues: [#300](https://github.com/sabbour/solstice/issues/300), [#301](https://github.com/sabbour/solstice/issues/301), [#302](https://github.com/sabbour/solstice/issues/302), [#303](https://github.com/sabbour/solstice/issues/303), and [#304](https://github.com/sabbour/solstice/issues/304). Specs: [Native import compatibility](../specs/PRESET_FORMAT.md#native-import-compatibility) and [Play a source](../specs/SYNTH_ENGINE.md#play-a-source). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing) and [Audio engines](../ARCHITECTURE.md#audio-engines).

## What this phase delivers

The desktop editor and Solstice VST3 can play an older preset with the same field values and wavetable selection. The user can try the sound and save without an edit. The original file stays intact. A real edit saves a current document that preserves the selected values after the user opens it again.

## Starting point

The [installed library audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/test-data/equator2-2.0.11/evidence/preset-audit.md) counts the first failure per path. A second survey of the same 1,759 supported-format files counted every affected record. Six files in the exponent group also contain repeated IDs. Removing the first error in a file can expose the next one.

| Issue | First failures | Installed case | What the survey adds |
| --- | ---: | --- | --- |
| #300 | 25 | Deep 5th Pluck | Other named references also occur in stored slots. An inactive slot does not require a table. |
| #301 | 75 | 8bit Syncovox | 81 files have repeated IDs. Some Math pairs disagree, including `0.25` followed by `0.0`. |
| #302 | 55 | Abyss Pad | 23 parameter values and 36 connection weights contain exponents. |
| #303 | 10 | Crystal EP | Four effect IDs account for 28 empty strings. Some slots have power on. |
| #304 | 2 | FM Pluck | Both `2.0.11` templates have the same 13 ID-only records. |

[`Preset.cpp`](../../src/preset/Preset.cpp) rejects exponents, every repeated ID, and every missing or empty numeric value. [`Upgrade.cpp`](../../src/preset/Upgrade.cpp) stops at those diagnostics before it can make the [older preset conversion](older-preset-editing.md). A template already has the current version, so it never reaches conversion. Fixing the upgrader alone also leaves [`RuntimePreset.cpp`](../../src/synth/RuntimePreset.cpp) with fixed-point parsing. Its scalar reader can substitute a fallback for a valid exponent.

## Read once and select by source format

`preset` owns the grammar and source spans. The lexer keeps each direct record in file order, with the ID, tag span, and optional value span. Two quotes with nothing between them give a present, zero-length span. A missing attribute has no span. A nested lookalike in an opaque block cannot supply a field or collide with one. Repeated attributes are malformed, even when both values agree.

The [stored number grammar](../specs/PRESET_FORMAT.md#stored-numbers) needs one locale-independent reader in `preset`. Match the grammar before `std::from_chars` with `std::chars_format::general`, then check the error, end pointer, and finite result. Use this reader for imported parameter values and weights in the parser, structural readers, editor projection, and native compiler. Keep the decimal policy for new tokens. An equal-value control commit must return an empty edit before the writer checks the old spelling. Otherwise a control can reject its own exponent token.

Collect the records before the version checks so that the order of an effect type and its setting cannot change the result. For `2.0.11`, the parser recognizes the [template shape](../specs/PRESET_FORMAT.md#template-records-without-a-value) in the bytes. It reserves those IDs for duplicate detection but omits the placeholders from numeric lookup. The top-level spans preserve the records. A value planner cannot replace a nonexistent span or add a second record for that ID.

For older input, `upgradeTo2011` handles the [approved pairs](../specs/PRESET_FORMAT.md#repeated-math-records) and [empty fields](../specs/PRESET_FORMAT.md#empty-values-in-209) before current validation. The original still fails the current version check. Match each repair to the exact record and source version. Ignoring every `duplicate-param` or `invalid-number` diagnostic also hides unrelated damage. `canUpgradeTo2011` must use the same conversion.

The upgrade selects the last valid Math record after it validates both values. This makes a later explicit zero effective and removes dependence on map insertion order. Remove the first tag from the copy by its exact span. Preserve neighboring text and unknown bytes. Fill an approved empty string between its original quotes. Do not remove the record, because the editor needs a real value span for the next edit.

The [alias table](../specs/PRESET_FORMAT.md#field-identity-and-precedence) uses the original version and complete ID. Resolve each current field once for the editor, route destination lookup, and compiler. If the alias alone supplies a field, replace its ID span in the copy. Keep the value token. If both IDs exist, keep the current record and leave the shadowed alias intact. A type change must not revive that alias.

An old default can differ from the current one. In that case, put the proven value in the copy before the version changes. Otherwise the saved file can sound different on reopen.

Apply all conversion edits in one revision-checked `EditPlan` with expected bytes. Combine insertions at the same offset. Retain the existing repairs for missing blocks, slot attributes, and `Effects Bypass`. Reparse the result as `2.0.11` and keep inherited route pairs in memory as before. Any remaining error returns a null upgrade document. No caller retries by replacing the version string alone.

## Keep the source separate from the editable copy

[`PresetSession`](../../src/editor/PresetSession.cpp) already compares the editable copy with its saved baseline and checks the disk file against a separate digest. Today `save()` publishes the converted bytes even when `unsaved()` is false. Retain the immutable input bytes beside the baseline for an upgraded document. After the path and conflict checks, an unchanged save keeps the existing file and its source digest. If the file disappeared, restore the original bytes. A new draft still needs a first save.

An edited save publishes the validated copy atomically and resets the baseline after success. **Save As** uses the copy and a fresh UUID. A failed write keeps the original bytes, edits, and digest. A clean older project stores the original requested bytes with their matching digest so that restore can rebuild the same copy. A dirty project retains its edited requested bytes. The plug-in keeps the last accepted sound separate from the request.

## Resolve named tables before file lookup

[`LocalAssetResolver`](../../src/synth/LocalAssetResolver.cpp) already owns a static sine table. Extend that lookup with one immutable `DecodedWavetable` per [built-in ID](../specs/SYNTH_ENGINE.md#play-a-source). Prepare each 2,048-sample cycle off the audio thread. Use original periodic functions for the basic shapes. Square has equal half cycles. Pulse has unequal high and low intervals. For `digital_12`, derive a distinct periodic shape from measured harmonic ratios in a controlled single-source render. Record the ratios and the construction rule, not the reference samples.

An exact built-in match returns the same stable table on repeated calls, even with empty catalog roots. Other IDs use the existing exact UUID path or return null. File lookup still checks the root and decoded identity. The compiler uses its existing signal-path test, including sources that modulation can make audible. It reports `MissingAsset` with the one-based source and exact ID for each unresolved active source. It never substitutes sine or bypasses the wavetable processor.

For `digital_12`, the resolver adds sine waves at the measured harmonic ratios and normalizes the cycle to a peak of 1.

| Harmonic | 1 | 2 | 3 | 4 | 7 | 8 | 9 | 10 | 12 | 13 | 14 | 15 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Ratio | 0.670 | 0.195 | 0.035 | 0.003 | 0.003 | 0.017 | 0.184 | 0.874 | 1.000 | 0.162 | 0.017 | 0.003 |

`RuntimePreset` copies values and borrows the tables. Built-in storage lives for the process. The owner of each candidate keeps the resolver alive until its processor stops and the control thread retires it. The audio callback adopts a complete candidate at block entry. It never parses, resolves, initializes a table, allocates, or destroys a candidate.

## Report the first remaining error

The parser and upgrader retain the [source diagnostics](../specs/PRESET_FORMAT.md#file-and-error-contracts) in record order. A repair consumes its own diagnostic, not the next error. Map a failure in the converted copy back to the original record or insertion point. `compileRuntimePreset` returns no runtime preset on failure. For `InvalidDocument`, carry the first cause through the desktop, plug-in, and audit instead of losing it behind a generic compile error.

Use the common [audit from PR #284](https://github.com/sabbour/solstice/pull/284). Its initial report stops after compilation and asset lookup. Extend that path with a native render rather than a second library scanner. `scanLibrary` supplies each Factory Library, template, and Soundpack path once. The audit reads the original without writing to it. It uses the editor conversion, a shared catalog, and a resolver for each candidate.

The local report records the source format, path, failed stage, diagnostic code, and affected field, route, or asset. Compare the input digest with the bytes that the session selects for an unedited save. For a compiled candidate, render fixed MIDI at 48 kHz in blocks of 512 frames. Start with note 60 at velocity 100 for one second and a one-second release. Record peak and RMS.

A pass requires identical unedited bytes, successful compilation, resolved active assets, and finite audio with positive RMS. Silence, a missing render, or a later failure cannot count as a pass. Keep unsupported versions separate.

## Build order

The numeric reader precedes upgrade because a single file can contain both errors. The template and wavetable work can start independently. All paths meet in the installed audit.

```text
A  Numeric input (#302) -> B  Upgrade and save (#301, #303) --+
C  Template placeholders (#304) ------------------------------+-> E  Installed audit
D  Built-in wavetables (#300) --------------------------------+
```

### A: Numeric input

Branch `preset/import-exponents`. In [PresetParserTests](../../tests/preset/PresetParserTests.cpp), replace the parser rejection of `1e2` with a malformed exponent. Keep the writer rejection. Compare signed exponents and ordinary decimals in scalar and route renders. Test overflow, underflow, nonfinite text, trailing bytes, unchanged commits, and an unrelated edit. Keep the canonical baseline byte-exact.

### B: Upgrade and save

Branch `preset/legacy-field-upgrade`. Exercise all five older versions, each allowed pair in both value orders, and each empty field. Test alias priority in both orders. Compare two conversions, the original bytes, and a reopened copy. Reject a third ID, a malformed losing value, an unexpected slot type, and a disallowed current-format duplicate.

The `2.0.7` and `2.0.8` tests currently expect `Oscillator Pulse Width` in the converted copy. For a proven alias, expect that ID in the source and `Wavetable Pulse Width` in the copy. Check the unchanged token and neighboring bytes. Keep unrelated ID spellings intact.

Use controlled Equator2 save-back and readback to compare conflicting Math values, empty settings, and explicit defaults. The survey establishes the file shapes. The host comparison establishes whether the proposed native choices preserve the sound. If they differ, correct the rule before accepting that shape. Compare an active effect with its explicit default under the same MIDI.

Update [PresetSessionTests](../../tests/app/PresetSessionTests.cpp) and [SaveAsRegistrationTests](../../tests/app/SaveAsRegistrationTests.cpp). Their unedited saves currently expect conversion. Cover undo, clean restore, a changed disk file, a missing file, edited save, and copy identity.

### C: Template placeholders

Branch `preset/template-coefficients`. Generate the complete placeholder set and compare its runtime values and render with an otherwise identical file without those records. Exercise a copy outside the template folder, an unrelated edit, and missing, extra, repeated, and empty attributes.

### D: Built-in wavetables

Branch `synth/named-wavetables`. Extend [LocalAssetResolverTests](../../tests/synth/LocalAssetResolverTests.cpp) with empty roots, stable identity, unknown names, and unchanged UUID lookup. In [SourceProcessorTests](../../tests/synth/SourceProcessorTests.cpp), change one active slot ID at a time. Require repeatable, finite, audible renders and pairwise differences in normalized waveform shape. Compare harmonic levels with the reference under the same note and phase settings. Repeat with an unknown inactive slot and with a required missing asset.

### E: Installed audit

Branch `test/import-compatibility-audit`. Run the [common audit](https://github.com/sabbour/solstice/blob/88ee428047d91969b9c9c6404403902cae143dfe/CONTRIBUTING.md#local-preset-compatibility) on all paths, including both FM Pluck templates. Compare the five example groups by path and report the next cause for each remaining failure. Test the report with a compile success followed by silence, nonfinite output, a byte mismatch, and a successful render. Keep installed files, full reports, and audio local.

## Related work

[#283](https://github.com/sabbour/solstice/issues/283) owns the remaining format mappings. [#305](https://github.com/sabbour/solstice/issues/305) covers repeated sampler offsets in The Dark Choir. These records stay outside the Math rule. The [compatibility epic](https://github.com/sabbour/solstice/issues/286) tracks later engine failures separately.
