# Phase 1 design: onboarding and native patching

Issue: #3. Product behavior: [`SPEC.md` Phase 1](../specs/SPEC.md#phase-1-first-launch-onboarding). Patch boundary: [`ARCHITECTURE.md`](../ARCHITECTURE.md#patch-implementation-boundary). Build foundation: [Phase 0 design, Slice A](phase-0-preset-core.md#slice-a-build-foundation-blocks-everything).

## Facts that drive the design

- The repository has no build system and no `src/` yet.
- `ROLI Studio Player.vst3` ships only `Contents\x86_64-win`. The dev machine is ARM64. Solstice and its tools build as **x64** so they can load the plugin (x64 emulation on ARM64).
- The installed EXE and VST3 are patched. Original `*.before-equator2-presets.bak` files exist with the original hashes. This lets us run a non-admin C++ patch parity test in a temp folder.
- The user preset folder is `FOLDERID_Documents\ROLI\Equator2\Presets` (OneDrive-redirected here, so use the Known Folder API, not `%USERPROFILE%`). Soundpacks live in `FOLDERID_PublicDocuments\ROLI\Soundpacks`.
- `File.Replace` in the PowerShell tool left a `~RF*.TMP` file beside the VST3. The C++ path uses `MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)` and cleans its own temp files.

## Slice D (#3): Windows utilities and setup core

`src/win`:
- `sha256File` (BCrypt), `knownFolder(Documents | PublicDocuments | ProgramData)`, reparse-point check over the full path, `writeFileDurable` (temp in same directory, `CREATE_NEW`, `FlushFileBuffers`), `replaceFile` (`MoveFileExW` replace + write-through), error mapping that separates *busy* (sharing violation / access denied on an open image) from other failures.

`src/setup`:
- `CompatibilityTable`: one constexpr table with the two 1.4.1 targets, original/patched hashes, RVAs, before/after bytes. A test parses `Patch-RoliStudioPlayer.ps1` and fails on drift.
- `PeMap::fileOffset(bytes, rva, length)` mirrors the PowerShell bounds checks.
- `inspect(targets, folders) -> SetupReport`: per target `missing | original | patched | unsupported | busy`, hash, backup state `none | valid-original | mismatch`, pending journal flag, folder states. Read-only.
- `applyPair()` (runs in the helper): take an exclusive setup lock; re-inspect both; refuse unsupported, busy, or mismatched backup before any write; create each missing backup through a temp file (copy, flush, verify original hash, then rename to the `.bak` name); require valid original backups for both targets; atomically write the pair journal; patch each original target (build bytes, check before-bytes, write temp, verify temp hash, replace, verify target hash), journaling each step; on any failure restore **both** targets from their verified backups, verify the original hashes, and report. Delete the journal only after success or a verified rollback.
- `recoverPair(journal)`: if both targets are patched, finish; otherwise restore both from verified backups. Never overwrite an unexpected hash.
- Journal: `FOLDERID_ProgramData\Solstice\setup\pair-journal` (simple line format, written to a temp file and renamed), directory created by the helper with an Administrators/SYSTEM write ACL and Users read. The setup lock is an exclusive handle on a lock file in the same directory.
- Fault injection: core functions accept a fault hook so tests can fail after each step and simulate a restart.
- Tests: synthetic PE files built in the test plus a test table; missing/busy/unsupported targets; mismatched backup refusal; second-target failure restores the first; crash after each journal step then `recoverPair`; already-patched no-op; PE bounds errors. Opt-in `realhost` parity test: copy the original `.bak` files to a temp folder, run `applyPair` there, assert the table's patched hashes.

## Slice E (#3): onboarding UI

`src/ui` (no services):
- `theme/SolsticeTheme`: SPEC palette and dimension hues, JUCE `LookAndFeel_V4` subclass.
- Primitives in `src/ui/components`: `ActionButton`, `StatusBadge`, `SectionTile`, `ProgressBar` (only what onboarding needs; #4 extends them).
- `src/ui/panels/OnboardingView` consumes `OnboardingViewModel` (two target rows with label, path, state, short hash, backup state; two folder rows; pending-recovery banner; busy flag; error text; enabled flags) and emits `OnboardingAction { PatchPair, RecoverPair, Recheck, Continue }`. Layout follows `.impeccable/mocks/00-onboarding.png` and `DESIGN.md`. All text in Simple Technical English and dehedged.
- Tests: view-model to enabled-state rules (Continue only when both patched and folders ready; Patch disabled for unsupported/busy) as pure functions.

## Slice F (#3): elevated helper and app startup flow

- `solstice-setup-helper.exe`: embedded manifest `requireAdministrator`. Commands `--apply-pair` and `--recover`. It takes no paths: it resolves the two fixed install paths itself through the shared resolver (Program Files and Common Files Known Folders), then trusts only its own re-inspection (regular file, no reparse point, hash in the table). It returns a documented exit code.
- `src/app`: main window, background `inspect()` on startup, then route to `OnboardingView` or a `SYNTH` placeholder (the real editor is #4). Patch/Recover launch the helper with `ShellExecuteExW` verb `runas`, wait on a background thread, then re-inspect. Folder creation runs unelevated. Never show `SYNTH` while a target is unsupported or unpatched.
- Changeset entries for user-visible behavior.

## Parallel plan and dependencies

```text
A foundation ──┬─> B preset core ───────┐
               ├─> C vst3 probe ─────────┴─> C final adapter wiring (after B)
               ├─> D win + setup core ──┐
               └─> E onboarding UI ─────┴─> F helper + app flow
```

Each slice runs in its own worktree and branch from `main` after A merges. Each slice ends with a local code review, then a PR, then a rebase merge.

## Out of scope

- Component gallery and all other controls belong to #4.
- Soundpack install recovery belongs to #7 and stays separate from pair-patch recovery.
