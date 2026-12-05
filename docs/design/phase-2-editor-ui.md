# Phase 2 design: reusable JUCE UI and all controls

Issue: #4. Product behavior: [`SPEC.md` Phase 2](../specs/SPEC.md#phase-2-unwired-editor-ui). UI structure: [`ARCHITECTURE.md`](../ARCHITECTURE.md#reusable-ui-component-structure). Visual system: [`DESIGN.md`](../../DESIGN.md). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#control-library).

## Facts that drive the design

- `preset-schema/2.0.11.document.json` has 458 fields.
- Each field has the kind `observed-decimal` and the editability `read-only`.
- No field has a range, an enum, a unit, a display transform, or a dependency.
- Each field has a `rawDefault` value from the `init MPE` fixture.
- `docs/specs/CONTROL_MATRIX.md` groups the 458 fields into 39 sections. Its IDs and raw values equal the schema. No tool generates it.
- An ID prefix does not always give the section. For example, `Effect Routing Type` is in `Global`.
- Ten fixture values are outside -1 to 1: `Source 3 Type`, `Source 6 Type`, `LFO 1` to `LFO 5 Wave Shape`, `Voice Count`, and `Multi-mod 1` and `2 Mode`.
- `src/ui` has the onboarding primitives: `ActionButton`, `StatusBadge`, `SectionTile`, `ProgressBar`, `MessageBanner`, `TextLine`, and `PageLayout`.
- `AppShell` shows one page and draws the focus ring. It has no page navigation.
- `src/app/Main.cpp` shows an `EditorPlaceholder` page for `SYNTH`.
- `solstice_ui` links only JUCE. It does not link `solstice_preset`.
- The mocks show the editor at about 1024 x 683 logical pixels. `pageMaxWidth` (832 px) is for form pages such as onboarding.

## Decisions

### Control kind comes from an ID rule table in the generator

The schema has no types. A build-time generator gives each field a control kind.

- `tools/schema/compile_controls.py` reads the schema and `CONTROL_MATRIX.md`. It writes `ControlCatalog.cpp` into the build directory.
- The generator reads section membership from the matrix tables.
- The generator fails when the matrix IDs, raw values, or `Parameters: N` counts differ from the schema.
- The rule table is in the Python script. Each rule matches an ID suffix or an exact ID.
- `Toggle`: suffixes `Enabled`, `Mute`, `Solo`, and `Bypass`, and the ID `FMEnabled`. Range 0 to 1.
- `Stepper`: integer choices. Examples are `Type`, `Mode`, `Repeat Type`, `Wave Shape`, `Polarity`, `Voice Count`, `Octave Shift`, `Transpose`, `Coarse`, and `Quantise Resolution`. Each rule gives an integer range that contains the fixture value.
- `Knob`: all other fields. The range is 0 to 1, or -1 to 1 for bipolar suffixes such as `Pan`, `Fine`, `Fine Tune`, and `Waveshaper Bias`.
- A knob range is nominal. The spec marks it with `rangeKnown = false`. The knob shows the raw decimal value.
- The generator fails when a fixture value is outside the range of its rule.

Enum labels such as `LP24`, units such as `Hz`, and real ranges need evidence. Issue #6 adds them to the schema. Until then, a `Stepper` shows the integer and a `Knob` shows the raw decimal value.

### Placement and editability

- `Sampler` and `Granular` fields are out of scope for V1. They get the placement `Hidden`. Composites do not show them.
- All other fields get the placement `Primary` or `Advanced`. The rule table sets `Advanced` for low-level fields such as `Slope`, `Pluck Off`, `Comb`, and `Waveshaper` fields.
- `ControlSpec` keeps the schema editability unchanged.
- In Phase 2, a control changes only the fixture view state. Phase 2 writes no preset and calls no plugin. `SPEC.md` Phase 2 records this rule.
- Issue #6 applies the editability. It hides `read-only` fields outside the advanced view.

### Catalog contract

`src/ui/schema/ControlCatalog.h`:

```cpp
enum class ControlKind { Knob, Toggle, Stepper };
enum class ControlPlacement { Primary, Advanced, Hidden };
enum class Editability { Editable, ReadOnly, OutOfScope };

struct ControlSpec {
    std::string_view schemaId;    // native PARAM id
    std::string_view section;     // CONTROL_MATRIX section, for example "Source 3"
    std::string_view label;       // id without the section prefix
    ControlKind kind;
    ControlPlacement placement;
    Editability editability;
    double minimum, maximum;      // rule range
    bool rangeKnown;              // false until #6 adds evidence
    double fixtureValue;          // parsed rawDefault
    std::string_view fixtureText; // rawDefault bytes, for display
};

const std::vector<ControlSpec>& controlCatalog();
const ControlSpec* findControl(std::string_view schemaId);
std::vector<const ControlSpec*> controlsInSection(std::string_view section);
```

The catalog is static data. Any thread can read it. A lookup returns `nullptr` or an empty list for an unknown ID or section.

### Primitive view model

`src/ui/components/ControlModel.h` holds the view model for value primitives:

```cpp
struct ControlModel {
    juce::String id;            // schema ID or automation ID
    juce::String label;         // visible label and accessible name
    double value, minimum, maximum, defaultValue;
    juce::String valueText;     // text for the value; empty means a formatted value
    juce::String unit;
    bool enabled, readOnly, invalid, busy, compact;
    juce::String errorText;
};

enum class ControlGesture { Preview, Commit, Cancel, Reset };
struct ControlEvent { juce::String id; ControlGesture gesture; double value; };
```

- A value primitive takes a `ControlModel` and sends `ControlEvent` values through one callback.
- A drag sends `Preview` values and one `Commit` on release.
- `Escape` during a drag sends `Cancel` and restores the start value.
- A double-click or `Delete` sends `Reset` with `defaultValue`.
- Arrow keys step the value and send `Commit`. `Shift` gives a fine step.
- A disabled or read-only primitive sends no event.
- The primitive does not store the committed value. The owner sends a new model.
- Hover, focus, active, and selected states come from JUCE input state, not from the model.
- Each primitive shows a tooltip with the label and the value.

### Gallery and snapshots

- `tools/component-gallery` builds the non-production `solstice-component-gallery` GUI target.
- The gallery shows each primitive and composite inside `AppShell`.
- It shows the normal, hover, focus, disabled, read-only, invalid, busy, and compact states side by side.
- It has a normal and a narrow width.
- It links `solstice_ui` only. It links no host, setup, preset, or Soundpack code.
- Each slice adds one section file, for example `tools/component-gallery/ValueSection.cpp`. Registration is one line in the gallery list and one line in CMake. Parallel slices rebase on `main` and resolve this line before the merge.
- `tests/ui/GallerySnapshotTests.cpp` renders each section at normal and narrow widths.
- The test renders into a `juce::SoftwareImageType` image. Rendering does not use Direct2D, so the output does not depend on the GPU.
- The test compares each render with a committed PNG in `tests/ui/snapshots/`. It allows a small per-pixel tolerance and a small count of different pixels.
- If `SOLSTICE_UPDATE_SNAPSHOTS=1`, the test writes new golden PNGs. A UI change commits the new goldens.
- On a failure, the test writes the actual image and a difference image into the build directory.

### Editor pages

- Editor pages use the full page area. They do not use `pageMaxWidth`.
- Add editor layout tokens to `Tokens.h` and `DESIGN.md` together, for example the minimum editor width and the narrow breakpoint.
- `AppShell` gets page tabs in the top bar: `SYNTH`, `ROUTING`, `EFFECTS`, and `INSTALL`. It sends the selected tab to the app.
- `GLOBAL` opens as a modal panel over the current page. Focus returns to the control that opened it.
- The app owns the pages and a fixture `EditorViewState`. The app updates the state on `Commit` and `Reset`, so the pages show an unsaved marker.
- Phase 2 does not load the VST3 and does not write `.equatorpreset` files.
- Pack Import and Duplicate change only in-memory fixture packs.

## Section owners

Each catalog section has one owner composite. The page test proves that each visible spec appears on exactly one page.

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

Structural controls have fixture models:

- `ModulationEditor` shows the five named 5D curves (Strike, Glide, Slide, Press, Lift) and the modulation connection list.
- `WavetableSlots` shows the source wavetable slots.
- `PianoKeytracking` shows the four keytracking curves and the `C-2` to `C8` piano.
- `MacroPad` shows the macro descriptions and the X/Y pad.

## Work slices

Each slice is one branch, one fresh worktree, and one pull request. A slice that changes many files can use ordered commits in a `gh stack`. Each slice adds header contracts and source comments as `CONTRIBUTING.md` tells you.

### Slice A: control catalog

Owner: coding agent. Area: `src/ui/schema`, `tools/schema`.

- Add `compile_controls.py` and the CMake custom command. Copy the pattern from `src/preset/CMakeLists.txt`.
- Add `ControlCatalog.h` and the generated `ControlCatalog.cpp` to `solstice_ui`.
- Tests in `tests/ui/ControlCatalogTests.cpp`:
  - The catalog has 458 specs, one for each schema field, in schema order.
  - The catalog has 39 sections. `Source 1` has 42 specs.
  - Each fixture value is inside its range.
  - Each field with a fixture value outside -1 to 1 is a `Stepper`.
  - `Sampler` and `Granular` fields are `Hidden`.
  - Each `Enabled`, `Mute`, and `Solo` field is a `Toggle`.
  - `findControl` returns `nullptr` for an unknown ID.
- The build fails when the matrix and the schema drift.

### Slice B: value primitives, gallery, and snapshots

Owner: Claude Opus 5.5 agent. Area: `src/ui/components`, `tools/component-gallery`, `tests/ui`.

- Add `ControlModel.h`.
- Add `Knob`, `HorizontalSlider`, `VerticalSlider`, `Toggle`, `Checkbox`, `SegmentedSelector`, `ComboBox`, `NumberEditor`, `Stepper`, and `Tooltip`.
- Use `juce::Slider`, `juce::ToggleButton`, `juce::ComboBox`, and `juce::Label` editors under the primitives where they fit. Draw them through `SolsticeLookAndFeel` and `Tokens.h`.
- Add the gallery target, `ValueSection`, and the snapshot test harness.
- Tests: preview, commit, cancel, reset, arrow-key step, disabled input refusal, accessible name, and the value section snapshots.

### Slice C: control factory and curve graphs

Owner: Claude Opus 5.5 agent. Depends on Slices A and B.

- Add `ControlFactory` in `src/ui/panels`. It makes the primitive for a `ControlSpec` kind and a `ControlModel`.
- Add `CurveGraph`, `EnvelopeGraph`, and `LfoGraph` in `src/ui/components`.
- Each graph takes a typed model of points and sends typed node events.
- Arrow keys move the selected node. `Tab` selects the next node.
- Add `GraphSection` to the gallery.
- Tests: the factory makes the right primitive for each kind, node drag events, keyboard node move, and the graph snapshots.

### Slice D: workflow primitives

Owner: Claude Opus 5.5 agent. Depends on Slice B.

- Add `TextField`, `TagInput`, `SearchField`, `FileSelector`, `PathField`, `IconButton`, `ValidationMessage`, `ListRow`, and `TabButton`.
- `FileSelector` sends a typed `BrowseRequested` action. It does not open a dialog.
- `IconButton` uses fixed SVG icons from `assets/icons`.
- Add `WorkflowSection` to the gallery.
- Tests: text commit and cancel, tag add and remove, list row selection and checkbox, tab keyboard navigation, and the workflow snapshots.

### Slice E: routing and performance primitives

Owner: Claude Opus 5.5 agent. Depends on Slice B.

- Add `RoutingGraph`, `XyPad`, and `PianoKeyboard` (`C-2` to `C8`).
- The piano shows MIDI notes 0 to 120. The note names put `C3` at note 60, as ROLI does. Thus `C-2` is note 0 and `C8` is note 120.
- Arrow keys move the routing cell, the X/Y point, or the selected key. `Space` toggles a cell or presses a key.
- Add `PerformanceSection` to the gallery.
- Tests: routing cell toggle, X/Y keyboard move, piano note range and key hit test, and the snapshots.

### Slice F: source, filter, and macro composites

Owner: Claude Opus 5.5 agent. Depends on Slices C and E.

- Add `SourceCard`, `FilterCard`, `MacroPad`, `WavetableSlots`, and `PianoKeytracking`.
- Each composite generates its value controls from `controlsInSection` through `ControlFactory`. A composite does not list parameter IDs by hand.
- The composites build their controls with `SchemaControlGrid` and `AdvancedArea` from `SchemaControls`. Label prefix rules make one captioned grid for each group, with short labels from a `ControlLabel` function. A Primary `Toggle` or `Stepper` without a rule goes into the header grid. `SourceParts` holds the slice events, the caption flow, and the waveform preview.
- `SectionTile::setSelected` and `SectionTile::setModified` draw the selection outline and the modified marker for each composite tile.
- Add `SourceSection` to the gallery.
- Tests: each composite makes one control for each visible spec in its sections, each control ID equals its schema ID, no `Hidden` spec appears, and the snapshots.

### Slice G: modulation composites

Owner: Claude Opus 5.5 agent. Depends on Slice C.

- Add `EnvelopeEditor`, `LfoEditor`, `MathEditor`, and `ModulationEditor`.
- Use the same generation and coverage rules as Slice F.
- The three section editors share `InstanceEditor`. It makes a `SchemaControlGrid` and an `AdvancedArea` for each instance and shows the selected instance. The tallest instance sets the tile height.
- An envelope graph node sends a `ControlEvent` for each schema field that it changes. The LFO graph has no nodes, because no schema field stores an LFO phase.
- `ModulationEditor` labels each 5D curve with its dimension name and its hue.
- Add `ModulationSection` to the gallery.

### Slice H: routing, effects, and global composites

Owner: Claude Opus 5.5 agent. Depends on Slices C and E.

- Add `RoutingMatrix`, `EffectChain`, and `GlobalSettings`.
- `EffectChain` shows the 12 `Effect N Type` and `Effect N Enabled` pairs and a selected-slot inspector.
- Use the same generation and coverage rules as Slice F.
- Add `RoutingSection` to the gallery.
- `SchemaControls` holds the shared parts: the generated control grid, the advanced area, the group tile, and the tile row layout.
- `RoutingMatrix` reads the graph rows and columns from the gain labels `<source> to <destination> Mixer Gain`. A cell without a gain field is not available.
- An `EffectChain` slot shows the type and the state of its pair. The inspector holds the generated controls. Only the selected slot shows its controls.
- `GlobalSettings` puts controls into groups by words in their labels.

### Slice I: Soundpack composites

Owner: Claude Opus 5.5 agent. Depends on Slice D.

- Add `PresetList`, `SoundpackLibrary`, and `InstallTarget` with typed fixture view models.
- Rows show draft, valid, invalid, selected, installing, installed, and failed states.
- Add `InstallSection` to the gallery.
- Tests: batch selection, search filter, MPE and Standard selection, validation text, and the snapshots.

### Slice J: editor pages and navigation

Owner: Claude Opus 5.5 agent. Depends on Slices F, G, H, and I.

- Add page tabs to `AppShell`.
- Add `SynthPage`, `RoutingPage`, `EffectsPage`, `GlobalPanel`, and `InstallPage` in `src/ui/panels`.
- Replace `EditorPlaceholder` in `src/app/Main.cpp` with the pages and the fixture `EditorViewState`.
- Keep onboarding routing unchanged. Never show an editor page while a target is unsupported or unpatched.
- Add the editor layout tokens to `Tokens.h` and `DESIGN.md`.
- Add a Changeset.
- Tests: tab navigation by mouse and keyboard, the modal focus return, the unsaved marker after a commit, page snapshots at normal and narrow widths, and full catalog coverage.

Slice J notes:

- A `SourceCard` has 42 controls. At a third of a 1024 px page, each card is more than 1500 px high. Thus the `SYNTH` page puts the analyzer and the wavetable slots of the selected source in the top row, and the six source cards in two columns under them. Sources 1 to 3 are at the left and 4 to 6 at the right.
- The `INSTALL` composites need about half of a 1024 px page. The page puts them in a 2 x 2 grid: the library and the details on top, the presets and the install target below.
- The `ROUTING` page shows only `RoutingMatrix`. The shared bottom workspace stays on `SYNTH`, because each control has one page.
- `GLOBAL` is a button after the tabs, not a tab. It opens the modal over the current page.
- The page snapshots are in `GallerySnapshotTests.cpp`, not in a gallery section. The narrow snapshot uses the minimum editor width.

## Dependencies

```text
A catalog ──────────────┐
B values + gallery ─────┼─> C factory + curves ──┬─> G modulation ─────────┐
                        │                        ├─> F source/filter/macro ┼─> J pages
B ──> E routing/perf ───┴────────────────────────┴─> H routing/fx/global ──┤
B ──> D workflow ──> I Soundpack composites ───────────────────────────────┘
```

Slices A and B start together from `main`. Slices C, D, and E start when their dependencies merge. Slices F, G, H, and I can run at the same time.

## Validation for each slice

- `./tools/dev.ps1 all -Preset x64-debug`
- Run the dehedge scanner on changed docs, comments, UI strings, and the pull request text.
- Do one local review of the full diff before the pull request.
- Attach the gallery PNGs to each UI pull request.

## Out of scope

- Control wiring, enum labels, units, real ranges, and editability enforcement belong to #6.
- The VST3 host and audible preview belong to #5.
- Soundpack persistence, validation logic, and installation belong to #7.
- The analyzer in the `SYNTH` mock is a static `display` well in Phase 2. It shows no audio.
