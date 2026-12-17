# Standalone launch and optional ROLI Setup

Issue: [#384](https://github.com/sabbour/solstice/issues/384). Spec: [Standalone launch and ROLI Setup](../specs/ONBOARDING.md). Architecture: [Patch implementation boundary](../ARCHITECTURE.md#patch-implementation-boundary). Existing pages: [Setup](../../.impeccable/mocks/README.md#onboarding) and [INSTALL](../../.impeccable/mocks/README.md#soundpacks).

## What this phase delivers

On a new computer, the first page is `SYNTH`. You can play the initial sound and save your own preset before you install any ROLI software. If a previous patch stopped between file replacements, Solstice opens recovery first. This protects the Studio Player installation without asking every user to prepare it.

## Starting point

`MainWindow::start` in `src/app/Main.cpp` shows `OnboardingView` while a worker resolves all setup paths and hashes the Studio Player files. `completeInspection` uses `canEnterEditor` from `OnboardingState.cpp`. That function uses the **Continue** button state. It requires two patched binaries and two ready folders.

[Phase 1](phase-1-onboarding.md) prepared Studio Player for the hosted engine. Today `HostService::start` ignores its VST3 path argument and selects `AudioEngine::Solstice`. The [canonical preset](../specs/PRESET_FORMAT.md#canonical-baseline-and-new-preset-path) comes from generated data. The app can start that engine before it knows whether Studio Player exists.

## Check the pair journal before the first page

If Windows cannot resolve one Known Folder, `setup::defaultSetupPaths` returns no paths. A problem with Documents can thus hide an interrupted patch under ProgramData. Give `SetupService` a read-only check for `ProgramData\Solstice\setup\pair-journal` that uses the ProgramData Known Folder alone. Share the path calculation with the helper. Keep the protected target paths independent of both content folders so that recovery can run without them.

The existing `fileExists` in `src/setup/Setup.cpp` treats every attribute error as absence. The setup worker must distinguish three results. Put the route decision in `OnboardingState.cpp` so that app tests can exercise it without a desktop window. `MainWindow` applies the result on the message thread before it enables navigation or starts audio:

| Result | First action |
| --- | --- |
| Windows reports a missing file or parent directory | Open `SYNTH` with the native engine. |
| The journal exists | Show `OnboardingView` in recovery mode. Inspect the pair on the setup worker. |
| Windows cannot resolve or inspect the journal path | Show the error and offer a retry. Keep the editor and a new patch unavailable. |

The app requests `--recover` after the user selects recovery. The helper resolves its fixed paths again and holds the setup lock. `recoverPair` checks the journal version, paths, phase, and live hashes. A crash can occur between a replacement and a journal update, so the hashes decide the result. The helper keeps a complete patched pair or restores the originals. An invalid journal or an unknown target hash stops recovery.

After the helper exits, the worker checks the journal again. A pending journal takes priority over the helper result, even after a patch from `INSTALL`. A failed check returns to the error state. Once the journal is absent, startup can enter `SYNTH` even after rollback to two originals. A late inspection result must never reopen setup or dismiss recovery.

## Start the editor independently of content folders

On a clear journal check, `MainWindow` calls `showEditorPage` for `Synth` instead of `setBusy`. `EditorController::showPage` already starts the desktop host through `editorShown`. Keep the same session and host for later page changes. Move the constructor calls to `discoverWavetables` and `discoverInstruments` off the first-page path. The catalog results can populate the selectors after the editor opens.

The setup worker reads a copy of `setup.userPresets` from the message thread. A saved path takes priority. Otherwise, the worker resolves Documents through Windows and appends `ROLI\Equator2\Presets`. This keeps [My presets](../specs/PRESET_LIBRARY.md#background) and the Solstice VST3 on the same path. Reuse the folder checks from `setup::ensureFolders` for one folder at a time. Create missing parents with normal user access. Reject a file, a reparse point, or an unreadable path instead of replacing it.

Publish the usable path through `EditorController::setPaths` and `SoundpackController::setUserPresets`. Until the path is ready, keep saves that need My presets from writing to a relative path. Show a folder error at the affected action and keep unsaved edits. **Change** updates both consumers and the saved path. Discard an older folder result after a new choice.

Resolve the public target separately with `soundpacks::defaultInstallPaths`. Start `SoundpackController` once with the resolved paths, even if the public target does not exist yet. Its install worker checks the separate holding folder for [per-pack recovery](../specs/SOUNDPACKS.md#install-or-replace-a-pack). If Windows cannot resolve Public Documents, report the error on `INSTALL` instead of constructing a relative install path. The editor never waits for this work.

## Give both entry points one setup page

The desktop menu sends a typed request through `EditorPlatform`, like the existing device settings command. `InstallPage` sends a typed action to the app. Both call the same `MainWindow` handler. It remembers the current page and shows the existing `OnboardingView` in `AppShell`. Returning restores that page without a new document or a new engine. The plug-in profile has neither command.

Opening `INSTALL` requests a read-only inspection for its folder and patch badges. Opening **ROLI Setup** requests current results for the full page. Use the existing setup worker and publish results on the message thread. `makePatchBadges` and `soundpackRootError` feed `SoundpackController`. A missing folder message directs the user to **Create** in **ROLI Setup** rather than a restart.

Separate the return action in `deriveControls` from patch eligibility. Missing files can disable **Patch** without trapping the user in setup. A running helper or unresolved recovery prevents a return. Keep **Patch** and **Recover** mutually exclusive.

Under the setup lock, the helper checks the journal again before a new patch. A pending journal or a failed check stops the patch. This protects a journal that appeared after inspection.

Keep the [pair transaction](phase-1-onboarding.md#replacing-two-binaries-as-one-operation) in `setup`. The app passes an operation, never target paths. The helper checks both hashes, backup states, patch bytes, and exclusive write access before the corresponding writes. It retains both original backups, journals before replacement, checks each atomic replacement, and rolls back the pair on failure. Refresh the setup page and `INSTALL` from disk after each operation. The [VST3 host](../specs/VST3_HOST.md#start-the-host) still checks the selected bundle before load.

## Keep a missing sample local to its preset

`synth::compileRuntimePreset` reports `MissingAsset` with a source number and asset ID. Preserve that detail through `host/LiveAudioEngine.cpp` and `HostService` so the user can identify the missing sample. A failed candidate leaves the accepted processor in place. The error belongs to the requested preset revision, not to setup. A later successful load clears it. Keep asset lookup on the compiler worker and preserve the original preset reference.

## Build order

The path split makes recovery independent of content folders. Both setup commands must work before the app removes the old startup route. The last slice exercises the new route with an incomplete library.

```text
A  Journal and folder checks -> B  Optional setup -> C  Native launch -> D  Missing assets
```

### Slice A: Separate the journal and folder checks

Branch `setup/standalone-paths`. Extract the journal check and single-folder operation in `setup`. Reuse the protected paths in the helper.

In `tests/setup`, distinguish a missing journal from a denied read. Use synthetic targets to interrupt the patch after each journal write. Check that a second patch preserves the journal and recovery works without the content folders. Test recursive preset folder creation, a file in the way, and a reparse point.

### Slice B: Open ROLI Setup on demand

Branch `app/optional-roli-setup`. Connect both commands, the return action, and the `INSTALL` status updates. Update the setup and `INSTALL` mocks and matching gallery cases with the page changes.

In `tests/app`, open setup from each command with an unsaved edit. Exercise cancellation and return to the previous page. Use a test helper with synthetic originals to complete the pair patch. Check the two patched hashes, original backups, cleared journal, refreshed badges, and unchanged edit. In `tests/ui`, check that a pending journal disables return and a new patch.

### Slice C: Launch the native engine

Branch `app/standalone-launch`. Replace the startup use of `canEnterEditor` with the journal decision. Start the library and Soundpack jobs independently of editor entry.

Update `OnboardingStateTests.cpp` and `EditorViewStateTests.cpp` to separate launch from patch eligibility. In an app test with empty ROLI paths, check the first page, native engine selection, and a playable `init MPE`. Expect no binary inspection or helper call. Save a preset under redirected Documents and repeat with a saved folder. A denied folder write must leave the edit open.

Restart with a journal after the first replacement. Check that recovery precedes audio and navigation, cancellation keeps recovery open, and a verified rollback opens `SYNTH`. Repeat with a completed pair and a remaining journal. With a Soundpack journal alone, check that the install worker runs and the first page stays `SYNTH`.

### Slice D: Show the missing asset

Branch `app/standalone-asset-errors`. Carry the native diagnostic to the editor and test the next load in `HostServiceTests.cpp`. Use a preset with an active sample reference and an empty catalog. Check the source number, asset ID, unchanged processor, and usable editor tabs. Load a built-in sound and check that playback resumes and the error clears.

## Not in this phase

[Phase 1](phase-1-onboarding.md) owns the supported Studio Player version and patch data. [Soundpack installation](../specs/SOUNDPACKS.md) owns pack validation and replacement. The [Solstice VST3](../specs/SOLSTICE_VST3.md) keeps its own startup behavior inside the DAW.
