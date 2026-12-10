# First-launch onboarding

Solstice prepares ROLI Studio Player to use Equator2 presets. On your first launch, you can see which binaries need the patch. You can also see where Solstice reads presets and installs Soundpacks.

## Background

The patch updates two ROLI Studio Player 1.4.1 files: `ROLI Studio Player.exe` and `ROLI Studio Player.vst3`. Solstice uses SHA-256 hashes to tell the original files from the patched files.

Solstice reads presets from `ROLI\Equator2\Presets` in your Documents folder. Windows can redirect Documents, so Solstice resolves this folder before it uses it. Soundpacks go in the public folder `%PUBLIC%\Documents\ROLI\Soundpacks`.

## Behavior

### Startup and folder readiness

At startup, Solstice checks the two target hashes without changing either file. It also checks the preset and Soundpack folders. If setup is incomplete on the first launch or either target needs the patch, Solstice opens **Onboarding**.

On a computer without ROLI Studio Player, the user can select `Use Solstice engine` in Onboarding. Solstice saves that engine choice, creates the preset and Soundpack folders, and enters the editor. The ROLI patch rows stay optional. The independent engine still reports a missing local Wavetable or sample when an active source needs that asset.

Onboarding shows the actual path of each target next to its state: `missing`, `original`, `patched`, `unsupported`, `busy`, or `unreadable`. Solstice reads each target with access that other apps can share. Thus it gets the hash of each target while ROLI Studio Player runs or while a DAW has the VST3 loaded. A target is `busy` only when another app locks it against this read, because then Solstice cannot get its hash. A target is `unreadable` when its file permissions do not let Solstice read it. Only a change to the file permissions fixes this state, so Onboarding tells you to check them. Onboarding also shows the preset and Soundpack folders. If a folder is missing, Onboarding lets you create it. The preset row offers **Change**. Solstice saves that choice and uses it on later launches. The Soundpacks row shows the resolved [Public Documents Soundpacks root](SOUNDPACK_FORMAT.md#pack-layout) as read-only text.

### Patch both targets

When you select **Patch (administrator needed)**, Windows asks for Administrator confirmation. The native C++ setup helper checks both target hashes and backup paths before it changes either binary. It checks the patch bytes and keeps a `.before-equator2-presets.bak` backup of each original.

An app that has a target open prevents the replacement of that file. A running EXE and a VST3 that a DAW loaded keep the file mapped in memory. This map blocks a write but not a read. Thus the helper opens each target that it must write with exclusive write access. This open writes no bytes. The helper does this check only when it must write, and it does it before the first backup or journal write. A patch can restore either target if it fails, so it checks both. A recovery checks only the patched targets that it must restore. If an app has a file open, the helper changes no file, and Onboarding names that app if Windows reports it.

The helper treats the two targets as one transaction. It records the operation in a pair journal and replaces each file atomically. If either patch fails, it restores both originals from backups with the expected original hashes. If the process stops during the patch, the helper uses the journal to recover the pair after restart.

### Enter the editor

Before Solstice enables **Continue to Synth Editor** for the VST3 engine, it checks both binary hashes and backup states again. When both targets match the patched 1.4.1 hashes and both folders are ready, you can continue. This is also true when another app uses a target, because Solstice does not write a patched pair. `Use Solstice engine` needs ready local folders but no ROLI binary.

## Rules

A target that is unsupported or unpatched keeps the VST3 path closed. The Solstice engine remains available. An unknown hash or a mismatched backup stops the helper before it writes either target. This protects files that the helper cannot identify or restore.

## Acceptance

The startup route, recovery result, and fallback behavior must meet these results:

1. An unpatched installation opens **Onboarding** first. A patched installation with completed setup opens `SYNTH` directly.
2. When the second target fails during patching, both targets again match the original hashes. After an interruption, restart recovers the journaled pair.
3. A patched pair opens `SYNTH` while ROLI Studio Player runs or a DAW has the VST3 loaded. An unpatched target that another app has open shows `original`. The in-use error shows only when you select **Patch (administrator needed)**.
4. A computer without ROLI Studio Player can create ready local folders and enter `SYNTH` with the Solstice engine.

## Delivery

Phase 1 moved patching into the Solstice `setup` module. The C++ implementation maps PE RVAs to file offsets before it checks the patch bytes. Solstice invokes the native helper for protected file changes.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 1: First-Launch Onboarding | [#3](https://github.com/sabbour/solstice/issues/3) | [Onboarding and native patching](../design/phase-1-onboarding.md) | Startup checks, folder readiness, patch confirmation, and pair recovery |

## Related documents

The [onboarding mock](../../.impeccable/mocks/README.md#onboarding) shows the two target rows, folder controls, and actions. The [patch implementation boundary](../ARCHITECTURE.md#patch-implementation-boundary) explains the division between the app and helper. [VST3 auditioning](VST3_HOST.md) describes how the editor uses the patched plugin.
