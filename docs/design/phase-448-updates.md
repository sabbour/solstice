# Phase 448 design: GitHub updates

Issue: [#448](https://github.com/sabbour/solstice/issues/448). Spec: [Solstice updates](../specs/UPDATES.md). Architecture: [Dependency rules](../ARCHITECTURE.md#dependency-rules). Existing surface: [App menu](../../.impeccable/mocks/README.md#app-menu).

## What this phase delivers

Standalone Solstice checks for updates and offers a direct path to the release page. The browser handoff is the first working slice because the release pipeline does not sign the published installer.

## Starting point

`CMakeLists.txt` reads the Changesets version and generates `SolsticeVersion.h`. `cmake/WriteCommit.cmake` already writes `buildCommitFull` as well as the short About commit. [Versioning](../VERSIONING.md) owns the version and release names.

The release workflows build, test, and stage unsigned artifacts for inspection. Local publisher scripts pass `-Sign` to `package.ps1`. The sign step calls Azure Trusted Signing through authenticated Azure CLI and verifies every native binary before it writes the checksums.

The published Dev installer, asset `906588174`, matched its GitHub API SHA-256 digest. Windows Authenticode reported `NotSigned`. No Stable installer existed at that time. Neither release workflow had a signing step.

## Pin the channel and compare builds

The release jobs set a CMake channel of `Stable` or `Dev`. Other builds default to `Local`. The standalone binary carries that channel, the native version, and the full Git commit. The updater never infers the channel from a filename, a version suffix, or a user setting. Packaging checks the staged executable stamp against the release inputs, including with `-SkipBuild`. This prevents a reused binary from entering the wrong release.

Stable reads the repository's `/releases/latest` endpoint. It accepts a published release with no prerelease flag and a strict `vMAJOR.MINOR.PATCH` tag. It compares numeric SemVer precedence and offers a strictly greater version.

Dev reads `/releases/tags/dev` and requires a published prerelease. It first skips an exact match with the installed full commit, even if the installer asset changed. For another commit, it requires GitHub's compare API to report `ahead` from the installed commit and to name it as the merge base. A lower app version, behind or divergent history, or an unavailable comparison gives no offer. Timestamps and asset IDs do not order builds.

## Bind the rolling release to one installer

`publish-dev.ps1` uploads a commit-qualified installer and checksum beside the current assets. It does not use `--clobber` for staged assets. A retry reuses staged assets that match the local size and SHA-256 digest. The publisher renames the old assets to permanent backups, restores the canonical names, updates the tag, and writes one final record that names the canonical installer. The updater accepts the legacy fixed installer name and the commit-qualified name for the record commit. The first Dev publication stays a draft until the record is ready. A Stable release also starts as a draft. Signing and signature verification finish before the publisher creates either draft.

The client requires the record, the resolved Dev tag commit, and the uploaded asset to agree. A legacy release, missing asset, duplicate exact name, missing digest, or mismatched record gives no offer. A new tag with old assets, or new assets with an old record, cannot produce a candidate. The client reads the Dev tag and asset tuple again before it offers a result.

On **View Release**, the app runs a fresh check and compares the tag, release ID, full Dev commit, installer asset ID, size, and digest. If the candidate changes or becomes invalid, the app replaces or clears the offer without opening the browser.

## Trust GitHub, not an executable from release text

The client uses anonymous HTTPS to `api.github.com` for `sabbour/solstice`. It uses Windows certificate and hostname validation. Requests use no GitHub credentials, follow no redirects, and share a 15-second deadline per check. Metadata reads stop at 8 MiB per response. Timeouts, rate limits, invalid JSON, and unexpected redirects yield a check error. Requests revalidate metadata and do not use a persisted offer.

The exact installer name is `Solstice-<version>-windows-x64-setup.exe` on Stable. Dev accepts the legacy `Solstice-dev-windows-x64-setup.exe` name and `Solstice-dev-windows-x64-setup-<commit>.exe`. The app accepts one uploaded match named by the Dev record with a positive size and a valid `sha256:` API digest. It does not substitute a ZIP, a source archive, or a URL from the release body. The packager also emits `<installer>.sha256`. The first slice uses the API digest and has no checksum fallback.

The handoff constructs a URL on `https://github.com/sabbour/solstice/releases/tag/` from the accepted tag. It never passes an asset URL or executable to the shell. The browser handles its own network requests. The rolling page can change after handoff. The user compares `Get-FileHash -Algorithm SHA256` for the downloaded installer with the digest shown in Solstice. If the digest differs, the user must not run that download.

The digest identifies bytes from GitHub. It does not authenticate a Windows publisher. A future in-app installer path needs the exact asset ID and bounded HTTPS redirects to approved GitHub asset hosts. Before it offers to launch, it must match the size and digest and validate Authenticode against the expected Solstice publisher. It must refuse unsigned or mismatched files and prevent replacement of the validated file before launch.

## Keep the editor and DAW running

`src/app/Main.cpp` owns the check worker. It starts one automatic check after the editor opens. Manual requests share the same worker. It posts typed results to the message thread and discards results after the window closes. Network requests and JSON parsing stay off the message and audio threads.

`AppShell` already opens `AppMenu` through `TopBarRegistration`. A desktop-only `EditorPlatform` callback connects the typed menu actions to the worker. The menu carries the status and actions without a new page or modal. The VST3 supplies no callback and shows no update entry.

`MainWindow::closeButtonPressed` already calls `continueAfterUnsaved`. Its Save path continues after a successful write. Cancel leaves the editor open. The update action does not call that path or request quit. The app opens a browser instead of passing installer flags or touching the optional VST3 task. The installer uses the existing app ID, and presets and user settings stay outside the app folder.

## Build order

The release stamp and final Dev record come first. The standalone check and handoff consume that contract.

### Slice A: Stamp builds and bind Dev assets

Branch `build/448-update-metadata`. Add the channel stamp and publish the Dev record last. Test Stable, Dev, and Local stamps, a stale `-SkipBuild` executable, and old or mixed Dev metadata during replacement.

### Slice B: Check and open the release page

Branch `app/448-update-check`. Add the worker, desktop menu actions, and browser handoff. Update the app menu mock and gallery for the new rows. Add a Changeset.

Use fixed releases to test SemVer ordering, exact-SHA skip, a same-version descendant, and downgrades by version or history. Replace the installer under the same name after a check and assert that the old action does not open the page. Cover partial releases, malformed metadata, redirects, timeouts, and window closure during a check.

Open the release page with unsaved edits. The editor must stay open with the same edits. Do a manual upgrade over an existing install and compare its presets, settings, and channel. Leave the VST3 task off and check that the DAW stays open and its plug-in files stay unchanged. Include the VST3 menu in the gallery test to show that it has no update action.

## Not in this phase

In-app download and installer launch wait for signed release installers and a published signer policy. Channel switching and plug-in updates from the DAW are outside this phase.
