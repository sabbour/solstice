# Phase 2 design: reusable JUCE UI and all controls

Issue: #4. Product behavior: [EDITOR_UI.md](../specs/EDITOR_UI.md) and [SOUNDPACKS.md](../specs/SOUNDPACKS.md). UI structure: [ARCHITECTURE.md](../ARCHITECTURE.md#reusable-ui-component-structure). Visual system: [DESIGN.md](../../DESIGN.md). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#control-library).

## What this phase delivers

After onboarding, the user can open `SYNTH`, `ROUTING`, `EFFECTS`, and `INSTALL`, or open `GLOBAL` over the current page. The editor shows native JUCE controls for the visible fields in the preset format 2.0.11 schema. The user can change fixture values with the mouse or keyboard and see the unsaved marker. The component gallery shows the same controls in different states and at normal and narrow widths.

The app keeps edits and Soundpack actions in memory. Issue #5 adds sound, issue #6 connects controls to presets, and issue #7 connects the Soundpack workflow to files.

## Starting point

Onboarding already used `ActionButton`, `StatusBadge`, `SectionTile`, `ProgressBar`, `MessageBanner`, `TextLine`, and `PageLayout` from `src/ui`. `AppShell` showed one page and drew its focus ring, but it had no navigation. `src/app/Main.cpp` showed an `EditorPlaceholder` for `SYNTH`. `solstice_ui` linked only JUCE, with no dependency on `solstice_preset`.

`preset-schema/2.0.11.document.json` listed 458 fields. Each had the kind `observed-decimal`, the editability `read-only`, and a `rawDefault` from the `init MPE` fixture. The schema had no ranges, enums, units, display transforms, or dependencies between fields. `docs/specs/CONTROL_MATRIX.md` grouped the same IDs and raw values into 39 sections. At the start of Phase 2, no tool generated the matrix.

The editor mocks showed a page at about 1024 x 683 logical pixels. The existing `pageMaxWidth` of 832 px was for form pages such as onboarding. The editor needed more room for dense control groups and a way to fit them on a narrow screen.

## Choosing a control without guessing the format

The raw decimal defaults do not tell the UI which primitive to show. Ten fixture values are outside -1 to 1. They are `Source 3 Type`, `Source 6 Type`, `LFO 1` to `LFO 5 Wave Shape`, `Voice Count`, and `Multi-mod 1` and `2 Mode`. These values cannot use the same nominal range as a normalized knob.

`tools/schema/compile_controls.py` reads the schema and `CONTROL_MATRIX.md` at build time. It writes `ControlCatalog.cpp` to the build directory. It takes section membership from the matrix because an ID prefix does not always identify the section. For example, `Effect Routing Type` belongs to `Global`. The generator fails if the IDs or raw values differ or a `Parameters: N` count does not match its rows.

The generator uses a Python rule table that matches an exact ID or a suffix. The rules select the primitive and give it a range for the fixture:

| Kind | ID rule | Range and display |
| --- | --- | --- |
| `Toggle` | Suffix `Enabled`, `Mute`, `Solo`, or `Bypass`, or the exact ID `FMEnabled`. | 0 to 1. |
| `Stepper` | Integer choices such as `Type`, `Mode`, `Repeat Type`, `Wave Shape`, `Polarity`, `Voice Count`, `Octave Shift`, `Transpose`, `Coarse`, and `Quantise Resolution`. | The rule gives an integer range that contains the fixture value. The control shows an integer. |
| `Knob` | All other fields. | 0 to 1, or -1 to 1 for bipolar suffixes such as `Pan`, `Fine`, `Fine Tune`, and `Waveshaper Bias`. The control shows a raw decimal. |

If a fixture value falls outside its rule range, the generator stops. Knob and stepper ranges have `rangeKnown = false`. Phase 2 uses those ranges to operate the fixture controls. Enum labels such as `LP24`, units such as `Hz`, and real ranges need evidence. Issue #6 adds that evidence to the schema.

The generator also gives each field a placement. `Sampler` and `Granular` are out of scope for V1, so their fields get `Hidden` and do not appear in a composite. Other fields get `Primary` or `Advanced`. The rule table puts low-level fields such as `Slope`, `Pluck Off`, `Comb`, and `Waveshaper` fields in `Advanced`.

Placement controls where a field appears. It does not replace schema editability, which `ControlSpec` preserves. Phase 2 uses the fixture for edits. Issue #6 applies schema editability and keeps `read-only` fields in advanced views.

### The catalog contract

`src/ui/schema/ControlCatalog.h` gives the UI a typed catalog without a runtime dependency on the preset module:

```cpp
enum class ControlKind { Knob, Toggle, Stepper };
enum class ControlPlacement { Primary, Advanced, Hidden };
enum class Editability { Editable, ReadOnly, OutOfScope };

struct ControlSpec {
    std::string_view schemaId;
    std::string_view section;
    std::string_view label;
    ControlKind kind;
    ControlPlacement placement;
    Editability editability;
    double minimum, maximum;
    bool rangeKnown;
    double fixtureValue;
    std::string_view fixtureText;
};

const std::vector<ControlSpec>& controlCatalog();
const ControlSpec* findControl(std::string_view schemaId);
std::vector<const ControlSpec*> controlsInSection(std::string_view section);
```

Each entry keeps the native `PARAM` ID and the matrix section, such as `Source 3`. If the section is a prefix of the ID, the label drops it. The entry keeps `rawDefault` as both a parsed value and the original text for display. The catalog is static and any thread can read it. An unknown ID gives `nullptr`. An unknown section gives an empty list.

## Keeping gestures separate from committed values

A drag moves the control before the user decides to keep the value. The app owns the committed value so a reset or cancel does not leave two values to reconcile. A primitive receives a model and sends its gestures through one callback. Its owner sends a new model after an update.

`src/ui/components/ControlModel.h` defines the model and event:

```cpp
struct ControlModel {
    juce::String id;
    juce::String label;
    double value, minimum, maximum, defaultValue;
    juce::String valueText;
    juce::String exactText;
    juce::String unit;
    bool enabled, readOnly, invalid, busy, compact;
    juce::String errorText;
};

enum class ControlGesture { Preview, Commit, Cancel, Reset };
struct ControlEvent { juce::String id; ControlGesture gesture; double value; };
```

The model ID is a schema ID or automation ID. The label is both the visible label and the accessible name. If `valueText` is empty, the primitive formats the value. A tooltip shows the label and value. `exactText` keeps the full raw value in the tooltip and accessible value when the control rounds the visible text. JUCE input state gives the primitive its hover, focus, active, and selected states.

The primitive sends a different event for each kind of input:

| Input | Result |
| --- | --- |
| Drag and release | Send `Preview` during the drag and one `Commit` on release. |
| `Escape` during a drag | Send `Cancel` and restore the start value. |
| Double-click or `Delete` | Send `Reset` with `defaultValue`. |
| Arrow keys | Step the value and send `Commit`. With `Shift`, use a fine step. |
| Disabled, read-only, or busy control | Send no event. |

## Giving each control one place

The page layout follows the catalog. Each section has one owner composite. That composite uses `controlsInSection` and `ControlFactory` to make its controls, so it does not keep a second list of parameter IDs. Each visible catalog spec appears once, on a page or in `GlobalPanel`.

The page test uses these section owners:

| Sections | Composite | Page |
| --- | --- | --- |
| `Source 1` to `Source 6` | `SourceCard` | `SYNTH` |
| `Filter 1`, `Filter 2` | `FilterCard` | `SYNTH` |
| `Amp Envelope`, `Envelope 2` to `Envelope 5` | `EnvelopeEditor` | `SYNTH` |
| `LFO 1` to `LFO 5`, `Multi-mod 1`, `Multi-mod 2` | `LfoEditor` | `SYNTH` |
| `Math 1` to `Math 4` | `MathEditor` | `SYNTH` |
| `Macros` | `MacroPad` | `SYNTH` |
| `Routing` | `RoutingMatrix` | `ROUTING` |
| `Effect 1` to `Effect 12` | `EffectChain` | `EFFECTS` |
| `Global` | `GlobalSettings` | `GLOBAL` |

Some controls represent structure instead of one catalog value, so they use typed fixtures. `ModulationEditor` shows the modulation connection list and the five named 5D curves: Strike, Glide, Slide, Press, and Lift. `WavetableSlots` shows the source wavetable slots. `PianoKeytracking` shows four keytracking curves and the `C-2` to `C8` piano. `MacroPad` adds the macro descriptions and the X/Y pad.

## Fitting the pages and keeping onboarding intact

The editor uses the full page width instead of `pageMaxWidth`. `Tokens.h` and `DESIGN.md` gained the editor layout tokens together, including the minimum editor width and the narrow breakpoint. At narrow widths, the pages put the composites in one column and scroll vertically.

At a third of a 1024 px page, a `SourceCard` with 42 controls is more than 1500 px high. `SYNTH` puts the six source cards in two wider columns instead. Sources 1 to 3 go on the left and 4 to 6 go on the right. The analyzer and the wavetable slots for the selected source sit in the top row. `ROUTING` shows `RoutingMatrix`. The shared bottom workspace stays on `SYNTH` because each control has one page.

The composites on `INSTALL` need about half of a 1024 px page each. The page uses a 2 x 2 grid with the library and details on top and the presets and install target below. At the 1461 px editor canvas width, the grid put `PRESETS`, the package preview, and `Install Selected` below the visible area, and only a thin scroll bar showed that the page continued. Thus a page of 1440 px or wider uses three columns: the short library over the presets, the pack details, and the install target. The canvas then shows all four tiles with no scroll. A workflow page that is taller than its viewport also shows a fade at the bottom edge until the user scrolls to the end, so the user can see that more content is below. The [Soundpacks spec](../specs/SOUNDPACKS.md) describes the workflow that the page represents. Pack Import and Duplicate change in-memory fixture copies.

`AppShell` sends the selected tab to the app, which owns the pages and switches them. `GLOBAL` is a button after the tabs. It opens a modal over the current page and gives focus back to its opener on close.

The app keeps the fixture `EditorViewState` in `src/app`. A `Commit` or `Reset` updates that state and shows the unsaved marker. `Preview` and `Cancel` affect the control without changing the fixture. Phase 2 writes no `.equatorpreset` file and calls no VST3.

The new pages replace the `SYNTH` placeholder after onboarding. Startup and Continue use `app::canEnterEditor` so they make the same setup decision. If a target is unsupported or unpatched, the app keeps onboarding visible.

## Comparing controls at both widths

The app can show a control during a workflow. The gallery puts the same controls side by side so a contributor can compare states directly. It shows primitives and composites inside `AppShell` at normal and narrow widths. The gallery covers normal, hover, focus, disabled, read-only, invalid, busy, and compact states.

`tools/component-gallery` builds the non-production `solstice-component-gallery` GUI target. It links `solstice_ui` alone, so it runs without host, setup, preset, or Soundpack code. Each gallery slice adds a section file, such as `tools/component-gallery/ValueSection.cpp`. A section adds one line to the gallery list and one to CMake. Parallel slices rebase on `main` and resolve those registration lines before merge.

`tests/ui/GallerySnapshotTests.cpp` renders each section at normal and narrow widths into a `juce::SoftwareImageType` image. This avoids Direct2D, so the output does not depend on the GPU. The test compares each render with a committed PNG in `tests/ui/snapshots/` and allows a small per-pixel tolerance and a small count of different pixels. On a comparison failure, it writes the actual and difference images to the build directory.

If `SOLSTICE_UPDATE_SNAPSHOTS=1`, the test writes new golden PNGs. The UI change includes those PNGs. The editor pages have their own snapshots in `GallerySnapshotTests.cpp`, separate from the gallery sections. The narrow page snapshots use the minimum editor width.

## Build order

Slices A and B started together from `main`. Slice C needed the catalog and the value primitives. Slices D and E shared the model and gallery from B. That work let F, G, H, and I build composites in parallel before J put them on pages.

```text
A catalog + B values and gallery ──> C factory and curves
B ──> D workflow ──> I Soundpack composites
B ──> E routing and performance
C ──> G modulation composites
C + E ──> F source, filter, and macro composites
C + E ──> H routing, effects, and global composites
F + G + H + I ──> J pages
```

Each slice used one branch, one fresh worktree, and one pull request. The plan allowed ordered commits in a `gh stack` for a large slice. Header contracts and source comments follow `CONTRIBUTING.md`.

Each slice uses `./tools/dev.ps1 all -Preset x64-debug` for the build and tests. The review steps include a dehedge scan of changed docs, comments, UI strings, and pull request text. They also include a local review of the full diff before the pull request. Each UI pull request includes the gallery PNGs.

### Slice A: control catalog

A coding agent built the catalog in `src/ui/schema` and `tools/schema`. The CMake custom command for `compile_controls.py` follows the pattern in `src/preset/CMakeLists.txt`. `solstice_ui` gets `ControlCatalog.h` and the generated `ControlCatalog.cpp`. The build fails when the matrix and schema differ.

`tests/ui/ControlCatalogTests.cpp` checks the catalog inventory and rule boundaries:

- The catalog has 458 specs in schema order and 39 sections. `Source 1` has 42 specs.
- Each fixture value is inside its range. Each value outside -1 to 1 belongs to a `Stepper`.
- The generator puts `Sampler` and `Granular` fields in `Hidden`. Each `Enabled`, `Mute`, and `Solo` field is a `Toggle`.
- `findControl` returns `nullptr` for an unknown ID.

### Slice B: value primitives, gallery, and snapshots

A Claude Opus 5.5 agent built the value controls in `src/ui/components`, the gallery in `tools/component-gallery`, and the tests in `tests/ui`. This slice added `ControlModel.h`, `ValueSection`, and the snapshot test harness. It built `Knob`, `HorizontalSlider`, `VerticalSlider`, `Toggle`, `Checkbox`, `SegmentedSelector`, `ComboBox`, `NumberEditor`, `Stepper`, and `Tooltip`.

Where they fit, the primitives use `juce::Slider`, `juce::ToggleButton`, `juce::ComboBox`, and `juce::Label` editors. They draw through `SolsticeLookAndFeel` and `Tokens.h`. The tests cover preview, commit, cancel, reset, arrow-key steps, disabled input, accessible names, and the value section snapshots.

### Slice C: control factory and curve graphs

A Claude Opus 5.5 agent added `ControlFactory` in `src/ui/panels`. It makes the primitive for a `ControlSpec` kind and a `ControlModel`. The slice added `CurveGraph`, `EnvelopeGraph`, and `LfoGraph` in `src/ui/components`, and `GraphSection` in the gallery.

Each graph takes a typed model of points and sends typed node events. Arrow keys move the selected node, and `Tab` selects the next node. Tests cover the factory choice for each kind, node drag events, keyboard node movement, and the graph snapshots.

### Slice D: workflow primitives

A Claude Opus 5.5 agent added `TextField`, `TagInput`, `SearchField`, `FileSelector`, `PathField`, `IconButton`, `ValidationMessage`, `ListRow`, and `TabButton`. `FileSelector` sends a typed `BrowseRequested` action so the owner opens the dialog. `IconButton` draws fixed SVG icons from `assets/icons`.

The slice added `WorkflowSection` to the gallery. The tests cover text commit and cancel, tag addition and removal, list row selection and checkbox input, keyboard tab navigation, and the workflow snapshots.

### Slice E: routing and performance primitives

A Claude Opus 5.5 agent added `RoutingGraph`, `XyPad`, and `PianoKeyboard` and showed them in `PerformanceSection`. The keyboard spans MIDI notes 0 to 120. It follows ROLI note names and puts `C3` at note 60. Thus `C-2` is note 0 and `C8` is note 120.

Arrow keys move the routing cell, the X/Y point, or the selected key. `Space` toggles a cell or presses a key. Tests cover routing cell toggles, X/Y keyboard movement, piano note range and key hit tests, and the snapshots.

### Slice F: source, filter, and macro composites

A Claude Opus 5.5 agent added `SourceCard`, `FilterCard`, `MacroPad`, `WavetableSlots`, and `PianoKeytracking`. `SchemaControls` provides `SchemaControlGrid` and `AdvancedArea` for the generated controls. Label prefix rules put each group into a captioned grid with short labels from `ControlLabel`. A `Primary` `Toggle` or `Stepper` without a rule goes into the header grid.

`SourceParts` holds the slice events, the caption flow, and the waveform preview. `SectionTile::setSelected` draws each tile's selection outline, and `SectionTile::setModified` draws its modified marker. `SourceSection` brings the composites into the gallery. The tests cover one control for each visible spec, the correct schema ID on each control, absence of `Hidden` controls, and the snapshots.

### Slice G: modulation composites

A Claude Opus 5.5 agent added `EnvelopeEditor`, `LfoEditor`, `MathEditor`, and `ModulationEditor` with the generation and coverage rules from Slice F. `InstanceEditor` gives each instance of the three section editors a `SchemaControlGrid` and an `AdvancedArea`. It shows the selected instance, and the tallest instance sets the tile height.

An envelope graph node sends a `ControlEvent` for each schema field it changes. The LFO graph in the composite has no nodes because no schema field stores an LFO phase. `ModulationEditor` labels each 5D curve with its dimension name and hue. `ModulationSection` adds the composites to the gallery. The tests cover section coverage, instance selection and height, envelope events, LFO wave shape, and the 5D curve names and events.

### Slice H: routing, effects, and global composites

A Claude Opus 5.5 agent added `RoutingMatrix`, `EffectChain`, and `GlobalSettings` with the generation and coverage rules from Slice F. `SchemaControls` holds the shared control grid, advanced area, group tile, and tile row layout. `RoutingMatrix` derives the graph rows and columns from `<source> to <destination> Mixer Gain` labels. A cell without a gain field is unavailable. Slice E of the [Equator2 replica](equator2-replica.md) removed `RoutingMatrix`, because the `ROUTING` replica in `RoutingPage` replaced it and no app code used it.

`EffectChain` shows the type and state of 12 `Effect N Type` and `Effect N Enabled` pairs. The inspector shows the generated controls for the selected slot. `GlobalSettings` groups controls by words in their labels. The slice added `RoutingSection` to the gallery. The tests cover schema IDs on routing events and how slot selection changes the effect inspector.

### Slice I: Soundpack composites

A Claude Opus 5.5 agent added `PresetList`, `SoundpackLibrary`, and `InstallTarget` with typed fixture view models. Rows show draft, valid, invalid, selected, installing, installed, and failed states. `InstallSection` puts those states in the gallery. Tests cover batch selection, the search filter, MPE and Standard selection, validation text, and the snapshots.

### Slice J: editor pages and navigation

A Claude Opus 5.5 agent added tabs to `AppShell` and built `SynthPage`, `RoutingPage`, `EffectsPage`, `GlobalPanel`, and `InstallPage` in `src/ui/panels`. The pages and fixture `EditorViewState` replaced `EditorPlaceholder` in `src/app/Main.cpp`. This slice kept the onboarding route, added the editor layout tokens to `Tokens.h` and `DESIGN.md`, and added a Changeset.

The tests cover tab navigation by mouse and keyboard, focus return from the modal, the unsaved marker after a commit, and full catalog coverage. The page snapshots cover normal and narrow widths.

## Not in this phase

The analyzer on `SYNTH` is a static `display` well. Issue #5 adds the VST3 host and audible preview. Issue #6 adds control wiring, enum labels, units, real ranges, and editability enforcement. Issue #7 adds Soundpack persistence, validation logic, and installation.
