# Default Soundpack covers design

Issue: [#97](https://github.com/sabbour/solstice/issues/97), a follow-up to [#7](https://github.com/sabbour/solstice/issues/7). Spec: [Default covers](../specs/SOUNDPACKS.md#default-covers). Architecture: [Soundpacks](../ARCHITECTURE.md#soundpacks). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#soundpacks).

## What this work delivers

A new pack on `INSTALL` starts with cover art. The user no longer needs an image before the pack can install. When the user chooses **New**, Solstice selects one of 12 embedded covers at random and copies it into the draft. The pack details show it at once, and Studio Player shows it on the pack card after installation. **Select Image** and **Crop** replace or crop it as they do today.

The page layout, the crop modal, the package plan, the validator, and the installer stay the same. A default cover is an ordinary cover copy in the draft, so these parts cannot tell it from a user image.

## Starting point

`soundpacks::PackDraft` holds an optional `CoverAsset` with a display name, a relative path in the draft folder, a SHA-256 digest, and an optional crop. `DraftStore::copyCover` reads a source file and publishes it under `cover\` with a fresh name. It then publishes a new draft revision that refers to the copy. `SoundpackController::imageChosen` decodes the file once with `decodeCoverImage` before it calls `copyCover`, so an unreadable image never enters the draft.

**New** calls `DraftStore::create`, which makes a draft with no cover. The batch validator in `PackagePlan.cpp` reports `missing-cover` for such a pack, so a new pack cannot install until the user selects an image. **Import** already requires the main cover JPEG in the source pack. **Duplicate** copies the source cover. Thus **New** is the only path that makes a pack without a cover. Solstice has no release yet, so no user has a draft without a cover, and no migration is necessary.

`src/ui/CMakeLists.txt` embeds the Red Hat Display fonts and the icons with `juce_add_binary_data`. The covers use the same mechanism.

## Store and embed the covers

The 12 covers live in `assets/soundpack-covers/` as 1040 × 1600 baseline JPEG files. This is the 13:20 portrait size of the main image in the [Soundpack format](../specs/SOUNDPACK_FORMAT.md#cover-art). The largest 13:20 crop of a default cover is thus the full image, and the cover writer writes the main image at the same size with no scale. The first set of covers was square. The writer cut about 35% of the width from each square cover and scaled the remaining 666 × 1024 pixels up to 1040 × 1600, so the art was soft and incomplete ([#130](https://github.com/sabbour/solstice/issues/130)).

The art of each cover follows the host card. Studio Player and Equator2 scale the main image to the card width and cut a small part from the top and the bottom. Both hosts draw a dark gradient that is darkest at the bottom, and they write the pack name in white near 77% to 80% of the card height. The thumbnail is the centre square of the main image. Thus the main subject of each cover sits in the centre square, a little above the middle. The lower third has larger, calmer, or darker areas, so the name stays easy to read. The edges have no important detail. The art has no text. The [cover README](../../assets/soundpack-covers/README.md) records the prompt for each file and states that the art is original to Solstice.

`src/app/CMakeLists.txt` adds `juce_add_binary_data(solstice_app_covers NAMESPACE SolsticeCovers ...)` and links it to `solstice_app` as a `PRIVATE` dependency. Thus only `app` sources can include `SolsticeCovers.h`, and no other module depends on the cover data. The covers go in `app` because `soundpacks` has no JUCE dependency and the cover set is product content, not format logic. A small `DefaultCovers.h` in `app` returns the list of covers. Each item has the file name and a pointer and size for the bytes. The list is in file-name order, so the index of each cover does not depend on the order of the CMake source list.

Loose files beside `Solstice.exe` would keep the executable smaller. They can go missing, though, and then **New** would fail. Embedded files add their full size to `Solstice.exe` and to each release download. `juce_add_binary_data` also writes the bytes as a C++ array source, which is several times larger than the files and adds build time. Each changed cover also stays in the Git history. For these reasons, the 12 files have a total budget of 1.6 MiB. A portrait cover has about 1.6 times the pixels of the earlier square cover. At JPEG quality 70, the portrait set uses 2.02 MiB. Thus the files use quality 57 with optimized Huffman tables, and they use 1,645,932 bytes, which is 1.57 MiB. Each card shows the cover at about 84 × 114 pixels, and the crop modal shows it at less than its full size, so the lower quality shows no visible loss. The new covers are also sharper than the earlier set, because the writer no longer scales them up. A unit test fails if the embedded total is above the budget. The same test decodes each embedded cover as a 1040 × 1600 image, so the app does not decode a default cover before it copies it.

## Copy the default cover into the draft

The controller copies the selected cover into the draft as it copies a user image. A copy keeps the draft complete without other files. The install snapshot pins the copy as it pins every other asset. A later Solstice version can change or remove a default cover, and existing drafts and installed packs keep the art that the user saw. Crop, preview, digest, and validation need no change. Each copy uses at most 251 KB in the workspace, which is small next to the preset copies.

**New** must not leave a pack without a cover. Thus the draft and its cover appear together or not at all. `DraftStore` gets one new operation, `createWithCover(name, coverName, coverBytes)`. It follows the steps of `importPack`. It makes the new pack folder, writes and hashes the cover under `cover\`, and then publishes `pack.json` at revision 1 as the last step. If a step fails, it removes the new pack folder and returns the error. The library derives its rows from `pack.json` files, so a failure adds no row, also when the process stops before the cleanup. The `soundpacks` module stays free of JUCE, because the bytes come from `app`.

The display name of the cover is the cover file name, for example `riso-bloom.jpg`. The crop modal and the cover detail line show this name.

For **New**, one workspace job calls `createWithCover`. The app receives one result, and the first draft that it shows already has a cover. If the operation fails, the controller shows the error through `applyDraftResult`, as it does for any failed workspace job, and the library stays the same. `DraftStore::create` stays for tests and has no app caller after this change.

When the user selects an image after this, `copyCover` replaces the default cover as it replaces any cover. The old copy stays on disk until **Delete** removes the draft folder.

## Select a cover at random

The controller owns one `std::mt19937` on the message thread. It seeds the generator from `std::random_device`, or from `SoundpackOptions::coverSeed` when a test sets that value. For each **New**, the controller selects an index from all 12 covers. Two new packs can get the same cover.

The controller makes the choice on the message thread and puts the selected cover into the worker job. Thus the worker does no random work, and a test with a fixed seed can predict each choice. The C++ standard does not fix the output of `std::uniform_int_distribution` across library versions. Tests therefore compare two controllers with the same seed and do not store expected indices.

## Build order

The work is one slice on one branch, because each part is small and the tests need all of them together.

```text
A default covers: assets, createWithCover, controller choice
```

### Slice A: Default covers

Branch `soundpacks/default-covers`. Add the binary data target, `DefaultCovers.h`, `DraftStore::createWithCover`, and the random choice in **New**. Add a Changeset. The page layout, the gallery snapshots, and the mocks stay the same.

Tests:

- Each embedded cover decodes with `decodeCoverImage` as a 1040 × 1600 image, and the 12 file names are unique. The total embedded size is at most 1.6 MiB.
- `createWithCover` publishes revision 1 with a cover digest that matches the bytes. A fault after the cover write or before the record publish leaves no pack folder and no library row.
- Two controllers with the same `coverSeed` give the same cover to a new pack. The display name of that cover is one of the 12 file names.
- After **New**, a reopened `DraftStore` returns the same cover display name and digest. This proves that the choice survives a restart.
- After **New**, **Select Image** replaces the default cover with the user image, and **Crop** applies to the default cover.
- A new pack with one selected preset installs with no image from the user. The staged pack contains `CoverArt/<name>.jpg` and the thumbnail, and the manifest has the `<CoverArt>` element.

## Not in this work

A control to change to a different default cover is out of scope. Covers that Solstice draws at runtime, covers with the pack name as text, and a user library of covers are also out of scope.
