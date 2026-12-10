# Phase 3 design: VST3 host and audible preview

Issue: #5. Spec: [`VST3_HOST.md`](../specs/VST3_HOST.md). Host contract: [`ARCHITECTURE.md`](../ARCHITECTURE.md#vst3-host) and [`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md#vst3-state-contract). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#synth).

## What this phase delivers

At the end of this phase, Solstice makes sound. After onboarding, the app loads the patched ROLI Studio Player VST3 and gives it the `init MPE` preset. When you play a MIDI keyboard, you hear that preset through the default audio output. The top bar shows `VST3 Ready`.

If the plugin does not load, the top bar shows `VST3 Error` and a `Select VST3` button. You can then pick the plugin bundle with a file dialog.

The editor controls still change only the screen. Phase 4 (#6) connects them to the plugin.

## Starting point

Phase 0 proved the difficult part. `PresetStateAdapter` turns an `.equatorpreset` document into a state that the plugin accepts. `HostSession` loads the plugin, sets and reads its state, and renders a fixed MIDI note offline. The real-host test loads presets A, B, and A again into one plugin instance, and each render has the expected level.

Five parts are missing before the app can use this:

1. The loop that loads a preset and waits for the plugin to accept it is in the test and in the probe tool. Production code does not have it, and the loop blocks its thread for up to 20 seconds.
2. `HostSession::load` loads any VST3 instrument, including the wrong plugin. It has no check for ROLI Studio Player.
3. No code opens an audio device or a MIDI input.
4. No code finds the macro and level parameters.
5. The top bar has no plugin status.

The sections that follow solve these five parts in order.

## Loading a preset into the plugin

### How the plugin behaves

The plugin applies a new state some time after the host calls `setStateInformation`, on the message thread. Thus the host must keep the message loop running and read the state back until the new preset shows in it.

Two more facts make this harder. First, an early readback can show the plugin graph with an empty preset uuid. This is a normal step, not an error. Second, three to four seconds after the plugin loads, it can restore its own startup preset. This replaces the preset that Solstice set. In some runs, this restore does not occur. [`PRESET_FORMAT.md`](../specs/PRESET_FORMAT.md#equator2-node) records these observations.

As a result, "the readback shows the expected uuid" is not enough after a fresh load. The uuid must stay in the readback until the startup restore can no longer occur.

### The reload state machine

The reload steps live in a small state machine, `host/PresetReload`. It does not call the plugin, start a timer, or read a clock. A driver calls the plugin and gives each readback to the machine. The machine then tells the driver what to do next.

```text
start(revision, presetDocument, currentState, settlePolls) -> Action
onReadback(readbackState) -> Action
Action = SetState(blob) | Poll | Done(readbackState) | Failed(error)
```

This split has two benefits. Unit tests can feed readbacks to the machine directly, without the plugin and without waiting. Also, the test and the app can use the same logic with different drivers:

- `host::reloadBlocking(session, document)` is for the real-host test and the probe. It dispatches Windows messages between polls and blocks until the machine finishes. It replaces the two copied loops.
- The app drives the machine with a `juce::Timer`, so the message thread never blocks.

The machine works like this:

- `start` builds the new state with `PresetStateAdapter` and returns `SetState`.
- The driver sets the state and then reads it back every 250 ms. It gives each readback to `onReadback`.
- When the readback has the expected uuid, the machine counts it as a match. A readback with a different uuid sets the count back to zero.
- The machine returns `Done` after `settlePolls + 1` matches in sequence. For the first reload after a plugin load, the driver uses 24 settle polls, which is 6 seconds. This covers the startup restore. For a later reload in the same instance, the driver uses 0, so the first match is enough.
- One attempt lasts a maximum of 80 polls (20 seconds). If the uuid does not settle in that time, the machine builds the state again from the last readback and returns `SetState`. This starts a new attempt. After three attempts, it returns `Failed`.
- If the outer plugin state cannot be decoded, the machine returns `Failed` with the decode error. A valid readback with an empty uuid or a transient `stateData` payload error gives `Poll`. Equator2 can expose incomplete state bytes during a reload.

To tell "empty uuid", "transient payload error", and "outer decode error" apart, the adapter gets `PresetStateAdapter::readLoadedPreset(state) -> {uuid, error, transient}`. The current `loadedPresetUuid` returns an empty string for all error cases. It stays for existing callers.

Each action carries a revision number. If the app starts a new load while an old one runs, the driver drops the actions of the old revision.

## Loading the right plugin

Two checks make sure that Solstice talks to the patched ROLI Studio Player.

First, `HostSession::load` reads the plugin name from the VST3 description. If the name is not `ROLI Studio Player`, the load returns `Unsupported VST3 plugin: <name>.` The existing errors stay: missing path, no instrument, failed load, and no output channel.

Second, the app makes sure that the plugin binary is the patched one. Onboarding already does a hash check of the patched file at `<CommonFiles>\VST3\ROLI Studio Player.vst3\Contents\x86_64-win\ROLI Studio Player.vst3`. When the user selects a different bundle, the app hashes the binary inside it with `win::sha256File`. It compares the result with the patched VST3 hash in `setup::kCompatibilityTable`. An unpatched plugin does not load Equator2 presets, so this check stops a silent failure.

## Playing sound live

`host/LiveAudio` connects the plugin to the default audio output and to all MIDI inputs. It owns one `juce::AudioDeviceManager` and one `juce::AudioProcessorPlayer`. The player is the audio callback. It sends MIDI to the plugin and copies the plugin output to the device. No Solstice code runs on the audio thread.

The order of the steps is important, because the player and the session both use the same plugin instance:

- The offline render calls `processBlock` directly. The player calls it from the audio thread. Both must not run at the same time. Thus `HostSession` gets `isLive()`. While the session is live, `renderFixedMidi` returns `Render needs an offline host. Close live audio first.`
- The player prepares the plugin with the device sample rate and block size. The offline render needs 48,000 Hz and 512 samples. Thus `close` prepares the plugin again with the fixed format.
- The player keeps a pointer to the plugin. If the session is destroyed first, the audio thread uses freed memory. Thus the owner must call `close` before it destroys or replaces the session.

`open(session)` does these steps:

1. Open the default output device with two output channels and no input channels. If no device opens, return `No audio output device is available.` The session stays offline.
2. Mark the session live, and release the offline preparation of the plugin.
3. Give the plugin to the player. The player prepares it for the device format.
4. Add the player as the audio callback and as the callback of each enabled MIDI input.

`close()` does the same steps in the opposite order. It removes the callbacks, takes the plugin away from the player, closes the device, prepares the plugin for 48,000 Hz and 512 samples, and marks the session offline. The destructor calls `close()`.

A preset reload can also occur while audio plays. `HostSession::setState` already suspends processing. But suspension does not stop an audio block that is in progress. Thus `setState` also holds the plugin callback lock while it sets the state. The lock waits for the current block to end. Each exit path resumes processing.

## Finding the macro and level parameters

Phase 4 will move the macros through live VST3 parameters. This phase finds the macro parameters and the `Volume` parameter, as [`VST3_HOST.md`](../specs/VST3_HOST.md) asks. Phase 4 changes their values.

`host::findPerformanceParameters(const ParameterResult&)` looks up each parameter by its exact name and keeps its ID and index:

| Solstice control | VST3 parameter name |
| --- | --- |
| Macro 1 | `Synth Macro 1` |
| Macro 2 | `Synth Macro 2` |
| Macro 3 | `Synth Macro 3` |
| X | `Synth Macro 4` |
| Y | `Synth Macro 5` |
| Level | `Volume` |

The plugin has five synth macros and no parameter with the name X or Y. The editor shows Macro 1 to 3, X, and Y. Thus X and Y use macros 4 and 5. If a name is missing, the result holds `VST3 parameter is missing: <name>.`

## How the app puts it together

The app gets one new service, `app/HostService`. It owns the session, the reload driver, and `LiveAudio`, and it runs on the message thread. The flow is:

1. The first editor page shows. The status becomes `VST3 Loading`.
2. The service finds the plugin path. It uses the `host.pluginPath` setting first. If the setting is empty, it uses the bundle that onboarding checked.
3. A background job hashes the plugin binary and compares it with the patched hash.
4. Back on the message thread, the service loads the plugin. It makes the `init MPE` preset from the canonical baseline with a new UUID, and it starts the reload. The editor shows the same `init MPE` values, so the sound and the screen agree.
5. When the reload is done, the service opens live audio. The status becomes `VST3 Ready`.
6. If a step fails, the status becomes `VST3 Error` with the error text.

When the user presses `Select VST3`, a native file dialog opens for a `.vst3` bundle. The selected bundle goes through steps 3 to 5. If it reaches `VST3 Ready`, the app saves its path in `host.pluginPath`.

A user can select a second bundle while the first one still loads. To keep the old load from overwriting the new one, each load request gets a new revision number before the hash job starts. The hash result, each timer step, and each reload action carry that number. The service ignores a result with an old number.

Before the service replaces or destroys a session, it stops the timer and closes live audio.

## What the top bar shows

The mock shows `VST3 Ready` with a green dot at the right of the top bar. `AppShell` gets `setHostStatus(HostStatusModel)`. The model has a state (`Loading`, `Ready`, or `Error`), a short text, and a detail text.

The badge shows only in editor mode. Onboarding keeps its page name at the right of the top bar. `Ready` uses the success tone, and `Loading` uses the caption tone. `Error` uses the error tone and adds a `Select VST3` button. The detail text is the badge tooltip, so the bar stays short when an error is long. The shell sends the button press to the app through a callback, like the tab and GLOBAL callbacks. The shell does not call the host.

## Build order

```text
A host core ──> B live audio ──┐
C top bar status ──────────────┴─> D app wiring
```

Slices A and C are independent and start together. Slice B waits for A, because both change `HostSession`. Slice D connects everything and closes the issue. Each slice has its own worktree, branch, and pull request.

### Slice A: reload machine, identity check, parameter lookup

Branch `host/reload`. Add `PresetReload`, `readLoadedPreset`, `reloadBlocking`, and `findPerformanceParameters`. Add the name check to `HostSession::load`. Move the real-host test and the probe to `reloadBlocking`.

Tests:

- With 0 settle polls, the first matching readback gives `Done`.
- A valid readback with an empty uuid gives `Poll`. A later match gives `Done`.
- With 24 settle polls, a startup restore after a match sets the count back to zero. `Done` comes on the 25th match in sequence.
- An attempt that ends after a startup restore gives `SetState` again. After three attempts, the machine gives `Failed`.
- A readback with bad bytes gives `Failed` with the decode error.
- `readLoadedPreset` gives an empty uuid and no error for a valid state with no preset. It gives an error for bad bytes.
- The parameter lookup finds all six parameters in a test list and reports a missing name.
- Real host: the A, B, A test uses `reloadBlocking`. The lookup finds all six parameters in the real plugin.

### Slice B: live audio

Branch `host/live-audio`. Add `LiveAudio` and `HostSession::isLive`. Block the offline render while live, and prepare the fixed format again on close. Hold the plugin callback lock in `HostSession::setState`.

Tests:

- An offline render on a live session returns the live-host error.
- Real host: reload preset B while live audio plays. The reload finishes, and the render after `close` matches preset B.
- Real host: play live audio for one second, close it, and render offline. The render RMS is more than 0.000001.

### Slice C: top bar status

Branch `ui/host-status`. A Claude Opus 5.5 agent builds this slice. Add `HostStatusModel`, `setHostStatus`, the badge, and the `Select VST3` button to `AppShell`. Use only the values in `Tokens.h`. Add the three states to the component gallery and update the snapshots.

Tests:

- The badge text and tone follow each state.
- The button shows for `Error` only. Each press sends one callback.
- The badge hides during onboarding.
- In the narrow layout, the tabs, GLOBAL, the unsaved marker, and the badge all stay visible.

### Slice D: app wiring

Branch `app/host-service`. Add `HostService`, connect it in `Main.cpp`, and add the patched-hash check for a selected bundle. Update `ARCHITECTURE.md` for the VST3 host and the runtime threads. Add a Changeset.

Tests:

- The plugin path comes from the setting first and from the onboarding target second.
- An unpatched bundle gives an error, and `host.pluginPath` keeps its old value.
- A hash result or a timer step with an old revision has no effect.
- Manual test: start the app with the patched plugin. The top bar shows `VST3 Ready`, and a MIDI keyboard plays the `init MPE` sound.

## Not in this phase

- Control wiring, live macro changes, and preset reload on control release. Phase 4 (#6) adds them.
- The on-screen piano and the analyzer. Phase 4 connects the piano as an MPE instrument ([`MPE_PIANO.md`](../specs/MPE_PIANO.md)).
- An audio or MIDI device selector. The app uses the default output device and all MIDI inputs.
- Automated load tests in Equator2 and the Studio Player EXE. These stay manual acceptance steps.
