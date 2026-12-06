---
"solstice": minor
---

`INSTALL` keeps each Soundpack as a saved draft with its own copies of presets and cover art. Drafts stay after a restart.
Select presets from My presets or with `Add From File`, set MPE or Standard for each preset, and crop the cover in the `Crop Cover Art` editor.
`INSTALL` edits the Pack ID, version, author, and description of each pack. `Save Pack` marks the draft as saved.
`Import` reads an installed Soundpack folder, and `Duplicate` makes a copy with a new pack ID and new preset UUIDs.
`Install Selected` validates the checked packs together and shows one confirmation. Each replacement needs its own approval.
Solstice installs each pack to `%PUBLIC%\Documents\ROLI\Soundpacks` and keeps a backup of each replaced pack in `ROLI\.solstice-soundpacks`.
`INSTALL` shows the progress and the result of each pack. If Solstice stops during an install, the next start restores or completes each interrupted pack.
`Target` shows the Soundpacks folder as read-only text, and onboarding offers `Change` only for the preset folder. `INSTALL` also shows the read-only patch state of the ROLI Studio Player EXE and VST3.
