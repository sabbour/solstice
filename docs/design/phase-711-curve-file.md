# Phase 711 design: expression curve files

Issue: [#711](https://github.com/sabbour/solstice/issues/711). Spec: [Expression curve files](../specs/PRESET_FORMAT.md#expression-curve-files) and [editor controls](../specs/EDITOR_UI.md#first-row). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing).

## What this phase delivers

The preset module can parse a separate expression curve file and return the same bytes on a valid no-op. It can report malformed input without emitting it. The editor keeps both curve file buttons disabled. A later slice can use this codec to save the selected curve and load it into a selected graph slot.

## Starting point

The [static evidence](https://github.com/sabbour/solstice/issues/711#issuecomment-8174677523) identifies the Windows Equator2 2.5.2 VST3 Save path at RVA `0x536100` and writer at `0x6978F0`. The Load callback starts at `0x1C7020` and the reader at `0x6974B0`. The writer copies the ordered `NODE` children from the selected `CURVE_STATE` to an `EQUATOR_CURVE_PRESET` root. The file contains no `CURVE_STATE` wrapper. The nodes carry `x` and `y`, and `coef` when the source node has a bend coefficient. The writer adds `uuid`, `version`, and `category`, and it sets the gesture category to `5D`.

The graph Load path passes the selected graph slot to the file controller. The reader checks the root and copies the nodes into that slot's `CURVE_STATE`. The file does not select a destination slot. The [preset format](../specs/PRESET_FORMAT.md#modulation-and-curves) already defines decimal node tokens, optional coefficients, and byte spans for preset curves. `src/preset/Preset.cpp` uses a tolerant lexer for the preset's nonstandard tags. The curve file instead has XML syntax, so its codec uses a separate strict reader without a DOM or serializer.

## Keep the bytes and separate the decisions

`CurveFile.h` exposes a value-owned document, ordered points with source spans, and diagnostics. The parser validates the root, UTF-8, paired tags, known node attributes, and decimal token syntax. It preserves unknown attributes and balanced unknown elements as bytes, including `NODE` inside an unknown subtree. XML numeric entities decode for known values, and their spans retain the original text. It accepts an empty root and does not invent metadata values or a destination. It rejects unsupported declarations, including DTDs, because no external entity resolution belongs in this codec.

The [#712 transfer curve evidence](https://github.com/sabbour/solstice/issues/712) gives the same `.equatorcurve` format and ordered `NODE` attributes, with no route identity. The codec has no expression or transfer dependency and can serve both callers. The caller owns the selected graph slot or route identity. The codec accepts negative coordinates because existing expression modes use them. The UI and preset edit actions for both features stay separate and disabled until their reference round-trip behavior is proven.

`emitCurveFile` returns a copy of a valid input and no value for invalid input. The codec does not normalize whitespace, quote style, attribute order, or node order. It leaves node count, point order constraints, and family-specific ranges to the caller that knows the selected graph. The [native curve rules](../specs/SYNTH_ENGINE.md#point-ranges-and-order) define those runtime constraints separately from the file format.

The editor must use one action for both products. That action captures the selected graph slot at its start. A later slice validates the file before it applies one edit to that slot. It must preserve all other preset bytes and leave cancellation and invalid files as no-ops. This slice does not add that action, a file chooser, or a file writer that invents reference metadata.

## Build order and tests

This slice adds `CurveFile.cpp` and `CurveFileTests.cpp` to the existing preset targets. The tests use synthetic XML to cover exact bytes, ordered nodes, optional bends, unknown content, empty roots, malformed structure, invalid UTF-8, and source offsets. They cover no-op emission and rejection without emission. The native target is `solstice_tests_preset`.

The remaining reference check needs a disposable Equator2 profile and a new init patch. It gives one curve an interior point and a nonzero bend, and a second slot on the same graph a different shape. Save the first slot to an empty folder without an extension in the name. Record the resulting extension, root attributes, node attributes, and the last node. Load the file into the second slot, and record destination selection, points, and bends. Compare the first slot and a neighboring graph before and after Load. Use the synthetic values, not a factory asset.

The reference save and reload still need proof for the exact writer output and destination behavior. The static evidence identifies the paths, but it does not supply a saved file or prove chooser cancellation, metadata values beyond `5D`, or unchanged neighboring slots after Load. The UI save and load actions wait for that evidence.
