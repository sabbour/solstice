# Phase 1 design: onboarding and native patching

Issue: #3. Product behavior: [`SPEC.md` Phase 1](../specs/SPEC.md#phase-1-first-launch-onboarding). Patch boundary: [`ARCHITECTURE.md`](../ARCHITECTURE.md#patch-implementation-boundary). Build foundation: [Phase 0 design, Slice A](phase-0-preset-core.md#slice-a-build-foundation-blocks-everything).

## Facts that drive the design

- The repository has no build system and no `src/` yet.
- `ROLI Studio Player.vst3` ships only `Contents\x86_64-win`. The development machine is ARM64.
- Solstice and its tools build as **x64** to load the plugin through x64 emulation on ARM64.
- The installed EXE and VST3 targets are patched.
- The original `*.before-equator2-presets.bak` backups exist with the original hashes.
- The backups support a non-admin C++ patch parity test in a temporary folder.
- The user preset folder is `FOLDERID_Documents\ROLI\Equator2\Presets`.
- OneDrive redirects this user preset folder. Use the Known Folder API instead of `%USERPROFILE%`.
- Soundpacks live in `FOLDERID_PublicDocuments\ROLI\Soundpacks`.
- `File.Replace` in the PowerShell tool left a `~RF*.TMP` file beside the VST3.
- The C++ path uses `MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)`.
- The C++ path removes its temporary files.

## Slice D (#3): Windows utilities and setup core

Put these functions in `src/win`:

- The `sha256File` function uses BCrypt.
- The `knownFolder(Documents | PublicDocuments | ProgramData)` function resolves Known Folders.
- The reparse-point check examines each component of the full path.
- The `writeFileDurable` function creates a temporary file in the same directory.
- The `writeFileDurable` function uses `CREATE_NEW` and `FlushFileBuffers`.
- The `replaceFile` function uses `MoveFileExW` replacement and write-through.
- The *busy* error mapping identifies *busy*.
- The error mapping handles other failures.

The *busy* state includes a sharing violation and access denied on an open image.

Put these items in `src/setup`:

- A single constexpr `CompatibilityTable` with the two 1.4.1 targets.
- The table contains original hashes, patched hashes, RVAs, before bytes, and after bytes.
- A test parses `Patch-RoliStudioPlayer.ps1`. The test fails when the table drifts.
- The `PeMap::fileOffset(bytes, rva, length)` function mirrors the PowerShell bounds checks.
- The `inspect(targets, folders) -> SetupReport` function is read-only.
- The report gives each target one state: `missing`, `original`, `patched`, `unsupported`, or `busy`.
- The report contains the target hash, backup state, pending journal flag, and folder states.
- The backup state is `none`, `valid-original`, or `mismatch`.

`applyPair()` runs in the helper and performs these steps in order:

1. Take the exclusive setup lock.
2. Inspect both targets again.
3. Refuse an unsupported or busy target before a write.
4. Refuse a mismatched backup before a write.
5. Copy each missing backup to a temporary file.
6. Flush each temporary backup.
7. Verify the original hash of each temporary backup.
8. Rename each temporary backup to its `.bak` name.
9. Require valid original backups for both targets.
10. Write the pair journal atomically.
11. Build the bytes for the first original target.
12. Write this step to the journal.
13. Check the target's before bytes.
14. Write this step to the journal.
15. Write the patched target to a temporary file.
16. Write this step to the journal.
17. Verify the temporary file's patched hash.
18. Write this step to the journal.
19. Replace the target.
20. Write this step to the journal.
21. Verify the target's patched hash.
22. Write this step to the journal.
23. Do steps 11 through 22 for the second original target.
24. If a step fails, restore both targets from the verified backups.
25. Verify the original hash of each restored target.
26. Report the failure.
27. Delete the journal after a success or a verified rollback.

`recoverPair(journal)` performs these steps in order:

1. If both targets are patched, finish.
2. If one or both targets are not patched, restore both targets from verified backups.
3. Never replace a target with an unexpected hash.

Put the journal at `FOLDERID_ProgramData\Solstice\setup\pair-journal`.
Write the journal in a simple line format to a temporary file, then rename the file.
The helper creates the journal directory.
Give Administrators and SYSTEM a write ACL for the directory. Give Users a read ACL.
Take the setup lock through an exclusive handle on a lock file in the same directory.

The core functions accept a fault hook.
Tests use the fault hook to fail after each step and to simulate a restart.

Add these tests:

- Build synthetic PE files and a test table in the tests.
- Test missing, busy, and unsupported targets.
- Test refusal for a mismatched backup.
- Test that a second-target failure restores the first target.
- Inject a crash after each journal step, then call `recoverPair`.
- Test an already-patched pair as a no-op.
- Test PE bounds errors.
- Run an opt-in `realhost` parity test.
- In that test, copy the original `.bak` backups to a temporary folder.
- Run `applyPair` in that folder.
- Assert the table's patched hashes.

## Slice E (#3): onboarding UI

Keep services out of `src/ui`.

- The `theme/SolsticeTheme` class uses the SPEC palette and dimension hues.
- The `theme/SolsticeTheme` class inherits from the JUCE `LookAndFeel_V4` class.
- Put `ActionButton`, `StatusBadge`, `SectionTile`, and `ProgressBar` in `src/ui/components`.
- Add only the primitives that onboarding uses. Issue #4 extends the primitives.
- The `src/ui/panels/OnboardingView` view consumes `OnboardingViewModel`.
- `OnboardingView` is a page inside `AppShell` and uses only `Tokens.h` values.

The view model contains these values:

- Two target rows with label, path, version, state, short hash, and backup state
- Two folder rows
- A pending-recovery banner
- A busy flag
- Error text
- Enabled flags

The view emits `OnboardingAction { PatchPair, RecoverPair, ChangeFolder, CreateFolders, Continue }`. `ChangeFolder` carries the folder index.
The layout follows `.impeccable/mocks/00-onboarding.png` and `DESIGN.md`.
Write all text in Simple Technical English and remove fine print.

Test the view model with pure functions:

- Continue is enabled only when both targets are patched and both folders are ready.
- Patch is disabled when a target is unsupported or busy.

## Slice F (#3): elevated helper and app startup flow

Build `solstice-setup-helper.exe` with an embedded `requireAdministrator` manifest.
Give the helper the `--apply-pair` and `--recover` commands.
The helper takes no paths.

The helper performs these steps:

1. Resolve the two fixed install paths with the shared resolver.
2. Use the Program Files and Common Files Known Folders.
3. Inspect each target again.
4. Trust only a regular file with no reparse point and a hash from the table.
5. Return a documented exit code.

Put these items in `src/app`:

- The main window
- A background `inspect()` call at startup
- The route to `OnboardingView` or the `SYNTH` placeholder
- The background-thread wait for Patch and Recover helper operations
- The follow-up inspection after a helper operation
- Unelevated folder creation

The real editor belongs to #4.
Patch and Recover start the helper through `ShellExecuteExW` with the `runas` verb.
Never show `SYNTH` while a target is unsupported or unpatched.
Add a Changeset entry for each user-visible behavior.

## Parallel plan and dependencies

```text
A foundation ──┬─> B preset core ───────┐
               ├─> C vst3 probe ─────────┴─> C final adapter wiring (after B)
               ├─> D win + setup core ──┐
               └─> E onboarding UI ─────┴─> F helper + app flow
```

Run each slice in its own worktree and branch from `main` after A merges.
End each slice with a local code review, then a pull request, then a rebase merge.

## Out of scope

- The component gallery and all other controls belong to #4.
- Soundpack installation recovery belongs to #7.
- Keep Soundpack installation recovery separate from pair-patch recovery.
