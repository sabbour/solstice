# Solstice updates

Standalone Solstice finds updates while you work. You choose when to get and install an update, so a check never interrupts a preset edit.

## Background

[Versioning](../VERSIONING.md) defines the two release channels. Stable releases have numbered tags. The rolling Dev release can contain a new build with the same app version.

## Behavior

### Find an update

The installed build selects Stable or Dev. In either channel, Solstice checks one time in the background, a short time after the editor opens. The app menu also offers **Check for Updates**.

Stable offers a higher release version and ignores prereleases. Dev offers a newer build on the same line of development and ignores the installed commit. Neither channel offers a downgrade or changes channels. Local builds without a release channel do not check GitHub and have no update rows in the app menu.

### Get an update

After a check finds an update, the app menu shows **View Release** under **Check for Updates**. The row shows the offered version, with `Dev` before the version of a Dev build. The help of the row gives the channel, the version, the full build commit for Dev, the installer name, and its SHA-256 digest. Both rows are disabled while a check runs. A manual check shows a message with the update, no update, or the check error. A background check shows no message.

**View Release** checks GitHub again. If the release still offers the same installer, Solstice opens the official GitHub release page in the browser and shows a message with the exact Windows x64 installer name and its SHA-256 digest. If the release changed or the check failed, Solstice does not open the page. It shows the new release in the menu, or removes the offer, and tells you why. The installer downloads through the browser at your request. Before you run it, compare its SHA-256 hash with the digest for the offered build.

## Rules

Solstice does not download or run the installer. Save your work and close Solstice before you run the installer yourself. Keep the existing install location to replace the app. The update keeps presets, settings, and the channel.

The Solstice VST3 does not check for updates. Leave the optional VST3 task off to update only the standalone app. If you choose to update the VST3, close the DAW before you run the installer.

Release publication signs the app, both helpers, the VST3 binary, and the installer. The publisher verifies each signature before upload. It calculates the release checksums from the final signed files.

Dev stages the installer, ZIP, source archive, and both checksums under commit-qualified names.
A retry reuses matching staged assets. The publisher keeps the previous assets under backup names and restores all five canonical names.
It verifies each asset by ID, size, and SHA-256 digest. It writes the final release record after the tag and assets agree.
If publication fails, it restores the previous assets, tag, and record or finishes the new release.
It recovers an interrupted publication even when `main` advances to another commit.
If journal cleanup fails after publication, a retry keeps the completed release.

## Acceptance

1. Stable offers `0.3.10` over `0.3.9`, but ignores equal or older versions and Dev releases.
2. Dev offers a newer commit with the same app version. It ignores the same commit, an older commit, and a commit outside the installed line of development.
3. A check error, incomplete release, or changed Dev asset never opens a browser or an installer. The editor stays usable.
4. **View Release** opens GitHub on request. The app identifies the installer and digest while unsaved edits stay open. The VST3 has no update commands.
5. A manual standalone upgrade keeps the installed channel, saved presets, and settings. It leaves a running DAW alone.

## Delivery

| Phase | Issue | Design | What it adds |
| --- | --- | --- | --- |
| Standalone updates | [#448](https://github.com/sabbour/solstice/issues/448) | [GitHub update design](../design/phase-448-updates.md) | Update detection and browser handoff |

## Related documents

[Standalone launch and ROLI Setup](ONBOARDING.md) owns startup and setup. [Preset editing](PRESET_EDITING.md) owns the save behavior.
