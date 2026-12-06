# Build design: Equator2 layout replica

Issue: [#66](https://github.com/sabbour/solstice/issues/66). Spec: [Editor interface](../specs/EDITOR_UI.md). Architecture: [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure). Visual contract: [Solstice design system](../../DESIGN.md) and [mock gallery](../../.impeccable/mocks/README.md#synth).

## Decision needed

Which preset navigation does Solstice use? Option A follows the editor spec: one click selects, and a double-click loads. If the preset has edits, the warning offers Discard or Cancel. Option B follows the library spec: one click loads. If the preset has edits, the warning offers Save, Discard, or Cancel.

## What this phase delivers

You can find each sound control in the same place and operate it the same way as in Equator2 2.0.11. On `SYNTH`, you see six compact source rows and the controls for one source in the center. When you turn on the analyzer, it takes that same space. The lower workspace keeps your selected modulator and its controls in view as you move between `SYNTH`, `ROUTING`, and `EFFECTS`.

The replica uses Solstice colors, type, icons, and native controls. [Phase 4](phase-4-preset-wiring.md) still owns exact document edits and live audition. The preset library [#57](https://github.com/sabbour/solstice/issues/57) supplies library data and file actions for the browser and `SAVE AS`.

## Starting point

Phase 4 ([#6](https://github.com/sabbour/solstice/issues/6)) is closed. Its editor wiring is available. All implementation slices in this design wait for [#7](https://github.com/sabbour/solstice/issues/7), the Soundpack workspace and safe install issue, to finish. The implementation starts from the resulting `main` so that the changes to `AppShell` keep its `INSTALL` entry and recovery actions.

Phase 2 put schema controls in generic tiles because the large source cards did not fit in thirds. `SynthPage` gives the `ANALYZER` and `WAVETABLE SLOTS` a row of their own. It then pairs Source 1 with Source 4 and gives both cards the height of the taller card. This produces the large empty areas. `EditorPage` already measures its content and scrolls focused controls into view through `AppShell`. The replica keeps that path and changes what the page measures.

The [screen inventory](../../.impeccable/mocks/SCREENS.md) marks the Phase 2 pages **Built**. This status records a merged page, not a match to the replica. Mocks 50 to 59 cover states that the first page snapshots miss. The table relates the issue gap counts to the current code and the replica targets.

The main references are [SYNTH](../../.impeccable/mocks/01-synth.png), [ROUTING](../../.impeccable/mocks/02-routing.png), and [EFFECTS with GLOBAL open](../../.impeccable/mocks/03-effects-global.png). The [analyzer mock](../../.impeccable/mocks/59-analyzer.png) shows that the outer `SYNTH` layout stays in place.

| Surface | #66 gaps | Current code and replica target |
| --- | ---: | --- |
| Top bar | 10 | `AppShell` has tabs, `GLOBAL`, a preset name, file actions, `Open`, and VST3 status. It needs the clickable wordmark, icon tabs, previous and next actions, the type and name browser button, undo and redo, analyzer toggle, `MASTER`, MIDI reset, and the full menu. It keeps `INSTALL` and `Select VST3` separate from the reference controls. About, Audio and MIDI Settings, and the `NEW` chooser use shell overlays. |
| `SYNTH` | 12 | `SynthPage`, `SourceCard`, `WavetableSlots`, and `FilterCard` put the analyzer, slot list, and schema grids ahead of the sound controls. The replica puts Sources 1–3 on the left and 4–6 on the right. It uses mirrored rows with power, type, content, arrows, number, mute, solo, sound graph, and type-specific knobs. The center shows the selected source with Wavetable, FM, Ring Mod, and local Filter groups, or the analyzer. Noise and read-only source types have their own center states. Two shared filter strips sit underneath with response, type, main knobs, and tone controls. |
| `ROUTING` | 7 | `RoutingPage` shows `RoutingMatrix`, a cell graph and catalog groups with labels such as `To Filter 1`. The replica uses shared source headers with five send knobs per row. Filter configuration tiles and ring mod sends use the center. A bottom row shows Filter 1 sends, `OUTPUTS (VCAS)`, and Filter 2 sends. Send groups, modulation rings, the off state, and the lower workspace need their reference treatment. |
| `EFFECTS` | 7 | `EffectChain` has numbered slot buttons and a generic inspector. The replica adds chain bypass, configuration, chain load and save, and the three input gains. It puts the slots in two lanes with their own power toggles and places the selected slot on the right. The inspector uses a type selector, slot load and save, and type-specific controls in reference order. The lower workspace stays available. |
| Lower workspace | 19 | `SynthPage` alone creates `MacroPad`, `ModulationEditor`, `MathEditor`, `EnvelopeEditor`, `LfoEditor`, and `PianoKeytracking`. The replica shares this workspace across the three editor pages. It adds macro reset and faders, the modulation tabs and source dots, Standard curves, note configuration, expanded curves, the Random tab, and the expanded envelope and LFO views. It gives Multi-mod its own graph and aligns the Keytracking curve with the piano beside the mode and help readout. |
| `GLOBAL PRESET SETTINGS` | 6 | `AppShell` already confines and restores focus for `GlobalPanel`. `GlobalSettings` groups fields by words in their names. The replica places the clock, tempo and tap, octave, preset adjustments, mode selectors and voice count, and portamento on the four reference rows. `Poly` and mono have different voice count and portamento states. |
| Preset browser | 9 | `AppShell` has no browser action on the preset name. `Main.cpp` offers a file chooser, and `PresetList` serves `INSTALL`. The browser needs a separate page with pack tiles and search, filters, preset and playlist views, list actions, details, macros, and a piano. It distinguishes editable, factory read-only, play-only, and unreadable presets. |
| `SAVE AS` | 5 | `Main.cpp` opens a path chooser. A shell panel replaces it with type and tags, name and description, a My presets target, and `Save As` or `Update`. The app keeps the draft on cancel or a write error and asks before it replaces a file. |
| Unsaved dialog | 4 | `Main.cpp` uses an `AlertWindow` with Save, Discard, and Cancel. The reference mock shows `CHANGES WILL BE UNSAVED`, `X`, `CANCEL`, `OK`, and `IGNORE WARNINGS`. The dialog keeps a pending navigation action until the user chooses what to do. The decision at the top of this design determines the warning actions. |
| Modulation pop-up | 4 | `ModulationEditor` shows connections in the lower workspace. It has no destination pop-up. The new modal lists the source, destination, amount, and `DELETE`. Its empty row adds a connection. It returns focus to the target knob and shares the connections with the matrix and rings. |
| Shared gestures | 4 | `ControlFactory` sends catalog choices to `Stepper`, and `Knob` uses the shared `ValueControl` path. The replica uses selectors in reference order, points the filter and wave menus at their own native views, and shows the knob value during hover or drag. It adds destination context actions and preserves the preview, commit, cancel, and reset rules. |

## Fit the reference layout without scaling controls

The editor uses the full width below `AppShell`, not the 832 px form limit. The grid extends `EditorPage` and its measure-and-place row helper. It takes the outer gutters and the gaps between tiles from `tokens::space::gutter` (12 px). Each panel measures its header, controls, preview, and padding at its allocated width. The first pass measures the same bands that the second pass places.

At 1024 logical px, `SYNTH` and `ROUTING` share a `32:34:32` grid for their top band. With two outer gutters and two column gaps, 976 px remain before the scrollbar. The columns get about 319, 338, and 319 px. The last column takes the rounding remainder. Each stack places its three compact rows at their measured height. The top band uses the larger of the stack height and the center minimum. A tall center panel does not stretch individual source rows. Graph wells and content names take spare width after the controls take their minimums.

`SYNTH` uses equal halves for the two filters. `ROUTING` uses the three top columns again for its send and output row. Below all three pages, Macros, modulation, and Math or Random use `32:36:30` weights. Envelopes and LFOs use equal halves, and the footer uses `22:78` for the readout and Keytracking. The curve and the piano share one note axis, including during horizontal scroll of that pair.

On `EFFECTS`, the chain header spans the top. At 1024 px, the input rail takes 88 px (`2 × controlHeight + 2 × space::md`). The slot grid takes 636 px (`6 × controlColumn + 5 × gutter`) with no extra horizontal inset. The inspector takes the remainder, 252 px before the scrollbar. If the scrollbar reduces the width, the inspector takes the smaller width and wraps its controls. This preserves six 96 px cards per lane and the position of the inspector, as in mock 14.

Dense replica panels use the 24 px compact control, the 32 px compact knob, and token padding. A source row measures its header and sound strip separately. If the name does not fit, the selector shortens the visible name and keeps its full accessible name and help text. The normal graph well is 112 px, but a source preview, filter strip, or curve thumbnail uses a smaller named token. The analyzer uses `analyzerHeight` (224 px) as its center minimum, not as a page-wide row. The 640 px generic graph split does not set the minimum for replica tiles. The grid slice gives replica-only minimums and ratios names in `Tokens.h` and records them in `DESIGN.md`.

The editor uses the window width for the `editorNarrowWidth` breakpoint (960 px). Below the breakpoint, the editor stacks the bands in their reading order. At 600 px, `SYNTH` and `ROUTING` put the left source stack first, the center next, and the right source stack last. Their bottom strips and workspace groups stack row by row. `EFFECTS` puts the inputs, the two slot lanes, and the inspector in order. If the last slot does not fit, that lane wraps its slots in numeric order. A control row that does not fit wraps at a group boundary. It keeps its controls and keyboard order.

`AppShell` stays fixed above the scroll area. At 600 px, it uses two 40 px rows (`topBarHeight`). Each row has two 16 px margins (`space::lg`), so 568 px remain. Controls read left to right within each row:

| Row | Groups in order | Width in logical px |
| --- | --- | --- |
| 1 | `SOLSTICE`, `SYNTH` / `ROUTING` / `EFFECTS`, `GLOBAL`, menu icon, `INSTALL` over the VST3 status | 176 + 192 + 64 + 24 + 96 + 16 in gaps = 568 |
| 2 | `<`, `>`, preset type icon and name, `SAVE`, `SAVE AS`, `NEW`, undo, redo, waveform toggle, `MASTER`, MIDI reset, `Select VST3` in the error state | 144 for six icon slots + 96 for the preset field + 144 for three file buttons + 80 for `MASTER` + 76 for recovery + 28 in gaps = 568 |

Row 1 uses four 4 px gaps (`space::xs`). The wordmark uses five `space::xxl` units plus `space::lg`. Each tab and `GLOBAL` use two `space::xxl` units. The tabs stack their 12 px `compactIcon` above the 16 px text line. The `INSTALL` status group stacks a 24 px control over a 16 px badge line in a 96 px slot. The status dot or spinner stays inside that slot.

Row 2 has seven 4 px gaps (`space::xs`) in the error state. The two arrow buttons, three file buttons, and two history buttons each form a group with no internal gaps. Icon slots use `compactControlHeight` (24 px). The file slots are 44, 60, and 40 px (`compactControlHeight` plus 20, 36, and 16 px from `space::sm` and `space::xs`). The 76 px recovery slot uses three `compactControlHeight` units plus `space::xs`. These slots include 8 px of padding on each side of the button text.

The `MASTER` slot fits a 32 px compact knob and 44 px of text on two lines, with a 4 px gap. The preset field uses `controlColumn` (96 px) for its minimum and takes the spare width. Long names shorten in the field and keep their full accessible name. When `SAVE` is hidden, its slot stays reserved so that the other file buttons stay in place.

A vertical scrollbar gets its width before page band layout. At 600 px, the page fits the available width without whole-page horizontal scroll. Below 600 px, the editor uses the 600 px layout and exposes horizontal scroll. One vertical viewport per editor page owns the page scroll. Lists with their own scroll, such as `MOD MATRIX`, retain a bounded list viewport. Tab and Shift+Tab bring the focused control into view.

Overlays use the 720 px modal maximum and the available width inside two side margins. At 600 px that gives a card up to 552 px wide. `GLOBAL` opens under the top bar. The modulation pop-up centers in the available window. If the controls exceed the card height, the card scrolls. The shell confines focus to the open overlay and restores it to the opener on close.

## Keep one editor state

The app supplies the same preset values, availability, and revision to each page. `SYNTH` and `ROUTING` use the same source header component with an expansion action in `SYNTH` and source identity in `ROUTING`. The view model keeps the selected source while the analyzer is open. Turning the analyzer off restores that source. The page draws the waveform and spectrum from a snapshot of the output. The host writes to a bounded, preallocated sample buffer. The message thread reads the latest samples and prepares the display. The gallery supplies fixed samples and axes. No audio callback calls the view or allocates memory.

One lower workspace instance follows the three editor pages. The editor viewport lays out the current top panel and the shared workspace together. The shared workspace keeps its selections and values during a page change. When the browser opens, the shared piano releases held notes and the browser shows its own audition piano. The live macro path keeps the Phase 4 revision and host-generation checks. Moving a macro or `MASTER` leaves preset bytes and the unsaved marker unchanged.

The matrix, source selection dots, rings, and destination pop-up use one projection of modulation connections. The app owns the document revision, assigned source, and edit dispatch. A new connection or a delete needs an exact structural edit plan. `Preset` already supplies plans for weight and node changes, so the pop-up uses those for updates. New structural plans preserve unrelated connections and unknown bytes. If a write plan fails or the preset changes during the gesture, the view keeps the committed state.

Some reference functions lack a current writable field or app action. The slice owner ties each action to an existing session, host, or catalog path before the action becomes available. `CLOCK`, `TEMPO`, and `TAP` use explicit clock state. Effect preset load and save need their own supported format and path. If a capability is missing, the action stays disabled and Help gives the reason. The screen comparison records that state as a difference.

## Separate choice text from edit permission

The `Source N Type` descriptor has four choices, but the factory creates a `Stepper`. `makeControlModel` also sends a read-only field to the stored-token path. Thus `0.0` reaches the screen in place of `WAVETABLE`. Both decisions must change. A label for a known stored choice does not grant permission to edit it.

When the layout calls for a selector, `ControlFactory` supplies it from the generated choices. `ControlValue` resolves a known raw choice to its label before the code decides whether to accept input. The closed source type uses uppercase. The menu uses `Wavetable`, `Sampler`, `Noise`, and `Granular` in field order. The filter tiles and LFO waveform buttons use the same raw-choice mapping. Choice commands send the stored value, not the row index or the shown text. An integer without choices, such as the octave switch, keeps its stepper.

If the preset has a known choice but the field is read-only or its dependency is inactive, the selector shows that choice and rejects input. The accessible value and Help use the same text. If a stored choice is unknown, the control shows the stored token with its Help reason and does not select a default. If the field is absent, there is no value or editable control. Tests cover `0.0`, a read-only Sampler, a blocked dependency, an unknown index, and an absent field. The tests also prove that a read-only selector cannot emit a commit or reset.

## Compare the actual component tree with the spec

The [control contract tables](../specs/EDITOR_UI.md#layout-contract) define the expected result. Slice A generates the fixture from these ordered rows. Each row names one control, its page, state, region, side, occurrence, exact label or icon name, and type. The generator expands the documented repetitions and state variants. There is no second expected order in C++.

A small generator reads those tables into a build fixture. It rejects missing columns, duplicate entries within a region and occurrence, unknown types, and empty contracts. It treats case and punctuation as data. The first slice also supports the Help and PRISM panel tables required by [Mock fidelity](../../CONTRIBUTING.md#mock-fidelity). [HELP.md](../specs/HELP.md) and [PRISM.md](../specs/PRISM.md) describe these panel controls in prose today. Their owning slices add explicit control tables and the live test fixtures for those panels.

The test creates the production pages and overlays in an `AppShell` with deterministic models. It lays them out at 1024 and 600 px. The test reads visible labels from the components, checks their actual primitive or structural role, and walks the live regions in their layout order. It checks Tab order separately. Labels drawn by JUCE or by a custom component come from the same model field that paints them. Icon-only controls give a stable accessible name. A wrapper or internal child of a primitive does not count as another control. A disabled or read-only control still counts. Icons or displays named as controls in the table also count.

The test compares the regions and their ordered controls. It reads each region and side from its production container, not from a control ID. A control in the wrong panel reports a missing control in the expected panel and an extra control in the actual panel. A missing, extra, misordered, or wrong-type control fails the build. A change in case fails the same way.

An error gives the page, state, width, panel, side, occurrence, position, expected control, and actual control. A conditional entry belongs to a named fixture such as Noise, analyzer, loaded effects, Poly, mono, or an open menu. A list with repeated rows gets a fixture with a known count. The test checks both sides of the condition with distinct fixtures.

The project build runs the focused contract test after it builds the test binary. CTest also registers it. The first slice uses a real region to prove that the test rejects removal, addition, swaps, case changes, and a wrong control type.

The initial build lists the known replica regions that still wait for a slice. Each slice removes its regions from that list and checks their exact result. The list can only shrink. The issue ends with no pending replica regions. When Help and PRISM have live panels, their owners register those states.

## Compare pixels and behavior at both widths

`solstice-component-gallery` and `solstice_tests_ui_gallery` use production components and fixed fixture values. Every changed screen or state gets snapshots at 1024 and 600 logical px. The narrow page image shows the initial viewport, as the narrow mocks do. Geometry and focus tests also reach controls below the fold. The snapshot test keeps its existing tolerance and writes the actual and difference images for a pixel mismatch. The contract test detects label, control, and order errors even if a pixel difference is small.

Each UI pull request shows both gallery snapshots beside the named mocks with full-commit-SHA blob links. If there is no narrow mock, the pull request uses the named reference and shows the specified reflow in the 600 px image. One review compares the regions and records any intentional difference in `SCREENS.md`. Solstice tokens take precedence for colors and sizes. The screen becomes **Verified** after the contract, both snapshots, and the mock comparison pass. A partial slice leaves the row **Built** or **Mocked** until the remaining regions pass.

## Build order

Each slice has one pull request and a fresh worktree. A builds the contract. B adds the shared layout and composition seams. Then C through K start on separate files.

B changes `Main.cpp` and `GallerySections.cpp` once. It creates one app registration file under `src/app/editor/` and one fixture registration file under `tools/component-gallery/editor/` for each UI slice (C through M). B declares and calls the named registration functions in a fixed order. It also adds every registration file to its target. An empty registration has no effect until its slice fills it.

The app registration supplies page objects, typed callbacks, and model updates to the existing app owner. The gallery registration supplies section and fixture factories to both the gallery and the contract test. Each slice edits its own registration pair. For example, D owns `SynthRegistration.cpp` in each directory. Page slices do not edit `Main.cpp`, `GallerySections.cpp`, or the central source lists.

The arrows show build and hookup dependencies. Page work and fixture tests can start before a cross-slice hookup. The shared gesture slice supplies the choice and context behavior. The modulation pop-up supplies the structural connection edits. The `SYNTH` analyzer and the top bar meet on the toggle state supplied by B.

```text
#7 finished -> A Contract -> B Grid
B -> C Top bar, D SYNTH, E ROUTING, F EFFECTS, G Workspace
B -> H GLOBAL, I Modulation pop-up, J Gestures, K Unsaved
J -> D/E/F/G/H choice and gesture acceptance
J -> I context menu
I -> G connection editing
C + D -> analyzer toggle acceptance
D + E + F + G -> shared workspace page comparisons
F -> H modal background comparison
C + K + #57 library model/actions -> L Preset browser
C + #57 save model/actions -> M SAVE AS
```

The contract owner uses the existing build and test path. A Claude Opus 5.5 agent owns each UI slice. The examples name snapshot pairs by stem. Each stem has a `-1024` and a `-600` file.

### Slice A: Layout contract

Branch `test/eq2-layout-contract`. Owner: UI test and build agent. This slice generates the expected controls from the spec tables. It adds the tree comparison, the build and CTest target, and the pending-region list.

Tests: Include a control with the correct label and type in the wrong panel. Cover the other real-region mutations in the contract section. The first live region is the `SAVE`, `SAVE AS`, and `NEW` group with an edited preset. View it in `page-synth` beside 01 and 15. This slice keeps the existing screenshots.

### Slice B: Shared editor grid

Branch `ui/eq2-layout-grid`. Owner: Claude Opus 5.5. This slice owns `EditorPage`, the replica tokens, and the shared source header. It extracts the lower workspace and creates the app and gallery registration files. It keeps the app's preset and host callbacks as typed seams.

Tests: At 1024 and 600 px, check band sizes, mirrored stack alignment, no overlap, and focus scroll. Include the breakpoint and a width below 600 px. View `page-synth`, `page-routing`, and `page-effects` beside 01/15, 02/16, and 14/17. These comparisons show the grid and reflow before the page slices finish.

### Slice C: Top bar and app commands

Branch `ui/eq2-top-bar`. Owner: Claude Opus 5.5. This slice owns chrome layout, command models, About, app menu, Audio and MIDI Settings, and the `NEW` chooser. The app owns reversible preset history and the existing host actions. Undo and redo reuse session revisions and do not record live macros.

Tests: Check both row budgets at 600 px with edits, a long preset name, and `Select VST3` visible. Check focus return and the `SAVE` slot in a clean preset. Prove that undo and redo change the correct document revision and that `MASTER` and reset leave preset bytes intact. View `shell-editor` beside 01/15, `dialog-about` beside 20, `menu-app` beside 21, `dialog-audio-midi` beside 22, `dialog-new-preset` beside 23, and `shell` beside 24.

### Slice D: SYNTH

Branch `ui/eq2-synth`. Owner: Claude Opus 5.5. This slice owns the source sound strips, center panels, analyzer, and shared filter strips. It replaces the permanent slot list with a content selector. It uses the source header from B and the selectors from J.

Tests: Check that all six rows fit and that an off source keeps its supported edits. In Noise, check that the pitch controls and content arrows are absent. Prove that the analyzer replaces the center and restores the selection. View `page-synth` beside 01/15, `page-synth-noise` and `page-synth-source-read-only` beside 13, and `page-editor-analyzer` beside 59.

### Slice E: ROUTING

Branch `ui/eq2-routing`. Owner: Claude Opus 5.5. This slice owns source sends, the four configuration diagrams, ring mod sends, and the filter and output row. It uses the source header from B and keeps each send bound to its existing field.

Tests: Check the send order, a configuration choice, gain text, and the off and modulated states. Edit a send and return to the same `SYNTH` source. View `page-routing` beside 02/16.

### Slice F: EFFECTS

Branch `ui/eq2-effects`. Owner: Claude Opus 5.5. This slice owns the chain header, input rail, slot lanes, and selected-slot inspector. It keeps one effect model for a slot toggle and the inspector power control.

Tests: Check that all six 96 px cards fit each lane at 1024 px with a vertical scrollbar. At 600 px, check the wrap order. Check that slot selection leaves preset values unchanged and that both power controls stay in step. Check the Bitcrusher control order. View `page-effects` and `page-effects-loaded` beside 14/17. Use the exposed effects regions in 03 for the modal background.

### Slice G: Lower workspace

Branch `ui/eq2-lower-workspace`. Owner: Claude Opus 5.5. This slice owns the shared workspace behind the seam from B. It keeps macro models, tab and curve selections, and the Keytracking view in one place. J supplies shared choice gestures, and I supplies connection edits.

Tests: Change editor pages and check the selected modulator, instance, and macro values. Check that the faders and pad agree. Check that the expanded views keep their selections. Open the browser and check that the shared piano releases its held notes. View `page-synth`, `page-routing`, and `page-effects` beside 01, 02, and 14. View `page-mod-matrix` beside 11. Compare `macros-faders`, `mod-panels-standard`, `mod-note-settings`, `mod-panels-expanded`, `mod-random`, `envelope-expanded`, `lfo-expanded`, and `multi-mod` beside 51–58 in that order.

### Slice H: GLOBAL modal

Branch `ui/eq2-global`. Owner: Claude Opus 5.5. This slice owns `GlobalPanel` and the explicit settings groups. It reuses the shell modal and the selectors from J.

Tests: Check row order, tempo and octave actions, `Poly` voice count, mono portamento, narrow card scroll, Escape, and focus return. View `page-global` beside 03 and `page-global-mono` beside 50.

### Slice I: Modulation pop-up

Branch `ui/eq2-mod-popup`. Owner: Claude Opus 5.5. This slice owns the destination modal and the shared connection edit actions. It consumes the context action from J. The matrix and the destination ring read the committed connection state from the same app projection.

Tests: Open from the pointer and keyboard. Add, change, and delete a connection. Check shared updates, byte preservation, rejected stale actions, read-only state, and focus return. View `modulation-popup` beside 09.

### Slice J: Shared gestures and choice labels

Branch `ui/eq2-control-gestures`. Owner: Claude Opus 5.5. This slice owns the value primitives, `ControlFactory`, and the selector menus. It emits a typed context request for a modulation target but does not own the modal.

Tests: Check known and unknown choice text, option order, and arrow steps at the ends. Check hover and drag text, wheel steps, and keyboard equivalents. Check that a click alone leaves the value unchanged. Exercise the existing document rules for reset, cancel, and commit. View `selector-menus` beside 12 and `values` beside 05.

### Slice K: Unsaved navigation

Branch `ui/eq2-unsaved-dialog`. Owner: Claude Opus 5.5. This slice owns the prompt and a typed result for guarded navigation. It takes the warning actions from the decision at the top of this design. It keeps the existing `NEW` and `Open` protection until their flows adopt that result. File replacement keeps its separate confirmation.

Tests: Close or cancel and check that the preset stays open. Check that an accepted action runs once. If the chosen warning offers Save, force a save error and check that the edits stay. View `preset-unsaved` beside `08-preset-library-unsaved.png`.

### Slice L: Preset browser

Branch `ui/eq2-preset-browser`. Owner: Claude Opus 5.5. This slice owns the page layout and interaction with filter chips, list rows, playlists, details, and the audition piano. It uses C to open the page and K to guard a load. #57 owns the scan, folder groups, version and edit policy, audition, and load or restore actions. The layout uses fixtures while #57 supplies the live model. The browser shows unavailable sources and engines without offering to load their files.

Tests: Check the chosen pointer action, keyboard audition and restore, dirty cancellation, and unreadable or play-only states. View `page-preset-browser` beside 08, `page-preset-browser-read-error` beside 43, `page-preset-playlists` beside 44, and `page-preset-edit-playlist` beside 45. View `page-preset-read-only` beside `08-preset-library-read-only.png` and `page-preset-factory` beside 46 with #57.

### Slice M: SAVE AS

Branch `ui/eq2-save-as`. Owner: Claude Opus 5.5. This slice owns the overlay and `Save As` and `Update` states. The browser and this overlay use the same tag choice data from the #57 view models. It uses C for the opener. #57 owns the destination, replacement decision, file write, and refreshed library result. The app reuses the preset session for the new UUID and current document.

Tests: Check the tags and target from the view model. Cancel a replacement and check that the existing file stays intact. Force a save error and check that the draft stays open. Save a copy and check for the new name without `*`. View `preset-save-as` and `preset-save-as-update` beside `08-preset-library-save-as.png`.

## Not in this phase

The file format and V1 source editing limits stay with [Preset format](../specs/PRESET_FORMAT.md) and [Product](../../PRODUCT.md#capabilities-and-constraints). Soundpack installation stays with #7. #57 owns library file policy and I/O. #63 owns the Help strip and tooltips. #68 owns PRISM. The replica supplies the control labels and layout seams that these surfaces use.

## Open questions

The mock shows the effect preset load and save actions, and the global clock includes external input and tap tempo. Which effect preset files and external clock source must Solstice support in this issue? The UI shows unavailable actions in their disabled state until the app has a supported path.
