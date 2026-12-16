# Phase 7 design: Preset library

Issue: [#57](https://github.com/sabbour/solstice/issues/57). Spec: [Preset library](../specs/PRESET_LIBRARY.md). Architecture: [Shared contracts](../ARCHITECTURE.md#shared-contracts). Visual contract: [mock gallery, Preset library](../../.impeccable/mocks/README.md#preset-library).

## What this phase delivers

You click the preset name and see the Equator2 Factory Library and your My presets folder in one browser. You click a row, and the hosted plugin plays that preset. With focus in the list, Up and Down play the previous or next preset while you play your keyboard. The search, the filters, and the sort narrow the 1,835 factory presets to the sounds that you want.

A preset in My presets with preset format 2.0.11 opens with editable controls. A factory preset and a preset in an older format play with read-only controls, and a banner under the top bar tells you why. **Save As** writes a copy into the `MPE` or `Standard` folder of My presets, so Equator2 lists it too. If you have unsaved edits, Solstice asks before it loads another preset. If another app changed the open file, **Save** does not write over that change.

The browser, the unsaved dialog, and the **SAVE AS** panel are #66 surfaces, built in its Slices L, K, and M. This phase gives them their data and their actions. You can also mark favorites and keep playlists, and Equator2 shows the playlists that you make in Solstice. Installed Soundpacks stay outside this phase.

## Starting point

`app::PresetSession` from Phase 4 owns the current document, its path, its source, and the last saved bytes. It already marks a document in the Factory Library as read-only and blocks **Save** for it. `canSaveAs` already requires preset format 2.0.11. `saveAs` writes a copy with a new UUID and refuses a path in the Factory Library. These rules match the spec, so this phase keeps them.

Two checks stop an older preset today. `PresetSession::open` rejects a file when `preset::parse` reports a diagnostic, and the parser reports `invalid-version` for each version other than 2.0.11. `HostService` also rejects a document that is not valid, in `setDocument` and again in `finishPluginLoad`. The plugin path itself does not need these checks. `PresetStateAdapter::build` reads the preset bytes with the JUCE XML reader, and `PresetReload` waits for the root UUID in the plugin readback.

`Main.cpp` opens and saves through native file choosers that start in the My presets folder. `continueAfterUnsaved` asks with `Save`, `Discard`, and `Cancel` before **New** and **Open**. `SoundpackController` already scans My presets for `INSTALL`. That scan keeps only valid 2.0.11 files for the Soundpack workspace. The library needs every file, so it has its own scan.

#66 is open and waits for #7. Its Slice L builds the browser page with fixtures, Slice K builds the unsaved dialog, and Slice M builds the **SAVE AS** panel. Each of these slices names #57 as the source of its live model and actions. The [#66 build order](equator2-replica.md#build-order) shows these dependencies.

The development machine has this Factory Library under `%PUBLIC%\Documents\ROLI\Equator2\Factory Library\Presets`:

| Collection folder | Subfolders | Presets | `EQUATOR_PRESET` versions |
| --- | --- | ---: | --- |
| `Aiyn Zahev` | `Standard` | 30 | 2.0.9 |
| `biomechanoid` | `MPE`, `Standard` | 50 | 2.0.9 |
| `Electric Himalaya` | `MPE`, `Standard` | 983 | 2.0.6 to 2.0.9 |
| `equator1` | `BLOCKS`, `RISE` | 360 | 1.9.0 to 1.9.7 |
| `Geoffrey Gee` | `MPE`, `Standard` | 50 | 2.0.9 |
| `Illegal Synthesis` | `MPE`, `Standard` | 44 | 2.0.9 |
| `Rozz3r` | `MPE`, `Standard` | 248 | 2.0.6 and 2.0.9 |
| `Yuli Yolo` | `MPE`, `Standard` | 70 | 2.0.9 |

Three facts from these files drive the design. First, no factory preset uses preset format 2.0.11, so each factory preset on this machine is play-only. Second, the 154 presets in `equator1\RISE` have no `description` attribute, so the parser also reports `missing-root-attribute` for them. Third, the last root tag of each preset in an `MPE` folder is `5D`, and in a `Standard` folder it is `2D`. The 360 presets in `equator1` have neither tag. The files average 43 KB, the largest is 94 KB, and the total is 80 MB.

My presets on this machine holds 18 files. In 10 of them, the description holds the escaped character `&#x27;`. The parser keeps attribute text as raw bytes, and `planRootDescription` rejects `&`. Thus a save must not plan a description that the user did not change.

## Decide what a file allows

The library, the session, and the host must use one rule. Otherwise the list can offer a row that the load then rejects. `preset` gets one pure function next to `parse`:

```cpp
/// Any thread can call it. It reads the document only and cannot fail.
bool playable(const PresetDocument& document);
```

A valid document is playable, and a valid document has version 2.0.11. An invalid document is playable when its version is not 2.0.11, its root has a version and a UUID, and its structure is complete. A complete structure has no `missing-root`, `duplicate-root`, `unbalanced-root`, or `unclosed-tag` diagnostic. Other diagnostics, such as `missing-root-attribute` and `missing-block`, do not stop play, because older formats differ in those places.

This gives three cases. A valid document is editable. A playable document that is not valid is play-only. Each other file is unreadable. A preset format 2.0.11 file with a diagnostic stays unreadable. Phase 4 rejects it on **Open** today, and the plugin path has no proof for a damaged 2.0.11 file.

The Factory Library rule needs the source path. That path is a Windows path, and `preset` must not know it. Thus one app function, `presetAccess(document, source)`, joins the two rules. It gives `Editable`, `ReadOnly`, `PlayOnly`, or `Unreadable`. `PresetSession` uses it for `editable`, and the scan uses it for each row, so the two cannot disagree.

## Play a preset that Solstice cannot edit

`PresetSession::open` accepts a play-only document. It sets the path, the source, and the saved bytes as it does for a 2.0.11 file. The existing `canSave` and `canSaveAs` rules then give read-only controls, no **Save**, and no **Save As**. A play-only document never gets unsaved bytes, because every edit plan stops at `editable`.

`HostService` checks the document in two places: `setDocument` and `finishPluginLoad`. The second check runs when a plugin load ends, for example after **Select VST3** or when you open a preset during `VST3 Loading`. Both checks change from `valid` to `playable`. The reload then sends the original bytes to the adapter and waits for the root UUID in the readback, as it does for a 2.0.11 preset. If the adapter cannot read the bytes, the status shows `VST3 Error` with the adapter message. The editor keeps the values of the file.

`PresetWiring::sync` already sends read-only control values when the session is not editable. An older preset can lack fields that the 2.0.11 schema lists. Those controls show no value, as the [editor rules](../specs/EDITOR_UI.md#rules) define for an absent field.

The spec requires proof that the plugin plays each factory version. That proof is the largest risk of the phase, so it runs first, and it needs only the code on `main`. A `realhost` test loads one preset of each version through `reloadBlocking`. It checks the UUID readback and a fixed-MIDI render that is not silent. If a version does not play, the spec changes before the library offers that version.

## Scan the two folders

`app/PresetLibrary` owns the scan and its result. The scan is a pure function that a worker thread runs:

```cpp
/// A worker thread calls it. It only reads files.
/// Read errors become rows or root states, so it does not fail.
LibraryScan scanLibrary(const std::filesystem::path& factoryPresets,
                        const std::filesystem::path& myPresets);
```

The factory root is `PresetSession::factoryRoot() / "Presets"`, so the read-only rule and the scan use the same folder. The My presets root is `SetupPaths::userPresets`, which includes a folder that you choose in onboarding. The scan resolves each root once with `win::resolveFinalPath`. Each row path then has the same form as the path that `PresetSession::open` stores, so the app can find the loaded row by its path.

For each `.equatorpreset` file, the scan reads the bytes, calls `parse` and `presetAccess`, and keeps only the row data. A row holds the path, the file name without its extension, the location, the collection, the version, the tags, the type, the last write time, the access, and an error. It does not keep the document. The collection of a factory row is its first folder under the root. The collection of a My presets row is its folder relative to the root, and a file at the top level has no collection.

The type comes from the last root tag: `5D` gives MPE and `2D` gives Standard. Studio Player marks the type from that tag and ignores the folder, as the [Soundpack format](../specs/SOUNDPACK_FORMAT.md#preset-type) records. `SoundpackController` uses the same rule through `preset::rootPresetType`. On this machine the folder and the tag agree in each factory preset, so the list looks the same with both rules. The spec said that the type comes from the folder, and this phase corrects that sentence.

A file that the scan cannot use becomes an `Unreadable` row with a short reason. The reasons are these: the file did not open, the file is empty, the file is larger than 1 MB, the file is not an Equator2 preset, or the preset structure is damaged. A 2.0.11 file with another diagnostic shows the first diagnostic message. A missing or unreadable root folder does not stop the scan of the other root. The scan result records the state of each root, and the browser footer shows it.

A full parse of 80 MB takes time, but it runs on the worker, and the editor stays usable. The parse gives the same answer that a load gives. A reader of the root tag alone is faster, but it adds a second reader of the format, and it can offer a damaged file. The scan slice records the scan time on the development machine in its pull request.

`PresetLibrary` owns one worker and a scan generation. The app starts a scan when the editor opens, on **Refresh**, after a successful save into My presets, and after a preset folder change in onboarding. Slice F adds these triggers, because nothing reads the result before the browser exists. A result with an older generation does not replace a newer one. The result returns to the message thread through `MessageManager::callAsync` with a lifetime guard, as in `SoundpackController`.

`SoundpackController` keeps its own scan of My presets for `INSTALL`. That scan runs when you open `INSTALL`, keeps only valid 2.0.11 files, and feeds the Soundpack workspace. A shared scan couples `INSTALL` to the library state and changes a finished Phase 5 path for no user result.

## Give the browser one model

The browser page is a #66 component, so its model must live in `ui`. This phase adds `src/ui/panels/PresetBrowserModel.h` with plain types and no component. #66 Slice L builds its fixtures on these types.

```cpp
struct PresetRowModel {
    std::string id;            // the resolved path in UTF-8
    std::string name;
    PresetLocation location;   // Factory or User
    std::string collection;
    std::optional<PresetKind> type;
    std::string version;
    std::vector<std::string> tags;
    std::string lastModified;  // "05 DEC 2026"
    PresetAccess access;       // Editable, ReadOnly, PlayOnly, or Unreadable
    bool favorite = false;
    std::string error;
};

struct PresetBrowserModel {
    std::vector<PresetRowModel> rows;      // visible rows in order
    std::vector<std::string> collections;  // factory collections for the tiles
    std::optional<std::string> loadedId;
    PresetQuery query;
    LibraryStatus status;                  // scan state, counts, and root states
};

using PresetBrowserAction =
    std::variant<LoadPreset, SetQuery, RefreshLibrary, RevealPreset>;
```

The app holds the query, not the page. The top bar `<` and `>` buttons need the same filtered list that the page shows, so the app answers both. `PresetLibrary::visibleRows(query)` filters and sorts the rows. `PresetLibrary::adjacent(id, step)` returns the next selectable row in that list, and it skips unreadable rows. If the loaded preset is not in the list, `>` gives the first row, and `<` gives the last row.

The filter rules are simple, and the spec now states them. The search matches the preset name without regard to case. Within one chip group, a row matches any selected chip. Across groups, a row must match each group that has a selection. The `TYPE` chips use the row type. `LOCATION` has `Factory` and `User` rows, and `Soundpacks` matches no row. In `ENGINE`, `Equator2` matches each row, because Solstice plays each library preset in the Equator2 engine. `Equator` matches no row. The tag chips match the root tags of the row. The default sort is by name in natural order, and the sort control switches to the last modified date.

The pack tiles show the factory collections and the installed Soundpacks that have Equator or Equator2 presets. A click on a tile sets a collection filter in the query. The library worker reads each Soundpack manifest and decodes its cover in the same job as the scan, so the message thread does no file or image work. The worker decodes with GDI+ into a small software image, because a JUCE image decode on a worker makes a Direct2D image that belongs to the message thread. The decoder reads the image format from the file bytes, so a `.JPG`, `.jpeg`, or `.png` file name has no effect. The worker reads an image only inside the pack folder, and a bad or missing image gives a tile with an empty well. Solstice ships no ROLI art and reads the covers only from the local installation. The page uses the row access for the row icon and the details.

## Load a preset from the library

A `LoadPreset` action goes through `continueAfterUnsaved`, the same path that **New** and **Open** use. #66 Slice K replaces its `AlertWindow` with the canvas dialog, and the pending action stays the same. The action holds the row path, not a row index. Thus a scan that ends while the dialog is open cannot change which preset loads.

The load calls `PresetSession::open` with the row path. The session reads the file again, so it gets the bytes on disk now, not the bytes from the scan. If the file is gone or no longer readable, the session stays as it is. Solstice shows the message, and the app starts a new scan. If the open succeeds, `PresetWiring::documentReplaced` updates the editor and queues the reload.

Up and Down send one `LoadPreset` for each key press. `HostService` keeps one active reload and one pending document, and a newer pending document replaces an older one. A fast run of key presses thus ends with the last highlighted preset, and the status shows `VST3 Loading` until it plays. The highlight follows `loadedId`, which comes from the session path.

The spec asked for an audition highlight that Enter keeps and Escape undoes. The [#66 browser rules](../specs/EDITOR_UI.md#preset-browser) copy Equator2 instead: each highlight is a load, Enter does nothing, and Escape closes the browser with the loaded preset. The two rules cannot both hold. This phase follows #66, because the browser is the Equator2 replica, and the spec now says so. This also removes the need to remember and restore an earlier preset.

## Save into My presets

**Save As** takes a name, a type, tags, and a description from the #66 **SAVE AS** panel. This phase adds `src/ui/panels/SaveAsModel.h` for that request and for the panel state: the target path, the `Save As` or `Update` state, and an error. The app computes the target each time the name or the type changes:

```text
<My presets>\MPE\<name>.equatorpreset
<My presets>\Standard\<name>.equatorpreset
```

The name must be a valid Windows file name. `PackInstaller.cpp` already has this check for Soundpack install names. This phase declares that function in `SoundpackPaths.h` and calls it from the library, so the library adds no second copy. An invalid name keeps the save action unavailable, and the panel shows the reason. Solstice creates a missing type folder. If the My presets folder itself is missing, the save fails, and the message points to onboarding.

The panel shows `Update` when a file exists at the target. Windows compares file names without regard to case, so the check finds `foo` for `Foo`. `Update` always asks before it replaces the file, and `Cancel` keeps the existing file. If the target is the open file, `Update` writes the metadata edits and keeps the UUID, as **Save** does. Without this rule, a save under the same name gives a new UUID or the Phase 4 error `Save As needs a different path`.

The copy gets the new UUID in an edit plan. The tags and the description join that plan only when the panel value differs from the source, so an unchanged field keeps its exact bytes. This matters for the 10 descriptions with `&#x27;`, which `planRootDescription` cannot write. The tags attribute holds the chosen tags in panel order, with `5D` or `2D` last. Studio Player reads the type from that last tag, so a copy in the `Standard` folder also plays as Standard. Tags that the panel does not show stay in the list in their original order. `PresetSession::saveAs` gets an optional `PresetMetadata` argument for these plans. If you change a field to text that the format cannot hold, the planner rejects it, and the panel shows the error.

A draft from **New** has no path. Its **Save** opens the **SAVE AS** panel with the name `init MPE` and the type MPE. The unsaved dialog uses the same path. `Save` on a draft opens the panel, and the pending action continues after the write succeeds. If you cancel the panel or the write fails, the preset and its edits stay open, and Solstice drops the pending action.

**Save** must not write over a file that changed outside Solstice. Before `PresetSession::save` writes, it reads the file and compares it with the saved bytes. If they differ, the save fails with `The file changed outside Solstice. Use SAVE AS to replace it or to keep both versions.` Your edits stay open. In **SAVE AS**, `Update` asks before it replaces the file, and that answer is the permission to write over the outside change. `PresetSession::save` gets a `replaceChangedFile` argument for that case. A missing file is not a change, so **Save** writes the file again. The check reads one small file on the message thread, which is the same cost as **Open**.

After a successful save into My presets, the app starts a new scan. The browser then lists the new file and highlights it.

## Keep favorites and playlists

The spec section [Favorites and playlists](../specs/PRESET_LIBRARY.md#favorites-and-playlists) records what is on disk. Equator2 and Studio Player keep no favorites file, so Solstice owns `%LOCALAPPDATA%\Solstice\favorites.json`. Equator2 keeps playlists in `.rolicollection` files, so Solstice shares those files. Both refer to presets by UUID, and the scan rows already hold the UUID.

`app/PresetCollections` owns both stores. It has no worker of its own. The library worker calls the store read functions after each scan, and the result comes back with the rows. Writes are small, so they run on the message thread with `win::writeFileDurable`, as **Save** does.

The favorites file is a JSON object with a version and a list of UUIDs:

```json
{ "version": 1, "favorites": ["8c2cad44ea095ffaaa08f52fbbf911b5"] }
```

`juce::JSON` reads and writes it. A missing file means no favorites. If the file exists but does not parse, the store marks favorites as unavailable and never writes the file. Otherwise one heart click could replace a damaged list that the user can still repair.

A `.rolicollection` file is standard XML. The files on the development machine hold only a `Collection` element with `uid` and `name`, and `Preset` children with `uid` and `name`. Equator2 writes them with a blank line after the XML declaration, CRLF line ends, two-space indents, `&amp;` for `&`, and a plain apostrophe. This matches the default output of `juce::XmlElement::writeTo`, which Solstice uses. A test reads a synthetic file with that layout and writes it again with the same bytes.

Solstice edits a playlist only when its file holds nothing else. A file with another element or attribute stays read-only, so no write can drop data that Solstice does not know. The factory folder is under the Factory Library root, and the store uses the same root check as `PresetSession`, so it never writes there. The user folder is `ROLI\Equator2\Playlists` under the Documents Known Folder, which handles a redirected Documents folder. A different preset folder from onboarding does not move the playlists, because Equator2 reads them from that one folder.

Each playlist edit reads the file first and compares it with the bytes from the last read. If they differ, the edit stops, the store reloads that playlist, and the browser shows the message. This is the same rule as **Save**. A new playlist gets a new UUID from `preset::newPresetUuid`, which gives the 32-character form that the files use. **Delete** calls `juce::File::moveToTrash`, so the file goes to the Recycle Bin. The rename writes the new name into the file and then renames the file. If the rename of the file fails, the store writes the old name back.

The browser model gets a `favorite` flag on each row, a `favoritesOnly` flag in the query, and a list of playlists. Each playlist entry holds the row ID of its preset, or the stored name when no row has that UUID. When a playlist is open, `adjacent` steps through its entries instead of the filtered list. The actions are `ToggleFavorite`, `OpenPlaylist`, `NewPlaylist`, `RenamePlaylist`, `DeletePlaylist`, `AddToPlaylist`, `MovePlaylistEntry`, and `RemovePlaylistEntry`. #66 Slice L draws the tabs and the drag gestures and sends these actions.

## Show why a preset is read-only

The [factory preset mock](../../.impeccable/mocks/46-factory-readonly.png) and the [play-only mock](../../.impeccable/mocks/08-preset-library-read-only.png) put a banner under the top bar. The banner names the source, the collection, and the version, and it gives the reason. A factory 2.0.11 preset also gets a `Save As` button in the banner. The [layout contract](../specs/EDITOR_UI.md#preset-browser-and-save-as) lists both rows under `Shell`.

No #66 slice owns this banner, so this phase owns it. The shell document model gets the banner text and a `canSaveAs` flag from the session. The #66 geometry record has no rectangle for the banner. The banner slice measures it from the two mocks and adds a `Bounds` row. #66 requires this before a slice claims parity for a panel without a measurement. The banner uses `Tokens.h` values and the canvas from #66 Slice B.

The banner pushes the page and the lower workspace down by its height and makes the canvas taller by the same height. The other choice was to draw the banner over the top of the page, but that hides the first row of controls, which the user needs to see. With the taller canvas, each Equator2 panel keeps its measured size and its position relative to the other panels. The fixed canvas then scales to fit the window, so the editor draws about 3% smaller while the banner shows. The app makes the banner model in `PresetDocumentModel`, so the shell stays free of session and file types.

## Build order

The core slices do not wait for #66. A and G start at once and run in parallel. C and D start when A merges, and they run in parallel. H starts when D merges, because it uses the file name check that D exposes. E waits for A and the #66 canvas and top bar. F waits for the #66 browser, dialog, and **SAVE AS** slices. G must pass before F merges, because F offers each factory version in the browser.

```text
A Play-only presets ──┬─> C Scan and browser model
                      └─> D Save into My presets ──> H Favorites and playlists
G Factory version proof (parallel with A) ───> F
A + #66 B/C ─────────────────────────────────> E Read-only banner
C + G + H + #66 K/L/M ───────────────────────> F Browser and SAVE AS wiring
```

MAI Code 2 owns the core slices A, C, D, F, G, and H. Claude Opus 5.5 owns the UI slice E. Each slice has its own branch, worktree, and pull request.

### Slice A: Play-only presets

Branch `app/play-only-presets`. Owner: MAI Code 2. Parallel group 1. This slice adds `preset::playable` and the app function `presetAccess`. It lets `PresetSession::open`, `HostService::setDocument`, and `HostService::finishPluginLoad` accept play-only documents. **Open** in the app menu then plays an older preset with read-only controls. The slice has two commits, one for `preset` and one for `app`. It adds a Changeset. The targets are `solstice_tests_preset` and `solstice_tests_app`.

Tests use synthetic bytes, not ROLI files:

- A valid 2.0.11 preset is playable and editable.
- A 2.0.9 preset with no `description` and a missing block is playable. A 1.9.0 preset with no type tag is playable.
- An empty file, a file with no root, an unclosed root, a 2.0.11 preset with a duplicate `PARAM`, and an older preset with an empty UUID are not playable.
- Open a 2.0.9 file. `editable`, `canSave`, `canSaveAs`, and `unsaved` are false. An edit plan fails with `read-only`, and the file hash stays the same.
- `presetAccess` gives `ReadOnly` for a 2.0.11 file under the factory root and `Editable` for the same bytes in another folder.
- `HostService` with test hooks accepts the play-only document and starts a reload with its original bytes. A plugin load that ends after the open also loads it.
- An unreadable file leaves the session and its revision unchanged.

### Slice G: Factory version proof

Branch `host/library-version-proof`. Owner: MAI Code 2. Parallel group 1. This slice adds a `realhost` test that loads one factory preset of each version on the machine. It checks the UUID readback and a fixed-MIDI render. It also records the SHA-256 of each file in the Factory Library before and after the test. The test reads the local Factory Library and commits no ROLI file. Without the Factory Library or `SOLSTICE_REAL_HOST=1`, it returns 77. The target is `solstice_tests_host_realhost`, run through `tools/host-acceptance.ps1`.

Tests:

- Each version from 1.9.0 to 2.0.9 on the machine plays and reads back its UUID.
- The hash of each factory file is the same after the test.

### Slice C: Scan and browser model

Branch `app/library-scan`. Owner: MAI Code 2. Parallel group 2. This slice adds `app/PresetLibrary`, `PresetSession::factoryRoot`, and `ui/panels/PresetBrowserModel.h`. The row model has the `favorite` flag and the query has `favoritesOnly` from the start, so H and F add no second row type. The target is `solstice_tests_app`.

Tests use a synthetic tree in the test output folder:

- The tree has two factory collections with `MPE` and `Standard`, a 1.9.0 folder, user files at the top level and in `Standard`, an empty file, and a 2 MB file. The counts match the file counts, and each bad file is a row with its reason.
- The type comes from the last root tag, also when the folder has another name.
- A missing My presets folder gives a root state, and the factory rows still show.
- Search, chips within and across groups, and both sorts give the expected order.
- `adjacent` skips unreadable rows. It gives the first or last row when the loaded preset is not visible.
- A scan result with an older generation does not replace a newer one.
- The loaded row matches a session path that differs only in letter case.

### Slice D: Save into My presets

Branch `app/library-save`. Owner: MAI Code 2. Parallel group 2. This slice adds `ui/panels/SaveAsModel.h`, the target and name rules, the metadata argument of `saveAs`, `Update` on the open file, and the changed-file check in `save`. It declares the Soundpack file name check in `SoundpackPaths.h`. It adds a Changeset for the changed-file check. The target is `solstice_tests_app`.

Tests:

- **Save As** with the MPE type and with the Standard type writes into the matching folder. It creates a missing type folder.
- The copy has a new UUID and the chosen tags with the type tag last. All other bytes match the source.
- A source description with `&#x27;` saves with its exact bytes when the panel keeps that description.
- A name with `:`, a name with a trailing dot, and `CON` are invalid, each with its reason.
- An existing target gives `Update`. A canceled replacement keeps the SHA-256 of the existing file.
- `Update` on the open file keeps the UUID. After an outside change, `Update` replaces the file only after its question.
- **Save As** of a play-only document and a write into the Factory Library fail, and no file changes.
- **Save** after an outside change to the file fails, and the session keeps its edits. **Save** after the file is removed writes the file.

### Slice E: Read-only banner

Branch `ui/preset-source-banner`. Owner: Claude Opus 5.5. Parallel group 3. This slice adds the banner and its `Save As` button to the shell. It adds the gallery states `page-preset-factory` and `page-preset-read-only` at full scale and at 75%. It compares them with mock 46 and the play-only mock, and it records the banner `Bounds` row.

Tests:

- The contract test finds the banner rows for a factory preset and for a play-only preset. An editable preset has no banner.
- The banner `Save As` shows only for a factory 2.0.11 preset, and it sends the same action as the top bar.
- Both snapshots match at full scale and at 75%.

### Slice H: Favorites and playlists

Branch `app/library-collections`. Owner: MAI Code 2. Parallel group 3, with E. This slice adds `app/PresetCollections` with the read functions, the write and edit operations, and `ui/panels/PresetPlaylistModel.h` for the playlist types and actions. It does not touch the scan or `Main.cpp`. The target is `solstice_tests_app`.

Tests use synthetic files in the test output folder:

- A missing favorites file gives no favorites. A toggle writes the file, and a second read gives the same UUIDs.
- A favorites file that does not parse makes favorites unavailable, and a toggle leaves its bytes unchanged.
- A synthetic `.rolicollection` with the Equator2 layout, an apostrophe, and `&` reads and writes back with the same bytes.
- A playlist file with an extra attribute is read-only, and each edit fails without a write.
- Add, move, remove, and rename give the expected order and name. A rename to an existing name fails and keeps both files.
- An edit after an outside change to the file fails, writes nothing, and returns the reloaded playlist.
- A playlist under the factory root is read-only.
- **New Playlist** picks `New Playlist 2` when `New Playlist` exists.
- **Delete** moves the file to the Recycle Bin and fails for a factory playlist.

### Slice F: Browser and SAVE AS wiring

Branch `app/library-browser`. Owner: MAI Code 2. Parallel group 4. This slice connects `PresetLibrary`, `PresetCollections`, and the save rules to the #66 browser, top bar, unsaved dialog, and **SAVE AS** registration files. It adds the scan triggers in `Main.cpp`, the read of favorites and playlists after each scan, and the playlist steps of `adjacent`. It connects the reveal button to the file manager. It replaces the native choosers for **Save** of a draft and for **Save As**. **Open** keeps its chooser for files outside the two folders. It adds a Changeset.

Tests drive the app with the `HostService` test hooks and the synthetic tree. They cover the spec acceptance items that do not need the real plugin:

- A click, Up, and Down each load one row and queue one reload. The highlight follows the loaded preset.
- With an edit, `Cancel` on a row load, `<`, **New**, and **Open** keeps the preset and the edit. A failed save keeps them too.
- **New** and then **Save As** writes into `MPE`, and the new scan lists the file.
- A file removed after the scan fails to load and starts a new scan.
- A preset folder change in onboarding changes the My presets rows.
- A heart click changes the favorite without a load. The favorites filter shows a renamed favorite after **Refresh**.
- With a playlist open, `>` steps through its entries and skips a missing entry.

## Not in this phase

- Installed Soundpacks, the `Soundpacks` location, and the `Equator` engine stay outside the library, as the spec says.
- Favorites that Equator2 shows. Equator2 keeps no favorites file that Solstice can share.
- Sync of favorites between computers.
- `AUTO DETECT` and the store link stay with #66. The random button sends one `LoadPreset` for a visible row, so it needs no new action.
- A file watcher. **Refresh**, the scan after each save, and the new read on each load keep the list current.
- Conversion of an older preset to preset format 2.0.11.
- The ROLI art of each factory collection.
