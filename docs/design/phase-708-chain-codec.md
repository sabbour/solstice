# Phase 708 design: Standalone effect chain codec

Issue: [#708](https://github.com/sabbour/solstice/issues/708). Spec: [Editor effects](../specs/EDITOR_UI.md#effects) and [standalone chain format](../specs/PRESET_FORMAT.md#standalone-effect-chain-format). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing).

## What this phase delivers

Solstice can read and validate an `.equatoreffectchain` file without rewriting it. The codec keeps the original bytes and exposes the routing token, twelve ordered slots, and unnumbered parameters. The preset core can apply the twelve owned slots in one revision-checked edit. The desktop and plug-in editors use the same chain header actions and chooser. The remaining reference proof belongs to later slices.

## Starting point

`src/preset/Preset.cpp` parses full `.equatorpreset` files with a tolerant lexer. That format is not standard XML, and its `EFFECT_CHAIN` block stores slot metadata separately from top-level effect parameters. A standalone chain uses a different root and nests the parameters in each slot. The codec therefore has its own parser and reuses only the existing finite stored-number check. It does not call JUCE, VST3, the filesystem, or the full-preset parser.

The [reference evidence](https://github.com/sabbour/solstice/issues/708#issuecomment-8175102250) records 13 installed `.equatoreffectchain` files. All 13 are UTF-8 XML with a declaration, CRLF, and no BOM. They use `EQUATOR_EFFECT_CHAIN_PRESET` with `version`, `uuid`, and `routingKind`. The observed factory version is `2.0.7`; routing values `0` and `1` occur. Twelve direct `EFFECT_SLOT0` through `EFFECT_SLOT11` children carry `category`, `categoryId`, and `enabled`. Some populated slots have `uuid`. Each parameter has `id`, `pKind`, `pSubIndex`, and `value`. The ID has no slot number. An empty slot has `category="Empty"`, `categoryId="0"`, `enabled="0"`, and no children.

The [new 2.5.1 exports](https://github.com/sabbour/solstice/issues/708#issuecomment-8204167071) use version `2.0.11`, twelve explicit slots, and only `routingKind`, `uuid`, and `version` at the root. Mixed uses `0`, Mixed with feedback `2`, and Parallel with feedback `3`. The Mixed export contains an enabled Compressor in slot 1 with seven parameters, an empty slot 2, and a disabled EQ in slot 12 with fifteen parameters. The disabled EQ retains its settings. The [Mixed reload](https://github.com/sabbour/solstice/issues/708#issuecomment-8204680047) clears a populated target slot 2 and keeps Effects Bypass and FX 1 gain unchanged.

## Preserve source bytes

`parseEffectChainFile` copies the input and returns typed values with spans into those bytes. `emitEffectChainFile` returns the exact input for a valid result and no value for an invalid result. The parser validates structural boundaries without building a replacement tree. Unknown attributes and elements in supported locations stay as bytes. The codec preserves whitespace, attribute order, spelling, and final line endings. It does not decode entities into rewritten output.

The codec decodes XML entities for field comparisons and keeps the original spelling in each span. It checks XML declaration grammar, reserved processing-instruction names, Unicode element names, and the closing CDATA marker in text. Unknown elements such as `EFFECT_SLOT_COLOR` stay opaque. Only a name with a numeric suffix identifies a known slot.

The codec rejects malformed XML, invalid UTF-8, missing required attributes, duplicate attributes, duplicate parameter identities, and missing, duplicate, or out-of-order slots. It checks that `categoryId` zero identifies an empty slot and that a populated slot does not claim the `Empty` category. It checks power as `0` or `1` and parameter values as finite stored numbers. The codec does not restrict the routing choice or version to known values. The owned-slot planner accepts only version `2.0.11` and a routing choice equal to the target.

## Isolate load ownership

Equator2 2.5.1 Load applies present slots by number and accepts category `0` without parameter children. An explicit empty slot replaces a populated destination slot. The effect type, its power state, and its settings are separate. The public single-effect files establish the setting names and `pKind`/`pSubIndex` pairs, including EQ subindexes and legacy spelling. The current 2.0.10 files establish current names where present. The planner accepts only a known setting and its matching identity; it rejects unknown fields instead of guessing.

`planEffectChainLoad` reuses the full-preset type planner and parameter edits. It adds the type defaults once for all changed slots and applies explicit values in the same plan. It preserves target-only data, including routing, bypass, feedback amount, lane gains, slot UUIDs, and route bytes. It rejects a different routing choice and a type or empty change that would invalidate a live route to that slot. A route inactive for both types stays byte for byte. An absent parameter preserves the target value for the same type and uses the native default for a new type. This avoids inferring missing parameter behavior from a full export.

Standalone values use the finite stored-number grammar. The planner expands exponent values to equivalent decimal tokens for full-preset edits. It preserves the target spelling when the values are equal.

`emitEffectChain` writes the current standalone version and twelve slots from the full preset. It uses the known parameter identities and native defaults for absent settings. The editor generates a fresh root UUID. It uses the existing chooser and the atomic new-file publication path. Save refuses an existing destination. Load and Save each keep the document generation at chooser open and refuse a stale result.

The remaining reference test needs a target modulation route to slot 2 and distinct feedback amounts in the source and target. It must record route and feedback changes after the Mixed reload. A separate capture must compare loading a chain with a routing choice different from the target. No evidence establishes those behaviors yet. The installed files and current export contain no chain-level bypass, feedback amount, lane gains, or modulation routes.

## Build order

The codec and its focused tests form the first slice. The owned-slot planner and its synthetic tests form the second slice. The editor file actions form the third slice. The tests cover explicit empty replacement, disabled parameters, unsupported identities, routing mismatch, route invalidation, export, cancellation, and stale chooser results. They assert preservation of bypass, gain, feedback, routes, and opaque bytes. The editor actions stay separate from single-effect and curve file actions.

## Not in this phase

This slice does not implement routing changes, feedback or bypass behavior, lane gains, or modulation-route edits. It does not copy or publish factory assets or use reference binaries.
