# Phase 711 design: expression curve files

Issue: [#711](https://github.com/sabbour/solstice/issues/711). Spec: [Expression curve files](../specs/PRESET_FORMAT.md#expression-curve-files) and [editor controls](../specs/EDITOR_UI.md#first-row). Architecture: [Preset editing](../ARCHITECTURE.md#preset-editing).

## What this phase delivers

The preset module can parse a separate expression curve file and return the same bytes on a valid no-op. It can report malformed input without emitting it. The typed Expression core can save a selected slot and apply a supported shape to a selected target without touching other preset bytes. The shared editor connects these operations to the existing curve file buttons in the desktop and plug-in.

## Starting point

The [static evidence](https://github.com/sabbour/solstice/issues/711#issuecomment-8174677523) identifies the Windows Equator2 2.5.2 VST3 Save path at RVA `0x536100` and writer at `0x6978F0`. The Load callback starts at `0x1C7020` and the reader at `0x6974B0`. The writer copies the ordered `NODE` children from the selected `CURVE_STATE` to an `EQUATOR_CURVE_PRESET` root. The file contains no `CURVE_STATE` wrapper. The nodes carry `x` and `y`, and `coef` when the source node has a bend coefficient. The writer adds `uuid`, `version`, and `category`, and it sets the gesture category to `5D`.

The graph Load path passes the selected graph slot to the file controller. The reader checks the root and copies the nodes into that slot's `CURVE_STATE`. The file does not select a destination slot. The [preset format](../specs/PRESET_FORMAT.md#modulation-and-curves) already defines decimal node tokens, optional coefficients, and byte spans for preset curves. `src/preset/Preset.cpp` uses a tolerant lexer for the preset's nonstandard tags. The curve file instead has XML syntax, so its codec uses a separate strict reader without a DOM or serializer.

## Keep the bytes and separate the decisions

`CurveFile.h` exposes a value-owned document, ordered points with source spans, and diagnostics. The parser validates the root, UTF-8, paired tags, known node attributes, and decimal token syntax. It preserves unknown attributes and balanced unknown elements as bytes, including `NODE` inside an unknown subtree. XML numeric entities decode for known values, and their spans retain the original text. It accepts an empty root and does not invent metadata values or a destination. It rejects unsupported declarations, including DTDs, because no external entity resolution belongs in this codec.

The [#712 transfer curve evidence](https://github.com/sabbour/solstice/issues/712) gives the same `.equatorcurve` format and ordered `NODE` attributes, with no route identity. The codec has no expression or transfer dependency and can serve both callers. The caller owns the selected graph slot or route identity. The codec accepts negative coordinates because existing expression modes use them. The Expression typed actions stay separate from the transfer actions and from the UI.

`emitCurveFile` returns a copy of a valid input and no value for invalid input. The codec does not normalize whitespace, quote style, attribute order, or node order. It leaves node count, point order constraints, and family-specific ranges to the caller that knows the selected graph. The [native curve rules](../specs/SYNTH_ENGINE.md#point-ranges-and-order) define those runtime constraints separately from the file format.

The [Strike import](https://github.com/sabbour/solstice/issues/711#issuecomment-8204718987) and [Glide re-export](https://github.com/sabbour/solstice/issues/711#issuecomment-8204753086) prove one cross-domain case. Strike exported `(0,0)` and `(1,1)` with one bend. Glide saved `(-1,-1)`, `(0,0)`, and `(1,1)`. The first segment kept the Strike bend, and the second had zero bend. The middle node is stored, not a graph display rule. Strike stayed unchanged. The file carries category `5D` and version `2.0.11`, but it has no source slot. The typed apply therefore recognizes only this exact bent shape for an unlabelled Glide import. A known Glide source disambiguates a nonnegative same-domain shape. No other direction or shape has that proof.

`emitExpressionCurveFile` saves known nodes from a selected slot and generates the UUID. `planExpressionCurveFileApply` validates the file, target and optional known source before it creates one edit plan. The plan preserves equal stored tokens and the rest of the preset. An empty standalone file has no source domain and is blocked. An empty native slot can be saved or populated. The editor uses one typed action for both products. It captures the selected slot, revision and generation before the chooser opens. The callback rechecks them and the live engine document revision before it reads or publishes a file. The plug-in processor supplies that revision immediately, before its 5 Hz editor sync. It uses the same atomic no-overwrite path as the transfer curve actions.

Slide uses separate domains for stored and incoming points. The first stored X selects the stored domain, while the preset mode selects the import domain. This preserves valid stored points when the flag differs, without adding a file conversion.

## Build order and tests

The codec lives in `CurveFile.cpp`; the typed operations use the existing lossless Expression planners in `Structural.cpp`. `CurveFileTests.cpp` uses synthetic XML to cover exact bytes, ordered nodes, optional bends, unknown content, empty roots, malformed structure, invalid UTF-8, and source offsets. It also checks selected-slot save, same-domain apply, the exact Strike-to-Glide shape, repeat no-ops, and atomic rejection. The target is `solstice_tests_preset`.

`ExpressionCurveFileTests.cpp` runs in `solstice_tests_editor` and `solstice_tests_plugin`. It checks both profiles, captured slots and revisions, cancel, invalid and locked input, exact no-ops, and save conflicts. `PluginEditorTests.cpp` restores a synthetic host state before the chooser returns and checks that the old curve cannot publish.

The remaining reference check needs a disposable Equator2 profile and a new init patch. It gives one curve an interior point and a nonzero bend, and a second slot on the same graph a different shape. Save the first slot to an empty folder without an extension in the name. Record the resulting extension, root attributes, node attributes, and the last node. Load the file into the second slot, and record destination selection, points, and bends. Compare the first slot and a neighboring graph before and after Load. Use the synthetic values, not a factory asset.

The reference still needs the exact saved bytes for the writer and the other cross-domain shapes and directions. The editor does not infer those mappings.
