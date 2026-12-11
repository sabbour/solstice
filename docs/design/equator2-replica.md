# Build design: Equator2 layout replica

Issue: [#66](https://github.com/sabbour/solstice/issues/66). Spec: [Editor interface](../specs/EDITOR_UI.md). Architecture: [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure). Visual contract: [Solstice design system](../../DESIGN.md) and [mock gallery](../../.impeccable/mocks/README.md#synth).

## What this phase delivers

You can find each sound control in the same place and operate it the same way as in Equator2 2.5.1. On `SYNTH`, you see six compact source rows and the controls for one source in the center. When you turn on the analyzer, it takes that same space. The lower workspace keeps your selected modulator and its controls in view as you move between `SYNTH`, `ROUTING`, and `EFFECTS`.

The replica uses Solstice colors, type, icons, and native controls. [Phase 4](phase-4-preset-wiring.md) still owns exact document edits and live audition. The preset library [#57](https://github.com/sabbour/solstice/issues/57) supplies library data and file actions for the browser and `SAVE AS`.

## Starting point

Phase 4 ([#6](https://github.com/sabbour/solstice/issues/6)) is closed. Its editor wiring is available. All implementation slices in this design wait for [#7](https://github.com/sabbour/solstice/issues/7), the Soundpack workspace and safe install issue, to finish. The implementation starts from the resulting `main` so that the changes to `AppShell` keep its `INSTALL` entry and recovery actions.

Phase 2 put schema controls in generic tiles because the large source cards did not fit in thirds. `SynthPage` gives the `ANALYZER` and `WAVETABLE SLOTS` a row of their own. It then pairs Source 1 with Source 4 and gives both cards the height of the taller card. This produces the large empty areas. The replica replaces the width-dependent layout in `EditorPage` with a fixed canvas.

The [screen inventory](../../.impeccable/mocks/SCREENS.md) marks the Phase 2 pages **Built**. This status records a merged page, not a match to the replica. Mocks 50 to 59 cover states that the first page snapshots miss. The table relates the issue gap counts to the current code and the replica targets.

The main references are [SYNTH](../../.impeccable/mocks/01-synth.png), [ROUTING](../../.impeccable/mocks/02-routing.png), and [EFFECTS with GLOBAL open](../../.impeccable/mocks/03-effects-global.png). The [analyzer mock](../../.impeccable/mocks/59-analyzer.png) shows that the outer `SYNTH` layout stays in place.

| Surface | #66 gaps | Current code and replica target |
| --- | ---: | --- |
| Top bar | 10 | `AppShell` has tabs, `GLOBAL`, a preset name, file actions, `Open`, and VST3 status. It needs the clickable wordmark, icon tabs, previous and next actions, the type and name browser button, undo and redo, analyzer toggle, `MASTER`, MIDI reset, and the full menu. It keeps `INSTALL` and `Select VST3` separate from the reference controls. About, Audio and MIDI Settings, and the `NEW` chooser use shell overlays. |
| `SYNTH` | 12 | `SynthPage`, `SourceCard`, `WavetableSlots`, and `FilterCard` put the analyzer, slot list, and schema grids ahead of the sound controls. The replica puts Sources 1–3 on the left and 4–6 on the right. It uses mirrored rows with power, type, content, arrows, number, mute, solo, sound graph, and type-specific knobs. The center shows the selected source with Wavetable, FM, Ring Mod, and local Filter groups, or the analyzer. Noise and read-only source types have their own center states. Two shared filter strips sit underneath with response, type, main knobs, and tone controls. |
| `ROUTING` | 7 | Before this slice, `RoutingPage` showed `RoutingMatrix`, a cell graph and catalog groups with labels such as `To Filter 1`. Slice E removes `RoutingMatrix`. The replica uses shared source headers with five send knobs per row. Filter configuration tiles and ring mod sends use the center. A bottom row shows Filter 1 sends, `OUTPUTS (VCAS)`, and Filter 2 sends. Send groups, modulation rings, the off state, and the lower workspace need their reference treatment. |
| `EFFECTS` | 7 | `EffectChain` has numbered slot buttons and a generic inspector. The replica adds chain bypass, configuration, chain load and save, and the three input gains. It puts the slots in two lanes with their own power toggles and places the selected slot on the right. The inspector uses a type selector, slot load and save, and type-specific controls in reference order. The lower workspace stays available. |
| Lower workspace | 19 | `SynthPage` alone creates `MacroPad`, `ModulationEditor`, `MathEditor`, `EnvelopeEditor`, `LfoEditor`, and `PianoKeytracking`. The replica shares this workspace across the three editor pages. It adds macro reset and faders, the modulation tabs and source dots, Standard curves, note configuration, expanded curves, the Random tab, and the expanded envelope and LFO views. It gives Multi-mod its own graph and aligns the Keytracking curve with the piano beside the mode and help readout. |
| `GLOBAL PRESET SETTINGS` | 6 | `AppShell` already confines and restores focus for `GlobalPanel`. `GlobalSettings` groups fields by words in their names. The replica places the clock, tempo and tap, octave, preset adjustments, mode selectors and voice count, and portamento on the four reference rows. `Poly` and mono have different voice count and portamento states. |
| Preset browser | 9 | `AppShell` has no browser action on the preset name. `Main.cpp` offers a file chooser, and `PresetList` serves `INSTALL`. The browser needs a separate page with pack tiles and search, filters, preset and playlist views, list actions, details, macros, and a piano. It distinguishes editable, factory, play-only, and unreadable presets. |
| `SAVE AS` | 5 | `Main.cpp` opens a path chooser. A shell panel replaces it with type and tags, name and description, a My presets target, and `Save As` or `Update`. The app keeps the draft on cancel or a write error and asks before it replaces a file. |
| Unsaved dialog | 4 | `Main.cpp` uses an `AlertWindow` with `Save`, `Discard`, and `Cancel`. The shell dialog keeps those actions and the pending navigation action. The [screen inventory](../../.impeccable/mocks/SCREENS.md) records the change needed in the mock. |
| Modulation pop-up | 4 | `ModulationEditor` shows connections in the lower workspace. It has no destination pop-up. The new modal lists the source, destination, amount, and `DELETE`. Its empty row adds a connection. It returns focus to the target knob and shares the connections with the matrix and rings. |
| Shared gestures | 4 | `ControlFactory` sends catalog choices to `Stepper`, and `Knob` uses the shared `ValueControl` path. The replica uses selectors in reference order, points the filter and wave menus at their own native views, and shows the knob value during hover or drag. It adds destination context actions and preserves the preview, commit, cancel, and reset rules. |

## Scale one fixed editor canvas

Equator2 2.5.1 ran at 100% zoom on a 144 DPI display, so one logical px is 1.5 screen px. Its client area was 2190 × 1458 screen px, or 1460 × 972 logical px, and its content component spans 1461.3 logical px. The [geometry record](../specs/EDITOR_UI.md#window-size-and-zoom) gives the window measurements. Equator2 does not scale one canvas. Its panels stretch with the client width and height. Its controls and text shrink below about 1230 × 810 logical px and keep their zoom size above about 1290 × 850. The `Zoom` preference, 100% to 200%, enlarges the controls inside the same panels. The window keeps the ratio of its outer frame at about 1.461, so the client ratio drifts between 1.476 and 1.524. The smallest window has a 995 × 653 logical px client. There is no maximum, and Maximize is disabled.

Solstice uses a 1461 × 972 logical px design canvas, the measured Equator2 layout at 100% zoom. The shell lays out the top bar, page, workspace, and overlays at that size. Each state uses named rectangles from the [geometry record](../specs/EDITOR_UI.md#equator2-geometry), not width weights. Resize changes one scale, not those rectangles. There is no breakpoint reflow. Lists inside a fixed panel keep their own scroll. The canvas scrolls only on a display too small for the scale floor, as the next section states.

Solstice does not copy the Equator2 stretch. At the reference size both give the same rectangles. At other sizes the stretch moves controls apart, and at large zoom values the controls overlap and clip. One uniform scale keeps every measured rectangle valid at every size, so one contract and one pair of snapshots prove the layout. Solstice has no `Zoom` preference. The window size takes its place.

Solstice locks the client aspect ratio at 1461:972. Equator2 locks the outer frame instead, but its client ratio then depends on the frame size of each DPI. When a resize changes both edges, the shell keeps the edge that changed more and sets the other from the ratio, as Equator2 does. If the OS imposes another ratio, the shell centers the canvas and fills spare space with the window token. The scale is the smaller of the two client-to-canvas dimension ratios.

The minimum size comes from the monitor work area, not from a fixed pixel size. A fixed 75% client of 1096 × 729 logical px does not fit a 1366 × 768 display with a 48 px taskbar and a title bar, and it fits even less at 125% Windows scale. The shell reads the work area of the monitor that holds the window and the frame size from Windows for the window DPI, both in logical px. The fit scale is the smaller of the free width divided by 1461 and the free height divided by 972. The minimum scale is the fit scale, held between 68% and 75%. On a large display the minimum stays at 75%. On a smaller display the window can shrink to the fit scale. 68% is close to the Equator2 minimum client, 995 × 653 logical px. At 68% an 11 px label draws at 7.5 logical px. A resize request below the minimum snaps to it. Solstice opens in the largest 1461 by 972 client-ratio window that fits the monitor work area, with the native title bar and taskbar visible. The Maximize button stays disabled because native maximize changes that ratio.

On a display where even the 68% canvas does not fit, the window fills the work area and the canvas stays at 68%. The client then shows part of the canvas, and the canvas scrolls inside the client on the axis that overflows. This is the only case with a canvas scroll bar. Keyboard focus scrolls its control into view. A 1366 × 768 display at 100% scale has a free area of about 1351 × 682 logical px. The fit scale is about 70%, and the canvas fits with no scroll. The same display at 125% scale has a free area of about 1078 × 529 logical px. The fit scale is 54%, so the window fills the work area, and the 994 × 661 canvas scrolls 132 logical px on the vertical axis. The maximum is the largest aspect-matched rectangle in the work area.

`AppShell` gives one canvas child a JUCE `AffineTransform` for scale and translation. The native title bar stays outside the transform. One fixed top bar row includes `INSTALL` and reserves space for `SAVE` and VST3 recovery. A long preset name shortens inside its own slot. `GLOBAL`, the modulation pop-up, menus, tooltips, and app-owned dialogs scale with the canvas. Their scrims cover the canvas. Native operating system dialogs remain native.

Every pop-up surface is a child of the canvas, so the canvas transform applies to it. Today the `AppShell` menu button calls `PopupMenu::showMenuAsync` with only a target component, and JUCE then makes a separate desktop window at scale 1. `Main.cpp` also creates the `TooltipWindow` on the main window, outside the canvas. The replica changes both. Each menu call uses `PopupMenu::Options` with `withTargetComponent` for its opener and `withParentComponent` for the canvas. `SolsticeLookAndFeel::getOptionsForComboBoxPopupMenu` adds the same parent so that `ComboBox` menus follow the rule. The `TooltipWindow` takes the canvas as its parent component. A menu or tooltip near a canvas edge stays inside the canvas bounds. Selector panels such as the effect type and filter type panels, the source minibrowser, the modulation pop-up, and the unsaved dialog are canvas overlays. A test helper rejects a `PopupMenu` or `TooltipWindow` that is on the desktop while the editor shows. [#63 Slice B](help-and-tooltips.md#slice-b-shell-help-and-tooltip-primitive) replaces the `TooltipWindow` with one `Tooltip` that `AppShell` owns on the canvas, and the same check applies to it.

JUCE draws text, paths, and outlines into the destination at its display scale. It does not stretch a canvas bitmap. JUCE converts input back to component coordinates through the inverse transform. Graph, knob, and pad drags use canvas deltas. Thus the same canvas travel gives the same value change at both scales. Letterbox space accepts no editor events. Tab order stays fixed. The focus ring scales with its target, and an overlay restores focus to its opener.

`EFFECTS` keeps six slots per lane and the inspector at the right. The Keytracking curve and piano share one note axis. The editor uses the smaller [editor density tokens](../../DESIGN.md#editor-canvas) inside the fixed panels. Standard workflow pages keep their existing layout and tokens.

## Keep one editor state

The app supplies the same preset values, availability, and revision to each page. `SYNTH` and `ROUTING` use the same source header component with an expansion action in `SYNTH` and source identity in `ROUTING`. The center shows the selected source. The analyzer action clears the selection, and a source selection closes the analyzer, as in Equator2. A second click on the number badge of the selected source also clears the selection and shows the analyzer. A click inside a powered-off source row selects it and turns it on through the normal edit path. The page draws the waveform and spectrum from a snapshot of the output. The host writes to a bounded, preallocated sample buffer. The message thread reads the latest samples and prepares the display. The gallery supplies fixed samples and axes. No audio callback calls the view or allocates memory.

One lower workspace instance follows the three editor pages. The canvas places it under the current top panel. Slice N owns the [shared state and cross-panel actions](../specs/EDITOR_UI.md#cross-panel-interactions) before the page slices start. When the browser opens, the shared piano releases held notes and the browser shows its own audition piano. The live macro path keeps the Phase 4 revision and host-generation checks. Moving a macro or `MASTER` leaves preset bytes and the unsaved marker unchanged.

The matrix, source selection dots, rings, and destination pop-up use one projection of modulation connections. The app owns the document revision, assigned source, and edit dispatch. A new connection or a delete needs an exact structural edit plan, which #108 supplies. Until then, those pop-up controls run against fixture state. `Preset` already supplies plans for weight and node changes, so the pop-up uses those for updates. New structural plans preserve unrelated connections and unknown bytes. If a write plan fails or the preset changes during the gesture, the view keeps the committed state.

Some reference functions lack a current writable field or app action. The slice owner ties each action to an existing session, host, or catalog path before the action becomes available. `CLOCK`, `TEMPO`, and `TAP` use explicit clock state. Effect preset load and save need their own supported format and path. If a capability is missing, the action stays disabled and Help gives the reason. The screen comparison records that state as a difference.

## Separate choice text from edit permission

The `Source N Type` descriptor has four choices, but the factory creates a `Stepper`. `makeControlModel` also sends a read-only field to the stored-token path. Thus `0.0` reaches the screen in place of `WAVETABLE`. Both decisions must change. A label for a known stored choice does not grant permission to edit it.

When the layout calls for a selector, `ControlFactory` supplies it from the generated choices. `ControlValue` resolves a known raw choice to its label before the code decides whether to accept input. The closed source type uses uppercase. The menu uses `Wavetable`, `Sampler`, `Noise`, and `Granular` in field order. The filter tiles and LFO waveform buttons use the same raw-choice mapping. Choice commands send the stored value, not the row index or the shown text. An integer without choices, such as the octave switch, keeps its stepper.

If the preset has a known choice but the field is read-only or its dependency is inactive, the selector shows that choice and rejects input. The accessible value and Help use the same text. If a stored choice is unknown, the control shows the stored token with its Help reason and does not select a default. If the field is absent, there is no value or editable control. Tests cover `0.0`, a read-only Sampler, a blocked dependency, an unknown index, and an absent field. The tests also prove that a read-only selector cannot emit a commit or reset.

## Compare the actual component tree with the spec

The [control contract tables](../specs/EDITOR_UI.md#layout-contract) define the expected result. Slice A generates the fixture from these ordered rows. Each row names one control, its page, state, region, side, occurrence, exact label or icon name, and type. The generator expands the documented repetitions and state variants. There is no second expected order in C++.

A small generator reads those tables into a build fixture. It rejects missing columns, duplicate entries within a region and occurrence, unknown types, and empty contracts. It treats case and punctuation as data. The first slice also supports the Help and PRISM panel tables required by [Mock fidelity](../../CONTRIBUTING.md#mock-fidelity). [HELP.md](../specs/HELP.md#layout-contract) has its control table. #63 Slice B adds it to the generator inputs. [PRISM.md](../specs/PRISM.md) describes its panel controls in prose today. Its owning slice adds an explicit control table and the live test fixtures for that panel.

The test creates production pages and overlays in `AppShell` with deterministic models. It uses the same canvas at 100% and 75%. The test compares canvas edges with each measured `Bounds` row to within 2 canvas px. It does not check `Reference` rows, which record an Equator2 surface that Solstice replaces, such as the Equator2 unsaved dialog with `CANCEL`, `OK`, and `IGNORE WARNINGS`. It checks the Solstice unsaved dialog rows with `Save`, `Discard`, and `Cancel` instead. It reads the edges from the live panels and maps scaled coordinates back to the canvas. Image estimates guide visual comparison, not the exact bound check. If a panel has no measurement, its owner records one before claiming parity for that panel.

The test reads visible labels and actual control roles from the components in layout order. It checks Tab order separately. Labels come from the field that paints them. Icon-only controls give a stable accessible name. A disabled or read-only control still counts. Internal children of one control do not count twice.

The interaction tests dispatch pointer and keyboard input to the transformed controls at both scales. The tests replay the recorded gestures and check the affected panels for each numbered cross-panel case. Each case asserts the visible result and what stays unchanged. A tab updates its state before the next Solstice frame, without a host reload. This is a Solstice target, not a measurement of Equator2 frame time. Unrecorded distances, modifiers, and cursor changes do not get guessed expectations.

The test compares the regions and their ordered controls. It reads each region and side from its production container, not from a control ID. A control in the wrong panel reports a missing control in the expected panel and an extra control in the actual panel. A missing, extra, misordered, or wrong-type control fails the build. A change in case fails the same way.

An error gives the page, state, width, panel, side, occurrence, position, expected control, and actual control. A conditional entry belongs to a named fixture such as Noise, analyzer, loaded effects, Poly, mono, or an open menu. A list with repeated rows gets a fixture with a known count. The test checks both sides of the condition with distinct fixtures.

The project build runs the focused contract test after it builds the test binary. CTest also registers it. The first slice uses a real region to prove that the test rejects removal, addition, swaps, case changes, and a wrong control type.

The initial build lists the known replica regions that still wait for a slice. Each slice removes its regions from that list and checks their exact result. The list can only shrink. The issue ends with no pending replica regions. When Help and PRISM have live panels, their owners register those states.

## Compare pixels and behavior at both widths

`solstice-component-gallery` and `solstice_tests_ui_gallery` use production components and fixed fixture values. Each editor screen or state gets one 1461 × 972 canvas snapshot and one 1096 × 729 snapshot at 75%. Both show the same complete editor. The second uses the production transform, not image resampling. The snapshot test keeps its existing tolerance and writes the actual and difference images for a pixel mismatch.

Each UI pull request shows both snapshots beside the same composition mock with full-commit-SHA blob links. One review compares the regions and records intentional differences in `SCREENS.md`. The old stacked SYNTH, ROUTING, and EFFECTS mocks are obsolete. The two-row examples in the VST3 sheet are obsolete too. The state badges in that sheet still apply. The screen becomes **Verified** after its contract, both snapshots, and the mock comparison pass.

## Build order

Each slice has one pull request and a fresh worktree. A builds the contract. B adds the canvas and composition seams. N installs the shared selection and cross-panel actions. Then C through K start on separate files.

B changes `Main.cpp` and `GallerySections.cpp` once. It creates one app registration file under `src/app/editor/` and one fixture registration file under `tools/component-gallery/editor/` for each later UI slice. B declares and calls the functions in a fixed order and adds their files to the targets. An empty registration has no effect until its slice fills it.

The app registration supplies page objects, typed callbacks, and model updates to the existing app owner. The gallery registration supplies section and fixture factories to both the gallery and the contract test. Each slice edits its own registration pair. For example, D owns `SynthRegistration.cpp` in each directory. Page slices do not edit `Main.cpp`, `GallerySections.cpp`, or the central source lists.

The arrows show build and hookup dependencies. Page work starts after N supplies the shared state and actions. The shared gesture slice supplies choice and context behavior. The modulation pop-up supplies structural connection edits.

```text
#7 finished -> A Contract -> B Canvas -> N Shared state and cross-panel actions
N -> C Top bar, D SYNTH, E ROUTING, F EFFECTS, G Workspace
N -> H GLOBAL, I Modulation pop-up, J Gestures, K Unsaved
J -> D/E/F/G/H choice and gesture acceptance
J -> I context menu
I -> G connection editing
C + D -> analyzer toggle acceptance
D + E + F + G -> shared workspace page comparisons
F -> H modal background comparison
C + K + #57 library model/actions -> L Preset browser
C + #57 save model/actions -> M SAVE AS
```

The contract owner uses the existing build and test path. A Claude Opus 5.5 agent owns each UI slice. The examples name snapshot pairs by stem. Each editor stem has a `-canvas` and a `-75` file.

The #63 help slices ship in the same milestone and interleave with these slices. #63 Slice B waits for N, C, and G. Each #63 C slice follows the #66 slice whose surfaces it explains. The [help build order](help-and-tooltips.md#build-order) maps each one to its registration files.

### Slice A: Layout contract

Branch `test/eq2-layout-contract`. Owner: UI test and build agent. This slice generates the expected controls from the spec tables. It adds the tree comparison, the build and CTest target, and the pending-region list.

Tests: Include a control with the correct label and type in the wrong panel. Reject a measured panel edge 3 canvas px from its expected position. Exercise the interaction harness on a recorded case. The first live control region is the `SAVE`, `SAVE AS`, and `NEW` group with an edited preset.

### Slice B: Fixed editor canvas

Branch `ui/eq2-layout-grid`. Owner: Claude Opus 5.5. This slice owns the canvas transform, density tokens, and reference rectangles. It extracts the lower workspace and creates the app and gallery registration files. It removes the editor width breakpoint and page viewport. Other workflow pages keep their layout.

Tests: Check both scales and a forced client ratio. Check that a resize keeps the edge that changed more and that a request below the minimum snaps to it. With a simulated 1366 × 768 monitor and a 48 px taskbar at 100% scale, check that the minimum is the fit scale of about 70% and that the whole canvas shows with no scroll bar. At 125% scale, check that the window fills the work area at 68%, that the canvas scrolls 132 logical px on the vertical axis, and that Tab scrolls the focused control into view. On a large monitor, check that the minimum stays 75%. At 75%, open the app menu, a `ComboBox` menu, a knob context menu, and a tooltip. Check that each one is a canvas child, draws at 75% next to its opener, stays inside the canvas, and maps a click back to the correct item. Check maximum sizing, letterbox hit rejection, and pointer mapping. Check that a 110 canvas px knob drag covers the full range at both scales. View `page-synth`, `page-routing`, and `page-effects` beside 01, 02, and 14.

### Slice N: Shared selection and cross-panel actions

Branch `ui/eq2-panel-state`. Owner: Claude Opus 5.5. This slice owns editor selection, the current panel, and focus restoration. It routes typed source, analyzer, modulator, curve, macro, slot, and page actions to one shared state. The app still owns preset writes and host calls.

Tests: Drive CP01–CP17 with fixture panels before the page slices wire up the production views. Assert which state changes and which selections survive. Check that selection and focus alone give no preset write or host reload.

### Slice C: Top bar and app commands

Branch `ui/eq2-top-bar`. Owner: Claude Opus 5.5. This slice owns chrome layout, command models, About, app menu, Audio and MIDI Settings, and the `NEW` chooser. The app owns reversible preset history and the existing host actions. Undo and redo reuse session revisions and do not record live macros.

`AppShell` holds the bar in three group components with the measured rectangles. Each group holds one container for each contract region, so the layout test reads the region and the side from the component tree. The app commands go through a typed `TopBarCommand` callback, and `TopBarRegistration.cpp` owns the About, app menu, settings, and `NEW` panels. The history is a separate `PresetHistory` class over `PresetSession`. It keeps the documents of one session revision, and `PresetSession::restore` rejects a document from another revision. Thus a stale undo after `NEW` or `Open` cannot replace the new preset. `MASTER` writes the `Volume` parameter that Phase 3 already discovers, and the settings file keeps the level. Thus no preset byte and no host reload is needed. The settings modal works on the `juce::AudioDeviceManager` that `LiveAudio` already owns, so Solstice keeps one device path. The `NEW` chooser sends the existing New command, so the unsaved prompt stays in one place for Slice K. The `init Standard` template sets the Standard type with the existing root type plan. The Factory Library templates come from the `Preset Templates` folder, and `PresetSession::newFromTemplate` copies one with a new UUID and no path. `MASTER` reads its value text from the VST3 parameter through `HostSession::parameterText`. A readback of the Studio Player state shows one MPE layout for all inputs, so Solstice keeps one `MpeLayout` in the settings. `HostMidiRouter` takes its channel range from that layout, and `HostService` writes the five MPE parameters that the readback names. A device name decides nothing. An automatic layout from the MPE Configuration Message of a controller is a possible follow-up.

Tests: Check the single row at both scales with edits, a long preset name, and `Select VST3` visible. Check focus return and the `SAVE` slot in a clean preset. Check tab changes on the next frame. Check that undo and redo use the correct revision. Check that `MASTER` and reset leave preset bytes intact. View `shell-editor` beside 01, `dialog-about` beside 20, `menu-app` beside 21, `dialog-audio-midi` beside 22, `dialog-new-preset` beside 23, and `shell` beside the status examples in 24.

### Slice D: SYNTH

Branch `ui/eq2-synth`. Owner: Claude Opus 5.5. This slice owns the source sound strips, center panels, analyzer, and shared filter strips. It replaces the permanent slot list with a content selector. It uses the source header from B and the selectors from J. The Filter 1 type selector opens the tile grid of J in the measured Equator2 card. Equator2 did not show a Filter 2 panel in the capture, so the Filter 2 card is derived: it has the same offset from its strip. The first tile sits at the measured tile position, and the other tiles follow at the uniform tile steps of J. Equator2 puts its third column 120 px after the second, not 118 px, so that column is 2 px left of the measurement. This is inside the 2 px tolerance of the layout contract. A Sampler source shows its stored `Start Offset` and `Normalisation` as read-only controls. Every expanded source state shows the source filter.

Tests: Cover CP01–CP03 and CP07. Select Source 3 and check its center panel. Check the source row bounds and analyzer replacement. In Noise, check that pitch controls and content arrows are absent. View `page-synth` beside 01, the Noise and read-only states beside 13, and the analyzer beside 59.

### Slice E: ROUTING

Branch `ui/eq2-routing`. Owner: Claude Opus 5.5. This slice owns source sends, the four configuration diagrams, ring mod sends, and the filter and output row. It uses the source header from B and keeps each send bound to its existing field.

Tests: Check the send order, gain text, the display-only configuration tiles, and the off and modulated states. Edit a send and return to the same `SYNTH` source (CP14). View `page-routing` beside 02.

### Slice F: EFFECTS

Branch `ui/eq2-effects`. Owner: Claude Opus 5.5. This slice owns the chain header, input rail, slot lanes, and selected-slot inspector. It keeps one effect model for a slot toggle and the inspector power control.

Tests: Check six cards per lane at both scales. Select a slot and check its inspector without a preset edit (CP16). Check both power controls and the Bitcrusher control order. View `page-effects` and `page-effects-loaded` beside 14. Use 03 for the modal background.

### Slice G: Lower workspace

Branch `ui/eq2-lower-workspace`. Owner: Claude Opus 5.5. This slice owns the shared workspace behind the seam from B. It keeps macro models, tab and curve selections, and the Keytracking view in one place. It draws the Info panel frame and the `VOICE MODE` and `PRESET SLIDE MODE` readout at `tokens::canvas::info`. #63 shows control help over that panel from the shell and does not edit the panel or its readout. J supplies shared choice gestures, and I supplies connection edits.

Tests: Cover CP04–CP06, CP08, CP12–CP13, and CP15 in live panels. Check the mode readout in the Info panel. #63 Slice B covers the control help of CP09. Check that the faders and pad agree and that expansion keeps the footer in place. Select LFO 2 in a fixture with a known destination and check its highlight. Open the browser and check that the shared piano releases held notes. Compare the editor workspace with 01, 02, and 14. Compare the matrix with 11 and the other workspace states with 51–58.

### Slice H: GLOBAL modal

Branch `ui/eq2-global`. Owner: Claude Opus 5.5. This slice owns `GlobalPanel` and the explicit settings groups. It reuses the shell modal and the selectors from J.

Tests: Cover CP17 at both scales. Check row order, the voice menu, tempo and octave actions, `Poly` voice count, mono portamento, Escape, and focus return. View `page-global` beside 03 and `page-global-mono` beside 50.

### Slice I: Modulation pop-up

Branch `ui/eq2-mod-popup`. Owner: Claude Opus 5.5. This slice owns the destination modal, its layout, and its typed add, change, and delete requests. It consumes the context action from J. The modal reads its rows from the connection projection that the matrix and the destination ring share. The `SOURCE` selector, `ADD NEW CONNECTION`, and `DELETE` ship against fixture state only. In the app they stay disabled with a Help reason. The amount slider uses the existing weight plan. [#108](https://github.com/sabbour/solstice/issues/108) Slice F binds add and delete to the app after its Slices B and D supply the exact plans and app actions. This slice does not wait for #108 to build or to finish.

Tests: Cover CP10–CP11 with fixture state. Open the same destination from the pointer and the keyboard. In the fixture, open the source selector of the empty row, choose a category and then an instance, click `ADD NEW CONNECTION`, change the amount, and delete the connection. Check that `ADD NEW CONNECTION` stays disabled until an instance is chosen. Check that the matrix and ring fixtures show each change and that focus returns to the knob. In the app, check that add and delete stay disabled and emit no request, that an amount change writes through the weight plan, and that a stale or read-only state rejects the change. View `modulation-popup` beside 09. #108 tests byte preservation for add and delete.

[#260](https://github.com/sabbour/solstice/issues/260) adds the source mode of the same modal. In Equator2, a right-click on a Multi-mod or envelope tab opens the routes of that source, so the user can change where a source goes from the source. `OpenModulation` carries an optional source, and the shared state keeps it while the modal is open. The app projects the rows from the document connections of that source and the destination groups from the proven destination list. The modal reuses the card, the amount slider, and `DELETE`. It swaps the source column for a transfer function preview with `Edit` and the destination selector, and it shows a `CurveGraph` below the rows for the edited route. A node release writes through `PresetWiring::connectionNode`, which uses the existing node plans. A destination choice writes through `replaceConnection`. The same issue makes the outer-ring drag of a production `Knob` real: the knob sends a ring event in its outer band when the app gives it the amount of the active source, and the app turns it into the existing `RingDrag` action. Before this change, only the gallery fixture sent `RingDrag`.

Tests: In the UI contract, the source mode shows the source title and the destination selector, sends `Destination`, `Add` with the chosen destination, `Curve` on a node release, and `Delete`, and disables each edit in a read-only preset. The workspace tabs send `OpenModulation` with their source on a right-click and on Shift+F10. A ring drag on a knob sends the amount and keeps the knob value. In the app, a source route is added, moved to a new destination, given a new amount and node, saved, and opened again with the same row. `connectionNode` changes only the node bytes and rejects a stale revision and a missing node.

### Slice J: Shared gestures and choice labels

Branch `ui/eq2-control-gestures`. Owner: Claude Opus 5.5. This slice owns the value primitives, `ControlFactory`, and the selector menus. It emits a typed context request for a modulation target but does not own the modal. A right-click or Shift+F10 on a `Knob` sends a `ControlContextRequest` with the schema ID of the knob. The knob sends it only when its owner sets a context callback, so a knob that is not a modulation target does nothing. Slice I sets the callback, with `setControlContextCallback` for a factory knob, and sends `OpenModulation` when its modal exists. Until then the app sets no callback, because the shared state would hold an overlay that the shell cannot show.

Tests: Check known and unknown choice text, option order, and arrow steps at the ends. Check hover and drag text, wheel steps, and keyboard equivalents. Check that a click alone leaves the value unchanged. Exercise the existing document rules for reset, cancel, and commit. View `selector-menus` beside 12 and `values` beside 05.

### Slice K: Unsaved navigation

Branch `ui/eq2-unsaved-dialog`. Owner: Claude Opus 5.5. This slice owns the `Save`, `Discard`, and `Cancel` prompt and its typed result. The app applies that result to the pending action. `Save` waits for a successful write before navigation. Browser loads, the preset arrows, `NEW`, and `Open` share the prompt. File replacement keeps its separate confirmation.

Tests: Choose `Save` and check that navigation follows one successful write. Force a save error and check that the preset stays open with its edits. Choose `Discard` and check that navigation runs once without a write. Close or cancel and check that the preset stays open. View `preset-unsaved` beside the updated `08-preset-library-unsaved.png`.

### Slice L: Preset browser

Branch `ui/eq2-preset-browser`. Owner: Claude Opus 5.5. This slice owns the page layout and interaction with filter chips, list rows, playlists, details, and the audition piano. C opens the page. One click on a preset row requests a load, and K protects unsaved edits. #57 owns the scan, folder groups, version and edit policy, audition, and load or restore actions. The layout uses fixtures while #57 supplies the live model. The browser shows unavailable sources and engines without offering to load their files. The mode box takes its rectangle from `tokens::canvas`, because #63 shows browser help at the same place.

Tests: Check that one click loads a preset and that an edited preset prompts before the load. Check that Up and Down load the previous or next row, that the highlight stays on the loaded preset, that Enter on the loaded row does nothing, and that Escape closes the browser without restoring an earlier preset. With edits, check that each load first opens the unsaved dialog and that `Cancel` keeps the preset, its edits, and the highlight. Check unreadable and play-only states. View `page-preset-browser` beside 08, `page-preset-browser-read-error` beside 43, `page-preset-playlists` beside 44, and `page-preset-edit-playlist` beside 45. View `page-preset-read-only` beside `08-preset-library-read-only.png` and `page-preset-factory` beside 46 with #57.

### Slice M: SAVE AS

Branch `ui/eq2-save-as`. Owner: Claude Opus 5.5. This slice owns the overlay and `Save As` and `Update` states. The browser and this overlay use the same tag choice data from the #57 view models. It uses C for the opener. #57 owns the destination, replacement decision, file write, and refreshed library result. The app reuses the preset session for the new UUID and current document.

Tests: Check the tags and target from the view model. Cancel a replacement and check that the existing file stays intact. Force a save error and check that the draft stays open. Save a copy and check for the new name without `*`. View `preset-save-as` and `preset-save-as-update` beside `08-preset-library-save-as.png`.

## Not in this phase

The file format and V1 source editing limits stay with [Preset format](../specs/PRESET_FORMAT.md) and [Product](../../PRODUCT.md#capabilities-and-constraints). Soundpack installation stays with #7. #57 owns library file policy and I/O. #63 owns the control help in the Info panel, the tooltips, and F1, and it ships with this issue in milestone 0.1.0. #68 owns PRISM. The replica supplies the control labels and layout seams that these surfaces use.

## Open questions

The mock shows the effect preset load and save actions, and the global clock includes external input and tap tempo. Which effect preset files and external clock source must Solstice support in this issue? The UI shows unavailable actions in their disabled state until the app has a supported path.
