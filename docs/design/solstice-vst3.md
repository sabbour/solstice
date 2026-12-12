# Solstice VST3 design

Issues: [#237](https://github.com/sabbour/solstice/issues/237) and [#262](https://github.com/sabbour/solstice/issues/262). Spec: [SOLSTICE_VST3.md](../specs/SOLSTICE_VST3.md). Architecture: [ARCHITECTURE.md](../ARCHITECTURE.md#audio-engines). Visual contract: [mock gallery](../../.impeccable/mocks/README.md).

## What this phase delivers

The user can add Solstice as a VST3 instrument in a DAW. The plug-in plays the same preset through the same original processor as the desktop application. The plug-in window shows the full standalone editor. This includes `SYNTH`, `ROUTING`, `EFFECTS`, the lower workspace, `GLOBAL PRESET SETTINGS`, and the preset browser. It also includes the live waveform, the modulation pop-ups, help, and **New**, **Open**, **Save**, and **Save As**. A preset edit in the DAW writes the same exact bytes as an edit in the application. The plug-in restores the open preset, its unsaved edits, and the performance controls with the project. It uses local Soundpack assets by ID and keeps the last accepted sound while it prepares a new preset.

The DAW owns audio devices, MIDI devices, transport, plug-in scanning, and project persistence. Thus the plug-in shell has no audio device settings, and the project state replaces the window-close question of the application. Onboarding, ROLI Studio Player patching, and Soundpack installation stay in the application because they prepare the computer. The plug-in still reads the installed Soundpacks through the shared asset resolver.

The ROLI Studio Player VST3 remains available in the desktop application as the compatibility engine. This phase does not replace that path. The complete source path for the original processor must reach its sound and preset acceptance gates before the plug-in target becomes a release artifact.

## Starting point

`src/synth` owns `RuntimePreset`, source processors, asset decoding, `LocalAssetResolver`, filter processing, and fixed-block render tests. The desktop application uses the ROLI VST3 path or the Solstice engine through `HostService`, `HostSession`, and `LiveAudio`. The preset parser keeps exact bytes and exposes typed values without JUCE types.

`src/plugin` builds the `SolsticeVST3` target. `SolsticeAudioProcessor` owns the candidate compile, the six performance parameters, the MPE layout, and the versioned `PluginState`. `hasEditor` returns false and `createEditor` returns null. `PluginEditorState` holds only the requested and accepted UUIDs, the error, the MPE layout, and the pending flag. `tests/plugin` has state codec, processor, and bundle load tests.

The editor that the plug-in needs exists, but `app` owns its composition. `src/app/editor/EditorRegistration.h` defines `EditorParts`, which the 13 slice registrations use. `EditorParts` holds `HostService&` and `PresetWiring&`. `PresetWiring.h` includes `HostSession.h` and `PresetStateAdapter.h`, so a preset edit computes ROLI readback fields. `PresetSession`, `PresetHistory`, `PresetSave`, `PresetLibrary`, `PresetCollections`, `StructureProjection`, `WavetableCatalog`, `InstrumentCatalog`, and `LiveOutputView` live in `src/app` next to onboarding, setup, and Soundpack code. `Main.cpp` builds the views, reads the preset folder from the `setup.userPresets` setting, and calls the registrations. `host/LiveOutput` holds the audio-thread waveform ring. The plug-in cannot link `solstice_app`, because that library links `host`, `setup`, and `soundpacks`.

## Keep one processor

The desktop app and plug-in must compile and process one `PresetProcessor` contract. A processor wrapper in `src/plugin` can translate host events and state, but it cannot duplicate source, route, effect, modulation, or MPE behavior. This rule prevents the two products from drifting after a parameter fix.

The common boundary is:

```text
compile(presetBytes, assetResolver) -> PreparedPreset
publish(requested, ready) -> processor swap at block entry
processBlock(audio, midi, performance, optionalHostTime, frames) -> bounded chunks
reset(resetGeneration)
state() -> requested bytes + accepted bytes + performance + MPE + document
feedback() -> bounded source and destination values
```

`PreparedPreset` owns the copied runtime values, processor state, and the asset pin that keeps decoded data alive. The control or worker thread prepares it. The audio thread sees a complete, immutable candidate. It adopts the candidate at block entry and acknowledges the swap without allocation, locking, parsing, or destruction.

## Share one editor

The plug-in must show the application editor, not a copy of it. Two copies of a page drift apart after the first fix, and the layout contract cannot prove parity between two code paths. The editor composition therefore moves out of `app` into a new `src/editor` module. The application and the plug-in both compose that module. Neither one owns a page, a panel, or a registration.

`solstice_editor` owns the code that turns preset files and engine feedback into view models and turns typed UI actions into preset edits. The table lists what moves and what stays. Each move keeps its public contract, so the desktop tests and gallery snapshots prove that the move changes no behavior.

| Code | New owner | Reason |
| --- | --- | --- |
| `PresetSession`, `PresetHistory`, `PresetDocumentModel`, `PresetSave` | `editor` | They own the open document, undo, the `*` marker, and exact writes for both products. |
| `PresetLibrary`, `PresetCollections` | `editor` | The browser, favorites, and playlists are the same in both products. |
| `PresetWiring`, `StructureProjection`, `PianoFeedbackMapper` | `editor` | They plan value and structural edits. The ROLI readback part moves to the desktop engine adapter. |
| `WavetableCatalog`, `InstrumentCatalog`, `CatalogScan` | `editor` | The source browsers list base and Soundpack content in both products. |
| `EditorViewState` without the `INSTALL` state, `LiveOutputView` | `editor` | They hold fixture and feedback mapping for the shared pages. |
| `src/app/editor/*Registration.cpp` | `src/editor/registrations` | The 13 slice registrations wire the same pages in both products. |
| `host/LiveOutput` | `synth` | The plug-in publishes the same waveform ring and cannot link `host`. |
| `HostService`, onboarding, `SetupService`, `SoundpackController`, covers, `MainWindowSetup` window code | `app` | They own desktop devices, installation, and the application window. |

`EditorParts` loses `HostService&` and gains two narrow references that each product supplies. `EditorEngine` is the sound side of the editor. `EditorPlatform` is the window and file side. There are two real implementations of each, desktop and plug-in, plus a fake for the editor tests.

```cpp
// src/editor/EditorEngine.h. The message thread calls every function.
class EditorEngine
{
public:
    virtual ~EditorEngine() = default;
    virtual EngineStatus status() const = 0;
    virtual void setStatusCallback(std::function<void(const EngineStatus&)> callback) = 0;
    // Sends the edited document and its file metadata as one commit.
    // changedFields lists the schema IDs of the applied plan. The plug-in refuses
    // a commit whose base revision is older than a host restore.
    virtual CommitResult applyPreset(DocumentCommit commit,
                                     std::vector<std::string> changedFields, bool keepLiveValues) = 0;
    virtual void retry() = 0;
    virtual ui::LiveMacros liveMacros() const = 0;
    virtual void setPerformance(PerformanceControl control, double value, GestureEdge edge) = 0;
    virtual void pianoGesture(const ui::PianoGestureAction& action) = 0;
    virtual void resetNotes() = 0;
    virtual EngineFeedback feedback() const = 0;
    virtual synth::LiveOutputSnapshot output() const = 0;
    virtual MpeLayout mpe() const = 0;
    virtual void setMpe(const MpeLayout& layout) = 0;
};

// src/editor/EditorPlatform.h. The value owns copies. The message thread uses it.
struct EditorPlatform
{
    ShellProfile profile;      // Desktop or Plugin
    EditorPaths paths;         // Factory root, My presets, favorites file, user playlists
    std::function<void(FileRequest, std::function<void(std::optional<std::filesystem::path>)>)> chooseFile;
    std::function<void(const std::filesystem::path&)> reveal;
    std::function<void(const std::string&)> openUrl;
    std::function<void()> openDeviceSettings;   // Empty in the plug-in
    std::function<void()> openInstall;          // Empty in the plug-in
};
```

`app/DesktopEditorEngine` adapts `HostService`, computes the ROLI readback fields from `changedFields`, and accepts every commit, because the application has no host restore. `plugin/PluginEditorEngine` adapts `SolsticeAudioProcessor`. `EditorController` in `src/editor` owns the session, history, wiring, library, collections, catalogs, and `EditorPanelState`, and it runs the registrations. `EditorView` in `src/editor` is one JUCE component that owns `AppShell`, the three pages, `LowerWorkspace`, `GlobalPanel`, the browser, **SAVE AS**, and the unsaved dialog. The application main window and the plug-in window each hold one `EditorView`.

The module direction after the move is:

```text
app ─────┬──> editor ──> ui, preset, synth, win
plugin ──┘
app ──> host, setup, soundpacks
plugin ──> synth, preset, win
```

`editor` does not include a header from `app`, `host`, `setup`, `soundpacks`, or `plugin`. A CMake check fails the configure step when `solstice_editor` or `solstice_plugin` links one of those libraries.

## Keep the editor alive when the window closes

A DAW destroys the `AudioProcessorEditor` each time the user closes the plug-in window, and it can open the window again many times. A controller in the window loses the unsaved edits, the undo history, and the browser state at each close. A registration that keeps a callback on a destroyed view calls into freed memory at the next engine status or library scan.

`SolsticeAudioProcessor` therefore owns the `EditorController` on the message thread. It creates the controller when the window opens for the first time, so an instance that the user never opens starts no library scan. The new controller starts from the current state snapshot of the processor, as [Store the open document in project state](#store-the-open-document-in-project-state) describes. Thus a project that the DAW restored before the first open shows its restored preset. The controller lives until the instance is destroyed. `SolsticeAudioProcessorEditor` builds one `EditorView` and calls `controller.attach(view)`. Attach runs the registrations against that view and sends the current models. Before the view dies, the editor destructor calls `controller.releaseInput()` and then `controller.detach()`. A DAW can close the window while the user drags a performance control or holds a piano key. If nothing releases them, the automation gesture stays open in the DAW and the note plays until the next reset. Release input therefore ends each open automation gesture once and sends one Note Off for each piano key that the editor holds. It does not stop the other voices, because DAW notes and effect tails must continue after the window closes. A full local MIDI queue cannot take the Note Off, and a dropped Note Off would keep the key down. Thus the processor also keeps a fixed table with one bit for each channel and note. The editor sets the bit when the queue is full. At the start of a block, the audio thread plays a Note Off for each set bit after the local MIDI that was queued before it, and then clears the bit. A piano key that the user lifts uses the same path. Detach clears every view callback, stops the 30 Hz feedback timer, and keeps the document, history, panel state, and library results.

The **Open** file chooser belongs to the controller, not to the window. An **Open** result that arrives after the window closed still applies to the document, and the next window shows it. **Save As** uses the in-canvas **SAVE AS** panel and no OS chooser, so it has no result that can outlive the window. The controller updates views only while a view is attached. The unsaved dialog, **SAVE AS**, and the other modals close with the window. The document keeps its edits. Window close asks no question, because the close loses no data and the DAW project keeps the state.

The DAW can also destroy the instance while the chooser is open, and the native dialog can return after that. Thus the controller holds a shared `alive` token, and each chooser callback captures only a weak reference to it. The processor destructor destroys the controller before the processor state. The controller destructor resets the token and then destroys the `juce::FileChooser`. A callback that finds the token expired returns at once. It writes no file and makes no call into the controller or the processor.

The plug-in window uses the same canvas scale rule as the application. The pure fit-scale function moves from `MainWindowSetup` to `editor`, and both windows call it. The plug-in editor sets a fixed aspect ratio of 1461 to 972 and a minimum size at the 68% scale floor. The plug-in window stores the last scale in the processor state, so the project reopens the window at the same size.

## Store the open document in project state

The application keeps the open document in memory and asks before it exits. A DAW closes a project without a question from the plug-in, and it restores the instance from its saved state. Thus the plug-in state must hold enough data to show the same editor after reopen. It needs the edited bytes, the file that **Save** writes, and the source rule of that file. It also needs a digest of the bytes that the user last saved.

Plug-in state version 2 adds a document block after the version 1 fields:

| Field | Value |
| --- | --- |
| `documentPath` | UTF-8 path of the open preset file, or empty for a draft |
| `documentSource` | `Draft`, `UserFile`, or `FactoryLibrary` |
| `savedDigest` | SHA-256 of the bytes at `documentPath` after the last read or write, or empty |
| `editorScale` | Last canvas scale of the plug-in window |

The requested preset bytes are the open document, with unsaved edits. The document block holds only the metadata of those bytes, but the bytes and the metadata must change together. A saved state with new bytes and an old **Save** target writes the edits into the wrong file after reopen. Thus the processor has one entry for every document change: `setDocument(DocumentCommit)`, which `PluginEditorEngine::applyPreset` calls. A `DocumentCommit` holds the base revision, the shared requested document, the path, the source, and the saved digest. An edit, a browser load, **Open**, **New**, **Save**, and **Save As** all use this entry. No second entry sends requested bytes. `setDocument` stores the complete commit under the control-side state lock and gives it a new state revision. If the bytes changed, it then starts the candidate compile. `getStateInformation` copies the complete `PluginState` under the same lock, so each saved state holds bytes and metadata from one commit.

`PresetSession` gains a restore entry that takes the document bytes, path, source, and saved digest. The `*` marker compares the SHA-256 of the open bytes with `savedDigest`. **Save** compares the SHA-256 of the file on disk with `savedDigest` before it writes. The desktop session uses the same digest rule, so both products give the same marker and the same conflict result. Only a file that exists with another digest takes the conflict path. If the file at `documentPath` is gone, **Save** makes any missing folder and writes the bytes again at that path with the same UUID. This is the [Preset library](../specs/PRESET_LIBRARY.md#edit-and-save) rule of the application. If Windows refuses that write, the editor keeps the edits, shows the reason, and tells the user to use **Save As**. A version 1 state opens its requested bytes as a draft with `savedDigest` equal to their SHA-256, so no `*` shows. A version 1 plug-in reads a version 2 state as an unknown version and keeps it byte for byte.

A host can call `getStateInformation` and `setStateInformation` on a thread other than the message thread. The controller must stay on the message thread. Thus the processor owns the `PluginState` value and its revision, under the existing control-side state lock. `getStateInformation` copies the value without a call into the controller. `setStateInformation` decodes the state, stores it with a new revision, and posts that revision to the message thread. The audio thread never touches the document block.

The controller and a host restore can meet in three orders, and each order must show the newest state. The controller stores the revision of the state that it shows. When the processor creates the controller, it reads one `PluginState` snapshot and its revision under the lock. The controller restores its session from that snapshot. Thus a restore before the first window open is not lost. When a posted revision arrives, the controller reads the current snapshot under the lock. It restores only if the snapshot revision is newer than its own, so a post for an older restore does nothing. A `DocumentCommit` carries the revision that the controller shows. If a host restore made a newer revision, `setDocument` refuses the commit, and the controller restores from the current snapshot. The DAW replaced the state, so the restore wins over an edit that started before it.

## Show the plug-in shell

The plug-in shell keeps the measured top bar groups and changes only the items that the DAW owns. [What the DAW owns](../specs/SOLSTICE_VST3.md#what-the-daw-owns) lists the changes. `AppShell` gets a `ShellProfile` value with `Desktop` and `Plugin`. The plug-in profile hides `INSTALL`, shows `Engine Loading`, `Engine Ready`, or `Engine Error`, shows `Retry` in place of `Select VST3`, and names the menu item `MIDI Settings…`. The settings modal in the plug-in profile shows only the MPE group and its two actions. The space of `INSTALL` stays empty, so no other top bar item moves.

The pages, the lower workspace, and every overlay get no profile. They cannot know which product shows them. This keeps the parity proof simple. A gallery test renders each page and overlay in both profiles. It compares every pixel outside the top bar rectangle. The plug-in top bar and the MIDI settings modal get their own layout contract rows and snapshots.

Two mocks define the visual contract of the plug-in shell. [60-plugin-shell.png](../../.impeccable/mocks/60-plugin-shell.png) shows the editor canvas with the plug-in top bar in the `Engine Loading`, `Engine Ready`, and `Engine Error` states. [61-plugin-midi-settings.png](../../.impeccable/mocks/61-plugin-midi-settings.png) shows the `MIDI Settings…` modal over the same shell. [Editor interface](../specs/EDITOR_UI.md#shell-and-shell-overlays) gives the layout contract rows of both, and [SCREENS.md](../../.impeccable/mocks/SCREENS.md) gives their planned snapshots. The UI work of the slice goes to a Claude Opus 5.5 agent.

## Feed the editor from the processor

The editor shows live values that the application reads from `HostService`. The plug-in reads the same values from its processor without new audio-thread work.

The processor writes its output into `synth::LiveOutput`, the same fixed ring and triple buffer that `LiveAudio` uses. `PluginEditorEngine::output` reads the latest copy on the message thread, and `LiveOutputView` maps it to the waveform and spectrum. The processor also publishes the bounded `feedback()` values of the selected voice, which drive the modulation markers and the piano gestures.

A piano note from the editor goes into a fixed single-producer queue that the message thread writes and the audio thread reads at block entry. The audio thread merges those events at offset 0 with the DAW MIDI of that block. A full queue can drop a note-on. The editor then shows no held key, because the note-on never reached the processor.

A note-off cannot be lost in the same way, because a lost note-off leaves a voice that sounds until the next reset. A normal note-off goes through the queue with its release velocity, because the Lift curve uses that velocity. Only a note-off that the full queue refuses uses a fallback path. A fallback after a queued note-off replaces the Lift velocity with 0. Thus the two paths never both release one note.

Each editor note-on carries a sequence number that increases by one for each note. The processor keeps a fixed fallback table of 16 by 128 atomic values, one for each channel and note. The value 0 means no fallback. When the user releases a key, the message thread first offers the note-off to the queue. Only if the queue refuses it, the message thread writes the sequence number of that note-on into the table. A queued note-off never writes the table.

At block entry, the audio thread first reads the queue and then reads the table. For each nonzero value, it releases the editor voice with that sequence number with a release velocity of 0. Then it sets the value back to 0. The audio thread also keeps the last sequence number that it started. A larger value belongs to a note-on that is still in the queue, so the value stays for the next block. A value at or below that number whose voice already ended goes back to 0. A new press of the same key gets a new sequence number, so an old fallback cannot release it. `resetNotes` raises the shared reset generation, which also clears the table.

The macro dials, the macro faders, the X/Y pad, and `MASTER` call `setPerformance` with a begin, change, or end edge. The plug-in engine maps the edges to `beginChangeGesture`, `setValueNotifyingHost`, and `endChangeGesture`, so the DAW records one automation gesture for one drag. The 30 Hz feedback timer reads the parameter values, so DAW automation moves the same controls. A preset load sets the first five parameters from the preset macro fields and notifies the host.

## Share library files between instances

A project can hold several instances, and the application can run beside them. Each instance has its own controller, document, and history, because each instance has its own sound. The library files are shared: the favorites file, the playlists, and the preset folders.

The library scan only reads, so each controller scans on its own. Favorites and playlists can lose an update when two writers read the same old file. The writers can be in one process or in several. A DAW can run instances in separate processes, and the application can run beside them. A lock inside one process does not prevent this loss.

Thus each favorites or playlist write holds the Windows named mutex `Local\Solstice.Library` for the complete read, change, and write. Inside the mutex, the writer reads the file again and applies its one change to the current contents. Then it writes the file through `win::writeFileDurable`, which replaces the file in one name change. `PresetCollections` keeps its stale-playlist check inside the mutex. Thus two instances that add different favorites keep both, in one process or in two. The writer waits at most two seconds for the mutex. After that, the write fails, the editor shows the reason, and the favorite or playlist keeps its previous value. `win` owns the mutex wrapper, so the public headers of `editor` get no Windows types.

## Build and package one VST3

`src/plugin` holds `SolsticeAudioProcessor`, the state codec, `PluginEditorEngine`, the plug-in `EditorPlatform`, and `SolsticeAudioProcessorEditor`. `CMakeLists.txt` adds a `juce_add_plugin` VST3 target for x64 Windows. It links `solstice_editor`, `solstice_ui`, `solstice_synth`, `solstice_preset`, and `solstice_win`. It does not link `solstice_app`, `solstice_host`, `solstice_setup`, or `solstice_soundpacks`. The target sets `JUCE_VST3_CAN_REPLACE_VST2=0`.

The plug-in `EditorPlatform` resolves its paths with the same functions as the application. It reads the `setup.userPresets` value from the Solstice settings file and never writes that file. If the value is empty, it uses `ROLI\Equator2\Presets` in the Documents Known Folder. The factory root and the Soundpack root are the Public Documents paths that the application uses. File choosers use `juce::FileChooser::launchAsync`, and menus, tooltips, and modals stay canvas children, so the editor opens no extra top-level window except the file chooser.

Release packaging stages the complete `.vst3` bundle, checks the x64 binary, and signs the inner binary when signing is active. The package test builds an installer and ZIP for release checks. Public release inclusion stays off until differential acceptance proves compatibility. Then the workflow publishes the intact bundle in the ZIP, the installer, and their checksums. The existing desktop installer stays unelevated. A separate explicit all-users task starts elevation and installs the same bundle to the system VST3 folder. `START-HERE.txt` in the release ZIP tells the user to copy the intact `Solstice.vst3` bundle to the 64-bit `%CommonProgramFiles%\VST3` folder. The release notes and notices give the JUCE/AGPLv3 binary terms and the matching source location. The package contains no ROLI payload.

## Build order

Slices A to C build the processor and the bare VST3 target. Slices D to H add the editor. D moves code without a behavior change, so E and F can start together after it. G needs the shell profile from E and the engine and state from F. H proves the complete editor in hosts. I and J package and compare the sound.

```text
A processor + assets -> B engine swap -> C VST3 target + state
                                                |
                                                v
                                   D shared editor module
                                      |                |
                                      v                v
                            E plug-in shell     F plug-in engine + state v2
                                      |                |
                                      +-------+--------+
                                              v
                                   G plug-in editor window
                                              |
                                              v
                                   H host editor acceptance
                                              |
                                              v
                              I packaging -> J differential acceptance -> public release
```

### Slice A: processor and asset contract

Branch `synth/asset-resolver`, followed by the source, filter, modulation, and effect slices under [Full synthesis](full-synthesis.md). Each native slice gives the processor one more tested sound rule.

Tests:

- A missing active asset blocks a candidate and names its slot.
- A fixed processor render returns exact samples on repeat at the same rate and block size.
- The full callback allocates no memory.

### Slice B: safe engine handoff

Branch `host/engine-selection`. Add the shared candidate publication, retirement, device generation, MIDI replay, and desktop engine choice. Keep the ROLI VST3 adapter as an independent candidate.

Tests:

- A failed or stale candidate leaves held notes and accepted audio active.
- Engine switches keep one device and preserve the current MPE layout.
- Rapid edits and shutdown do not destroy state on the audio thread.

### Slice C: Solstice VST3 target

Branch `plugin/solstice-vst3`. Add the JUCE processor wrapper, state codec, parameters, local asset compile, and shared processor handoff. Add a plugin-host smoke executable.

Tests:

- A host test scans the bundle, prepares it at several rates and block sizes, and renders fixed MIDI.
- State round trips preserve exact preset bytes and performance values.
- Corrupt state and missing assets preserve the previous accepted state.
- A new instance restores and renders the first event before the worker has any startup delay.
- A 64-frame block and a 2,048-frame block keep the same sample offset and processor state as the equivalent 128-frame render.
- A separately built bundle from the same source retains the manufacturer code, plug-in code, and parameter IDs.

### Slice D: shared editor module

Branch `editor/shared-module`. Move the code in [Share one editor](#share-one-editor) to `src/editor` and `host/LiveOutput` to `synth`. Add `EditorEngine`, `EditorPlatform`, `EditorController`, `EditorView`, `app/DesktopEditorEngine`, and the fit-scale function. Put favorites and playlist writes under the library mutex. `Main.cpp` composes `EditorView` with the desktop engine and platform. Update the module paths in `docs/ARCHITECTURE.md`. The desktop application keeps its behavior.

Tests:

- The existing app, UI, and preset tests pass without a changed expectation.
- Every existing gallery snapshot stays pixel-identical.
- A fake `EditorEngine` receives one `applyPreset` with the changed field IDs for one value edit and one effect move.
- The configure check fails when `solstice_editor` links `solstice_app`, `solstice_host`, `solstice_setup`, or `solstice_soundpacks`.
- Two processes add different favorites to one file in interleaved read and write steps, and the file holds both. A playlist edit in the same steps keeps both changes or refuses the stale one.
- A wait for the library mutex that passes two seconds fails the write, and the favorites file stays unchanged.
- The `*` marker and the **Save** conflict check give the same results with the saved digest as with the saved bytes.
- **Save** of an open file that is gone writes the file again at the same path with the same UUID. It also makes the missing folder. **Save** of a file that another application changed gives the conflict result.

### Slice E: plug-in shell profile

Branch `ui/plugin-shell`. Add `ShellProfile`, the engine badge states, `Retry`, `MIDI Settings…`, and the MPE-only settings modal to match mocks 60 and 61 and their layout contract rows. Add the gallery sections and snapshots. A Claude Opus 5.5 agent does the UI layout.

Tests:

- The layout contract passes for the plug-in shell in the loading, ready, and error states and for the MIDI settings modal.
- Snapshots `shell-plugin-canvas`, `shell-plugin-75`, `dialog-midi-settings-canvas`, and `dialog-midi-settings-75` match.
- Each page and overlay renders the same pixels in both profiles outside the top bar rectangle.
- `INSTALL` and `Select VST3` are not in the plug-in focus order.

### Slice F: plug-in engine and state version 2

Branch `plugin/editor-engine`. Add `PluginEditorEngine`, the editor note queue and note-off fallback table, the live output and feedback publication, and the parameter gesture edges. Add `setDocument`, the state version 2 codec, and the message-thread restore post.

Tests:

- State version 2 round trips the document block, the editor scale, and every version 1 field.
- A version 1 state opens as a draft without the `*` marker. A version 3 frame stays byte for byte.
- A worker thread calls `getStateInformation` in a loop while the editor loads, edits, saves, and uses **Save As** 1,000 times. Each state decodes, and its requested bytes and **Save** target come from one commit revision.
- A `setStateInformation` that arrives during an edit leaves the newer revision in the controller. The processor refuses the commit of the older edit.
- A posted restore for an older revision does not replace a newer document in the controller.
- A piano note reaches `processBlock` at offset 0 without allocation, and a full queue drops the note-on without a held voice.
- Queue a piano note-on and a note-off with a release velocity of 0.7. The voice releases once with 0.7 for Lift, and the fallback table stays at 0.
- Queue 1,000 piano notes and releases at a normal rate. Each voice releases once with its own release velocity.
- Accept a note-on, fill the queue, and release the key. The note-off does not enter the queue, and the table holds its sequence number. The voice releases once at the next block with a release velocity of 0.
- Write a fallback for a note-on that is still in the queue. The voice starts and releases in the same block. A new press of the same key in that block keeps sounding.
- One editor drag gives one begin and one end gesture on the host parameter.
- The live output snapshot of a fixed render matches the desktop snapshot of the same render.

### Slice G: plug-in editor window

Branch `plugin/editor-window`. Add `SolsticeAudioProcessorEditor`, controller ownership in the processor, attach and detach, the plug-in `EditorPlatform`, the resizable fixed-ratio window, and keyboard focus. `hasEditor` returns true. Add a Changeset for the plug-in editor.

Tests:

- Open and close the editor 50 times during edits and library scans. No callback reaches a destroyed view, and the document and history stay.
- Close the window with an open **Open** chooser, then choose a file. The document opens, and the next window shows it.
- Destroy the instance with an open **Open** chooser, then complete the chooser. No file is written, and no callback reaches the destroyed controller or processor.
- Set a version 2 state before the window opens for the first time, then open the window. The editor shows the restored preset, the `*` marker, and the **Save** target.
- The window keeps the 1461 to 972 ratio and refuses a size under the 68% floor.
- The plug-in finds the My presets folder from `setup.userPresets` and from the Documents default.
- Each spec acceptance from 17 to 21 passes against the statically linked processor with desktop tests on.

### Slice H: host editor acceptance

Branch `plugin/editor-acceptance`. Extend `tests/plugin/HostLoadTests.cpp` and add a host-acceptance result for a DAW.

Tests:

- The bundle test loads `Solstice.vst3` through the JUCE VST3 format, opens the editor, loads a fixture preset, edits a value, and reads the state. It destroys the instance, creates a new one, sets the state, and opens the editor. The requested bytes, the `*` marker, and the **Save** target match. The performance values, the MPE layout, and the window size match. The first block plays the accepted preset.
- The bundle test closes and opens the editor during a pending candidate compile.
- `tools/host-acceptance.ps1` asks for a DAW result. The tester loads a factory preset, edits each page, records a macro drag, and uses **Save As**. The tester saves the project, closes the DAW, reopens the project, and checks the editor state and the sound. The report is `incomplete` without this result.

### Slice I: packaging and source distribution

Branch `plugin/package`. Add the installer entry, signing allowlist, ZIP, notices, and source-build instructions.

Tests:

- Packaging lists every binary and source artifact.
- A clean machine can install, scan, save, reopen, and play the bundle through both the manual ZIP path and the elevated system path.

### Slice J: differential acceptance

Branch `host/synthesis-acceptance`. Run the same fixed-MIDI contexts through the desktop processor, Solstice VST3, Equator2, and ROLI Studio Player VST3. Record repeat-run noise, then set feature tolerances from that noise.

Tests:

- One case passes for each source, each shared filter, each effect family, each route family, and each MPE dimension.
- Desktop and VST3 native renders match exactly.
- Missing and unsupported cases block explicitly instead of producing silent or partial audio.

## Not in this phase

The plug-in does not show onboarding, the ROLI Studio Player patch, the `INSTALL` page, or the audio device settings. The application and the DAW own them. The plug-in does not implement host automation for every synth field, sample editing, time stretching, or user VST3 plug-ins. A later editor page, for example [PRISM](../specs/PRISM.md), joins the plug-in through `EditorView` in its own phase. The desktop and plug-in do not claim sample-for-sample identity with Equator2. Compatibility proof uses the documented scalar and shape metrics.
