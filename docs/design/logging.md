# Runtime logging and crash dump capture

Issue: [#193](https://github.com/sabbour/solstice/issues/193). Specs: [Preset library](../specs/PRESET_LIBRARY.md#play-a-preset) and [VST3 auditioning](../specs/VST3_HOST.md#play-and-hear-changes). Architecture: [Runtime threading](../ARCHITECTURE.md#runtime-threading).

## What this phase delivers

After a preset fails to open or play, the user can find the last completed step in a local log. A crash marker links the log to a Windows minidump. Together they identify the selected preset, distinguish a file error from a VST3 error, and show where the plugin stopped.

## Starting point

`SolsticeApplication` in `src/app/Main.cpp` starts the main window and checks setup readiness. It has no runtime log or crash handler. `src/win/Win.cpp` already resolves the Windows Local AppData known folder.

`PresetBrowserRegistration.cpp` sends `LoadPreset` and `stepPreset` through the same preset open function after the unsaved changes prompt. `PresetWiring` then asks `src/app/HostService.cpp` to reload the document. `HostService` can queue a newer document while the active reload completes. Its timer reads state back because the [plugin applies state after the call returns](../specs/PRESET_FORMAT.md#state-replacement-and-readback).

`HostSession::setState` suspends audio, takes the JUCE callback lock, and calls `setStateInformation`. It returns an error for a C++ exception. An unhandled Windows access violation can stop the process before the service updates the VST3 status.

## Local log and privacy

Solstice resolves Local AppData with `win::knownFolder` and creates `solstice-<timestamp>-<pid>.log` in `%LOCALAPPDATA%\Solstice\logs`. The timestamp is the UTC start time. Each process writes to its own log, so instances do not share a log file. Each UTF-8 line has a timestamp, a session ID, an event name, and an outcome or step. The sink escapes line breaks and limits each record without splitting a UTF-8 character.

The sink caps each log at 2 MiB. Before a record exceeds that limit, the sink truncates the same file and writes a rollover record before the new record. This gives each long session space for new events. At startup, Solstice keeps the ten newest session logs by start time. An open log denies deletion, so cleanup skips older logs from live sessions and removes them on a later launch. If the directory or log is unavailable, Solstice continues the original operation and retries on a later write.

The log uses preset file basenames, library categories, format versions, and access states. It omits full paths, library row IDs, user search text, preset contents, audio, plugin state, and proprietary ROLI payloads. Error records use known stages and error codes instead of raw exception messages or plugin text. Diagnostics stay on the device. Users choose which files to share. A minidump contains stack memory, so users must treat it as private.

## Module and thread boundaries

`win` owns the log directory, sink, retention, and Windows crash helpers. The sink accepts generic fields and knows nothing about presets. `app` owns the sink for the application lifetime and supplies it to `host`. The sink outlives the main window and its workers. `preset` remains pure C++ over bytes and contains no logging, JUCE, or Win32 code. UI components still send typed actions without access to services.

The sink serializes writes and rollover with a mutex in the current process. Only the message thread and background workers call the normal sink. They release application and plugin locks before doing log I/O. The audio callback does zero log allocations, takes zero log locks, and does zero log file I/O. Neither `HostService` nor `LiveAudio` calls the sink from `processBlock` or a callback that processes audio or MIDI.

## Trace preset selection and VST3 calls

`Main.cpp` starts diagnostics before window creation on desktop launches and records the native version. The startup flow records the onboarding and setup results, including readiness, patch or recovery outcomes, and entry into the editor. `PresetSession` records the start and result of Open, Save, and Save As. These records include the basename, format version, and access state as each value becomes known.

`PresetBrowserRegistration.cpp` records `LoadPreset` and `stepPreset` before the unsaved changes prompt. A step records its direction and whether it found a preset. The unsaved changes flow records whether the request proceeds or stops. `PresetLibrary::workerLoop` records scan start and finish by generation. The finish record gives factory, user, and unreadable counts and an outcome such as canceled.

`HostService` records the plugin load steps, reload steps, status transitions, and errors. It creates a new operation ID for each reload and copies the preset basename, version, and access state with the active or pending document. The pending document receives its own context. This keeps a new selection from replacing the identity of the preset in the active reload. The plugin load records use the bundle basename and host revision.

The host writes records before and after plugin calls, including load, state reads, and state writes. The sink writes each start record to the file before the call, so process termination does not lose it to a user-space buffer. `HostSession::setState` writes its records outside the callback lock. It publishes the operation ID and current step in one lock-free value before suspend, state write, and resume. It clears that value on return.

The crash marker records that value for a fault on the host thread. A fault on another thread records its own thread ID without claiming that it occurred inside the active call. A start record with no return, plus the crash marker, distinguishes a fault in `setStateInformation` from a fault during readback or resume. The return record distinguishes success from a C++ error. The reload result distinguishes a successful return from successful preset readback.

## Capture unhandled exceptions

`CMakeLists.txt` adds `JUCE_CATCH_UNHANDLED_EXCEPTIONS=1` to `solstice_juce_headers`. The `solstice_juce` object library links that target as `PUBLIC`, so the JUCE sources and their callers both see the definition. This enables the catch in JUCE message dispatch. `SolsticeApplication` overrides `JUCEApplicationBase::unhandledException` and records the exception category, source basename, and line number. It omits `what()` because exception text can contain paths or preset data.

### Capture fatal faults in a separate process

Solstice starts its own unelevated `solstice-crash-helper.exe` before plugin load. The helper ships next to `Solstice.exe` and loads DbgHelp in its own process. Startup shares a request, signal handles, and a process handle for memory read, process query, and exit notification. The helper monitors a single Solstice session and exits after capture or normal shutdown. The elevated setup helper remains separate.

`win` registers `std::set_terminate` and `SetUnhandledExceptionFilter` before plugin load. The Windows filter passes the faulting thread ID and exception pointers in the Solstice address space. The terminate handler prepares equivalent exception pointers in reserved storage with the current thread context and a C++ termination code. The first handler uses a lock-free claim to publish the request and signal the helper. The request includes the process ID and the operation ID and step for a fault on the host thread. The handler allocates no memory, takes no application locks, and does no file I/O.

The handler waits up to five seconds for the helper, so the faulting thread and its exception pointers stay valid during capture. A second fault waits for the same signal and leaves the first request intact. After the signal or timeout, the process exits without resuming plugin work. If the helper cannot start, normal logging continues and the fatal path exits without an in-process dump.

The helper first writes `crash-<timestamp>-<pid>.txt` in the log directory. The crash marker records the session log basename, faulting thread ID, reason, host step data, and intended dump basename. It stays separate from the session log, so capture never waits for the log mutex or a rollover. The helper calls `MiniDumpWriteDump` with `MiniDumpNormal | MiniDumpWithoutOptionalData` and `ClientPointers=TRUE` for exception pointers in Solstice. The helper reads Solstice memory from outside the process, so the Solstice loader lock cannot block code execution in the helper.

The dump uses `crash-<timestamp>-<pid>.dmp` with the same UTC crash time as the marker. If the dump write fails, the helper removes the incomplete dump and records the Windows error in the marker. The helper signals completion after it closes the files. Startup keeps the five newest crash reports and deletes older markers and dumps together. An open marker denies deletion, so startup skips that report until capture ends.

## Build order

The sink comes first because the app events and crash helper use the same directory and session ID. After the sink, the app events and crash capture can proceed in parallel.

### Slice A: Log sink

Branch `win/runtime-log`. This slice adds the path, sink, UTF-8 records, and retention. Windows tests verify rollover at a small size limit and intact records from concurrent writers. A two-process test verifies distinct files and checks that startup cleanup keeps the ten newest logs without deleting an open log. An unwritable path test verifies that the caller receives control without an exception.

### Slice B: App and host events

Branch `app/runtime-log-events`. This slice adds startup, setup, preset, library, and host events. Tests use project fixtures and fake host calls to verify preset open and save outcomes, scan counts, and the ordered reload records. A queued reload test verifies that the active and pending records keep different preset identities. A privacy test passes path and payload text in errors and verifies that the records omit it. A review traces the audio and MIDI callbacks to make sure that they never enter the sink.

### Slice C: Crash capture

Branch `win/crash-dumps`. This slice adds the JUCE exception report, fatal handlers, helper, and packaging. A JUCE test application throws from a callback posted with `MessageManager::callAsync` and runs the Windows message loop. The test verifies that `unhandledException` writes a record without a direct call to the override.

Windows child processes exercise C++ termination and an unhandled access violation. The parent verifies that each child exits and that its marker links to the session log and a readable minidump. Fault tests hold the sink mutex or loader lock in the target to verify that the helper still reports the crash. A stalled helper test verifies that the target exits after the bounded wait.

The combined slices run the focused Windows and app tests and `.\tools\repo\checks.ps1 -Base origin/main`. The implementation adds a Changeset that names the diagnostic folder.

## Not in this phase

The user shares diagnostic files manually. This phase adds no upload service and no new UI.
