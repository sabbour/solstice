# Soundpack creation and installation

The `INSTALL` page lets you collect Equator2 presets and cover art into Soundpacks for ROLI Studio Player. You can work on several packs at once and choose which ones to install together.

## Background

ROLI Studio Player 1.4.1 reads each installed Soundpack folder when it starts. The manifest gives the pack card, the cover art, and the preset names. The [Soundpack format](SOUNDPACK_FORMAT.md) defines the folder layout and connects each manifest entry to a preset file. Studio Player shows no error for a pack or a preset that it cannot use. It leaves that item out of its list. Solstice keeps drafts in a separate workspace, so your draft edits stay there until you install the pack.

The `INSTALL` page also shows read-only ROLI Studio Player patch badges. Changes to the Studio Player binaries belong to [onboarding](ONBOARDING.md).

## Behavior

### Work on a pack

The library on `INSTALL` holds your saved packs and your drafts. You can start a pack with **New** or copy an existing pack into the workspace with **Import**. You can also use **Duplicate** to start from a pack in the library. Solstice gives the copy a new pack ID and every copied preset a new UUID. It updates the manifest references to match.

When you select a library row, the page shows the details, presets, validation result, and package preview for that pack. Each pack has its own name, ID, version, author, and description. You can rename a pack and save it independently of the other packs. If a draft is invalid or unsaved, it stays in the library while you work on another pack.

Solstice stores pack definitions as JSON in the current user's local application-data directory. Each pack has a stable workspace ID and its own folder for preset copies and cover assets. The pack keeps that folder after a name change. Solstice restores the latest draft after restart. **Save Pack** marks the current revision as saved without changing the installed pack. **Delete** removes the workspace data for that pack and leaves the installed pack and its backups in place.

**Import** reads an existing Equator2 Soundpack folder. It copies the presets in the manifest and the supported cover art. It keeps the pack ID and preset UUIDs. If the source is invalid, Solstice reports the error and leaves the library and source folder unchanged. **Duplicate** creates new identities so that the copy can install beside the source.

### Add presets and cover art

The preset list lets you search for presets that Solstice owns, which are the presets in the **My presets** group of the [preset library](PRESET_LIBRARY.md), and select them with checkboxes. For a preset outside that list, you can choose **Add From File**. Each row shows the preset type, MPE or Standard. You can select the type for that pack.

When you select a preset for the first time, Solstice copies the saved file into the workspace folder for that pack. **Add From File** copies and selects the file in one action. In this phase, Soundpacks accept preset format 2.0.11 files. Each row takes its type from the last root tag of the preset: `5D` for MPE and `2D` for Standard. Studio Player uses this tag, not the folder, to mark the type. A preset with neither tag starts as MPE, and its copy receives the `5D` tag. If you change the type, Solstice changes that tag in the workspace copy and writes the file to the folder of the new type. The other preset bytes stay the same.

When you clear a preset checkbox, Solstice removes the preset from the package preview and keeps the workspace copy. Selecting the preset again uses that copy. The pack stays intact when the source changes. Solstice uses the planned file path and the UUID from each selected copy to make its `<Preset>` entry.

The pack details tile shows a preview of the cover art. **Select Image** copies a supported image into the workspace. **Crop** opens the crop editor. Studio Player and Equator2 show each cover as a portrait card, so the crop has the 13:20 shape of the factory covers. The editor shows the crop on a Studio Player card and on an Equator2 tile, with the pack name and the dark gradient that each host draws over the lower part. **Reset Crop** selects the largest centered 13:20 crop in the image. **Apply Crop** saves the crop to the draft. **Cancel** leaves the previous crop intact.

### Default covers

Studio Player shows no art for a pack without a cover, so every pack starts with one. When you choose **New**, Solstice selects one of its default covers at random. It copies that cover into the workspace folder for the pack, as it does for an image that you select. Thus the pack keeps the same cover after a restart. A later Solstice version can change the set of default covers, and your existing packs keep their copies. **Duplicate** copies the cover of the source pack. **Import** copies the cover of the imported pack.

The default covers are original art that Solstice includes. They contain no text, so they suit any pack name. **Select Image** replaces a default cover with your image. You can crop a default cover as you crop any other image.

If Solstice cannot copy the default cover, **New** fails as one action. Solstice shows the error and adds no pack to the library.

### Preview and select packs for installation

The package preview shows what Solstice will install for the active pack. **Target** shows the resolved [Public Documents Soundpacks root](SOUNDPACK_FORMAT.md#pack-layout) as read-only text. Each pack keeps its collision policy and last install result. The library checkboxes mark the packs to install together. Thus you can edit the active pack while you select a batch.

When you choose **Install Selected**, Solstice validates every selected pack. It shows errors next to the affected packs or files. If the batch is valid, Solstice shows one confirmation. The confirmation shows new packs, skipped packs, and replacements with the old version and planned backup path. A collision with the **Skip** policy leaves the existing pack untouched. If every selected pack would skip, the confirmation disables the install action.

After you approve the batch, Solstice freezes the draft revisions and file digests in an immutable snapshot. It validates that exact snapshot again before it changes installed files. If a draft, file, or target changed before approval, Solstice requires a new preview and approval. Edits after approval go into the next install. Solstice processes each pack independently and shows the progress and result for each one.

### Restore a ROLI backup

On a new computer, you restore a ROLI backup into the ROLI folder in Public Documents. Equator2 and ROLI Studio Player read their factory content and Soundpacks from this folder, so the backup must go there and not into My presets. The folder is not easy to find, because Windows shows Public Documents in a different location from your own Documents folder.

`INSTALL` shows the folder under **ROLI FOLDER**. Solstice gets Public Documents from Windows and adds `ROLI`. On a standard Windows setup, the path is `C:\Users\Public\Documents\ROLI`. If Windows moves Public Documents, `INSTALL` shows the moved path. The text under the path tells you to copy the contents of the extracted backup into this folder and to keep the `Equator2` and `Soundpacks` folders. Thus `Equator2` and `Soundpacks` from the backup become `ROLI\Equator2` and `ROLI\Soundpacks`.

**Open ROLI folder** opens the folder in File Explorer. If the folder does not exist yet, Solstice makes the empty `ROLI` folder first and then opens it. Solstice copies, extracts, installs, and changes no backup file. You copy the files in File Explorer. Your My presets folder and the Soundpacks install target stay the same. **Open My presets folder** in the preset browser still opens your personal presets.

If Windows does not report Public Documents, `INSTALL` says so, and the button shows the same message. If Solstice cannot make the folder, the path is a file, or File Explorer does not open the folder, a message shows the path and the Windows error.

### Install or replace a pack

Solstice builds each complete pack in a staging folder on the same volume as its destination. The staging folder and backups stay outside the Soundpacks root so ROLI Studio Player sees neither as installed packs. A same-volume rename publishes the complete new pack.

For each replacement, you approve the specific installed pack in the batch confirmation. Before each rename, Solstice records the planned move in the install journal. The first rename moves the old pack to a timestamped backup. The second rename moves the staged pack into place. After a successful install, Solstice removes the staging data and keeps the backup.

If a replacement fails after the old pack moves, Solstice restores it from the backup when the target is empty. Other packs that installed successfully stay in place. If the process stops, Solstice reads the journal at the next launch. It keeps a completed publication or restores the old pack if publication did not occur.

If a file is busy or the paths no longer match the journal, Solstice keeps the known copies and reports **Recovery required**. It blocks further installs for that target until recovery succeeds. If Studio Player holds a file open, close it and restart Solstice to retry recovery.

Because each pack installs independently, Solstice gives each pack its own journal for recovery. During onboarding, the [setup module](../ARCHITECTURE.md#dependency-rules) uses a separate journal to recover the Studio Player EXE and VST3 as a pair.

Soundpack installation and recovery run with your normal Windows access. If Windows denies access, Solstice shows the path and the error. Administrator approval for the Studio Player patch does not grant access to the Soundpack installer.

## Rules

Before staging, Solstice requires at least one selected preset and valid cover art. The preset copies must be readable and follow the [preset format](PRESET_FORMAT.md). Solstice validates the manifest, relative paths, and cover art against the [Soundpack format](SOUNDPACK_FORMAT.md).

Solstice also validates the selected packs together to prevent collisions during installation. Preset UUIDs must be unique within each pack, across the batch, and against installed packs at other targets. If two installed presets share a UUID, Studio Player hides one of them. The selected packs must have distinct pack IDs, names, target directories, and manifest paths. An installed pack with the same ID at a different destination is a conflict, not a replacement.

Solstice resolves each target under the [approved Public Documents Soundpacks root](SOUNDPACK_FORMAT.md#pack-layout). It rejects path traversal, junctions, reparse points, and symlink-like paths. Install writes stay within the approved root and the dedicated holding folder beside it.

## Acceptance

The acceptance tests cover what ROLI Studio Player sees and what remains on disk after a replacement:

1. After installation and a fresh start, ROLI Studio Player lists the Soundpack with the preset names and UUIDs from the manifest.
2. A collision replacement leaves a restorable backup of the old pack. If publication fails, Solstice restores the old pack when the target is empty. A blocked restore keeps the backup and shows **Recovery required**.

## Delivery

Three phases and one follow-up establish the format, build the page, and connect it to installation:

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 0 | #2 | [Preset core](../design/phase-0-preset-core.md) | Establishes the preset format and byte-preserving editor used by the Soundpack workspace. |
| 2 | #4 | [Editor UI](../design/phase-2-editor-ui.md) | Adds the `INSTALL` page with fixture data. **Import** and **Duplicate** use in-memory fixture copies. |
| 5 | #7 | [Multi-Soundpack workspace](../design/phase-5-soundpacks.md) | Adds persistent pack storage, validation, and installation with recovery for each pack. |
| 5 | [#97](https://github.com/sabbour/solstice/issues/97) | [Default covers](../design/default-covers.md) | Gives each new pack a random default cover. |

## Related documents

These documents cover the file formats, the module boundaries, and the page layout:

- [Soundpack format](SOUNDPACK_FORMAT.md): Manifest grammar, folder layout, cover art, and host discovery.
- [Preset format](PRESET_FORMAT.md): The Equator2 `.equatorpreset` file format.
- [Architecture](../ARCHITECTURE.md#soundpacks): The Soundpack module and the batch install contract.
- [Soundpack mock](../../.impeccable/mocks/README.md#soundpacks): The visual reference for `INSTALL`.
