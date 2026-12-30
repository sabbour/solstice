# Phase 710 design: Single-effect preset codec

Issue: [#710](https://github.com/sabbour/solstice/issues/710). Spec: [Editor interface](../specs/EDITOR_UI.md#effects) and [preset format](../specs/PRESET_FORMAT.md#single-effect-preset). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing).

## What this phase delivers

The editor has separate Load and Save controls for a selected effect. The phase adds a pure C++ reader and exact no-op emitter for one `.equatoreffect` file. The shared editor connects those controls to files. The reference same-type Load power remains open.

## Starting point

The full-preset parser in `src/preset/Preset.cpp` uses a tolerant lexer for the nonstandard `.equatorpreset` grammar. It keeps byte spans and uses revision-checked edits. The standalone effect uses standard UTF-8 XML and a different root, so it has its own reader and source bytes. It shares the format diagnostics and finite stored-number grammar, not the full-preset parser or its edit plan.

[The static reference evidence](https://github.com/sabbour/solstice/issues/710#issuecomment-8175180526) says that Equator2 2.5.2 writes `.equatoreffect` in `Equator2/Effects/<type>`. It records `EQUATOR_EFFECT_PRESET`, version `2.0.11`, `uuid`, `category`, and `categoryId`. Bitcrusher is `1` and Chorus is `4`. Direct `PARAM` records carry `id`, `value`, `pKind`, and `pSubIndex`. The reference reader requires the root. The apply path sets the destination type from `categoryId` before it applies each setting through `pKind` and `pSubIndex`.

## Parsing and no-op emission

The codec reads one root and its direct `PARAM` children. It rejects malformed XML, a wrong root, missing known fields, unsupported versions, invalid category IDs, duplicate parameter IDs, and invalid setting numbers. It keeps unknown root and parameter attributes, balanced unknown elements, comments, instructions, whitespace, and the complete input bytes. A `PARAM` inside an unknown element is not a setting of the effect. The input uses UTF-8. The parser decodes XML entities for typed values and emits the original bytes without serialization.

The reference does not identify the standalone UUID grammar or the domains of `pKind` and `pSubIndex`. The codec keeps those values as nonempty text. It accepts unsigned category IDs and does not map every ID to a type name. The synthetic fixture uses identifiers chosen for tests, not identifiers from an Equator2 export.

The standalone file contains no slot power field. The reference apply path makes no direct slot power write, and the final power after a same-type load or a type change remains open. The Compressor capture establishes that a Chorus Load menu hides that file. The codec does not select a destination slot, assign power, expose a menu, or alter a full preset.

## Build order

The first slice adds `EffectPreset.h` and `EffectPreset.cpp` to `src/preset`, plus focused tests in `tests/preset`. The tests check a synthetic Bitcrusher document, typed values, exact no-op output, an XML and UTF-8 spelling variant, unknown data, and malformed input.

The [user-created Compressor capture](https://github.com/sabbour/solstice/issues/710#issuecomment-8204680076) reports `EQUATOR_EFFECT_PRESET`, version `2.0.11`, category `Compressor`, and seven parameter entries. It has no top-level `enabled` attribute. The saved file does not appear in the Chorus slot's Load menu. This proves visibility for that pair, not a cross-type load. The same-type load power remains unproven.

The export slice writes one populated slot through `emitEffectPreset(document, slot, uuid)`. The chain writer in `Structural.cpp` already extracts typed slot data and validates setting identities, ranges, and steps. The single-effect writer shares that extraction and uses the existing `EffectPreset` codec for its final output check. It emits only the selected type and settings, with native defaults for absent settings. It takes a supplied 32-character lowercase hexadecimal UUID, as the chain writer does. The standalone UUID grammar remains open. It writes no power, slot UUID, routing, or other full-preset fields. It rejects an empty slot and an unsupported or invalid selected setting.

The editor slice reuses the #863 chain slot planner for `planEffectPresetLoad`. The planner accepts only the same populated type, validates known settings, and preserves absent target settings and target power bytes. The shared controller connects the existing inspector icons in both editors. It locks the document generation, engine revision, and selected slot while the chooser is open. Save refuses an existing path and publishes a new file atomically. Invalid input and a different type leave the preset unchanged.

The remaining reference capture needs an isolated same-type load. Save a Bitcrusher with nondefault Drive and Dry / Wet. Record the suffix, setting identifiers, and values. Load it into another Bitcrusher with opposite power and record settings, power, and an untouched neighbor. The Compressor capture proves only that a Chorus Load menu hides that file. Cross-type load behavior remains unproven. Keep the exports local.

The remaining native capture must record same-type target power before and after Load. The editor tests use synthetic files and cover same-type Load, Save, cancellation, invalid input, existing destinations, and stale chooser results in both profiles. Cross-type application stays outside this slice.
