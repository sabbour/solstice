# Phase 3 design: VST3 host and audible preview

Issue: #5. Product behavior: [`SPEC.md` Phase 3](../specs/SPEC.md#phase-3-vst3-host) and [section 5](../specs/SPEC.md#5-vst3-auditioning). Host contract: [`ARCHITECTURE.md`](../ARCHITECTURE.md#vst3-host) and [`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md#vst3-state-contract). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#synth).

## Facts that drive the design

- Phase 0 added `host/HostSession` and `host/PresetStateAdapter`. `HostSession` loads the plugin, lists parameters, reads and sets state, and renders fixed MIDI offline at 48,000 Hz and 512 samples.
- `tests/host/RealHost.cpp` proves A, B, and A again in one instance. The proof passes.
- The reload loop is in the test and again in `tools/vst3-probe/main.cpp`. Production code has no reload loop.
- The reload loop must dispatch messages. The plugin applies state on the message thread. It can replace a new state with a startup preset three to four seconds after load.
- The test loop blocks the thread for up to 20 seconds. The app cannot block the message thread.
- `HostSession::load` accepts any VST3 instrument. It does not check that the plugin is ROLI Studio Player.
- `renderFixedMidi` calls `processBlock` directly. An audio device must not call `processBlock` at the same time.
- No code opens an audio device or a MIDI input.
- Setup verifies the patched VST3 binary at `<CommonFiles>\VST3\ROLI Studio Player.vst3\Contents\x86_64-win\ROLI Studio Player.vst3`. `setup::kCompatibilityTable` holds the patched hash. `win::sha256File` hashes a file.
- The parameter names are `Synth Macro 1` to `Synth Macro 5` and `Volume`. The plugin has no parameter named X or Y.
- The mock shows a `VST3 Ready` status with a green dot at the right of the top bar.
- The Phase 2 editor state holds the `init MPE` values. `preset::emitCanonical` makes the same document with a new UUID.

## Decisions

### Preset reload is a pure state machine in `host`

`host/PresetReload` holds the reload steps. It has no timer and no thread. A driver calls it.

```text
start(revision, presetDocument, currentState, settlePolls) -> Action
onReadback(readbackState) -> Action
Action = SetState(blob) | Poll | Done(readbackState) | Failed(error)
```

- `start` builds the blob with `PresetStateAdapter` and returns `SetState`.
- The driver polls every 250 ms. Each poll gives one readback to `onReadback`.
- `onReadback` returns `Done` when the readback uuid equals the expected uuid on `settlePolls + 1` sequential polls. A different uuid resets this count.
- The startup restore can replace the state three to four seconds after load. For the first reload after load, the driver sets `settlePolls` to 24 (6 seconds). For a later reload in the same instance, `settlePolls` is 0.
- `onReadback` returns `Poll` while the uuid is not settled and the attempt has less than 80 polls (20 seconds).
- If the attempt ends, the machine builds a new blob from the last readback and returns `SetState`. It makes three attempts and then returns `Failed`.
- Each action carries the revision. A driver drops an action for an old revision.
- The machine uses a poll count, not a clock. Tests give it readbacks directly.

The machine reads the uuid with a new `PresetStateAdapter::readLoadedPreset(state) -> {uuid, error}`. An early readback can have a valid state with an empty uuid. The machine polls again for it. A state that the adapter cannot decode returns `Failed` with the adapter error. `loadedPresetUuid` stays for existing callers.

Two drivers use the machine:

- `host::reloadBlocking(session, document)` dispatches Windows messages between polls. The real-host test and the probe use it. Remove their copied loops.
- The app drives the machine with a `juce::Timer` on the message thread.

### Plugin identity check at load

`HostSession::load` accepts only a description with the name `ROLI Studio Player`. Any other plugin returns `Unsupported VST3 plugin: <name>.` The load keeps the existing errors for a missing path, no instrument, a failed load, and no output channel.

### Live audio and MIDI in `host/LiveAudio`

`host/LiveAudio` owns one `juce::AudioDeviceManager` and one `juce::AudioProcessorPlayer`.

- `open(session)` opens the default output device with two channels and no input. It enables every MIDI input device and sends its messages to the player.
- `LiveAudio` borrows the session. The owner must call `close()` before it destroys or replaces the session. The destructor calls `close()`.
- `HostSession` gets `isLive()`. `renderFixedMidi` returns `Render needs an offline host. Close live audio first.` while the session is live.
- If no output device opens, `open` returns `No audio output device is available.` The session stays offline and prepared at 48,000 Hz and 512 samples.
- No device selector UI is in this phase. The app uses the default output device.

`open` uses this order:

1. Open the device. If this fails, stop and return the error.
2. Mark the session live and call `releaseResources` on the plugin.
3. Call `player.setProcessor (plugin)`. The player prepares the plugin with the device rate and block size.
4. Add the player as the audio callback and as the callback for each enabled MIDI input.

`close` uses the opposite order:

1. Remove the MIDI input callbacks and the audio callback.
2. Call `player.setProcessor (nullptr)`. The player releases the plugin.
3. Close the device.
4. Call `prepareToPlay (48000, 512)` and mark the session offline.

`HostSession::setState` suspends processing and then holds the plugin callback lock while it sets the state. The lock waits for a block that is in progress. Every exit path resumes processing.

The audio callback is the JUCE player callback. Solstice adds no code to the audio thread.

### Parameter discovery

`host::findPerformanceParameters(const ParameterResult&) -> PerformanceParameters` finds the IDs and indices by exact name:

| Slot | Parameter name |
| --- | --- |
| Macro 1 | `Synth Macro 1` |
| Macro 2 | `Synth Macro 2` |
| Macro 3 | `Synth Macro 3` |
| X | `Synth Macro 4` |
| Y | `Synth Macro 5` |
| Level | `Volume` |

If a name is missing, the result has the error `VST3 parameter is missing: <name>.` This phase connects no UI callback to these parameters.

### App composition

The app adds `app/HostService`. It owns the session, the reload driver, and `LiveAudio`. It runs on the message thread.

1. After the app shows the first editor page, it sets the status to `VST3 Loading`.
2. It finds the plugin path. It uses the saved `host.pluginPath` setting first. Otherwise it uses the bundle that contains the VST3 target from setup.
3. A thread pool job hashes the inner binary of the bundle. The hash must equal the patched VST3 hash in `setup::kCompatibilityTable`.
4. On the message thread, it loads the session, emits the canonical baseline with a new UUID, and starts the reload.
5. When the reload is `Done`, it opens live audio and sets the status to `VST3 Ready`.
6. Any failure sets the status to `VST3 Error` and the error text. The error status has a `Select VST3` action.
7. `Select VST3` opens a native file chooser for a `.vst3` bundle. A new path goes through steps 3 to 5. A good path goes into `host.pluginPath`.

Each load request gets a new revision before the hash job starts. The hash result, each timer step, and each reload action check the revision. A result for an old revision does nothing. It does not load a plugin, change the status, or write `host.pluginPath`.

Before the app replaces or destroys the session, it stops the timer and closes live audio.

### Shell status

`AppShell` gets `setHostStatus(HostStatusModel)`. The model has a state (`Loading`, `Ready`, `Error`), a text, and a detail text. The shell shows a `StatusBadge` at the right of the top bar while navigation shows. `Ready` uses the success tone. `Loading` uses the caption tone. `Error` uses the error tone and shows an `ActionButton` with the label `Select VST3`. The tooltip of the badge is the detail text. The shell sends the action through a callback. The shell calls no plugin code.

## Work slices

```text
A host core ──> B live audio ──┐
C shell status ────────────────┴─> D app wiring
```

Slices A and C start together. B starts after A merges because both change `HostSession`. Each slice has one worktree, one branch, and one pull request.

### Slice A: reload machine, identity check, parameter discovery (`host/reload`)

- Add `PresetReload`, `reloadBlocking`, and `findPerformanceParameters`.
- Add the identity check to `HostSession::load`.
- Change `tests/host/RealHost.cpp` and `tools/vst3-probe/main.cpp` to use `reloadBlocking`.

Tests:

- With `settlePolls` 0, the machine returns `Done` when the first readback matches.
- The machine returns `Poll` for a valid readback with an empty uuid, and then `Done` for a late match.
- With `settlePolls` 24, a match followed by a startup restore resets the count. The machine does not return `Done` before 25 sequential matches.
- The machine sends `SetState` again when a startup restore replaces the state and the attempt ends.
- The machine returns `Failed` after three attempts.
- The machine returns `Failed` with the adapter error for a readback that the adapter cannot decode.
- `readLoadedPreset` returns an empty uuid and no error for a valid state with no preset, and an error for bad bytes.
- Parameter discovery finds all six slots in a synthetic list and reports a missing name.
- Real host (`realhost`): the A, B, A proof uses `reloadBlocking`. Discovery finds all six slots in the real plugin.

### Slice B: live audio (`host/live-audio`)

- Add `LiveAudio` and `HostSession::isLive`.
- Block offline render while live. Prepare the fixed format again after `close`.
- Hold the plugin callback lock in `HostSession::setState`.

Tests:

- An offline render on a live session returns the live-host error.
- Real host (`realhost`): reload preset B while live audio is open. The reload completes, and the render after `close` matches preset B.
- Real host (`realhost`): open live audio on the default device, wait one second, close, then render offline. The render is not silent.

### Slice C: shell host status (`ui/host-status`)

Give this slice to a Claude Opus 5.5 agent.

- Add `HostStatusModel` and `setHostStatus` to `AppShell`.
- Add the badge and the `Select VST3` action to the top bar. Use only `Tokens.h` values.
- Add a gallery state for each host state. Update the shell snapshots.

Tests:

- The badge text and tone follow each state.
- The action shows only for `Error` and sends one callback for each press.
- The badge does not show while navigation is hidden.
- The narrow layout keeps the tabs, GLOBAL, the unsaved marker, and the badge visible.

### Slice D: app wiring (`app/host-service`)

- Add `app/HostService` and connect it in `Main.cpp`.
- Add the patched-hash check for a selected bundle.
- Update `ARCHITECTURE.md` (VST3 host and runtime threading) and add a Changeset.

Tests:

- The plugin path comes from the setting first and from the setup target second.
- A bundle with an unpatched hash returns an error and changes no setting.
- A hash result or a timer step for an old revision does nothing.
- Manual check: start the app with the patched plugin. The status shows `VST3 Ready`. A MIDI keyboard plays the `init MPE` sound.

## Out of scope

- Control wiring, macro value changes, and preset reload on control release. Phase 4 adds them (#6).
- The UI piano and the analyzer.
- An audio or MIDI device selector.
- Equator2 and Studio Player EXE load checks. These stay manual acceptance steps.
