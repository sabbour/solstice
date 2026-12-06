# Soundpack format

Solstice writes a Soundpack manifest so that ROLI Studio Player 1.4.1 can find the Equator2 presets in a pack. The manifest describes the pack and points to the files. Each preset uses the separate [Equator2 `.equatorpreset` format](PRESET_FORMAT.md).

## Pack layout

An installed pack lives at `%PUBLIC%\Documents\ROLI\Soundpacks\<Pack Name>\`. The layout gives the manifest, cover art, and preset files separate locations:

```text
<Pack Name>/
  <Pack Name>.manifest
  CoverArt/
  Equator2/Presets/MPE/*.equatorpreset
  Equator2/Presets/Standard/*.equatorpreset
```

The manifest file takes its base name from the pack name. The `Equator2\Presets\MPE\` and `Equator2\Presets\Standard\` folders keep the two preset types separate.

The `CoverArt/` folder holds the final cover assets. Solstice generates them from the square crop and leaves the uncropped source in the workspace. Before staging, Solstice validates the source and crop against the output size and format.

The [Phase 5 format slice](../design/phase-5-soundpacks.md#slice-a-soundpack-format-evidence) records the cover file names, formats, dimensions, and thumbnail rules that ROLI Studio Player 1.4.1 accepts. The pack details and library row previews are Solstice UI sizes. They do not set the installed file dimensions.

## Manifest grammar

The manifest root is `<SoundPack>`. Its attributes are `name`, `version`, `roliSoundpacksVersion`, `id`, and `publicId`. Before staging, Solstice validates the pack name, ID, public ID, and version. The manifest must use UTF-8 and valid escaping.

Each `<Preset>` entry has `engine="Equator2"`, `name`, `path`, and `uuid`. The `path` uses forward slashes and is relative to the pack root. It points to a preset in the `MPE` or `Standard` folder. The `uuid` is a 32-character lowercase hexadecimal value. It matches the UUID in the root metadata of the preset file.

Solstice uses the pack ID for `id` and `publicId` in generated manifests. Duplicate display names are permitted when the UUIDs and relative paths differ. Solstice retains author and description in the workspace. It writes these values to the manifest when the output format has confirmed fields for them.

The Phase 5 format slice records the value of `roliSoundpacksVersion`, the accepted ID and version forms, and the exact output for a synthetic manifest. It records the byte order mark (BOM), newline form, attribute order, optional fields, and escaping. The [manual manifest example](../../README.md#soundpacks) shows the entry layout. It does not define the complete output format.

## Host discovery

The discovery test starts a fresh ROLI Studio Player process with the pack installed. ROLI Studio Player must find the pack and show the expected preset names and UUIDs.

The Phase 5 discovery tests use an MPE-only pack, a Standard-only pack, and a mixed pack. The format and validation tests cover duplicate display names, duplicate UUIDs, invalid IDs, missing cover art, and missing relative files.

The [Soundpack installation specification](SOUNDPACKS.md) describes how Solstice builds these packages from workspace files, validates a batch, and protects installed packs during replacement.
