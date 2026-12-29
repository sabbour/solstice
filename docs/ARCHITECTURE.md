# Solstice Architecture

## Goal

Solstice is one Windows JUCE 8 desktop application. It keeps the preset format, UI, audio host, binary setup, filesystem transactions, and Soundpack workflow in separate modules with one-way dependencies. This separation keeps the editor testable without ROLI software and keeps native-platform work out of the UI.

## Module map

```text
src/
  app/         desktop composition root, startup, onboarding, install, desktop devices
  editor/      shared editor controller, preset session, library, registrations, EditorView
  plugin/      Solstice VST3 processor, state codec, plug-in editor window
  ui/          views, theme, generated controls, component gallery
  preset/      exact preset format 2.0.11 parser, schema, edit plans, canonical emitter
  prism/       pure native matching algorithms and bounded optimization
  host/        audio devices, MIDI, VST3 adapter, and state reload
  synth/       original Solstice DSP, runtime preset compiler, and source assets
  setup/       EXE/VST3 readiness and transactional patch coordinator
  soundpacks/  multi-pack workspace, validation, manifests, install and recovery
  win/         Windows Known Folders, paths, identity, durable file operations

tests/
  preset/      format, schema, preservation, UUID and generation tests
  prism/       deterministic matching and optimization tests
  ui/          component snapshots and interaction tests
  host/         fake-host tests and real-host probes
  synth/        deterministic render, voice, source, route, modulation, and effect tests
  setup/        hash, backup, failure and recovery tests
  soundpacks/  manifests, collisions, batch install and journal recovery
```

## Dependency rules

- `app` depends on all feature modules. Feature modules do not depend on `app`.
- `editor` depends on `ui`, `preset`, `synth`, and `win`. The desktop application and the Solstice VST3 both compose it, so the two products show one editor. It reaches the sound through `EditorEngine` and the window and files through `EditorPlatform`. [Solstice VST3 design](design/solstice-vst3.md#share-one-editor) defines both.
- `plugin` depends on `editor`, `ui`, `synth`, `preset`, and `win`. It never links `app`, `host`, `setup`, or `soundpacks`.
- `ui` consumes typed view models and emits typed actions. It does not open files, run patch scripts, or call the VST3 directly.
- `preset` depends only on the C++ standard library and generated schema data. It knows nothing about JUCE, Windows paths, or VST3.
- `prism` owns reusable native matching algorithms and depends only on the C++ standard library. It receives objective values and never renders audio or edits presets.
- `host` depends on JUCE Audio, `synth`, and small `win` utilities. It never parses editor text.
- `synth` depends on JUCE Audio, `preset`, and small `win` path utilities. It never writes files. The audio callback never parses the preset or resolves assets.
- `setup` and `soundpacks` own their own recovery journals. Do not create a generic transaction framework for two different operations.
- `win` owns filesystem details and never knows Equator2 concepts.

## Patch implementation boundary

The Solstice application does not invoke PowerShell. The `setup` module implements hash inspection, PE mapping, patch planning, backup creation, atomic replacement, pair journaling, pair rollback, and restart recovery directly in C++.

Package a separate native setup helper for protected-file work. Solstice itself stays unelevated and sends the minimum patch request. The helper independently revalidates both target paths, hashes, backup state, journal state, and expected patch table. It receives no trusted readiness object from the UI. The editor and helper share one generated compatibility table so `host` and `setup` cannot drift to different hashes. The helper owns the protected journal and never overwrites an unexpected hash.

## Shared contracts

### Preset editing

```text
parse(bytes) -> PresetDocument
plan(document, edit) -> EditPlan
apply(document, plan) -> PresetDocument
emit(model, version, uuid) -> PresetDocument
```

`PresetDocument` holds immutable bytes, typed values, diagnostics, byte spans, and a revision. `EditPlan` stores source revision, expected bytes, offsets, and replacements. Apply rejects overlap and stale revisions, splices from the highest offset, and reparses once.

### UI state

```text
ControlSpec + ViewState -> native JUCE Component
User event -> UiAction
```

`ControlSpec` comes from the generated schema. Components are stateless over typed props where practical. Domain views own presentation state only. Application services own files, plugin state, and install jobs.

The desktop and Solstice VST3 share the [matrix inspector](specs/EDITOR_UI.md#inspect-routes-in-mod-matrix), [MPE connections modal](specs/EDITOR_UI.md#connect-an-mpe-gesture) and transfer function card in the core editor. On the message thread, `editor` builds one ordered route model from the session document. `LowerWorkspace`, `ModulationPopup` and destination rings use projections of that model. `WorkspaceView` retains the matrix search, collapsed groups, draft and focus separately from the active source in `EditorPanelState`.

`ui` sends typed actions for the [original connection](design/route-curve-compatibility.md#share-the-matrix-and-transfer-card). `editor/PresetWiring` checks the revision and both endpoints before it applies the preset plan through the shared session. The `synth` worker compiles the result. The [shared transfer curve](design/route-curve-compatibility.md#use-the-same-curve-for-the-graph-and-the-sound) supplies both the editor trace and native playback.

### VST3 host

```text
loadPlugin(path) -> HostSession
PresetToStateAdapter.build(presetDocument) -> PluginStateBlob
reload(revision, PluginStateBlob) -> HostResult
readState() -> PluginStateBlob
setMacro(id, value) -> HostResult
processMidi(event) -> audio
```

The `preset` module never creates a VST3 state object. A separate `host/PresetStateAdapter` depends on the typed preset model and the observed VST3 state contract, then produces an opaque blob. The host receives only that blob.

The adapter suspends and drains processing before full-state reload. Macro parameters update live. Revision IDs prevent stale callbacks from reporting old sound state as current.

`app/HostService` owns `HostSession`, `PresetReload`, and `LiveAudio`. It checks the patched VST3 hash, then loads the canonical init preset. The service changes the top-bar status from Loading to Ready or Error. `PresetReload` waits for stable state on the app timer. `LiveAudio` then connects the session to the default output and MIDI inputs.

### Audio engines

```text
compile(preset, assets) -> RuntimePreset
prepare(runtimePreset)
swap(runtimePreset)
processBlock(audio, midi)
snapshot() -> SourceFeedback
```

`app` selects the ROLI Studio Player VST3 engine or the Solstice synth engine. `host/LiveAudio` owns audio devices and MIDI, so both engines use one live processing path. The VST3 adapter keeps `PresetStateAdapter`, plugin state readback, and parameter discovery. `synth` owns the original processor and its runtime compiler.

`host/LiveAudioEngine` gives both engines the same prepare, process, reset, and release boundary. `HostService` compiles native candidates with `LocalAssetResolver` on a worker. ROLI preset reloads use a candidate `HostSession`. The live callback adopts at most one candidate at block entry. The control thread retires the old engine only after the callback acknowledges that generation.

`host/LivePreview` plays one prepared clip once or in a loop, such as a PRISM A/B render or one PRISM note, over the device output after the live engine processes its block. The engine keeps its MIDI and held notes, so live sound comes back when the clip stops. The clip gets the gain of the user output level, because the live engine applied that level before the clip replaced its block. The callback acknowledges each command, and the control thread frees a clip only after that acknowledgement.

Compilation, file reads, and asset decoding run off the audio thread. `RuntimePreset` owns copied values and route tables. The processor copies the configuration and owns its voices and buffers. The asset owner keeps the borrowed decoded data alive and unchanged until the processor stops and is destroyed. The native adapter splits variable host blocks into chunks of at most 512 frames and rebases each MIDI offset for its chunk. The audio callback processes MIDI and buffers without allocation or file access. The active engine keeps its current runtime state until the next compile completes. A failed compile, load, prepare, or swap leaves that state and the audio output active. A preset replacement releases held notes and blocks new MIDI until the candidate becomes active. A live settings edit can keep its notes across the swap.

The VST3 engine and the Solstice engine share no proprietary implementation. The VST3 state remains opaque compatibility data. The Solstice engine implements the behavior that [Solstice synth engine](specs/SYNTH_ENGINE.md) defines from controlled exports and audio observations.

### Native performance

The desktop application and Solstice VST3 share the [performance view](specs/PERFORMANCE.md#high-fidelity-performance-view) in the main editor. The shared `editor` sends settings and live values through `EditorEngine`. Each instrument instance owns its `PerformanceConfig` independently of its editor window and preset bytes. Both products pass the same typed inputs to `synth` through `PresetProcessorAdapter`.

The [performance design](design/performance-layers.md) puts one `MidiTransformer` in `PresetProcessor` before voice allocation and `SourceProcessor`. The audio thread advances three independent layer clocks from sample offsets and tempo. The worker compiles `MacroRoute` records in the existing modulation table and typed `RuntimeEffectChain` settings for `EffectRack`. The four performance pads keep their assignments separate from the twelve preset slots. The processor owns all mutable voice and rack state. A rejected candidate leaves the accepted processor active.

The desktop `host` owns optional Studio Player comparison and fallback. The native players share no runtime dependency on that plug-in.

The desktop passes its MPE layout to the native engine and queues editor MIDI separately from device MIDI. The adapter marks local notes and merges them at block entry, as it does in the plug-in. The desktop keeps the MIDI collector for the optional Studio Player engine.

### Onboarding

```text
inspect() -> SetupReport
applyPair(report, consent) -> SetupResult
recoverPair(journal) -> SetupResult
```

Setup treats EXE and VST3 as one patch transaction. It preflights both targets and backups, writes recovery state before replacement, verifies both output hashes, and restores both originals on failure.

### Soundpacks

```text
PackDraft -> BatchPreview -> InstallSnapshot -> PackResult[]
```

Each pack has a stable workspace ID independent of display name. Batch install freezes draft revisions and file digests, validates once after confirmation, stages complete packs, journals each rename, and recovers interrupted replacements on restart.

`app` maps the Soundpack results to `ui` models and owns the file choosers. `soundpacks` owns workspace writes, package plans, and per-pack recovery. It uses `preset` to read or edit preset bytes and `win` for native file operations. The Soundpack worker uses normal Windows access and never calls the setup helper.

`app/SoundpackController` connects `INSTALL`, the crop modal, and the batch confirmation to the module. It owns two worker threads. The workspace worker owns the `DraftStore`, the draft writes, the My presets scan, image reads, and batch planning. The install worker runs startup recovery and install jobs. Thus a draft edit can run while an install job runs. Each worker releases the asset pins that it holds. Setup readiness, folder creation, install, and recovery use the same resolved root, `%PUBLIC%\Documents\ROLI\Soundpacks`.

`app` also embeds the default Soundpack covers from `assets/soundpack-covers/` as private binary data. **New** selects one cover on the message thread and passes its bytes to `DraftStore::createWithCover`, so `soundpacks` stays free of JUCE.

## Reusable UI component structure

**App shell and tokens.** Every screen is a page inside `src/ui/shell/AppShell`. The shell draws the top bar, the focus ring, and later the status bar. A page does not draw window chrome. A form page such as onboarding uses `PageHeader` and `pageBodyBounds` from `src/ui/components/PageLayout.h` for its title and content column. Panels and components read colors, type roles, spacing, radii, and control sizes only from `src/ui/theme/Tokens.h`. They contain no raw colors and no fixed pixel values. `Tokens.h` and `DESIGN.md` hold the same values.

**Editor navigation.** After onboarding, the top bar shows the `SYNTH`, `ROUTING`, `EFFECTS`, `SEABOARD`, and `INSTALL` tabs, the `GLOBAL` button, the preset name, `SAVE`, `SAVE AS`, `NEW`, the VST3 status badge, and the menu button at the far right. `AppShell::setDocument` sets the preset name, which gains a trailing `*` while the preset has unsaved edits. `SAVE` shows only while the preset has edits and supports Save. The menu has the `Open` command. The shell sends `NEW`, `SAVE`, `SAVE AS`, and `Open` as a typed `DocumentCommand`, and the app owns the files and dialogs. `AppShell::setHostStatus` sets the badge. In the `Error` state, a `Select VST3` button shows after the badge and sends a typed callback. On the fixed editor canvas, the top bar is one row. In the flow mode of the gallery, if the top bar items and the wordmark do not fit in one row, the preset name and the file buttons move to a second row, so every action stays visible at the minimum width. The shell hides the wordmark only if the first row still does not fit beside it. While onboarding shows, the shell hides the navigation items and the VST3 status. `AppShell::setProfile(ShellProfile::Plugin)` gives the Solstice VST3 top bar: `INSTALL` hides and keeps its empty slot, the badge names the engine, `Retry` replaces `Select VST3`, and the menu item reads `MIDI Settings…`. The plug-in item opens `MidiSettingsPanel`, and the application item opens `app/DesktopAudioSettings`. The shell sends the selected tab through a typed callback. The app owns the pages and changes the page. Left and Right move between the tabs. Only the selected tab is in the Tab order, so Tab moves from it into the page. `GLOBAL` opens `GlobalPanel` through `AppShell::showModal`. The panel covers the canvas and keeps the focus in its card. Escape or Close sends a close request, and `AppShell::closeModal` gives the focus back to the opener.

**Editor canvas.** In the app, `AppShell` lays out the top bar, the page, the lower workspace, the modal, and each menu and tooltip on one canvas of 1461 × 972 logical px. A JUCE `AffineTransform` scales the canvas to the smaller of the two client-to-canvas ratios, and the shell centers it in the window token. `editor/EditorScale` holds the scale rule of both products: `canvasFitScale` gives the scale at which the canvas fits a free area, and `restoredCanvasScale` holds a stored scale between 68% and 200% and inside the fit scale. `app/MainWindowSetup` reads the monitor work area and the frame, keeps the client at the canvas ratio, and gives the shell its minimum scale, the fit scale held between 68% and 75%. On a display too small for 68%, the window fills the work area and the canvas scrolls. The plug-in window `plugin/SolsticeAudioProcessorEditor` keeps the 1461 to 972 ratio and the 68% floor with the JUCE resize limits. It stores its scale in the processor, and plug-in state version 2 keeps that scale with the open document, so a project opens the window at the same size. Menus use `popupMenuOptions` or the `ComboBox` options of the look and feel, so they open as canvas children. `AppShell` owns one `Tooltip` as the top child of the canvas, so the app has no `juce::TooltipWindow`. The tooltip shows 700 ms after the pointer or the keyboard focus stops on a control. It reads the `HelpModel` of the nearest `HelpTarget`, or the `getTooltip()` text when the control has no model. The shell also owns one `HelpView`. In the editor and its overlays, `HelpView` covers the Info panel above the scrim. In the preset browser, it uses the mode box. On INSTALL and onboarding, it is the Help strip at the bottom of the page area. The pointer selects the topic first, and keyboard focus selects it second. A click focus selects no topic. F1 pins the topic and moves the focus into `HelpView`, and F1 or Escape gives the focus back. The editor sets the page and dialog topics in `src/editor/registrations/HelpRegistration.cpp`. The component gallery and the workflow snapshots use the flow mode of the shell, which fills the window at scale 1.

**Editor pages.** `SynthPage`, `RoutingPage`, and `EffectsPage` in `src/ui/panels` fill the top panel of the canvas. One `LowerWorkspace` follows the three pages under it. It holds `MACROS`, the modulation tabs with `MOD PANELS` or `MOD MATRIX`, the Math and Random tabs, the envelope group, the LFO and Multi-mod group, the Info panel with the voice and slide mode readout, and the Keytracking curve on the piano note axis. Each panel and control sits at its rectangle from `tokens::canvas` and `tokens::canvas::lower`, the measured Equator2 geometry. There is no width breakpoint and no scroll in a workspace panel, except the `MOD MATRIX` rows. The shared selections come from `EditorPanelState`. `WorkspaceView` holds the choices that only the workspace reads, for example the fader layout and the `STANDARD` curves. `InstallPage` keeps the workflow layout of `WorkflowPage`: a vertical `juce::Viewport` and one column below the narrow breakpoint token. Each visible catalog spec has one control on one page, in the workspace, or in `GlobalPanel`. `SeaboardPage` is the page of the `SEABOARD` tab. It has no workspace. It owns its octave range and one `SeaboardSurface`, and it draws the light stage and the instrument body from tokens. Its preset selector is a `ComboBox` that gets the rows of the preset arrows as `SeaboardPresetsModel` and sends `LoadPreset`. `registerPresetBrowser` builds both from one row list, so the arrows and the selector always agree, and it loads a choice in the same way as a browser load. The page and the surface keep the static art in two cached child images, so a feedback tick repaints only the marks.

**Editor slice registration.** Each UI slice of the [Equator2 replica](design/equator2-replica.md) owns one file in `src/editor/registrations/` and one in `tools/component-gallery/editor/`. `EditorController::attach` and `GallerySections.cpp` call the registrations in a fixed order. The editor registration gets `EditorParts`, the editor views, the `EditorEngine`, and the `EditorPlatform` callbacks, and can add model updates. The gallery registration adds sections and fixtures. An empty registration has no effect. A page owns presentation state, for example the selected source and the open advanced areas. It sends each edit to the app. The app keeps the Phase 2 fixture state in `src/app/EditorViewState`. A `Commit` or a `Reset` changes the state and shows the unsaved marker. A `Preview` changes only the control. Phase 2 writes no preset and calls no plugin.

**Shared editor selection.** The replica pages do not keep their own selections. `ui::EditorPanelState` in `src/ui/panels/EditorPanelState.h` holds the selected source or the analyzer, the envelope, LFO, and curve tabs, the Math or Random tab, the active modulation source, the expanded workspace panel, the effect slot, the page, the overlay and its opener, and the focused and pointed controls. A view sends a typed `EditorPanelAction`. `applyPanelAction` changes the state and returns an `EditorRequest` for the work that the app must do: a preset edit, a connection edit, a live macro, or a note. The state never writes the preset and never calls the host, so a selection alone does not mark the preset unsaved and does not reload the plugin. The rule set follows the [cross-panel table](specs/EDITOR_UI.md#cross-panel-interactions). For example, a click that selects a powered-off source requests `Source N Enabled` on, and a page change keeps every selection. `registerPanelState` puts the state in `EditorParts::panel` and sets `EditorParts::panelAction`. That function sends a preset edit to `PresetWiring`, a macro or note to `HostService`, and then refreshes the views. A connection edit stays without effect until the structural plans of #108 exist. The state follows the page and the modal that the shell shows, and a desktop focus listener reports the focused control. `AppShell::setPage` gives the focus to the selected tab when the focused control leaves with its page. The `panel-state` gallery section drives the same state with fixture panels, and `tests/ui/CrossPanelTests.cpp` checks CP01 to CP17 through it.

**Control states.** `makeControlModel` gives each generated control its state from the descriptor and a `FieldValue`. An editable field shows its display text and unit from `ControlValue` and accepts input. A read-only field shows its raw token in the read-only state. A field whose dependency does not hold, or a field of a preset that accepts no edits, shows its raw token in the disabled state. The help of a locked preset gives the factory read-only or play-only reason and no dependency reason. A disabled control stays focusable, so keyboard and screen reader users can read its help. A field with choices resolves its stored value to the choice label before the edit state applies, so the editable, read-only, and disabled states show the same label. A stored value that matches no choice shows the stored token, and the selector selects no choice. The edit state comes only from the descriptor and the field. `makeControl` gives a field with choices a `ComboBox` selector with the generated choices in field order, and each choice sends its stored value. An integer without choices keeps its `Stepper`. A read-only `Stepper` shows no step buttons. An entry that the edit path rejects shows the invalid state. `documentControlValues` projects a document into one `FieldValue` for each catalog field, and `SchemaControlGrid` hides the control of a field that the document does not have. A control sends a `ControlEvent` with its schema ID and raw value: `Preview` during a drag, `Commit` on release or for a key or wheel step, `Cancel` on Escape, and `Reset` on Alt+click of a knob or on Delete. A knob with a context callback sends a `ControlContextRequest` for a right-click or Shift+F10. The owner of a modulation target sets the callback and opens the pop-up. The macro dials, the macro faders, and the X/Y pad send `MacroAction` to `LowerWorkspace::setMacroCallback`. These live values never edit the document. If the host is unavailable, `LiveMacros::available` disables the live controls.

Primitive controls live in `src/ui/components`:

- `Knob`, `HorizontalSlider`, `VerticalSlider`
- `Toggle`, `Checkbox`, `SegmentedSelector`, `ComboBox`, `ChoiceMenu`, `SelectorPopup`
- `NumberEditor`, `Stepper`, `TextField`, `SearchField`, `TagInput`, `FileSelector`, `PathField`
- `IconButton`, `ActionButton`, `StatusBadge`, `Tooltip`
- `ValidationMessage`, `SectionTile`, `ListRow`, `TabButton`, `ProgressBar`, `ScrollPanel`
- `CurveGraph`, `EnvelopeGraph`, `LfoGraph`, `RoutingGraph`

`ComboBox` opens its choices in a `ChoiceMenu` that a `SelectorPopup` puts on the canvas next to the box: a text list, the filter type tiles, or the LFO waveform buttons. A click outside the menu closes it and goes nowhere else. `IconButton` and `ValidationMessage` draw fixed SVG icons from `assets/icons`. Each icon is a 24 px square in black. The theme replaces black with a token color. `FileSelector` and `PathField` send `BrowseRequested`. The owner opens the dialog.

Domain composites live in `src/ui/panels`: `SourceCard`, `SourcePanel`, `FilterCard`, `EnvelopeEditor`, `LfoEditor`, `ModulationEditor`, `EffectChain`, `MacroPad`, `GlobalSettings`, `PianoKeytracking`, `LowerWorkspace`, `PresetList`, `SoundpackLibrary`, and `InstallTarget`.

Use composition and typed props. Avoid deep component inheritance. Each control exposes stable `schemaId`, accessibility description, focus behavior, disabled/error state, unit or enum, and reset behavior.

The non-production `solstice-component-gallery` target renders normal, hover, focus, disabled, error, compact, and loading states. CI takes deterministic snapshots from this gallery.

## Runtime threading

- Main/message thread: UI, host state, plugin scan and load, file-dialog results, current preset reads, parsing, edits, writes, and the preset reload timer. JUCE creates VST3 instances on this thread.
- `HostService` checks each reload revision on the message thread.
- A 30 Hz feedback timer runs on the message thread while an editor page with the lower workspace or the `SEABOARD` page shows. Each tick sends the piano notes and the live macros to `LowerWorkspace`, and the same piano notes to the preset browser and `SeaboardPage`. On the SYNTH page, each tick also sends the live output traces to `SynthPage`. A tick with no change does no UI work: it rebuilds no model, does no layout, and requests no repaint. A full page model update takes about 200 milliseconds in a Release build under x64 emulation, so a timer must never send one.
- Live output: the audio callback mixes the output to mono into a fixed ring of 2048 samples. Each 512 samples, it publishes a copy through a lock-free triple buffer. `HostService::outputSnapshot` reads the latest copy on the message thread, and `app/LiveOutputView` turns it into the waveform and spectrum traces there. The audio thread does no analysis.
- Background jobs: hashing, the preset library folder scan, and Soundpack workspace I/O, validation, staging, install, and recovery. `HostService` hashes the VST3 binary in its one-job pool. `SoundpackController` uses one workspace worker and one install worker.
- Audio thread: the JUCE player calls plugin processing and MIDI only. Solstice does not allocate, lock, parse, hash, or touch UI from this callback. It only measures the output peak and copies the live output samples into preallocated buffers.
- Use revision-tagged asynchronous results. Ignore stale results after navigation or document replacement.

## Testing and CI

Windows x64 CI runs the build and the tests that use project fixtures. The `realhost` tests use local ROLI installations and record acceptance on that machine. The [Phase 6 design](design/phase-6-ci-release.md#record-host-acceptance-locally) describes the two test paths. [Testing and proof](TESTING.md) explains each test layer, the audio comparison rules, and when an issue closes.

- Preset: byte-identical no-op, one-span edits, deterministic generation, invalid input, UUID lifecycle, structural transitions.
- UI: descriptor coverage, component gallery snapshots, keyboard and pointer tests, narrow layout checks.
- Host: fake-adapter unit tests, same-instance state reload, fixed offline MIDI render, failure-state behavior.
- Setup: missing/busy/unsupported targets, mismatched backups, second-target failure, restart recovery.
- Soundpacks: copied workspace, duplicate UUID rewrite, cross-pack collisions, immutable snapshots, crash injection around each rename.

## Documentation system

- `README.md`: user entry point and build commands.
- `docs/specs/`: what the product must do. [`README.md`](specs/README.md) lists each spec and the phase that builds it. A new spec starts from [`TEMPLATE.md`](specs/TEMPLATE.md).
  - `ONBOARDING.md`: first launch, binary patching, and folder setup.
  - `EDITOR_UI.md`: the editor pages, the shell, and the visual system.
  - `VST3_HOST.md`: hosting ROLI Studio Player and live audio.
  - [PERFORMANCE.md](specs/PERFORMANCE.md): shared native note tools, macros and effects.
  - `MPE_PIANO.md`: the Keytracking piano as an MPE instrument.
  - `PRESET_EDITING.md`: open, edit, and save Equator2 presets.
  - `PRESET_LIBRARY.md`: find and play Equator2 factory presets and your own presets.
  - `PRESET_FORMAT.md`: exact format and compatibility method.
  - `SOUNDPACKS.md`: the Soundpack workspace and install.
  - `SOUNDPACK_FORMAT.md`: Soundpack manifest and folder layout.
  - `CONTROL_MATRIX.md`: complete observed control inventory.
- `docs/design/`: how each phase is built. One design per phase issue, written before the work starts from [`TEMPLATE.md`](design/TEMPLATE.md).
- `docs/ARCHITECTURE.md`: ownership, dependencies, contracts, threading, and long-lived decisions.
- `docs/TESTING.md`: test layers, audio proof rules, evidence storage, and issue close rules.
- `docs/VERSIONING.md`: version source and release naming.
- `CONTRIBUTING.md`: build, test, and change process.
- `AGENTS.md`: source-of-truth rules for coding agents.
- `.github/copilot-instructions.md`: short pointer to `AGENTS.md`.

Keep code comments focused on non-obvious format, state, or recovery behavior. Public headers document ownership, thread, and failure contracts.
