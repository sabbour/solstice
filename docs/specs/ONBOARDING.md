# Standalone launch and ROLI Setup

Solstice opens `SYNTH` with its own engine. You can play, edit, and save a sound without ROLI Studio Player or Equator2. If you use Studio Player, you can prepare it later from `INSTALL` or the app menu.

## Background

The [Solstice engine](SYNTH_ENGINE.md) can play the [built-in `init MPE` preset](PRESET_FORMAT.md#canonical-baseline-and-new-preset-path) without a factory library. Some factory and Soundpack presets refer to samples on your computer. The engine looks for those samples when an active source needs them.

The patch lets ROLI Studio Player 1.4.1 use Equator2 presets. It changes `ROLI Studio Player.exe` and `ROLI Studio Player.vst3` as a pair. An interruption between replacements can leave the two files in different states. Solstice records the operation in a pair journal so that it can recover both files.

## Behavior

### Start Solstice

On every launch, Solstice first checks for an interrupted pair patch. If the journal is absent, the first page is `SYNTH`. The native engine starts immediately, even on a computer with no ROLI files or folders. Solstice skips the setup page, binary inspection, and Administrator prompt.

If the journal exists, Solstice opens pair recovery before the editor. **Recover Original Files** asks for Administrator approval. The helper checks the journal and both files. If both hashes match the patched pair, the helper keeps that pair. Otherwise, it restores the original pair from the backups. The helper removes the journal after both hashes match the completed result.

Solstice checks the journal again before it opens `SYNTH`. A restored original pair is a complete recovery. You do not need to patch it again. If you cancel recovery or the helper cannot finish, the journal stays in place. You can retry or quit. If Solstice cannot check the journal, it shows the error and lets you retry the check.

### Use your presets

Solstice uses your saved [My presets](PRESET_LIBRARY.md#edit-and-save) folder. The default is `ROLI\Equator2\Presets` under Documents. Solstice asks Windows for the location of Documents so that it follows folder redirection. It creates the missing folder and its parents with your normal Windows access. This keeps your presets in one place even if you install Equator2 later.

If Solstice cannot use the folder, it shows the path and the error. You can keep editing and choose another folder in **ROLI Setup**. A failed save keeps your edits.

If an active source needs a missing ROLI sample or wavetable, Solstice shows `Asset unavailable` with the source number and asset name or ID. The [engine keeps the last accepted sound](SYNTH_ENGINE.md#play-a-source). Solstice preserves the reference in the preset. You can still edit, change pages, or open another sound.

### Open ROLI Setup

`INSTALL` shows the [Public Documents Soundpacks folder](SOUNDPACK_FORMAT.md#pack-layout) and the patch status of each Studio Player file. If the folder is missing or unusable, `INSTALL` explains why installation is unavailable. You can still use `SYNTH`, `ROUTING`, and `EFFECTS`.

**ROLI Setup** on `INSTALL` and **ROLI Setup** in the app menu open the same page. The page shows each file path, backup state, and inspection result: `missing`, `original`, `patched`, `unsupported`, `busy`, or `unreadable`. A shared read lets Solstice check the SHA-256 hash while Studio Player runs or a DAW uses the VST3. A lock that prevents this read gives `busy`. If permissions prevent the read, the page shows `unreadable` and tells you to check the permissions.

**Change** selects a different preset folder for the library and `INSTALL`. Solstice remembers your choice. The Soundpacks path stays fixed at `ROLI\Soundpacks` under Public Documents. **Create** makes missing folders with your normal Windows access. You can return to the previous page without a patch or a folder change. Solstice keeps the open preset and your unsaved edits.

### Patch both targets

When you select **Patch (administrator needed)**, Windows asks for Administrator confirmation. The native C++ setup helper checks both target hashes and backup paths before it changes either binary. It checks the patch bytes and keeps a `.before-equator2-presets.bak` backup of each original.

An app that uses a target can prevent replacement even when the hash check succeeds. Before the first backup or journal write, the helper checks exclusive write access to both targets without changing them. A failed patch can require both originals. Recovery checks exclusive write access to the patched targets that it must restore. If a file is in use, the helper stops before replacement. If Windows identifies the app, **ROLI Setup** names it.

The helper checks both original backups before it writes the journal. It then replaces each original file atomically and checks the patched hash. If a patch step fails after the journal write, the helper restores both originals and checks both hashes. If rollback fails, Solstice stays in recovery.

After each operation, Solstice reads the files again and updates `INSTALL`. A successful patch leaves the native engine selected. **Select VST3** starts the [optional host](VST3_HOST.md#start-the-host).

## Rules

An unresolved pair journal blocks editor entry and a new patch. An unknown target hash or a mismatched backup stops a patch before the helper writes either target. Recovery never overwrites an unknown file or uses a mismatched backup. The helper leaves an already patched pair unchanged.

A missing, unsupported, or unpatched target prevents Studio Player playback, not native playback.

[Soundpack recovery](SOUNDPACKS.md#install-or-replace-a-pack) uses a separate journal for each pack. An interrupted pack replacement affects installation for that target. It never opens pair recovery.

## Acceptance

These results cover the first page, the files on disk, and the return to the editor:

1. With neither ROLI product nor any ROLI folders, the first launch opens `SYNTH` and plays `init MPE`. **Save As** writes to My presets. The public Soundpacks folder stays absent.
2. Without a journal, an original, patched, unsupported, or busy pair gives the same native launch. A saved preset folder still takes priority over the default.
3. After an interruption between replacements, restart opens recovery first. Cancellation leaves recovery in place. After recovery, both hashes match the originals, the journal is gone, and `SYNTH` opens. After both replacements, recovery keeps the patched pair.
4. Both commands open **ROLI Setup**. A supported original pair accepts the patch. Both backups match the original hashes, `INSTALL` shows both patched files, and the open preset keeps its edits.
5. A running original EXE shows `original` during inspection. A patch reports the file in use before a backup or journal write. A failure during the second replacement restores both originals.
6. With no Soundpacks folder, `INSTALL` shows the target and both patch states. All three editor pages work. After **Create**, `INSTALL` shows the ready folder.
7. A factory or Soundpack preset with a missing active sample identifies the source and the asset. A subsequent preset with built-in sources plays normally.

## Delivery

Phase 1 moved patching into the Solstice `setup` module. The C++ implementation maps PE RVAs to file offsets before it checks the patch bytes. Solstice invokes the native helper for protected file changes.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 1: First-Launch Onboarding | [#3](https://github.com/sabbour/solstice/issues/3) | [Onboarding and native patching](../design/phase-1-onboarding.md) | Startup checks, folder readiness, patch confirmation, and pair recovery |
| Standalone launch | [#384](https://github.com/sabbour/solstice/issues/384) | [Standalone launch](../design/standalone-launch.md) | Native startup, recovery before editor entry, and optional ROLI Setup |

## Related documents

The [onboarding mock](../../.impeccable/mocks/README.md#onboarding) shows the two target rows, folder controls, and actions. The [patch implementation boundary](../ARCHITECTURE.md#patch-implementation-boundary) explains the division between the app and helper. [VST3 auditioning](VST3_HOST.md) describes how the editor uses the patched plugin.
