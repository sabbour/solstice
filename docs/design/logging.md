# Runtime logging and crash dump capture

Issue: [#193](https://github.com/sabbour/solstice/issues/193). Specs: [Preset library](../specs/PRESET_LIBRARY.md#play-a-preset) and [VST3 auditioning](../specs/VST3_HOST.md#play-and-hear-changes). Architecture: [Runtime threading](../ARCHITECTURE.md#runtime-threading).

## What this phase delivers

After a preset fails to open or play, the user can find the last completed step in a local log. A crash marker links the log to a Windows minidump. Together they identify the selected preset, distinguish a file error from a VST3 error, and show where the plugin stopped.

## Starting point

`SolsticeApplication` in `src/app/Main.cpp` starts the main window and checks setup readiness. It has no runtime log or crash handler. `src/win/Win.cpp` already resolves the Windows Local AppData known folder.

`PresetBrowserRegistration.cpp` sends `LoadPreset` and `stepPreset` through the same preset open function after the unsaved changes prompt. `PresetWiring` then asks `src/app/HostService.cpp` to reload the document. `HostService` can queue a newer document while the active reload completes. Its timer reads state back because the [plugin applies state after the call returns](../specs/PRESET_FORMAT.md#state-replacement-and-readback).

`HostSession::setState` suspends audio, takes the JUCE callback lock, and calls `setStateInformation`. It returns an error for a C++ exception. An unhandled Windows access violation can stop the process before the service updates the VST3 status.

## Local log and privacy

Solstice resolves Local AppData with `win::knownFolder` and writes to `%LOCALAPPDATA%\Solstice\logs\solstice.log`. The log holds one structured UTF-8 record per line. Each record includes a UTC timestamp, a session ID, an event name, and an outcome or step. The sink escapes line breaks in values and limits the byte count of each record without splitting a UTF-8 character.

The sink rotates before a write exceeds 2 MiB and keeps two archives, `solstice.log.1` and `solstice.log.2`. Rotation removes the oldest archive and moves the active log to `solstice.log.1`. The sink reserves space for the crash marker on each write. If the directory or log is unavailable, Solstice continues the original operation and retries the log on a later write.

The log uses preset file basenames, library categories, format versions, and access states. It omits full paths, library row IDs, user search text, preset contents, audio, plugin state, and proprietary ROLI payloads. Error records use known stages and error codes instead of raw exception messages or plugin text. Diagnostics stay on the device. Users choose which files to share. A minidump contains stack memory, so users must treat it as private.

## Module and thread boundaries

`win` owns the log directory, sink, rotation, and Windows crash helpers. The sink accepts generic fields and knows nothing about presets. `app` owns the sink for the application lifetime and supplies it to `host`. The sink outlives the main window and its workers. `preset` remains pure C++ over bytes and contains no logging, JUCE, or Win32 code. UI components still send typed actions without access to services.

The sink serializes writes and rotation with a mutex. Only the message thread and background workers call the normal sink. They release application and plugin locks before doing log I/O. The audio callback does zero log allocations, takes zero log locks, and does zero log file I/O. Neither `HostService` nor `LiveAudio` calls the sink from `processBlock` or a callback that processes audio or MIDI.

## Trace preset selection and VST3 calls

`Main.cpp` starts diagnostics before window creation on desktop launches and records the native version. The startup flow records the onboarding and setup results, including readiness, patch or recovery outcomes, and entry into the editor. `PresetSession` records the start and result of Open, Save, and Save As. These records include the basename, format version, and access state as each value becomes known.

`PresetBrowserRegistration.cpp` records `LoadPreset` and `stepPreset` before the unsaved changes prompt. A step records its direction and whether it found a preset. The unsaved changes flow records whether the request proceeds or stops. `PresetLibrary::workerLoop` records scan start and finish by generation. The finish record gives factory, user, and unreadable counts and an outcome such as canceled.

`HostService` records the plugin load steps, reload steps, status transitions, and errors. It creates a new operation ID for each reload and copies the preset basename, version, and access state with the active or pending document. The pending document receives its own context. This keeps a new selection from replacing the identity of the preset in the active reload. The plugin load records use the bundle basename and host revision.

The host writes records before and after plugin calls, including load, state reads, and state writes. The sink writes each start record to the file before the call, so process termination does not lose it to a user-space buffer. `HostSession::setState` writes its records outside the callback lock. It publishes the operation ID and current step in one lock-free value before suspend, state write, and resume. It clears that value on return.

The crash marker records that value for a fault on the host thread. A fault on another thread records its own thread ID without claiming that it occurred inside the active call. A start record with no return, plus the crash marker, distinguishes a fault in `setStateInformation` from a fault during readback or resume. The return record distinguishes success from a C++ error. The reload result distinguishes a successful return from successful preset readback.

## Capture unhandled exceptions

`SolsticeApplication` overrides `JUCEApplicationBase::unhandledException` and records the exception category, source basename, and line number. It does not log `what()` because exception text can contain paths or preset data. This callback reports the exception to the log. A fatal exit uses the crash path.

On Windows, `win` registers handlers with `std::set_terminate` and `SetUnhandledExceptionFilter` before plugin load. The top-level filter supplies the Windows exception context. The terminate handler captures the current thread context and labels the event as C++ termination. The first handler to claim the crash signals a dedicated worker with the faulting thread ID and context. The handler uses a preallocated request and waits up to five seconds for the worker. The crash worker does the file I/O, even for a fault on the audio callback thread.

After a handler claims a crash, the normal sink stops accepting writes. The worker opens `solstice.log` for append and writes a short crash marker without taking the normal sink mutex. This handle denies rename during crash capture, so rotation does not move the marker to an archive. The marker records the session ID, UTC time, faulting thread ID, exception code or termination reason, and intended dump basename.

The worker then calls `MiniDumpWriteDump` once with the faulting thread context and `MiniDumpNormal | MiniDumpWithoutOptionalData`. The filename `crash-<UTC>-<pid>.dmp` links the dump to the marker. If the dump write fails, the worker removes the incomplete file and logs the Windows error code. At startup, Solstice keeps the five newest dumps.

The crash worker uses paths and handles prepared during startup and never calls JUCE or the plugin. If the worker stalls, the timeout lets the process exit rather than hang in the crash handler. The fatal paths end the process and do not resume plugin work. Normal shutdown stops application workers before it removes the crash handlers and closes the sink.

## Build order

The sink comes first because the app events and crash worker use the same directory and record format. After the sink, the app events and crash capture can proceed in parallel.

### Slice A: Log sink

Branch `win/runtime-log`. This slice adds the path, sink, UTF-8 records, and rotation. Windows tests exercise a small size limit and verify archive order, retention, and intact records from concurrent writers. An unwritable path test verifies that the caller receives control without an exception.

### Slice B: App and host events

Branch `app/runtime-log-events`. This slice adds startup, setup, preset, library, and host events. Tests use project fixtures and fake host calls to verify preset open and save outcomes, scan counts, and the ordered reload records. A queued reload test verifies that the active and pending records keep different preset identities. A privacy test passes path and payload text in errors and verifies that the records omit it. A review traces the audio and MIDI callbacks to make sure that they never enter the sink.

### Slice C: Crash capture

Branch `win/crash-dumps`. This slice adds the JUCE exception report, fatal handlers, crash marker, and minidump. Tests verify path and record formatting, including absent exception information. A Windows child process exercises termination and an unhandled access violation. The parent verifies that each child exits, the marker names a readable minidump, and crash capture works while the normal sink mutex is held.

The combined slices run the focused Windows and app tests and `.\tools\repo\checks.ps1 -Base origin/main`. The implementation adds a Changeset that names the diagnostic folder.

## Not in this phase

The user shares diagnostic files manually. This phase adds no upload service and no new UI.
