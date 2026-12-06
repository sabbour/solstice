# First-launch onboarding

Solstice prepares ROLI Studio Player to use Equator2 presets. On your first launch, you can see which binaries need the patch and confirm where Solstice reads presets and installs Soundpacks.

## Background

The patch updates two ROLI Studio Player 1.4.1 files: `ROLI Studio Player.exe` and `ROLI Studio Player.vst3`. Solstice uses SHA-256 hashes to tell the original files from the patched files.

Solstice reads presets from `ROLI\Equator2\Presets` in your Documents folder. Windows can redirect Documents, so Solstice resolves this folder before it uses it. Soundpacks go in the public folder `%PUBLIC%\Documents\ROLI\Soundpacks`.

## Behavior

### Startup and folder readiness

At startup, Solstice checks the two target hashes without changing either file. It also checks the preset and Soundpack folders. If setup is incomplete on the first launch or either target needs the patch, Solstice opens **Onboarding**.

Onboarding shows the actual path of each target next to its state: `missing`, `original`, `patched`, `unsupported`, or `busy`. You can also confirm the preset and Soundpack folders here. If a folder is missing, Onboarding lets you create it. You can choose another folder for presets. Solstice saves that choice and uses it on later launches. The Soundpack folder chooser accepts the [Public Documents Soundpacks root](SOUNDPACK_FORMAT.md#pack-layout).

### Patch both targets

When you select **Patch EXE + VST3 (Admin)**, Windows asks for Administrator confirmation. The native C++ setup helper checks both target hashes and backup paths before it changes either binary. It checks the patch bytes and keeps a `.before-equator2-presets.bak` backup of each original.

The helper treats the two targets as one transaction. It records the operation in a pair journal and replaces each file atomically. If either patch fails, it restores both originals from backups with the expected original hashes. If the process stops during the patch, the helper uses the journal to recover the pair after restart.

### Enter the editor

Before Solstice enables **Continue to Synth Editor**, it checks both binary hashes and backup states again. When both targets match the patched 1.4.1 hashes and both folders are ready, you can continue. On later launches, a ready installation opens directly to `SYNTH`.

## Rules

A target that is unsupported or unpatched keeps the synth editor closed. An unknown hash or a mismatched backup stops the helper before it writes either target. This protects files that the helper cannot identify or restore.

## Acceptance

The startup route, recovery result, and fallback behavior must meet these results:

1. An unpatched installation opens **Onboarding** first. A patched installation with completed setup opens `SYNTH` directly.
2. When the second target fails during patching, both targets again match the original hashes. After an interruption, restart recovers the journaled pair.
3. `Patch-RoliStudioPlayer.ps1` rejects unknown hashes and refuses to overwrite mismatched backups.

## Delivery

Phase 1 moved patching into the Solstice `setup` module. The C++ implementation maps PE RVAs to file offsets before it checks the patch bytes. Solstice invokes the native helper for protected file changes. `Patch-RoliStudioPlayer.ps1` remains a manual fallback and reference implementation.

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 1: First-Launch Onboarding | [#3](https://github.com/sabbour/solstice/issues/3) | [Onboarding and native patching](../design/phase-1-onboarding.md) | Startup checks, folder readiness, patch confirmation, and pair recovery |

## Related documents

The [onboarding mock](../../.impeccable/mocks/README.md#onboarding) shows the two target rows, folder controls, and actions. The [patch implementation boundary](../ARCHITECTURE.md#patch-implementation-boundary) explains the division between the app and helper. [VST3 auditioning](VST3_HOST.md) describes how the editor uses the patched plugin.
