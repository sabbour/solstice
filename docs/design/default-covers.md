# Default Soundpack covers design

Issue: follow-up to [#7](https://github.com/sabbour/solstice/issues/7). Spec: [Default covers](../specs/SOUNDPACKS.md#default-covers). Architecture: [Soundpacks](../ARCHITECTURE.md#soundpacks). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#soundpacks).

## What this work delivers

A new pack on `INSTALL` starts with cover art. The user no longer needs an image before the pack can install. Solstice selects one of 12 embedded covers at random and copies it into the draft. The pack details show it at once, and Studio Player shows it on the pack card after installation. The user can replace it with **Select Image**, crop it, or choose **Shuffle** for a different default cover.

The crop modal, the package plan, the validator, and the installer stay the same. A default cover is an ordinary cover copy in the draft, so these parts cannot tell it from a user image.

## Starting point

`soundpacks::PackDraft` holds an optional `CoverAsset` with a display name, a relative path in the draft folder, a SHA-256 digest, and an optional crop. `DraftStore::copyCover` reads a source file and publishes it under `cover\` with a fresh name. It then publishes a new draft revision that refers to the copy. `SoundpackController::imageChosen` decodes the file once with `decodeCoverImage` before it calls `copyCover`, so an unreadable image never enters the draft.

**New** calls `DraftStore::create`, which makes a draft with no cover. The batch validator in `PackagePlan.cpp` reports `missing-cover` for such a pack, so a new pack cannot install until the user selects an image. **Import** already requires the main cover JPEG in the source pack. **Duplicate** copies the source cover. Thus **New** is the only current path that makes a pack without a cover. Drafts that users made before this change can also have no cover.

`src/ui/CMakeLists.txt` embeds the Red Hat Display fonts and the icons with `juce_add_binary_data`. The covers use the same mechanism.

## Store and embed the covers

The 12 covers live in `assets/soundpack-covers/` as 1024 × 1024 baseline JPEG files. This is the main image size of the [Soundpack format](../specs/SOUNDPACK_FORMAT.md#cover-art), so the cover writer only re-encodes them at the same size and makes the 100 × 100 thumbnail. The [cover README](../../assets/soundpack-covers/README.md) records the prompt for each file and states that the art is original to Solstice.

`src/app/CMakeLists.txt` adds `juce_add_binary_data(solstice_app_covers NAMESPACE SolsticeCovers ...)` and links it to `solstice_app`. The covers go in `app` because `soundpacks` has no JUCE dependency and the cover set is product content, not format logic. A small `DefaultCovers.h` in `app` returns the list of covers. Each item has the file name and a pointer and size for the bytes. The list is in file-name order, so the index of each cover does not depend on the order of the CMake source list.

Loose files beside `Solstice.exe` would keep the executable smaller. They can go missing, though, and then **New** would fail. Embedding the files adds about 2.4 MB to `Solstice.exe`, which is the sum of the 12 files. A unit test decodes each embedded cover, so the app does not decode a default cover before it copies it.

## Copy the default cover into the draft

The controller copies the selected cover into the draft as it copies a user image. A copy keeps the draft complete without other files. The install snapshot pins the copy as it pins every other asset. A later Solstice version can change or remove a default cover, and existing drafts and installed packs keep the art that the user saw. Crop, preview, digest, and validation need no change. Each copy uses up to 300 KB in the workspace, which is small next to the preset copies.

`DraftStore` gets one new operation, `copyCoverBytes(workspaceId, displayName, bytes)`. It uses the same write, publish, hash, and revision steps as `copyCover`, so `copyAsset` changes to share these steps between a path source and a byte source. The display name is the cover file name, for example `riso-bloom.jpg`. The crop modal and the cover detail line show this name. The `soundpacks` module stays free of JUCE, because the bytes come from `app`.

## Select a cover at random

The controller owns one `std::mt19937` on the message thread. It seeds the generator from `std::random_device`, or from `SoundpackOptions::coverSeed` when a test sets that value. For **New**, the controller selects an index from all 12 covers. For **Shuffle**, it excludes the cover whose file name matches the display name of the current cover. Thus Shuffle always shows a change. If the current cover is a user image, Shuffle selects from all 12 covers.

The controller makes the choice on the message thread and puts the selected cover into the worker job. Thus the worker does no random work, and a test with a fixed seed can predict each choice. The C++ standard does not fix the output of `std::uniform_int_distribution` across library versions. Tests therefore compare two controllers with the same seed and do not store expected indices.

## Keep the copy in the order of the workspace jobs

For **New**, one workspace job calls `create` and then `copyCoverBytes`. The app receives one result, and the first draft that it shows already has a cover. If the cover copy fails, the job returns the new draft without a cover, and the controller shows the copy error. The draft stays usable, and **Shuffle** or **Install Selected** can add the cover later.

**Shuffle** queues one `copyCoverBytes` job for the active pack. The old cover copy stays on disk as it does after **Select Image**. **Delete** removes it with the draft folder.

**Install Selected** first queues one `copyCoverBytes` job for each checked pack that has no cover. It then queues the preview job. The workspace worker runs jobs in order, so the preview reads the new revisions. The validator still reports `missing-cover` if a copy failed, and the message shows the disk error. A draft from an earlier version thus installs with a default cover and needs no migration at startup. A startup migration would change the revision of each old draft and mark saved packs as unsaved before the user acts.

## Add the Shuffle button

`ui::PackDetailsAction` gets `ShuffleCover`. **PACK DETAILS** shows a `Shuffle` button after `Crop`, with the same compact button style. The button sends the action with the workspace ID and draft revision, as the other buttons do. `EDITOR_UI.md` adds the row `PACK DETAILS | Shuffle | Button | Replaces the cover with a different default cover.` in the same commit as the button, because the layout contract test reads that table. A Claude Opus 5.5 agent builds the button and its layout. The INSTALL mock `04-install-patch.png` and its entry in `SCREENS.md` change to show the button.

## Build order

The work is one slice on one branch, because each part is small and the tests need all of them together.

```text
A default covers: assets, store bytes copy, controller choice, Shuffle button
```

### Slice A: Default covers

Branch `soundpacks/default-covers`. Add the binary data target, `DefaultCovers.h`, `DraftStore::copyCoverBytes`, the random choice in `SoundpackController`, the cover step in **New** and **Install Selected**, and the **Shuffle** button. Update `EDITOR_UI.md`, the INSTALL mock, the gallery snapshots, and add a Changeset.

Tests:

- Each embedded cover decodes with `decodeCoverImage` as a 1024 × 1024 image, and the 12 file names are unique.
- `copyCoverBytes` publishes a new revision whose cover digest matches the bytes. A fault after the asset publish leaves the previous draft intact.
- Two controllers with the same `coverSeed` give the same cover to a new pack. The display name of that cover is one of the 12 file names.
- After **New**, a reopened `DraftStore` returns the same cover display name and digest. This proves that the choice survives a restart.
- **Shuffle** changes the cover to a different default cover. After **Select Image**, the draft shows the user image, and **Shuffle** replaces it with a default cover.
- **Install Selected** on a draft with no cover adds a default cover before validation. The staged pack contains `CoverArt/<name>.jpg` and the thumbnail, and the manifest has the `<CoverArt>` element.
- The gallery snapshots that show **PACK DETAILS**, `page-install-1024` and `page-install-600` among them, show the `Shuffle` button.

## Not in this work

A picker that shows all default covers in a grid is out of scope. Covers that Solstice draws at runtime, covers with the pack name as text, and a user library of covers are also out of scope.
