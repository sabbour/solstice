# Phase 5 design: Multi-Soundpack workspace and safe installation

Issue: [#7](https://github.com/sabbour/solstice/issues/7). Specs: [Soundpacks](../specs/SOUNDPACKS.md) and [Soundpack format](../specs/SOUNDPACK_FORMAT.md). Architecture: [Soundpacks](../ARCHITECTURE.md#soundpacks). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#soundpacks).

## What this phase delivers

The user can create, import, and duplicate Soundpacks on `INSTALL`. Each draft owns copies of its presets and cover art. This keeps the pack intact when the source files change. The user can return after a restart, continue a draft, and install a selection of packs in one job.

Solstice shows the files that each pack will install. It also shows which packs will replace an installed pack and where it will keep each backup. If the job stops, Solstice recovers each interrupted pack on the next launch. Successful packs stay installed, and the Studio Player patch badges remain read-only.

## Starting point

`src/ui/panels/InstallPage` already composes `SoundpackLibrary`, `PackDetails`, `PresetList`, and `InstallTarget`. It accepts `InstallPageModel` and sends typed `InstallPageAction` events. The current layout uses two columns at normal width and one column at narrow width. This phase keeps the layout and extends the existing composites for the controls and states in the mocks.

`src/app/Main.cpp` sends these events to `EditorViewState::workspace` through `applyInstallAction`. New, Duplicate, and Import create in-memory entries. The fixture builds a package tree and checks names and UUIDs, but it reads no source files. The app ignores **Add From File**, **Crop**, and **Install Selected**. `SoundpackPanelTests.cpp`, `EditorPageTests.cpp`, and the gallery already cover the UI fixture. `EditorViewStateTests.cpp` covers fixture actions.

The architecture names `src/soundpacks` and `tests/soundpacks`, but neither directory exists on `main`.

`src/win/Win.h` already provides Known Folder lookup, SHA-256, reparse inspection, and durable file writes. `src/setup/Setup.cpp` resolves the Public Documents Soundpacks folder. `src/app/SetupService.cpp` starts the separate elevated patch helper. The Soundpack module uses the Windows file primitives and owns its own directory moves and journal rules.

## Keep each draft independent

The pack name serves two purposes: the user sees it in the library, and Studio Player uses it as the installed folder name. A rename must not move the draft or change its identity. `soundpacks` assigns an opaque workspace ID when it creates the draft. The editable pack ID serves as the manifest identity and is separate from the workspace ID.

The workspace lives at `%LOCALAPPDATA%\Solstice\Soundpacks\`. `win` resolves `FOLDERID_LocalAppData`. Each `packs\<workspace-id>\` folder has one versioned `pack.json` and separate `presets\` and `cover\` folders. The JSON records the draft revision, saved revision, metadata, selected presets, crop, collision policy, and last install result. The app owns the active row, search, and checked pack IDs for the session. The library derives its contents from the pack folders.

The workspace writer holds a per-user lock. A second instance reports that the workspace is busy. The writer writes a new asset under a fresh name before it publishes the JSON that refers to it. It publishes the JSON with a durable replace. If a write fails, the previous JSON and its files stay valid. If the process stops between these writes, the extra file has no reference and cannot enter a package.

The install snapshot holds a pin on each selected revision. A pin keeps the copied asset paths readable until the job releases it. The last install result identifies the installed revision. Newer edits keep their own status.

Each accepted edit saves a recoverable draft revision. **Save Pack** updates the saved revision for that pack. Validation, rather than the saved marker, determines if the draft can install. The app keeps an edit that fails to save on screen for retry. An unreadable or unsupported JSON record shows an error on its row. Solstice keeps the file rather than starting a blank pack in its place.

New starts an empty draft. Duplicate copies the source draft and assets under a new workspace ID and gives it a new pack ID. It calls `preset::planRootUuid` and the existing edit API once for each copied preset. This changes the UUID span and preserves the rest of the preset. Import reads one supported Soundpack folder and copies the presets in its manifest and the supported art. Import keeps identities, so it can become an update to the same installed pack.

Import and Duplicate publish the new library entry after all required copies succeed. An error leaves the source and the library intact. Delete renames `pack.json` to `deleted.json`, so the draft disappears from the library and stays absent after restart. The asset paths stay in place until the last pin releases them. Cleanup then removes the draft folder. Delete never changes the installed target or its backup.

## Copy presets and cover art

The preset list shows files from **My presets** and the copies already in the active pack. The [preset library spec](../specs/PRESET_LIBRARY.md) defines the source root. The app uses the onboarding preset path. This includes a supported redirected Documents folder. Issue [#57](https://github.com/sabbour/solstice/issues/57) owns the editor browser. A small app-owned scan of the My presets root serves `INSTALL` until that browser provides the same list.

The first selection copies the saved file. **Add From File** uses the same path with a native file chooser. The worker validates the source bytes with the tolerant preset parser and reads the UUID from the root. It keeps the file bytes and a private asset name. The row keeps its display name, preset type, and stable entry ID. Clear and Select All still apply to visible rows. A cleared row retains its copy, so the next selection cannot silently pick up newer source bytes.

The preset's root `tags` value supplies the initial type. Studio Player marks a preset as MPE or Standard from the last tag, `5D` or `2D`, and ignores the folder. If the tags have neither value, the row starts as `MPE` and the copy receives `5D`. The type selector uses the existing `tags` edit planner to change that tag in the workspace copy. The planner then writes the file to the folder of that type. The rest of the preset bytes stay the same. The app reports an unreadable or unsupported file at its row. It leaves other rows and previous copies intact. The package validator checks UUIDs again from the actual copied bytes.

[Mock 41](../../.impeccable/mocks/41-install-cover-crop.png) gives the user a crop frame with corner handles, a zoom slider, and two live previews. Studio Player and Equator2 draw each cover as a portrait card and cut the top and the bottom of the main image to fit it, so the frame has the 13:20 shape of the factory covers. The previews show the crop on a Studio Player card and on an Equator2 tile, with the host gradient and the pack name, as the [Soundpack format](../specs/SOUNDPACK_FORMAT.md#cover-art) measures them. The worker checks image dimensions before decode and reports unsupported or oversized input. The modal uses a bounded 13:20 rectangle in decoded source pixel coordinates. The crop stays fixed when the modal size changes. The crop moves with the arrow keys, and `+` and `−` change the zoom. Reset selects the largest centered 13:20 crop.

The modal keeps a local candidate crop. **Apply Crop** sends the crop with the workspace ID and source asset revision. The app drops a result for a source that changed while the modal was open. Cancel, Close, and Escape leave the draft crop intact and return focus to the opener. The worker uses the same crop for the two previews and the installed art. The format sets the installed files: a 1040 × 1600 JPEG main image and a 100 × 100 JPEG thumbnail of the centre square. The preview size has no effect on them.

## Use one package plan for preview and validation

The [format spec](../specs/SOUNDPACK_FORMAT.md) defines the pack tree and the manifest. The package planner produces a path list, manifest bytes, and asset digests for one draft revision. The preview reads this path list. Staging writes the same plan rather than rebuilding it from UI text. This keeps the preview and the installed files in agreement.

The planner uses the pack name for the target folder, the `.manifest` file name, the `name` attribute, and the cover file names. Studio Player reads the cover by the `name` attribute and ignores the cover paths in the manifest, so these names must agree. The planner rejects a pack name that is not a safe Windows path component. Each preset file name starts with a safe form of its display name. When names conflict within one type folder, the planner adds a stable UUID suffix. It validates the final paths under Windows name comparison rules. The display names in the manifest stay unchanged.

The writer uses the format profile for `<SoundPack>` and its `<Preset>` entries. It emits escaped UTF-8 attributes and writes `engine="Equator2"` for each selected preset. It joins relative path components with `/` and uses the UUID read from the preset bytes. Stable entry order makes the output repeatable. The manifest is XML. The `.equatorpreset` files stay in their own format. Studio Player lists every preset file in a pack's preset folders, also a file that has no manifest entry. Thus the staged tree holds only the files in the plan.

Import reads the manifest as data and rejects external XML references. For each supported entry, it resolves the relative path under the imported pack and requires a regular preset file in the expected type folder. It rejects traversals, reparse points, unsupported engines, and manifest UUIDs that differ from the files. It never copies arbitrary files from a source tree.

### Format facts

Slice A ran discovery tests on the patched Studio Player 1.4.1 with synthetic packs. The [format spec](../specs/SOUNDPACK_FORMAT.md) records the exact manifest bytes, the accepted ID and version forms, the cover rules, and the result of each test. Four facts change the plan that the earlier text of this design gave.

First, Studio Player shows no error for a bad pack. It leaves the card or the preset out of its list. A missing `name` or `publicId`, malformed XML, an uppercase UUID, an unknown engine, or a duplicate UUID only removes an item from the list. Thus the package validator is the only place where the user learns about these errors.

Second, the host reads the cover from `CoverArt/<name>.jpg` and ignores the paths in `<CoverArt>`. It shows no art for PNG files. The planner names the cover files after the pack name and writes JPEG files. Third, the host takes the preset type from the `5D` or `2D` root tag, not from the folder. The type selector therefore edits the tag. Fourth, the host lists every preset file in a pack's preset folders. A stray file in a stage becomes a visible preset.

The root test confirms the approved root. Studio Player listed a synthetic pack in `%PUBLIC%\Documents\ROLI\Soundpacks\`. After a move to the user Documents folder or to the holding folder, the pack was absent from the list. This branch also updates the [behavior spec](../specs/SOUNDPACKS.md) for the preset type rule and the [preset format](../specs/PRESET_FORMAT.md#structural-fixtures) for the type tag. The evidence and test fixtures contain synthetic data. Vendor binaries and assets stay on the test machine.

## Validate the batch before asking for approval

The active row selects the pack to edit. The checked library rows select the batch. A worker plans all checked drafts together and returns problems by workspace ID and preset entry ID. The app shows those problems through the existing validation controls. A failed batch leaves every pack selected so the user can fix the problem and run validation again.

The validator rejects an empty pack, unreadable presets, invalid preset syntax or UUIDs, and missing or invalid cover output. It rejects duplicate UUIDs within one pack or across checked packs. It also rejects a UUID that an installed manifest at another target lists, because Studio Player then hides one of the two presets. It rejects collisions between pack IDs, names, targets, or manifest paths in the batch. A matching pack ID in an installed manifest at another target is a conflict. A safe existing pack at the requested target becomes a replacement or a skip. An unrecognized directory, inaccessible target, or pending recovery gives an error rather than replacement consent.

The [Studio Player 1.4.1 install instructions](../../README.md#soundpacks) place Soundpacks under Public Documents. The current folder chooser writes `setup.soundpacks` for Solstice readiness. It sends no path to Studio Player. An editable path suggests that Studio Player will discover packs where Solstice writes them. Phase 5 supports the documented root. The Slice A root test showed that Studio Player lists packs from that root and ignores the same pack in the user Documents folder.

Solstice resolves `ROLI\Soundpacks` under the Windows Public Documents Known Folder. Onboarding and `INSTALL` show the same read-only path. Onboarding still offers **Create** if the root is missing. Solstice ignores the old `setup.soundpacks` setting and leaves files at that location intact.

[Mock 42](../../.impeccable/mocks/42-install-confirm.png) shows the root, each planned action, the validation summary, and the snapshot message. A replacement row shows the old pack identity, version, and exact backup path. Each replacement has a separate approval checkbox. The final button stays disabled while a replacement lacks approval. It also stays disabled for an all-skip batch. Cancel releases the preview.

On approval, the app matches the modal results to the preview revisions and closes the modal. If a checked pack or its files changed before approval, the app requests a new preview. The job then owns the `InstallSnapshot` and its revision pins. The snapshot carries generated bytes or pinned asset references, so staging reads no live draft record. With the install lock held, the worker validates the frozen batch before it writes installed files. Before each pack moves, the transaction compares its target again to catch changes during an earlier pack's install.

## Publish a complete pack and keep the old pack

A stage on another volume requires a file-by-file copy to publish a pack. The installer creates its stage beside the Soundpacks root on the same volume. The controlled holding folder is `ROLI\.solstice-soundpacks\`, a sibling of `ROLI\Soundpacks\`. It holds the install lock and separate directories for stages, journals, and backups. The backup name includes the pack name, timestamp, and transaction ID. The transaction ID prevents two backups in the same second from colliding.

This location keeps stages and backups outside the host discovery tree. In Slice A, Studio Player did not list a pack in `ROLI\.solstice-soundpacks\backups\`. Mock 42 shows a backup under `Soundpacks`. The confirmation uses the actual sibling path in that field, with the same layout and approval control. The real-machine check starts Studio Player with an old pack in the holding folder and confirms that the host lists the installed pack once.

The worker holds one Windows lock for the holding folder during installation or recovery. This serializes Solstice instances that use the same root. `win` adds same-volume moves that reject overwrite and bind changes to verified directories. It keeps the checked parent directories open during each move to prevent path substitution. The installer rejects absolute manifest paths, parent traversal, alternate streams, reserved names, case aliases, and reparse points. It derives recovery paths from validated relative names and the approved root.

For each pack, the worker records the planned stage path in its journal. It creates a private stage and records the stage directory identity before it writes files. It writes and flushes the manifest and assets, then validates the staged tree against the snapshot. It records the expected staged tree identity and digests before it can move the old pack. A staging error leaves the installed target untouched.

For a replacement, the worker records and flushes a backup intent before it moves the old directory to the reserved backup path. For new packs and replacements, it records and flushes a publish intent before it moves the stage to the target. The target is empty at this step. Each rename is atomic, but there is a gap between the two renames for a replacement. During the gap, the backup holds the complete old pack.

When the published tree matches the staged tree, the worker marks the journal committed. It clears the journal after it finishes cleanup and records the result for that revision. If publication fails after backup, the worker records a restore intent before it moves the backup to the empty target. The worker proceeds to the next independent pack and reports each result. A later pack never rolls back an earlier one.

## Recover one pack at a time

Each journal belongs to one pack and one transaction. It records the workspace ID, versioned state, operation, relative target, stage and backup names, and tree identities. A tree identity uses the directory file ID and a digest over the relative entries and file bytes. This distinguishes an expected folder after a rename from a new folder with the same name.

The journal records intent before each rename because the process can stop after the move and before the next write. At launch, the worker compares the journal with the disk state. It uses the same recovery path after a reported move error. The worker uses both a recorded intent and a matching directory identity to identify a completed move.

| Disk state that matches the journal | Recovery result |
| --- | --- |
| A replacement still has its old target and no backup | Keep the old target. Remove a stage that Solstice can identify. Report that the replacement did not install. |
| The target is empty and the expected backup exists | Record restore intent and move the backup to the target without overwrite. Report rollback. |
| The target is the staged tree after publish intent, with the expected backup for a replacement | Complete the commit, clear staging data, and keep the backup. Report installed. |
| A new pack has an empty target and the stage never moved | Remove a stage that Solstice can identify. Report that the pack did not install. |
| The old target is back after restore intent and the backup path is empty | Finish rollback cleanup. Report rollback. |
| A path is busy, the journal is invalid, or the disk holds an unexpected tree | Keep the journal and existing copies. Report **Recovery required** with the path and error. |

The worker can run recovery again after a second interruption. It blocks an affected target while recovery remains open. If a damaged journal hides the target identity, the worker stops installs for that root until it can identify the affected target. It leaves drafts available. The app shows a recovery result even if the user deleted the draft that started the job.

## Keep jobs off the message and audio threads

`app` owns the draft and selection view state, native file choosers, modals, and job lifetime. It maps worker results to `ui` models. A Soundpack worker owns disk state. Preset parsing, copying, image processing, hashing, validation, staging, install, and recovery run there. The app also scans the My presets folder in a background job. The message thread dispatches actions and applies results. The audio thread does no Soundpack work.

The worker takes values or immutable asset references. It returns owned result data tagged with the request, workspace ID, and draft revision. The app discards stale preview results and applies file chooser results to the pack that opened the chooser. A batch uses its own job ID. Navigation and draft edits do not discard the job result or overwrite the current draft with an old revision.

Windows access errors remain Soundpack errors. Solstice uses normal access for the workspace, the install root, and recovery. If a protected or busy path stops a move, the app shows that path and the Windows error. Soundpack operations never contact the elevated patch helper or read the pair-patch journal. The setup and Soundpack services share Windows primitives, not transaction state.

The progress model shows waiting, staging, installation, and backup or rollback for each pack. The final result distinguishes invalid input, a changed preview, a skipped collision, a stage error, rollback, installation, and recovery required. A stage error changes no installed files. A completed rollback restores the old pack byte for byte. A blocked rollback preserves the backup and journal. A result carries the operation, path or field, and reason that the user can act on.

## Build order

```text
A format evidence ───────────────┐
B workspace and types ──────┬────┴──> C package plan and validation ──┐
                            └───────> D install and recovery ─────────┤
E crop modal ─────────────────────────────────────────────────────────┤──> G app wiring and acceptance
F Install page and confirmation ──────────────────────────────────────┘
```

Slices A, B, E, and F start together. B publishes the shared types that C and D need. C produces frozen plans after A supplies the format. D consumes the same types and uses synthetic plans in its tests. The installer and package planner do not depend on each other. E and F use independent UI fixtures.

G connects the completed slices in the app. Each slice has its own branch, worktree, and pull request.

### Slice A: Soundpack format evidence

Branch `docs/phase-5-pack-format`. Owner: format engineer. Dependencies: none. Record the exact format facts in `SOUNDPACK_FORMAT.md` and add synthetic fixture descriptions.

Tests: Start a fresh Studio Player 1.4.1 process for MPE-only, Standard-only, and mixed layouts. Check preset names, UUIDs, and cover discovery. Vary manifest attributes, encoding, version forms, and cover outputs one at a time. Record the accepted output and the observed error cases without copying vendor files into the repository.

For the root test, start Studio Player with a synthetic pack in the documented location. Move that pack to an alternate folder outside the documented root. Restart Studio Player and compare its pack list. Record what the host discovers in each location.

`tools/soundpacks/make_test_packs.py` writes and removes the synthetic packs. The [synthetic test packs](../specs/SOUNDPACK_FORMAT.md#synthetic-test-packs) table gives the result of each variant.

### Slice B: Workspace and preset copies

Branch `soundpacks/phase-5-workspace`. Owner: C++ engineer. Dependencies: none. Add the draft store, copy intake, revision writes, and duplicate UUID edit.

B owns the shared frozen file-plan and transaction types. A `FrozenFile` gives the relative path, digest, and either generated bytes or a pinned asset reference. A `FrozenPackPlan` gives the workspace ID, revision, file list, and collision policy. It also gives the relative target path, expected target identity or absence, and planned backup path. `InstallSnapshot` owns the plans, replacement approvals, and pins. `PackResult` carries the workspace ID, revision, status, and error details.

Tests: Reopen independent drafts after a rename and restart. Edit or delete a source file after copying it and compare the pack bytes. Compare Duplicate output outside the UUID spans. Inject a failure between asset write and JSON publication. Reopen the old complete revision and keep an unrelated pack intact. Check that a second writer leaves the first instance's files intact.

### Slice C: Package plan, import, and validation

Branch `soundpacks/phase-5-package-plan`. Owner: C++ engineer. Dependencies: A and B. Add the format writer, prepared import, cover output, and batch validation. Build the frozen plans with the types from B.

Tests: Compare synthetic manifest bytes and cover outputs with the format profile. Check name collisions, case aliases, escaped attributes, missing assets, and unsafe or unreadable import paths. Check that a UUID conflict across packs identifies both rows. Check that a UUID from an installed pack at another target fails validation. Change an input digest or target after preview. The old snapshot must fail validation.

### Slice D: Install and recovery

Branch `soundpacks/phase-5-install-recovery`. Owner: Windows and C++ engineer. Dependencies: B. Add durable moves, staging, backup, and restart recovery. Use the frozen plans from B and own the journal for each pack.

Tests: Inject an interruption before and after backup, publish, and restore moves. Restart twice where recovery itself stops. Compare the installed or restored tree byte for byte. Check busy destinations, access denial, path aliases, a changed target, and a backup name collision. Check that an unrelated pack can install after a failure and that no Soundpack operation touches a setup journal.

### Slice E: Crop modal

Branch `ui/phase-5-cover-crop`. Owner: Claude Opus 5.5 agent. Dependencies: none. Add the modal from mock 41 with existing tokens and focus handling. Use deterministic art from the gallery.

Tests: Check that the four handles, drag, arrows, zoom, and Reset keep the 13:20 crop inside the source. Check that both previews show the centre of the crop at the host card shape after Apply. Cancel and Escape keep the old crop and return focus. Add `install-cover-crop-1024` and `install-cover-crop-600` gallery snapshots and compare each with mock 41.

### Slice F: Install page and batch confirmation

Branch `ui/phase-5-install-page`. Owner: Claude Opus 5.5 agent. Dependencies: none. Keep the current page layout. Extend the existing composites and add the confirmation from mock 42. Build against typed UI fixtures.

Extend `PackDetailsModel` with `manifestId`, `version`, `author`, `description`, and field errors. Keep `packId` as the workspace ID. Add `draftRevision` and `canSave` to the model. Each edit sends a `PackDetailsEvent` with the workspace ID and the committed text. The **Save Pack** action sends the workspace ID and revision.

The **PACK DETAILS** region of [mock 04](../../.impeccable/mocks/04-install-patch.png) gives these controls and actions:

| Control | Action | Interaction test |
| --- | --- | --- |
| `Name` | `Rename` | A committed edit sends the new name with the active workspace ID. |
| `Pack ID` | `SetManifestId` | A commit edits the manifest ID and preserves the workspace ID. A field error appears at `Pack ID`. |
| `Version` | `SetVersion` | A commit sends the version text. A field error appears at `Version`. |
| `Author` | `SetAuthor` | A commit sends the author text. The field shows the next active pack's author after a switch. |
| `Description` | `SetDescription` | A multiline edit sends the description with its line breaks. |
| `Save Pack` | `SavePack` | A press sends one action for the active revision. With no active draft or no unsaved changes, the button is disabled. |

Replace the destination editor in `InstallTarget` with read-only text. Remove `SetDestination` and `BrowseDestination` from `InstallAction`. Add a per-row **Change** flag to `OnboardingFolderViewModel` and set it for the preset row. A missing Soundpacks root still offers **Create**. Update [mock 00](../../.impeccable/mocks/00-onboarding.png) in the folder region and mock 04 in the **INSTALL** region.

Tests: Compare control labels, order, and types with the [INSTALL controls](../specs/EDITOR_UI.md#install). Check that `Target` shows the resolved path and offers no edit or browse action. Check that onboarding offers **Change** for presets and **Create** for the missing Soundpacks root. Check that the Soundpacks row emits no **Change** action.

Check active-row and batch selection separately. Check that every replacement requires approval and that an all-skip batch cannot install. Check error and recovery rows and keyboard focus.

Update `page-install` and capture `page-onboarding`, `page-onboarding-busy`, `page-install-progress`, and `install-batch-confirm` at 1024 and 600 logical pixels. Compare each state with its mock. Record differences in [SCREENS.md](../../.impeccable/mocks/SCREENS.md).

### Slice G: App wiring and acceptance

Branch `app/phase-5-soundpacks`. Owner: app engineer. Dependencies: C, D, E, and F. Replace the production workspace fixture with real service calls. Keep the fixture in tests and the gallery. Use the approved root for setup readiness, folder creation, install, and recovery. Remove the old Soundpacks path handling from the app. Wire the patch badges and add a Changeset.

App tests cover selection from My presets, stale scan and chooser results, draft reopening, and a canceled crop. They also cover a canceled confirmation and a changed preview. A draft edit after confirmation must leave the running job intact. One invalid batch must write no installed files. Check per-pack results after a partial success and startup recovery without the patch helper. Check that an old alternate root receives no writes.

Pause an install after it creates the snapshot and before it reads the first asset for staging. Delete the draft and check that its row disappears. Resume the job and finish staging. Compare the staged file digests with the frozen plan. Check that the pinned assets are still readable before the job releases the pin. After release, check that cleanup removes the assets and leaves the draft absent.

Real-machine tests use normal Windows access and synthetic packs with unused IDs and paths. Install a mixed pack and start Studio Player 1.4.1 again. Check the cover, names, UUIDs, and playback. Replace that pack and check that the backup remains. Reproduce one interruption between backup and publication. Restart Solstice and compare the restored pack with the original.

Restart Studio Player and check that it lists one pack at the approved root. On a test machine that denies normal write access, check that Solstice reports the path without an Administrator prompt.

Debug builds and builds that set the `SOLSTICE_TEST_HOOKS` CMake option read the `SOLSTICE_SOUNDPACK_STOP_AT` environment variable for the interruption check. The value names one install stop point, for example `AfterBackupMove`. The install worker then waits at that point, so the tester can end Solstice there. Other builds do not contain this hook.

## Not in this phase

Issue [#57](https://github.com/sabbour/solstice/issues/57) delivers the editor preset browser and factory audition. This phase installs Equator2 presets and cover art. It leaves sample and wavetable asset packaging, a Soundpack store, uninstall, and backup management outside the workspace.
