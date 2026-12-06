# Design: Tooltips and context help

Issue: [#63](https://github.com/sabbour/solstice/issues/63). Spec: [Help](../specs/HELP.md). Architecture: [Reusable UI component structure](../ARCHITECTURE.md#reusable-ui-component-structure). Visual contract: [Design system](../../DESIGN.md) and [mock gallery](../../.impeccable/mocks/README.md).

## What this phase delivers

You can pause on an unfamiliar control to find out what it does. Open **Help** to see how it works with nearby controls or what to do when it is unavailable. The Help strip uses its own space, so you can read an explanation and keep the control in view.

## Starting point

`Tooltip` already draws a token-styled, non-interactive bubble and exposes a tooltip role. `tooltipText` gives value controls a label, value, unit, and error. `Main.cpp` owns a `juce::TooltipWindow` with a 700 ms delay. Other controls supply their own strings, such as the VST3 badge detail. These paths tell us what the UI already knows, but they do not share the control's purpose or cover keyboard focus.

`AppShell` owns the top bar and tracks keyboard focus. It scrolls the focused control into view. The architecture reserves the status bar for the shell, but the shell does not draw it yet. A page supplies its content and does not draw window chrome.

`compile_controls.py` builds `ControlCatalog.cpp` from the schema and the control matrix. [Phase 4 Slice D](phase-4-preset-wiring.md#slice-d-editor-controls-and-document-actions) connects the descriptors from Phase 4 to real values and editability. Help uses those same descriptors and view states. The preset library (#57) owns play-only versions and its own controls.

Solstice follows Equator2's screens, sections, control order, labels, value text, units, and interactions in the Solstice visual system. Separate screen capture work records the exact Equator2 layout and labels in [`EDITOR_UI.md`](../specs/EDITOR_UI.md). Issue #63 uses that record and adds help without changing the control order or actions.

## Keep control facts and descriptions together

The editor and help must agree on such details as the switch from Hz to kHz. Copied numbers in prose give the same control two sources of truth. Extend `tools/schema/compile_controls.py` to produce a static help catalog in the existing generated source. The compiler joins the Phase 4 schema, captured labels, and `src/ui/schema/help-descriptions.json` by stable ID. Add the layout spec and description file to the existing CMake generator dependencies.

Help has two sources for Equator2 names. `EDITOR_UI.md` supplies the screen, section, and control labels. The generator reads the captured ID and label table from that spec. [`FIELD_VALUES.md`](../specs/FIELD_VALUES.md) supplies the choice labels and value formats through the Phase 4 schema.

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

`value` and the domain carry formatted text from the same view model that draws the control. `summary` serves the tooltip, and `detail` gives related controls and tips for the strip. A notice names a typed state such as factory read-only, play-only version, unsupported field, disabled dependency, live performance, or invalid input.

The owner that sets the state supplies its reason and next action. The app supplies session and host reasons. The panel supplies reasons for its own UI states, such as an unselected row. For a play-only version, the view shows the stored value if it lacks a verified display format. If a field also lacks edit support, its notice explains why a writable copy leaves it read-only.

Primitives keep a copy of their help model. Existing typed props carry it to value controls and workflow controls. `AppShell` reads it from a small help-target interface on the nearest owning component. A selector's nested editor and its popup choices resolve to the same owner, with choice-specific help where the app owns the row. Graph nodes, routing cells, and piano keys use their hit or focus target within the composite. They share the composite description and add the current node, path, note, or gesture context.

A disabled editing child keeps a named, focusable help target in its parent. The parent exposes the unavailable state and accepts no edit actions. Use the same approach for read-only values and status badges that need explanation. This gives keyboard and screen reader users the reason without making an unavailable action appear operable. When a state changes, keep the same help ID and update the model.

## Let the shell show help without taking focus

`AppShell` owns one `Tooltip` and the delay on the JUCE message thread. Remove the production `juce::TooltipWindow` from `Main.cpp` so two timers cannot show two bubbles. `Tooltip` takes the short text from `HelpModel` and uses the existing theme to wrap it at the 240 px width token. The bubble never takes focus or intercepts clicks.

The shell tries positions beside the target within the active surface. It rejects a position that intersects the visible bounds of any interactive component, including the target, its neighbors, and the **Help** toggle. Disabled controls with help targets count too. If no position fits, the shell hides the bubble and leaves the topic in the strip. Layout changes or scrolling cause the shell to check the position again.

Reuse the shell focus listener after it scrolls the target into view. Add a mouse listener for the active shell surface. On motion, use hit testing and the owning help target so disabled children can still resolve to the parent. The shell keeps safe component pointers for hover and focus. It resolves the live model just before it shows the tooltip or updates the strip. The delay belongs to the target and current surface. Reset it on a target change and clear it when the target hides, the surface changes, or the window loses activation. This prevents stale text from appearing over a new page or modal.

Pointer down hides the bubble before a drag begins. Keep the drag topic until release or cancel, including lost capture. Then resolve the active target and start a fresh delay. The input path classifies help events without emitting an edit, piano, or host action. Escape first goes to active edit cancellation. If no edit handles it and the bubble is visible, Escape dismisses the bubble. Otherwise Escape follows the existing dialog behavior.

Reserve the status bar at the bottom of the shell and put the **Help** toggle there. The bar and the strip form the Help footer. When open, the strip uses space above the bar and shrinks the page viewport. Use `Tokens.h` for space, size, color, and text styles. Wrap the text at narrow widths and let longer help scroll within a bounded area.

An app modal covers the shell, so a footer behind it would be out of reach. `AppShell` owns a modal overlay that draws the scrim and contains the modal content and the same Help footer as siblings. Move the footer into the overlay when the modal opens. The app keeps ownership of the modal content. The overlay reserves space for the footer before it lays out the content, so neither covers the other.

The overlay owns the focus trap instead of the modal content. Tab and Shift+Tab move between the modal controls and the footer and stay inside the overlay. The page behind it cannot receive input, accessibility focus, or supply a help target. When the modal closes, the shell moves the footer back and restores focus to the opener.

The shell handles plain F1 on the active app surface and uses the same toggle action as the button. If focus is on a control, F1 leaves it there. If focus is in help when it closes, return it to the prior visible control or the **Help** toggle. Keep the topic while the pointer or focus is in the strip or on the toggle. Reset it to the new page or modal topic on navigation. The **Help** toggle has its own tooltip and accessible name without replacing the strip topic.

`Main.cpp` reads the `ui.helpOpen` setting through `ApplicationProperties` before it shows the first page. If the key is absent, it starts with the strip closed. The shell receives the initial state and emits a typed visibility change for the toggle or F1. The app saves each change through the existing settings store. The shell does not read or write settings.

Put the explanation on the control's JUCE accessibility description and keep its existing role, value, and error text. Mark the visual `Tooltip` inaccessible and remove its tooltip-role handler so the screen reader does not read the same text again. Expose the strip as a named, keyboard-reachable region. Announce its topic once when the strip opens or receives focus. Topic changes from hover, control focus, or edits update the text without a strip announcement.

## Build order

```text
Phase 4 Slice D (#6) + Equator2 layout and labels
    └──> A catalog ──> B shell and primitive ──> C editor and workflows

C editor and workflows + Phase 4 Slices F and G (#6) + Preset library (#57)
    └──> D live and library integration
```

Implementation starts after Phase 4 Slice D merges, because both changes touch the editor controls. Slice A also waits for the separate Equator2 capture task to record the exact labels in `EDITOR_UI.md`. Slices A to C use fixture states while the piano, app wiring, and preset library finish. Slice D attaches help to those live surfaces. Each slice has its own branch, worktree, and pull request.

### Slice A: Help catalog

Branch `schema/help-catalog`. Add the description file and extend `compile_controls.py`. Generate parameter help from the Phase 4 descriptors and the exact labels in the updated editor interface spec. Keep workflow and page prose in the same file.

Generator tests fail on a missing label or description, an ambiguous match, and an unknown reference ID. A UI test compares the title and related-control text with captured labels. The format test checks exact strings from [Field values](../specs/FIELD_VALUES.md). It uses literal expectations so an error in the shared formatter cannot pass both sides of the test. These cases cover boundaries and intermediate values:

| Field | Stored value → expected text |
| --- | --- |
| `Filter 1 Cutoff` | `0` → `20 Hz`, `0.5` → `548 Hz`, `0.6` → `1.1 kHz`, `1` → `15.0 kHz` |
| `Source 1 Coarse` | `-1` → `-48`, `-0.5` → `-24`, `1` → `48` |
| `LFO 1 BPM Sync Enabled` | `0` → `Off`, `0.5` → `On`, `1` → `On` |
| `LFO 1 Wave Shape` | `0` → `Square`, `3` → `Sine`, `6` → `Random SH` |

Separate cases cover an unknown display conversion and a mode with no confirmed display range. The help model shows the stored value and omits the unconfirmed display facts.

### Slice B: Shell help and tooltip primitive

Branch `ui/help-shell`. A Claude Opus 5.5 agent builds the strip, target tracking, tooltip, and accessibility wiring. Replace the production hover window and add a gallery fixture for closed help, open help, and a keyboard tooltip.

Shell tests drive the delay without waiting for wall time. They cover pointer and focus selection, Escape, F1, and drag release or cancel. A pending tooltip cannot show after replacement of its page or control. A placement test covers a clear spot and a dense row with no clear spot. It checks that no visible bubble overlaps an interactive component.

The modal test tabs from the dialog to Help and back in both directions, then closes the dialog and checks the restored focus. The accessibility test checks that the visual bubble stays out of the accessibility tree. It counts strip announcements on open and focus, with none on topic changes. The narrow gallery shows the focused control and the strip together. Update `05-control-library.png` and the gallery snapshots for these states.

### Slice C: Editor and workflow help

Branch `ui/help-surfaces`. A Claude Opus 5.5 agent adds help to the generated editor controls and the app-owned structural controls, pages, and workflow surfaces. Use fixtures for factory, play-only, unavailable, and invalid states. Map actual page and control IDs rather than matching display labels.

The UI test walks every page, tab, advanced group, and app dialog. It opens selectors and exercises conditional states. Each visible control's stable ID must resolve to its catalog entry, with a nonempty summary and detail. A page topic does not satisfy a control lookup. An unavailable control must also have the notice for its state, with a reason and the next action if one exists. A separate test checks that reading the accessible description sends no action.

Update `.impeccable/mocks/01-synth.png` for the cutoff topic and `02-routing.png` for page help. Update `03-effects-global.png` for help within the GLOBAL modal and `00-onboarding.png` for disabled Continue. Show Install help in `04-install-patch.png` and the shell badges and workflow items in `07-workflow-controls.png`. Record the new regions and states in the mock gallery and manifest.

### Slice D: Live and library integration

Branch `app/help-integration`. Map the current preset, audition state, and unavailable reasons to help notices in the app. Connect the Help toggle to app settings. A Claude Opus 5.5 agent connects the piano and preset library UI targets and updates their mock states. Add a Changeset.

The app tests open a factory format 2.0.11 preset, make an editable copy, and open a play-only version. The descriptions change with the action availability. Moving a macro leaves preset bytes and the unsaved state intact. Help interactions also leave the host state and gesture actions unchanged. Repeat UI coverage with the library rows, Save As, and the piano. On Windows, use Narrator to read a value, a disabled reason, and a page topic, then return to editing.

A settings test starts without a saved choice and checks that the strip is closed. It toggles help open, recreates the app with the same settings, and checks that the strip opens. Then it repeats the test with help closed.

Update `01-synth.png` and `06-structural-controls.png` for the piano gesture topic. Update `08-preset-library.png`, `08-preset-library-read-only.png`, `08-preset-library-save-as.png`, and `08-preset-library-unsaved.png` for library, play-only, and save help. Add the matching fixture states to the gallery.

## Not in this phase

This phase explains the controls that Solstice provides. Separate editor work owns the Equator2 layout and interaction match. Phase 4 and #57 own editability, file writes, and audition behavior. Issue #7 owns the installation workflow. When a later change adds a control, the same help coverage applies to it. Windows file dialogs keep their own help.

Searchable manuals, guided tours, and an online help service are separate work. This phase uses the control and page already in front of the user.
