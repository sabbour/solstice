# Phase 708 design: Standalone effect chain codec

Issue: [#708](https://github.com/sabbour/solstice/issues/708). Spec: [Editor effects](../specs/EDITOR_UI.md#effects) and [standalone chain format](../specs/PRESET_FORMAT.md#standalone-effect-chain-format). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing).

## What this phase delivers

Solstice can read and validate an `.equatoreffectchain` file without rewriting it. The codec keeps the original bytes and exposes the routing token, twelve ordered slots, and unnumbered parameters. The editor chain Load and Save actions stay disabled. A later slice can connect them after the reference proves which bytes a load owns.

## Starting point

`src/preset/Preset.cpp` parses full `.equatorpreset` files with a tolerant lexer. That format is not standard XML, and its `EFFECT_CHAIN` block stores slot metadata separately from top-level effect parameters. A standalone chain uses a different root and nests the parameters in each slot. The codec therefore has its own parser and reuses only the existing finite stored-number check. It does not call JUCE, VST3, the filesystem, or the full-preset parser.

The [reference evidence](https://github.com/sabbour/solstice/issues/708#issuecomment-8175102250) records 13 installed `.equatoreffectchain` files. All 13 are UTF-8 XML with a declaration, CRLF, and no BOM. They use `EQUATOR_EFFECT_CHAIN_PRESET` with `version`, `uuid`, and `routingKind`. The observed factory version is `2.0.7`; routing values `0` and `1` occur. Twelve direct `EFFECT_SLOT0` through `EFFECT_SLOT11` children carry `category`, `categoryId`, and `enabled`. Some populated slots have `uuid`. Each parameter has `id`, `pKind`, `pSubIndex`, and `value`. The ID has no slot number. An empty slot has `category="Empty"`, `categoryId="0"`, `enabled="0"`, and no children.

## Preserve source bytes

`parseEffectChainFile` copies the input and returns typed values with spans into those bytes. `emitEffectChainFile` returns the exact input for a valid result and no value for an invalid result. The parser validates structural boundaries without building a replacement tree. Unknown attributes and elements in supported locations stay as bytes. The codec preserves whitespace, attribute order, spelling, and final line endings. It does not decode entities into rewritten output.

The codec decodes XML entities for field comparisons and keeps the original spelling in each span. It checks XML declaration grammar, reserved processing-instruction names, Unicode element names, and the closing CDATA marker in text. Unknown elements such as `EFFECT_SLOT_COLOR` stay opaque. Only a name with a numeric suffix identifies a known slot.

The codec rejects malformed XML, invalid UTF-8, missing required attributes, duplicate attributes, duplicate parameter identities, and missing, duplicate, or out-of-order slots. It checks that `categoryId` zero identifies an empty slot and that a populated slot does not claim the `Empty` category. It checks power as `0` or `1` and parameter values as finite stored numbers. It does not restrict the routing choice or version to known factory values. The version of a new Equator2 2.5.1 export and the feedback routing values remain unproven.

## Isolate load ownership

Equator2 2.5.1 Load applies present slots by number and accepts category `0` without parameter children. An explicit empty slot replaces a populated destination slot. The effect type, its power state, and its settings are separate. The codec records these facts but does not map them to a full preset or enable editor controls.

The next reference test uses a disposable chain with distinct effects in slots 1 and 12, an empty slot 2, and a powered-off effect. It chooses feedback routing and gives the source and target distinct bypass, feedback amount, and lane gain values. It gives target slot 2 an effect and a modulation route. The observer exports the target before and after Load and records the chain Save and Load steps and the new file version. The comparison must show what Load preserves or resets outside slot data. The installed files contain no chain-level bypass, feedback amount, lane gains, or modulation routes, so the codec assigns no behavior to them.

## Build order

The codec and its focused tests form the first slice. They use only synthetic chains. The next slice can map proven fields to lossless full-preset edits for both editors, then add isolated round trips, cancellation, and invalid-file checks. UI actions stay disabled until that ownership proof exists.

## Not in this phase

This phase does not implement editor actions, file choosers, chain save to disk, feedback or bypass behavior, lane gains, modulation routes, or full-preset load. It does not copy or publish factory assets or use reference binaries.
