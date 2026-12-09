# Design: Tooltips and context help

Issue: [#63](https://github.com/sabbour/solstice/issues/63). Spec: [Help](../specs/HELP.md). Architecture: [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure). Visual contract: [Design system](../../DESIGN.md) and [mock gallery](../../.impeccable/mocks/README.md#help). Layout: [Equator2 layout replica](equator2-replica.md) (#66).

## What this phase delivers

You can point at an unfamiliar control and read what it does in the Info panel at the bottom left of the editor, as in Equator2. After a short pause, a tooltip next to the control gives its value, its range, and the effect at each end. Press F1 to move into the Info panel and read the full topic, including why a control is unavailable and what to do next. INSTALL and onboarding show the same help in a strip at the bottom of the page.

Help ships with the Equator2 layout replica in milestone 0.1.0. It uses the measured canvas of #66 and does not move or resize any panel.

## Starting point

`Tooltip` draws a token-styled, non-interactive bubble and exposes a tooltip role. `tooltipText` gives value controls a label, value, unit, and error. Other controls supply their own strings, such as the VST3 badge detail. These paths show what the UI already knows, but they do not share the control's purpose or cover keyboard focus.

[#66 Slice B](equator2-replica.md#slice-b-fixed-editor-canvas) put the editor on one 1461 × 972 canvas that one transform scales. `AppShell` lays out the top bar, the page, the lower workspace, the modal, the menus, and the tooltips on that canvas. The page viewport and the width breakpoints are gone. `Main.cpp` makes a `juce::TooltipWindow` with a 700 ms delay and the canvas as its parent component, so tooltips draw at the canvas scale. A test helper rejects a tooltip or menu on the desktop while the editor shows. INSTALL and onboarding keep their own layout inside the canvas page area.

The architecture reserved a status bar at the bottom of the shell, and the first help design put a Help footer there. That footer took height from the page viewport. The fixed canvas has no page viewport, and each editor rectangle comes from the [Equator2 geometry](../specs/EDITOR_UI.md#equator2-geometry). A footer pushes the lower workspace off its measured place.

Equator2 already has a place for control help. The Info panel at `(4, 891, 247, 77)` shows `VOICE MODE` and `PRESET SLIDE MODE`. When the pointer is on a control, the panel shows the help text of that control. When the pointer leaves, the mode values come back ([CP09](../specs/EDITOR_UI.md#cross-panel-interactions)). `tokens::canvas::info` holds that rectangle. [#66 Slice G](equator2-replica.md#slice-g-lower-workspace) builds the Info panel with its mode readout. In the preset browser, the mode box at `(1109, 766, 351, 112)` shows the same two values.

`compile_controls.py` builds `ControlCatalog.cpp` from the schema and the control matrix. Phase 4 connected the descriptors to real values and editability. `tools/ui/compile_layout_contract.py` reads the control tables of [`EDITOR_UI.md`](../specs/EDITOR_UI.md) into the layout fixture. The preset library (#57) owns play-only versions and its own controls.

## Keep control facts and descriptions together

The editor and help must agree on such details as the switch from Hz to kHz. Copied numbers in prose give the same control two sources of truth. Extend `tools/schema/compile_controls.py` to produce a static help catalog in the existing generated source. The compiler joins the Phase 4 schema, captured labels, and `src/ui/schema/help-descriptions.json` by stable ID. Add the layout spec and description file to the existing CMake generator dependencies.

Help has two sources for Equator2 names. `EDITOR_UI.md` supplies the screen, section, and control labels. The compiler imports the table reader of `compile_layout_contract.py` for those labels, so one parser reads the spec. [`FIELD_VALUES.md`](../specs/FIELD_VALUES.md) supplies the choice labels and value formats through the Phase 4 schema.

The editor and help use the same display label. Help resolves references to related controls by ID, so the description file cannot give a control a second name. Solstice actions use their existing labels.

`FIELD_VALUES.md` also documents the numeric facts that Phase 4 puts in the schema. Help reads the value facts through the schema, not through a second parser for Markdown. The description file supplies a short family explanation and field text for purpose, endpoint meanings, and related controls or tips. Repeated slots can share a field description within a family. The compiler expands those entries to exact schema IDs, with an exact override for a field with different behavior. The file also holds entries for app surfaces, structural controls, and pages, keyed by their stable UI IDs.

The view uses the same formatter for the current value and known endpoints as the editor. It passes the active mode and dependencies to the formatter. For example, a synced LFO shows a range from its sync mode when that range is known. Value text keeps the documented precision and suffix. If the format omits a known unit, the prose gives it separately. A selector takes its available choices from the current editor model.

The catalog selects the cutoff explanation for the known filter type. If the type is unknown, it gives the general cutoff description. For an unknown conversion, the view passes a labeled raw token and omits the corresponding display facts.

The compiler reports the failing ID for missing labels or descriptions on primary and advanced schema controls. It also rejects duplicate or ambiguous matches and unknown schema IDs in overrides or related-control references. At runtime the catalog lives for the process lifetime. Structural controls supply their own typed facts, such as the name of a routing destination. A UI coverage test visits the actual visible controls, because a complete parameter catalog does not cover a menu, a graph, or a file action.

## Give the view one help model

The app already knows why an action is unavailable. It passes that reason with the rest of the view state. A component must not infer a preset version from a label or ask the host whether it is ready. The help model belongs in `ui`, alongside the control models. Its shape is:

```text
HelpModel = { id, title, summary, detail, value?, domain?, notices }
HelpDomain = Endpoints { min, max, lowEffect?, highEffect? } | Choices { labels }
HelpNotice = { kind, reason, nextActionText? }
```

`value` and the domain carry formatted text from the same view model that draws the control. The tooltip uses the title, `value`, the notices, `summary`, and the domain. The notices come before `summary`, so a pointer over an unavailable control, such as the VST3 Error badge in mock 24, shows the reason and the next action first. The Info panel uses the title, the notices, `summary`, and `detail`. A notice names a typed state such as factory read-only, play-only version, unsupported field, disabled dependency, live performance, or invalid input.

The owner that sets the state supplies its reason and next action. The app supplies session and host reasons. The panel supplies reasons for its own UI states, such as an unselected row. For a play-only version, the view shows the stored value if it lacks a verified display format. If a field also lacks edit support, its notice explains why a writable copy leaves it read-only.

Primitives keep a copy of their help model. Existing typed props carry it to value controls and workflow controls. `AppShell` reads it from a small help-target interface on the nearest owning component. A selector's nested editor and its popup choices resolve to the same owner, with choice-specific help where the app owns the row. Graph nodes, routing cells, and piano keys use their hit or focus target within the composite. They share the composite description and add the current node, path, note, or gesture context.

A disabled editing child keeps a named help target in its parent. The parent exposes the unavailable state and accepts no edit actions. Use the same approach for read-only values and status badges that need explanation. This gives keyboard and screen reader users the reason without making an unavailable action appear operable. When a state changes, keep the same help ID and update the model.

## Show help where Equator2 shows it

The topic goes into a measured place that already exists, so help adds no band and moves no panel. `AppShell` owns one `HelpView` on the canvas. It is a read-only, scrollable text area that draws the title, the notices, the summary, and the detail of one `HelpModel` with the editor density tokens. The shell puts it at the place of the current surface:

| Surface | Help place | Idle content |
| --- | --- | --- |
| `SYNTH`, `ROUTING`, `EFFECTS` | Info panel, `tokens::canvas::info` | Slice G mode readout |
| Editor overlays: `GLOBAL`, modulation pop-up, unsaved dialog, About, settings, New preset, selector panels | Info panel, above the scrim | Slice G mode readout under the scrim |
| `SAVE AS` | Info panel, above the scrim | Readout of the surface under `SAVE AS` |
| Preset browser | Mode box of `PRESET INFO`, `tokens::canvas` rectangle from #66 L | Browser mode readout |
| `INSTALL`, onboarding | Help strip at the bottom of the page area | Page topic |

In the editor, `HelpView` sits on top of the Info panel at the same rectangle and draws the same panel frame. With a topic, it shows. Without a topic, it hides and the mode readout of Slice G shows. Slice G keeps sole ownership of the Info panel and its readout, and #63 does not edit them. The layout contract finds the `Control help` row of the `Footer/Info` region in `HelpView`.

An editor overlay draws a scrim over the whole canvas. None of the measured overlay cards covers the Info panel rectangle. The shell keeps `HelpView` above the scrim, so a topic from a `GLOBAL` control stays readable. A modal card that intersects `HelpView` is a layout error, and the coverage test fails on it.

`SAVE AS` opens over the editor or over the preset browser. Its measured rows end at y 878, so the Info panel rectangle stays clear in both cases, and `HelpView` uses it. Over the editor, the idle content is the Slice G readout under the scrim. Over the browser, the audition piano is under the scrim at that place. A `HelpView` with a topic covers about 22 low keys of that piano. The scrim already blocks the piano, so no input is lost.

The preset browser replaces the lower workspace, and its audition piano covers the Info panel rectangle. The browser mode box shows the same two mode values as the Info panel. It is the browser's equivalent place. The mode box is a fixed measured rectangle, so the shell takes it from the `tokens::canvas` rectangle that #66 L adds for it. This is a Solstice rule. The Equator2 record does not show what the browser mode box does on hover.

INSTALL and onboarding do not follow Equator2 geometry. They keep their own layout inside the canvas page area. The shell gives them a Help strip with the Info panel height at the bottom of that area and lays out the page above it. This takes height only from those two pages. With no control target, the strip shows the page topic, so a first-time user sees what the page is for.

Help stays on at all times, as the Info panel does in Equator2. The first design needed a Help toggle and a saved `ui.helpOpen` setting because the strip took space when it was open. The Info panel takes no extra space, so the toggle, the setting, and the status bar go away. F1 takes the role of the toggle for the keyboard.

## Track the pointer and focus without taking focus

The topic comes from the pointer first and from keyboard focus second. Add a mouse listener on the canvas. On motion, hit testing finds the owning help target, so a disabled child resolves to its parent. A focus change from the keyboard also selects a topic. A click that moves focus does not. Equator2 restores the mode readout when the pointer leaves a control. A clicked control keeps focus after the pointer leaves it. If a click selects a topic, the readout does not come back. If the pointer leaves a control, the topic goes to the keyboard-focused control. If there is none, the idle content shows.

`globalFocusChanged` does not tell the shell what caused a focus change, and JUCE reports most moves as direct. The shell decides from its own facts. It ignores a focus change that follows a pointer press on the canvas. It also ignores the focus moves that it makes itself: modal open, modal close, the return from F1, and a page change. Each other focus change comes from the keyboard. Thus a mouse user who opens `GLOBAL` and closes it with `X` sees the mode readout again.

The Info panel updates at once on a target change. It covers nothing, so a delay gives no benefit. While an overlay is open, only its controls supply a topic. While the pointer is over `HelpView`, the topic stays.

The shell keeps safe component pointers for hover and focus. It resolves the live model just before it shows the tooltip or updates `HelpView`. On a page change, overlay change, or loss of window activation, the shell clears the topic and any pending tooltip. This prevents stale text from a former page or modal.

F1 pins the current topic and moves keyboard focus into `HelpView`. With no control target, it pins the topic of the current page or overlay. In `HelpView`, the arrow keys, Page Up, and Page Down scroll the text. F1 or Escape returns focus to the control that had it and releases the pin. If that control is gone, focus goes to the opener of the current overlay or to the selected page tab. While an overlay is open, Tab and Shift+Tab stay inside the overlay, and F1 is the only path into `HelpView`. `HelpView` is not in the Tab order, so the editor Tab order stays the same as the layout contract.

Pointer down hides the tooltip before a drag begins. The topic stays on the drag target until release or cancel, including lost capture. Then the shell resolves the active target and starts a fresh tooltip delay. The input path classifies help events without emitting an edit, piano, or host action. Escape first goes to active edit cancellation. If `HelpView` has focus, Escape returns focus to the control. Otherwise Escape hides a visible tooltip and also follows the existing overlay behavior. One Escape still closes `GLOBAL` or the browser while a keyboard tooltip shows.

## Show tooltips on the canvas

Slice B of #66 made the tooltip a canvas child, and that rule stays. The `juce::TooltipWindow` follows only the mouse, reads a plain string, and runs its own timer. It cannot show a tooltip for keyboard focus or read a `HelpModel`. With a second timer in the shell, two bubbles can compete. Replace the `TooltipWindow` in `Main.cpp` with one `Tooltip` that `AppShell` owns as the top child of the canvas. The canvas transform scales it, as before. Update the #66 test helper to find this tooltip and keep its canvas checks.

The shell owns the 700 ms delay on the JUCE message thread. The delay belongs to the target and the current surface. A target change resets it. `Tooltip` wraps the text at the 240 px width token in canvas px. The bubble never takes focus or intercepts clicks.

Today several controls set plain tooltip text through `juce::TooltipClient`. Examples are the VST3 error detail, the field errors of `TextField`, `FileSelector`, and `TagInput`, the value primitives, `PianoKeyboard`, `RoutingGraph`, and `XyPad`. If Slice B only removes the `TooltipWindow`, that text disappears until each C slice adds a help model. If a target has no help model, the shell tooltip shows the `getTooltip()` text of the hit component. Each C slice then replaces that text with a help model for its controls.

The first design rejected each position that covered any interactive control and hid the bubble when no position fit. On the measured canvas, controls sit close together, and that rule hides most tooltips. The topic is always in the Info panel now, and the tooltip is a short addition. The shell tries positions below, above, right of, and left of the target, inside the canvas bounds. It rejects a position that covers the target, the focused control, or `HelpView`. The bubble can cover a neighbor. It does not intercept the pointer, and pointer down hides it, so the neighbor still gets the click. If no position fits, the shell hides the bubble.

## Read help with a screen reader

Put the explanation on the control's JUCE accessibility description and keep its existing role, value, and error text. Mark the visual `Tooltip` inaccessible and remove its tooltip-role handler, so the screen reader does not read the same text again. Expose `HelpView` and the workflow Help strip as a named `Help` region. When F1 moves focus into it, the screen reader announces the topic once. Topic changes from hover, control focus, or edits update the text without an announcement. Labels and state text carry the meaning, so color is never the only cue.

## Build order

#63 ships with #66 in milestone 0.1.0. Each #63 slice starts after the #66 slices that own its files, so two branches never edit the same file at the same time. A Claude Opus 5.5 agent owns each UI slice.

```text
A Catalog (starts now)

#66 N + #66 C + #66 G ──> B Shell help and tooltip

A + B ──> C-workflow
A + B + #66 J ──> C-controls
A + B + #66 C ──> C-top-bar
A + B + #66 D ──> C-synth
A + B + #66 E ──> C-routing
A + B + #66 F ──> C-effects
A + B + #66 G ──> C-workspace
A + B + #66 H ──> C-global
A + B + #66 I ──> C-mod-popup
A + B + #66 K ──> C-unsaved

C-* + #57 F + #66 L + #66 M ──> D Live and library integration
```

Slice A reads only the schema and the spec tables, so it can start at once. Slice B changes `AppShell`, and #66 C changes the top bar in the same file. B also needs the shared focus state of #66 N and the Info panel of #66 G. Each C slice adds help to the controls that one #66 slice built. It starts after that #66 slice merges. If that #66 pull request is still open, stack the C pull request on its branch with `gh stack`. Slice D needs the live library model of #57 F and the browser and `SAVE AS` layouts of #66 L and M.

Each #63 slice edits only the files in this table. B adds the `Help` registration pair once, in the same way that #66 Slice B added the other pairs. After B, no #63 slice edits `Main.cpp`, `GallerySections.cpp`, `EditorRegistration.h`, `GalleryRegistration.h`, or the central source lists.

| Slice | Branch | Owner | Files it edits |
| --- | --- | --- | --- |
| A | `schema/help-catalog` | Schema agent | `tools/schema/compile_controls.py`, `src/ui/schema/help-descriptions.json`, the generated catalog, generator tests |
| B | `ui/help-shell` | Claude Opus 5.5 | `AppShell`, `Tooltip`, new `HelpView`, `Main.cpp`, new `src/app/editor/HelpRegistration.cpp` and `tools/component-gallery/editor/HelpRegistration.cpp`, one line each in the registration headers, `GallerySections.cpp`, the source lists, and the inputs of `compile_layout_contract.py`, help tests |
| C-controls | `ui/help-controls` | Claude Opus 5.5 | `ControlFactory`, value primitives, gallery `GesturesRegistration.cpp` |
| C-top-bar | `ui/help-top-bar` | Claude Opus 5.5 | Top bar views, `TopBarRegistration.cpp` pair |
| C-synth | `ui/help-synth` | Claude Opus 5.5 | `SYNTH` composites, `SynthRegistration.cpp` pair |
| C-routing | `ui/help-routing` | Claude Opus 5.5 | `ROUTING` composites, `RoutingRegistration.cpp` pair |
| C-effects | `ui/help-effects` | Claude Opus 5.5 | `EFFECTS` composites, `EffectsRegistration.cpp` pair |
| C-workspace | `ui/help-workspace` | Claude Opus 5.5 | Lower workspace composites, `WorkspaceRegistration.cpp` pair |
| C-global | `ui/help-global` | Claude Opus 5.5 | `GlobalPanel`, `GlobalRegistration.cpp` pair |
| C-mod-popup | `ui/help-mod-popup` | Claude Opus 5.5 | Modulation pop-up, `ModulationPopupRegistration.cpp` pair |
| C-unsaved | `ui/help-unsaved` | Claude Opus 5.5 | Unsaved dialog, `UnsavedRegistration.cpp` pair |
| C-workflow | `ui/help-workflow` | Claude Opus 5.5 | `InstallPage`, onboarding page, `HelpRegistration.cpp` pair |
| D | `app/help-integration` | Claude Opus 5.5 | Browser and `SAVE AS` views, `PresetBrowserRegistration.cpp` and `SaveAsRegistration.cpp` pairs, app help notices in the app `HelpRegistration.cpp` |

B adds a help coverage test with a list of surfaces that do not have help yet, one line for each surface. Each C slice and D remove their lines. The list can only shrink, and #63 ends with an empty list. Each slice has its own fresh worktree and pull request. B, each C slice, and D add a Changeset.

### Slice A: Help catalog

Branch `schema/help-catalog`. Add the description file and extend `compile_controls.py`. Generate parameter help from the Phase 4 descriptors and the exact labels in the editor interface spec. Keep workflow and page prose in the same file.

Generator tests fail on a missing label or description, an ambiguous match, and an unknown reference ID. A UI test compares the title and related-control text with captured labels. The format test checks exact strings from [Field values](../specs/FIELD_VALUES.md). It uses literal expectations so an error in the shared formatter cannot pass both sides of the test. These cases cover boundaries and intermediate values:

| Field | Stored value → expected text |
| --- | --- |
| `Filter 1 Cutoff` | `0` → `20 Hz`, `0.5` → `548 Hz`, `0.6` → `1.1 kHz`, `1` → `15.0 kHz` |
| `Source 1 Coarse` | `-1` → `-48`, `-0.5` → `-24`, `1` → `48` |
| `LFO 1 BPM Sync Enabled` | `0` → `Off`, `0.5` → `On`, `1` → `On` |
| `LFO 1 Wave Shape` | `0` → `Square`, `3` → `Sine`, `6` → `Random SH` |

Separate cases cover an unknown display conversion and a mode with no confirmed display range. The help model shows the stored value and omits the unconfirmed display facts.

### Slice B: Shell help and tooltip primitive

Branch `ui/help-shell`. This slice adds `HelpModel`, the help-target interface, `HelpView`, the shell tooltip with its `getTooltip()` fallback, the topic tracking, F1, and the accessibility wiring. It removes the `TooltipWindow` from `Main.cpp`. It updates the editor canvas and app shell text in `ARCHITECTURE.md`. Gallery fixtures use fixture help models in the gallery `HelpRegistration.cpp`.

Shell tests drive the delay without wall time. They cover pointer and keyboard topics and check that a click-focused control does not keep the topic. They check that the Info panel shows a topic at once and that the mode readout returns when the pointer and keyboard focus leave (CP09). They cover F1 in and out, Escape order, and drag release or cancel. A pending tooltip cannot show after its page, overlay, or control goes away.

The placement test runs at 100% and 75%. The tooltip is a canvas child, stays inside the canvas, and covers neither its target, the focused control, nor `HelpView`. A target at the canvas corner hides the bubble when no position fits. The overlay test opens a `GLOBAL` fixture, presses F1, checks that `HelpView` is above the scrim and has focus, and presses F1 to return to the same control. Tab never leaves the overlay. The workflow test lays out INSTALL and onboarding fixtures on the fixed canvas at 100% and 75% and checks that each page ends above the Help strip. A fallback test points at a control with plain tooltip text and no help model and checks that the bubble shows that text. A focus test opens a `GLOBAL` fixture with a click, closes it with `X`, and checks that the mode readout shows.

The accessibility test checks that the bubble stays out of the accessibility tree. It counts one announcement on F1 and none on topic changes. B adds `HELP.md` to the inputs of `compile_layout_contract.py` and registers the `Control help` row of the `Footer/Info` region with `HelpView` as its container. Add the snapshots `help-control` and `help-page-topic` at canvas size and 75%, and `help-workflow` at 1024 and 600 px.

### Slice C: Editor and workflow help

Each C slice adds help to the surfaces of one #66 slice. It maps actual page and control IDs to catalog entries, not display labels. It uses fixtures for factory, play-only, unavailable, and invalid states. C-controls gives generated controls their help models through `ControlFactory`. The page slices add help targets to structural controls, page topics, and the reasons that their panels own. C-workflow covers INSTALL, the crop modal, and onboarding.

The help coverage test walks each surface of the slice. It opens selectors and exercises conditional states. Each visible control's stable ID must resolve to its catalog entry, with a nonempty summary and detail. A page topic does not satisfy a control lookup. An unavailable control must also have the notice for its state, with a reason and the next action if one exists. A separate test checks that reading the accessible description sends no action.

Each slice compares its snapshots with the help mocks of its surface. C-synth uses the cutoff topic in `01-synth.png` and the read-only source in `13-source-expanded.png`. C-routing uses the page topic in `02-routing.png`. C-global uses `03-effects-global.png`. C-workspace uses the piano gesture topic in `06-structural-controls.png`. C-top-bar uses the VST3 error tooltip in `24-vst3-states.png`. C-workflow uses `00-onboarding.png`, `40-onboarding-recovery.png`, `04-install-patch.png`, and `07-workflow-controls.png`.

### Slice D: Live and library integration

Branch `app/help-integration`. Map the current preset, audition state, and unavailable reasons to help notices in the app. Connect the piano, the preset library, and `SAVE AS` targets. Show browser help at the mode box rectangle that #66 L puts in `tokens::canvas`.

The app tests open a factory format 2.0.11 preset, make an editable copy, and open a play-only version. The descriptions change with the action availability. Moving a macro leaves preset bytes and the unsaved state intact. Help interactions also leave the host state and gesture actions unchanged. Repeat the coverage test with the library rows, `SAVE AS`, and the piano. In the browser, point at a row and check that the mode box shows its help and that the mode values return. On Windows, use Narrator to read a value, a disabled reason, and a page topic, then return to editing.

Update `08-preset-library.png`, `08-preset-library-read-only.png`, `08-preset-library-save-as.png`, `08-preset-library-unsaved.png`, and `46-factory-readonly.png` for library, play-only, and save help. Add the matching fixture states to the gallery.

## Not in this phase

This phase explains the controls that Solstice provides. #66 owns the Equator2 layout and interaction match, including the Info panel frame and its mode readout. Phase 4 and #57 own editability, file writes, and audition behavior. Issue #7 owns the installation workflow. When a later change adds a control, the same help coverage applies to it. Windows file dialogs keep their own help.

Searchable manuals, guided tours, and an online help service are separate work. This phase uses the control and page already in front of the user.
