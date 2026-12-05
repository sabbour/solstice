# Soundpack creation and installation

The `INSTALL` page lets you collect Equator2 presets and cover art into Soundpacks for ROLI Studio Player. You can work on several packs at once and choose which ones to install together.

## Background

ROLI Studio Player 1.4.1 finds presets through the manifest in an installed Soundpack. The [Soundpack format](SOUNDPACK_FORMAT.md) defines the folder layout and connects each manifest entry to a preset file. Solstice keeps drafts in a separate workspace, so your draft edits stay there until you install the pack.

The `INSTALL` page also shows read-only ROLI Studio Player patch badges. Changes to the Studio Player binaries belong to [onboarding](ONBOARDING.md).

## Behavior

### Work on a pack

The library on `INSTALL` holds your saved packs and your drafts. You can start a pack with **New** or copy an existing pack into the workspace with **Import**. You can also use **Duplicate** to start from a pack in the library. Solstice gives the copy a new pack ID and every copied preset a new UUID. It updates the manifest references to match.

When you select a library row, the page shows the details, presets, validation result, and package preview for that pack. Each pack has its own name, ID, version, and description. You can rename a pack and save it independently of the other packs. If a draft is invalid or unsaved, it stays in the library while you work on another pack.

Solstice stores pack definitions as JSON in its application-data directory. Each pack has a stable workspace ID and its own folder for preset copies and cover assets. The pack keeps that folder after a name change. **Delete** removes the workspace data for that pack and leaves the installed pack in place.

### Add presets and cover art

The preset list lets you search for presets that Solstice owns, which are the presets in the **My presets** group of the [preset library](PRESET_LIBRARY.md), and select them with checkboxes. For a preset outside that list, you can choose **Add From File**. Each row shows the preset type, MPE or Standard. You can select the type for that pack.

When you add or import a preset, Solstice copies the file into the workspace folder for that pack. Because each pack owns its MPE and Standard copies, edits to one pack stay with that pack. Solstice uses each copied file name and UUID to make the corresponding `<Preset>` entry in the manifest.

The pack details tile shows a preview of the cover art. You can choose an image with **Select Image** and change the crop with **Crop**.

### Preview and select packs for installation

The package preview shows what Solstice will install for the active pack. You can set its destination and collision policy on the same page. Each pack keeps these choices with its validation result and install status. The library checkboxes mark which packs to install together. Thus you can edit the active pack while you select a batch.

When you choose **Install Selected**, Solstice validates every selected pack and shows one confirmation for the batch. After you approve the batch, Solstice freezes the draft revisions and file digests in an immutable snapshot. It validates that exact snapshot again before it changes files. The snapshot ties each install to the same pack data that passed validation. Solstice processes each pack independently and shows the progress and result for each one.

### Install or replace a pack

Solstice builds each complete pack in a staging folder on the same volume as its destination. This lets it move the staged pack into place atomically, so ROLI Studio Player sees the new pack as a whole.

If a pack already exists at the destination, Solstice asks you to approve its replacement before it changes the target. Before each rename, Solstice records the planned move in the install journal. For a replacement, the first rename moves the old pack to a timestamped backup. Solstice then moves the staged pack into place. After a successful install, Solstice removes the stage. If it replaced a pack, Solstice keeps the backup.

If a replacement fails after the old pack moves, Solstice restores it from the backup. Other packs that installed successfully stay in place. If the process stops during installation, Solstice reads the journal at the next launch. The journal tells Solstice where the install stopped, so it can complete the operation or roll it back.

Because each pack installs independently, Solstice gives each pack its own journal for recovery. During onboarding, the [setup module](../ARCHITECTURE.md#dependency-rules) uses a separate journal to recover the Studio Player EXE and VST3 as a pair.

## Rules

Before staging, Solstice requires readable preset files with valid XML-like syntax as defined in the [preset format](PRESET_FORMAT.md). It validates the manifest, relative paths, and cover art against the [Soundpack format](SOUNDPACK_FORMAT.md).

Solstice also validates the selected packs together to prevent collisions during installation. Preset UUIDs must be unique within each pack and across the batch. The selected packs must have distinct pack IDs, names, target directories, and manifest paths.

Solstice resolves each target under the [approved Public Documents Soundpacks root](SOUNDPACK_FORMAT.md#pack-layout). It rejects path traversal, junctions, reparse points, and symlink-like paths. These checks prevent an install from writing outside the Soundpacks root.

## Acceptance

The acceptance tests cover what ROLI Studio Player sees and what remains on disk after a replacement:

1. After installation and a fresh start, ROLI Studio Player lists the Soundpack with the preset names and UUIDs from the manifest.
2. A collision replacement leaves a restorable backup of the old pack. If the replacement fails, the target contains the old pack and none of the replacement files.

## Delivery

Three phases establish the format, build the page, and connect it to installation:

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| 0 | #2 | [Preset core](../design/phase-0-preset-core.md) | Records two deterministic preset fixtures and Soundpack fixtures. Documents the Soundpack manifest grammar, cover art, MPE and Standard layout, and host discovery. |
| 2 | #4 | [Editor UI](../design/phase-2-editor-ui.md) | Adds the `INSTALL` page with fixture data. **Import** and **Duplicate** use in-memory fixture copies. |
| 5 | #7 | Not written | Adds persistent pack storage, validation, and installation with recovery for each pack. |

## Related documents

These documents cover the file formats, the module boundaries, and the page layout:

- [Soundpack format](SOUNDPACK_FORMAT.md): Manifest grammar, folder layout, cover art, and host discovery.
- [Preset format](PRESET_FORMAT.md): The Equator2 `.equatorpreset` file format.
- [Architecture](../ARCHITECTURE.md#soundpacks): The Soundpack module and the batch install contract.
- [Soundpack mock](../../.impeccable/mocks/README.md#soundpacks): The visual reference for `INSTALL`.
