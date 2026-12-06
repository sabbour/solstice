# Phase 1 design: onboarding and native patching

Issue: #3. Product behavior: [ONBOARDING.md](../specs/ONBOARDING.md). Patch boundary: [ARCHITECTURE.md](../ARCHITECTURE.md#patch-implementation-boundary). Build foundation: [Phase 0 design, Slice A](phase-0-preset-core.md#slice-a-build-foundation-blocks-everything). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#onboarding) and [DESIGN.md](../../DESIGN.md).

## What this phase delivers

Solstice checks the installed ROLI Studio Player EXE and VST3 and the two folders that it needs. If setup is incomplete, onboarding shows each target path and its state. The user can fix the folders and approve an Administrator operation to patch the two binaries. If the operation stops partway through, the next launch can recover the pair.

When both targets are patched and both folders are ready, the user can select `Continue to Synth Editor`. A later launch with a complete setup goes directly to `SYNTH`. This phase supplies a `SYNTH` placeholder. Issue #4 replaces it with the editor.

## Starting point

When the design started, the repository had no build system and no `src/`. Phase 0 supplied an x64 build because `ROLI Studio Player.vst3` ships its Windows binary under `Contents\x86_64-win`. On the ARM64 development machine, Solstice and its tools use x64 emulation to load it.

`Patch-RoliStudioPlayer.ps1` already patched both installed targets. The original `*.before-equator2-presets.bak` files still had the original hashes. A test can copy those backups to a temporary folder and compare the C++ patch output with the PowerShell output without Administrator access. The script remains a manual fallback and the reference for the native implementation.

## Finding and inspecting the paths

OneDrive redirects the user Documents folder on the development machine. The path under `%USERPROFILE%` can point to the wrong folder. The app uses the Known Folder API for `FOLDERID_Documents\ROLI\Equator2\Presets` and `FOLDERID_PublicDocuments\ROLI\Soundpacks`.

`src/win` provides `knownFolder(Documents | PublicDocuments | ProgramData)` and computes SHA-256 with BCrypt in `sha256File`. It examines each component of a full path for reparse points. The Windows error mapping distinguishes `busy` from other failures. For a file replacement, a sharing violation or access denied on an open image counts as `busy`. For the inspection read, only a sharing or lock violation counts as `busy`. Access denied on that read comes from the file ACL, so the target is `unreadable`.

`src/setup` keeps the two supported 1.4.1 targets in one `constexpr` `CompatibilityTable`. It records their original hashes, patched hashes, RVAs, before bytes, and after bytes. The PE mapper, planned as `PeMap::fileOffset(bytes, rva, length)` and implemented as `fileOffset` in `src/setup`, mirrors the PowerShell bounds checks. A test reads `Patch-RoliStudioPlayer.ps1` so the script and the table cannot change independently without a test failure.

Inspection is read-only. Its contract is `inspect(targets, folders) -> SetupReport`. The report gives each target a hash and one state: `missing`, `original`, `patched`, `unsupported`, `busy`, or `unreadable`. The backup has one state: `none`, `valid-original`, or `mismatch`. The report also holds the pending journal flag and the folder states. The app uses these facts to show what the user must do before entering the editor. Inspection opens each target with read, write, and delete sharing, so a running EXE or a VST3 that a host loaded still gives its hash. A target is `busy` only when another process denies this read. The helper checks for other users of a target only before it writes that target, because only a write needs exclusive access. A loaded image keeps no file handle, so a share-none read open succeeds while a host has the VST3 loaded. The check therefore opens the target for exclusive write. That open fails for an open handle and for an image map, and it writes no bytes.

## Replacing two binaries as one operation

The two binaries form one patch transaction. If the second replacement fails after the first succeeds, setup must restore both originals. That requires a verified backup of each target before either replacement and a journal that survives a restart.

The PowerShell `File.Replace` operation left a `~RF*.TMP` file beside the VST3. The C++ path uses `replaceFile` and removes its temporary files. `replaceFile` calls `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH`. `writeFileDurable` creates a temporary file in the same directory with `CREATE_NEW` and flushes it with `FlushFileBuffers`. This puts the temporary file on the same volume as its destination.

The helper creates `FOLDERID_ProgramData\Solstice\setup` and uses an exclusive handle on a lock file there. The directory ACL gives write access to Administrators and SYSTEM and read access to Users. This lets the app see pending recovery while the helper owns changes to the journal. The journal, `FOLDERID_ProgramData\Solstice\setup\pair-journal`, uses a simple line format. The helper writes a temporary file and renames it to replace the journal atomically.

`applyPair()` runs in the helper under the setup lock. It inspects both targets again, then refuses missing, unsupported, busy, or unreadable targets and mismatched backups before it writes. If the pair is not already patched, it opens both targets for exclusive write and refuses with `busy` before it writes a backup or the journal. For each missing backup of an original target, it copies the target to a temporary file, flushes the copy, and verifies its original hash. It then renames the file to its `.bak` name. With two valid original backups in place, it writes the pair journal.

For the first original target, the helper builds the patched image in memory and checks the before bytes as it applies the patch. It writes a temporary file and verifies the patched hash before replacement. Then it replaces the target and verifies that the saved file has the same patched hash. It repeats this sequence for the second original target.

The design called for a journal update after each step in that sequence. The implementation records `prepared` before either replacement. It records `exe-patched` and `both-patched` after the respective target hashes pass. Recovery uses the target hashes, so it can resolve a stop between these journal updates.

If a patch step fails after the journal exists, the helper restores both targets from the verified backups. It verifies both original hashes before it reports the failure. A successful patch or a verified rollback removes the journal.

If the process stops first, `recoverPair(journal)` inspects the targets again. If both are patched, recovery finishes by removing the journal. If one or both are not patched, recovery restores both from the verified backups. Recovery never writes over a target with an unexpected hash.

The setup core accepts a fault hook. Tests can stop the operation at each journal step and start recovery from the state that step leaves on disk.

## Showing what the user can do next

The setup core knows about files and backups. The view in `src/ui` needs the result of that work, not access to the files. `src/ui/panels/OnboardingView` consumes an `OnboardingViewModel` and shows a page inside `AppShell`. The model has two target rows with label, path, version, state, short hash, and backup state. It also carries two folder rows, a pending-recovery banner, a busy flag, error text, and enabled flags.

The page sends an `OnboardingActionEvent` with an action from `OnboardingAction { PatchPair, RecoverPair, ChangeFolder, CreateFolders, Continue }`. `ChangeFolder` carries the folder index. The app handles these actions, so the view can show progress and errors without starting a service. If a target is unsupported, busy, or unreadable, the page disables Patch. Continue requires two patched targets, two ready folders, an idle app, and no pending recovery.

The page follows [`.impeccable/mocks/00-onboarding.png`](../../.impeccable/mocks/00-onboarding.png) and uses only `Tokens.h` values. `theme/SolsticeTheme` supplies `SolsticeLookAndFeel`, which inherits from JUCE `LookAndFeel_V4`. It uses the palette and dimension hues in [DESIGN.md](../../DESIGN.md). The page uses `ActionButton`, `StatusBadge`, `SectionTile`, and `ProgressBar` from `src/ui/components`. The text uses Simple Technical English. Issue #4 extends these primitives for the editor.

## Keeping Administrator access in the helper

Patching writes to protected install paths, but inspecting setup and using the app do not require Administrator access. Phase 1 built `solstice-setup-helper.exe` with an embedded `requireAdministrator` manifest. Patch and Recover start it with `ShellExecuteExW` and the `runas` verb. The app stays unelevated, including when it creates folders.

The helper accepts `--apply-pair` and `--recover` and takes no paths. It uses the shared resolver to find the fixed targets in the Program Files and Common Files Known Folders. It inspects the targets again and accepts regular files without reparse points and with hashes from the table. It returns a documented exit code. These checks keep the app from passing a different target or a stale readiness result to the helper.

`src/app` owns the main window and calls `inspect()` in a background job at startup. It routes to `OnboardingView` or the `SYNTH` placeholder with the result. It waits for Patch and Recover in a background job so the window can still respond. After each helper operation, the app inspects again before it changes the page state. An unsupported or unpatched target keeps the user in onboarding.

## Build order

Slices D and E started in parallel after Phase 0 Slice A merged. Slice F needed the setup core to act on the files and the UI to send the request. Each slice used its own worktree and branch from `main`, with a local review, a pull request, and a rebase merge.

```text
A foundation ──┬─> B preset core ───────┐
               ├─> C VST3 probe ────────┴─> C final adapter wiring
               ├─> D win + setup core ──┐
               └─> E onboarding UI ─────┴─> F helper + app flow
```

### Slice D (#3): Windows utilities and setup core

Slice D added Windows path and file operations, inspection, the pair transaction, and restart recovery. Synthetic PE files and a test table let the tests exercise these cases without the installed targets:

| Area | Tests |
| --- | --- |
| Inspection and preflight | Report missing, busy, and unsupported targets. Refuse a mismatched backup. |
| Pair patch and recovery | Restore the first target after a second-target failure. Inject a crash after each journal step, then call `recoverPair`. Leave an already-patched pair unchanged. |
| Patch data | Reject PE bounds errors and match the compatibility table to the PowerShell script. |

The opt-in `realhost` parity test copies the original `.bak` backups to a temporary folder and runs `applyPair` there. The test compares the results with the patched hashes in the table.

### Slice E (#3): onboarding UI

Slice E added the theme, the primitives that onboarding uses, and the page. Pure view-model tests cover the Continue and Patch decisions. They require patched targets and ready folders for Continue and reject unsupported or busy targets for Patch.

### Slice F (#3): elevated helper and app startup flow

Slice F connected startup inspection, the helper operations, and the route from onboarding to `SYNTH`. It added a Changeset entry for each user-visible behavior. The helper tests cover its two commands, rejection of other arguments, and the exit code for each setup error.

## Not in this phase

Issue #4 adds the component gallery, the editor, and the other controls. Issue #7 adds Soundpack installation and its recovery. Soundpack recovery stays separate from pair-patch recovery because it restores individual packs, not the EXE and VST3 as a pair.
