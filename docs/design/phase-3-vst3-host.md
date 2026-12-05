# Phase 3 design: VST3 host and audible preview

Issue: #5. Product behavior: [`SPEC.md` Phase 3](../specs/SPEC.md#phase-3-vst3-host) and [section 5](../specs/SPEC.md#5-vst3-auditioning). Host contract: [`ARCHITECTURE.md`](../ARCHITECTURE.md#vst3-host) and [`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md#vst3-state-contract). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#synth).

## Facts that drive the design

- Phase 0 added `host/HostSession` and `host/PresetStateAdapter`.
- `HostSession` loads the plugin, lists parameters, reads and sets state, and renders fixed MIDI offline at 48,000 Hz and 512 samples.
- `tests/host/RealHost.cpp` loads presets A, B, and A again in one instance and passes.
- The reload loop is in the test and again in `tools/vst3-probe/main.cpp`. Production code has no reload loop.
- The plugin applies state on the message thread. Thus the reload loop must dispatch messages.
- Three to four seconds after load, the plugin can restore a startup preset over a new state.
- The test loop blocks its thread for up to 20 seconds. The app must not block the message thread.
- `HostSession::load` loads every VST3 instrument. It has no identity check for ROLI Studio Player.
- `renderFixedMidi` calls `processBlock` directly. An audio device must not call `processBlock` at the same time.
- No code opens an audio device or a MIDI input.
- Setup does a hash check of the patched VST3 binary at `<CommonFiles>\VST3\ROLI Studio Player.vst3\Contents\x86_64-win\ROLI Studio Player.vst3`.
- `setup::kCompatibilityTable` holds the patched hash. `win::sha256File` hashes a file.
- The parameter names are `Synth Macro 1` to `Synth Macro 5` and `Volume`. The plugin has no parameter with the name X or Y.
- The mock shows a `VST3 Ready` status with a green dot at the right of the top bar.
- The Phase 2 editor state holds the `init MPE` values. `preset::emitCanonical` makes the same document with a new UUID.

## Decisions

### Preset reload is a pure state machine in `host`

`host/PresetReload` holds the reload steps as pure logic. A driver gives it each readback and does each action that it returns.

```text
start(revision, presetDocument, currentState, settlePolls) -> Action
onReadback(readbackState) -> Action
Action = SetState(blob) | Poll | Done(readbackState) | Failed(error)
```

- `start` builds the blob with `PresetStateAdapter` and returns `SetState`.
- The driver polls every 250 ms. Each poll gives one readback to `onReadback`.
- `onReadback` returns `Done` after the readback uuid equals the expected uuid on `settlePolls + 1` sequential polls.
- A different uuid sets this count to zero.
- For the first reload after load, the driver sets `settlePolls` to 24 (6 seconds). This window covers the startup restore.
- For a later reload in the same instance, the driver sets `settlePolls` to 0.
- An attempt has a maximum of 80 polls (20 seconds). Before this limit, an unsettled uuid gives `Poll`.
- At the end of an attempt, the machine builds a new blob from the last readback and returns `SetState`.
- After three attempts, the machine returns `Failed`.
- Each action carries the revision. A driver drops an action for an old revision.
- The machine counts polls. It reads no clock. Thus tests give it readbacks directly.

The machine reads the uuid with a new function, `PresetStateAdapter::readLoadedPreset(state) -> {uuid, error}`. An early readback can hold a valid state with an empty uuid. For this state, the machine returns `Poll`. If the adapter cannot decode a readback, the machine returns `Failed` with the adapter error. Existing callers keep `loadedPresetUuid`.

Two drivers use the machine:

- `host::reloadBlocking(session, document)` dispatches Windows messages between polls. The real-host test and the probe use it in place of their copied loops.
- The app drives the machine with a `juce::Timer` on the message thread.

### Plugin identity check at load

`HostSession::load` requires the plugin name `ROLI Studio Player`. For a different name, it returns `Unsupported VST3 plugin: <name>.` The existing errors stay: missing path, no instrument, failed load, and no output channel.

### Live audio and MIDI in `host/LiveAudio`

`host/LiveAudio` owns one `juce::AudioDeviceManager` and one `juce::AudioProcessorPlayer`.

- `open(session)` opens the default output device with two output channels and no input channels.
- `open` enables each MIDI input device and sends its messages to the player.
- `LiveAudio` borrows the session. The owner must call `close()` before it destroys or replaces the session.
- The destructor calls `close()`.
- `HostSession` gets `isLive()`. While the session is live, `renderFixedMidi` returns `Render needs an offline host. Close live audio first.`
- If no output device opens, `open` returns `No audio output device is available.` The session stays offline at 48,000 Hz and 512 samples.

`open` uses this order:

1. Open the device. If the device does not open, return the error.
2. Mark the session live. Call `releaseResources` on the plugin.
3. Call `player.setProcessor (plugin)`. The player prepares the plugin with the device rate and block size.
4. Add the player as the audio callback and as the callback for each enabled MIDI input.

`close` uses the opposite order:

1. Remove the MIDI input callbacks and the audio callback.
2. Call `player.setProcessor (nullptr)`. The player releases the plugin.
3. Close the device.
4. Call `prepareToPlay (48000, 512)`. Mark the session offline.

`HostSession::setState` suspends processing. Then it holds the plugin callback lock while it sets the state. The lock waits for the audio block in progress to end. Each exit path resumes processing.

The audio thread runs the JUCE player callback and the plugin. Solstice code on the audio thread stays at zero lines.

### Parameter discovery

`host::findPerformanceParameters(const ParameterResult&) -> PerformanceParameters` finds the ID and index of each slot by exact name:

| Slot | Parameter name |
| --- | --- |
| Macro 1 | `Synth Macro 1` |
| Macro 2 | `Synth Macro 2` |
| Macro 3 | `Synth Macro 3` |
| X | `Synth Macro 4` |
| Y | `Synth Macro 5` |
| Level | `Volume` |

If a name is missing, the result holds the error `VST3 parameter is missing: <name>.`

### App composition

The app adds `app/HostService`. It owns the session, the reload driver, and `LiveAudio`. It runs on the message thread. It does these steps:

1. After the app shows the first editor page, set the status to `VST3 Loading`.
2. Get the plugin path from the `host.pluginPath` setting.
3. If the setting is empty, use the bundle that holds the VST3 target from setup.
4. In a thread pool job, hash the inner binary of the bundle. Compare it with the patched VST3 hash in `setup::kCompatibilityTable`.
5. On the message thread, load the session. Emit the canonical baseline with a new UUID. Start the reload.
6. When the reload returns `Done`, open live audio. Set the status to `VST3 Ready`.
7. If a step fails, set the status to `VST3 Error` with the error text. The error status shows the `Select VST3` action.

`Select VST3` opens a native file chooser for a `.vst3` bundle. The selected path goes through steps 4 to 6. After step 6, the app writes the path to `host.pluginPath`.

Each load request gets a new revision before the hash job starts. The hash result, each timer step, and each reload action carry this revision. The app drops a result for an old revision.

Before the app replaces or destroys the session, it stops the timer and closes live audio.

### Shell status

`AppShell` gets `setHostStatus(HostStatusModel)`. The model holds a state (`Loading`, `Ready`, or `Error`), a text, and a detail text.

- While navigation shows, the shell shows a `StatusBadge` at the right of the top bar.
- `Ready` uses the success tone. `Loading` uses the caption tone.
- `Error` uses the error tone and shows an `ActionButton` with the label `Select VST3`.
- The badge tooltip is the detail text.
- The shell sends the action through a callback. The app handles the action.

## Work slices

```text
A host core ──> B live audio ──┐
C shell status ────────────────┴─> D app wiring
```

Slices A and C start together. Slice B starts after A merges, because both slices change `HostSession`. Each slice has one worktree, one branch, and one pull request.

### Slice A: reload machine, identity check, parameter discovery (`host/reload`)

- Add `PresetReload`, `reloadBlocking`, and `findPerformanceParameters`.
- Add the identity check to `HostSession::load`.
- Change `tests/host/RealHost.cpp` and `tools/vst3-probe/main.cpp` to use `reloadBlocking`.

Tests:

- With `settlePolls` 0, the machine returns `Done` on the first matching readback.
- For a valid readback with an empty uuid, the machine returns `Poll`. A later match gives `Done`.
- With `settlePolls` 24, a startup restore after a match sets the count to zero. The machine returns `Done` on the 25th sequential match.
- At the end of an attempt after a startup restore, the machine returns `SetState` again.
- After three attempts, the machine returns `Failed`.
- For a readback that the adapter cannot decode, the machine returns `Failed` with the adapter error.
- For a valid state with no preset, `readLoadedPreset` returns an empty uuid and no error. For bad bytes, it returns an error.
- Parameter discovery finds all six slots in a synthetic list. For a missing name, it returns the missing-parameter error.
- Real host (`realhost`): the A, B, A proof uses `reloadBlocking`. Discovery finds all six slots in the real plugin.

### Slice B: live audio (`host/live-audio`)

- Add `LiveAudio` and `HostSession::isLive`.
- Block offline render while the session is live. After `close`, prepare the fixed format again.
- Hold the plugin callback lock in `HostSession::setState`.

Tests:

- An offline render on a live session returns the live-host error.
- Real host (`realhost`): reload preset B while live audio is open. The reload returns `Done`. The render after `close` matches preset B.
- Real host (`realhost`): open live audio on the default device for one second. Close it, then render offline. The render RMS is more than 0.000001.

### Slice C: shell host status (`ui/host-status`)

Give this slice to a Claude Opus 5.5 agent.

- Add `HostStatusModel` and `setHostStatus` to `AppShell`.
- Add the badge and the `Select VST3` action to the top bar. Use the values in `Tokens.h`.
- Add a gallery state for each host state. Update the shell snapshots.

Tests:

- The badge text and tone follow each state.
- The action shows for `Error` and hides for `Loading` and `Ready`. Each press sends one callback.
- The badge hides while navigation is hidden.
- In the narrow layout, the tabs, GLOBAL, the unsaved marker, and the badge stay visible.

### Slice D: app wiring (`app/host-service`)

- Add `app/HostService` and connect it in `Main.cpp`.
- Add the patched-hash check for a selected bundle.
- Update `ARCHITECTURE.md` (VST3 host and runtime threading). Add a Changeset.

Tests:

- The plugin path comes from the setting first and from the setup target second.
- A bundle with an unpatched hash returns an error. The `host.pluginPath` setting keeps its value.
- The app drops a hash result or a timer step for an old revision.
- Manual test: start the app with the patched plugin. The status shows `VST3 Ready`. A MIDI keyboard plays the `init MPE` sound.

## Out of scope

- Control wiring, macro value changes, and preset reload on control release. Phase 4 adds them (#6).
- The UI piano and the analyzer.
- An audio or MIDI device selector. The app uses the default output device and all MIDI inputs.
- Equator2 and Studio Player EXE load checks. These stay manual acceptance steps.
