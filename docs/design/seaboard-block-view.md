# Seaboard Block view

Issue: [#381](https://github.com/sabbour/solstice/issues/381). Specs: [MPE piano](../specs/MPE_PIANO.md) and [Editor interface](../specs/EDITOR_UI.md#seaboard-block-view). Architecture: [UI state](../ARCHITECTURE.md#ui-state) and [runtime threading](../ARCHITECTURE.md#runtime-threading). Visual reference: [Synth workspace](../../.impeccable/mocks/README.md#synth-workspace).

## What this phase delivers

A musician can hold a chord on a Windows touch screen and bend one note across the Seaboard Block. The other notes keep their pitch and pressure. A physical controller lights the same keywaves. The musician can return to the full piano to edit the Keytracking curve. The standalone application and the VST3 editor share this behavior.

## Starting point

[`PianoKeyboard`](../../src/ui/components/PianoKeyboard.h) already tracks several pointers. It keeps the starting note, ramps Press for a mouse and calculates Lift from recent motion. Its black and white keys have different widths. A bend across several keys needs a continuous pitch axis instead.

[`PianoKeytracking`](../../src/ui/panels/PianoKeytracking.cpp) groups the fixture curves and keyboard. The live [`LowerWorkspace`](../../src/ui/panels/LowerWorkspace.cpp) and [`PresetBrowserPage`](../../src/ui/panels/PresetBrowserPage.cpp) each own a `PianoKeyboard` directly. A change to the fixture tile alone never reaches either player.

[`EditorController`](../../src/editor/EditorController.cpp) reads [`EditorEngine::feedback()`](../../src/editor/EditorEngine.h) once per 30 Hz tick. [`PianoFeedbackMapper`](../../src/editor/PresetWiring.cpp) converts the `EngineFeedback` snapshot to `PianoNoteFeedback` for both pianos. A release can leave the engine snapshot after one read. A second reader for the Seaboard can miss that release.

## Share the view without moving the curve

The [Seaboard Block page](seaboard-block-page.md) of #393 replaces the footer and browser layout in this section. The `SEABOARD` top bar tab now shows the surface on its own page, and the footer and the browser show only the full piano. The input, channel, and feedback decisions in the other sections still apply.

The editor attachment owns the view and first note for its window. A new `ui::MpePianoModel` carries those values and the existing `PianoKeyboardModel` for each location. The editor supplies the active bend range, readiness and status from `EditorEngine`. It also keeps the browser audition restrictions. The model contains no engine pointer. A view or octave action changes the presentation of both locations on the message thread, without a document commit.

`LowerWorkspace` and `PresetBrowserPage` own their selector, octave controls, keyboard and new `src/ui/components/SeaboardSurface.h` and `.cpp` component. Each panel shows one playing surface. It passes the model and feedback separately so a note never triggers layout. The workspace alone owns the curve and its controls. It keeps the curve selection while those controls are hidden. `PianoKeytracking` keeps its existing graph and keyboard fixture.

The panels use the existing selector and icon buttons in a column at the left of the piano area. In piano mode, the workspace shortens the graph and keyboard together. The centers of the first and last keys still set the graph endpoints. In Block mode, the octave controls use the space below the selector. The keywaves and ribbons use the full remaining height. Hidden controls leave the focus order and the accessibility tree.

The outer bounds come from `tokens::canvas::keytracking` and `tokens::canvas::browser::piano`. The component draws native JUCE paths with `tokens::colour::controlWell` in the troughs and `raisedControl` at the crests. The sharp notes have higher ridges with a distinct top edge. The two ribbons share the keywave pitch axis.

All colors, sizes, spacing, type and strokes come from [`Tokens.h`](../../src/ui/theme/Tokens.h). Add missing roles there and in [DESIGN.md](../../DESIGN.md). The component uses no raw colors or pixel sizes.

## Keep one gesture per contact

`SeaboardSurface` owns hit tests, focus, capture and drawing on the JUCE message thread. It consumes values and sends `PianoGestureAction` through the existing callback. The workspace callback and the browser `AuditionNote` action both reach `EditorEngine::pianoGesture`. The component never opens a MIDI device or calls a service.

JUCE delivers Windows touch points as `MouseInputSource` objects. Each down, drag and up uses `pianoPointerId(event.source)`. It combines the source type with `getIndex()`, so the first finger, pen and mouse can all use index zero. Space keeps `pianoSpacePointer`. Ignore duplicate downs for a live source and moves or releases without a matching start. A fresh down after release starts a new gesture.

Both surfaces need the same Press clock, Lift history and release logic. Extract that state from [`PianoKeyboard.cpp`](../../src/ui/components/PianoKeyboard.cpp) into a message-thread helper in `ui/components`. Keep the piano hit tests and black-key bend behavior in `PianoKeyboard`. Each surface supplies its own position and pitch conversion. The helper stores the note, origin and scale at Start. It sends Update for changed values and one End for the original note.

Divide the Block playing width into 25 equal pitch cells. Use the same centers for drawing and hit tests, including both ribbons. At a cell boundary the higher note wins. A drag produces `(currentX - startX) / cellWidth` semitones, limited to the engine bend range. Clamp the captured point to the surface before conversion. A move across a ridge never runs the initial hit test again.

The vertical distance from the bottom of the keywave field gives CC 74. Round the fraction of the field height times 127. The ribbons hold the endpoint values.

Send the initial value with the note-on at the same sample offset. Then send absolute positions in both modes. The [synth](../specs/SYNTH_ENGINE.md#route-and-modulate-sound) already stores the strike origin and applies `PRESET SLIDE MODE`. Subtraction in the component applies relative Slide twice. The display uses the original CC 74 position, as it does for hardware.

Use valid JUCE pressure first. Without pressure, use contact area for Press. JUCE source indices identify fingers but give no contact area. A Windows adapter in `win` supplies the fraction of the maximum area for a matched contact through the editor. A JUCE index is not a Windows pointer ID. Reject an unmatched sample or a missing maximum.

Clamp the fraction to 0 through 1 and round to the nearest MIDI value. Keep the last valid measurement across a missing sample. Without measurements, use the [pointer defaults](../specs/MPE_PIANO.md#play-the-seaboard-block).

An up or cancel removes its entry before the End callback. This order prevents a second release during a synchronous model change. If Windows cancels capture without an up, clear the affected source on the capture-loss notification. A cancel ends the note with Lift 0.

On focus loss, hide, disable, Escape or MPE layout change, drain all local entries and stop the ramp clock. Drain before replacing the view or octave and before detaching callbacks. Window close also calls `releaseInput()` while the engine still exists. A global `resetNotes()` also stops DAW notes, so it cannot serve as a local release.

## Keep channel ownership in the engine

[`HostMidiRouter`](../../src/host/HostMidi.cpp) already skips busy local and external members. [`PluginEditorEngine::allocateChannel`](../../src/plugin/PluginEditorEngine.cpp) cycles back to a busy channel at capacity and returns channel 1 in Standard mode. That lets a new finger bend a held note.

Keep allocation in the two adapters. Use the active layout and reject a start without a free member or local voice slot. In Standard mode search all 16 channels. In the plug-in, account for held DAW channels from the played MIDI path before assigning a local channel. The display timer is too late for this decision.

Each accepted start binds the contact to its channel and note until End. A rejected start reserves nothing. Further events for that contact do nothing until a new down. Reserve the whole start group before sending bend, pressure, CC 74 and note-on. The desktop path currently sends a neutral CC 74 before note-on and the touch value later. Put the touch value in that first group so that the relative origin survives a block boundary.

If a send fails after note-on, release the original note before removing its binding. Keep the plug-in `stopLocalNote` fallback for a full queue. A pending release must precede reuse of its channel. Retire stale bindings on reset or engine replacement. Synth voice stealing stays separate from channel allocation. A stolen voice slot cannot redirect an old contact to a new note.

## Draw the notes that played

Keep one feedback read in `EditorController::timerCallback`. Pass the same mapped notes to the workspace and browser. The surface draws engine feedback for local and external input, never a second copy from pointer events. The audio callback uses fixed storage and the existing MIDI queues. It allocates nothing, takes no locks and calls no UI code.

Keep the source, channel, note and voice identity through the mapper. A channel alone loses the distinction between two inputs. Use stable lanes for simultaneous notes at one pitch. A reused pointer or pitch also needs a new attack after release. Process each release before a later attack on the same identity. Keep their display lifetimes separate.

If a tap ends between ticks, the release record supplies its Strike and Lift. Preserve that record through rapid reuse in both adapters. Keep the latest attack position and release per voice in bounded storage. A newer event replaces an older event of the same kind. Active notes take priority over old releases in the fixed `EngineFeedback` array.

The renderer uses `dimensionColour` with the `Strike`, `Press`, `Slide`, `Glide` and `Lift` values of `MpeDimension`. A new attack flashes for its first display frame. Press sets the halo radius. Slide sets the height of the light and its vertical trail. Glide sets the ribbon tick at `note + glide` and the line back to the starting pitch. Clip the marks at the nearest edge and show the direction for a pitch outside the range.

A release keeps its final position. Its opacity falls to zero over `pianoLiftDisplayMs`. The mapper advances the flash and release age on the existing clock. A timed transition changes the display values. After the last frame, discard its state.

Compare the visible values before requesting a repaint. Equal frames need no repaint, layout or page model update. A hidden surface stores the latest values without painting. On resume, discard expired marks and show held notes. Reduced motion keeps positions and uses fixed marks until expiry.

## Play without touch

The selector and octave buttons use the normal keyboard actions and the shell focus ring. The surface reuses the piano note names and announcement handler. Its arrow keys, Space and Escape follow the [footer contract](../specs/EDITOR_UI.md#seaboard-block-view). Space starts at Strike 100, Glide 0 and Slide 64. It uses the Press ramp and ends with Lift 64. Key repeat creates no second note.

The accessible value exposes the note, input, channel and named dimensions on request. A feedback tick never moves focus or speaks a continuous stream of values.

## Build order

Claude Opus 5.5 implements the UI, layout, mocks and gallery fixtures. The engine work and the surface fixture can start together. The shared editor needs both before it can play a chord safely.

```text
A  Channel ownership and release ──┐
                                  ├── C  Shared editor ── D  Live marks and proof
B  Surface and input fixture ──────┘
```

### Slice A: Channel ownership and release

Branch `editor/seaboard-channels`. Align both engine adapters and preserve the start and release records. Extend `HostMidiTests`, `HostServiceTests` and the plug-in processor tests. Exercise one and fifteen members in each zone, Standard mode, a busy hardware channel, a full queue and immediate reuse. Check two equal pitches, different pressure and noncentral Slide origins across a block boundary. Each accepted note ends exactly once.

### Slice B: Surface and input fixture

Branch `ui/seaboard-surface`. Add the service-free surface, typed model, shared gesture state and tokens. Extend `PerformanceControlTests` with two touch indices and a mouse at index zero. Cross both ribbons, reverse direction and release outside the surface. Use a fixed clock for pressure, area, fallback, Lift and cancellation. Keep the current piano pointer and Space tests.

### Slice C: Shared editor

Branch `editor/seaboard-view`. Connect the selector, octave actions and two panels to one editor attachment. Add the [view rows](../specs/EDITOR_UI.md#piano-view-controls) to the generated layout contract for both footer states with the live controls. Cover focus, range limits, read-only playback and disabled input in `WorkspaceTests` and `PresetBrowserTests`. Extend `AuditionPianoTests` to compare browser and workspace MIDI and native audio. Switch views and octaves during a chord. A late release must leave the next note intact.

### Slice D: Live marks and proof

Branch `ui/seaboard-feedback`. Complete the mapper and the five effects. Feed matching local and external snapshots through the same clock. Check a tap between ticks, a retrigger during Lift and two sources at one pitch. After the last transition, 30 identical ticks must request zero repaints. Exercise the audio path with allocation checks and add a Changeset for the feature.

Update the Synth, structural controls and preset library references in [`.impeccable/mocks`](../../.impeccable/mocks/README.md). Add `seaboard-block.png` with a held chord, a bent pitch and a release. Record the states in `manifest.json` and the snapshot pairs in [SCREENS.md](../../.impeccable/mocks/SCREENS.md). Use deterministic gallery frames for idle, focus, disabled, mixed input, release and reduced motion. Capture each at full canvas and 75% as `seaboard-<state>-canvas` and `seaboard-<state>-75`. Refresh the affected editor and browser pairs.

Run the matching `solstice_tests_ui_gallery.exe` cases directly. Compare each pair with its mock and link both at the full commit SHA in the UI pull request. Run the [acceptance cases](../specs/MPE_PIANO.md#acceptance) on a Windows touch screen in standalone Solstice and a VST3 host. Play the same phrase from a hardware controller. Close the editor during a local chord while a hardware note sounds. The hardware note must continue until its own release.

## Not in this phase

The view uses the current preset Slide mode, MPE layout and synth voice policy. It adds no preset fields, DAW parameters or separate MIDI device configuration.
