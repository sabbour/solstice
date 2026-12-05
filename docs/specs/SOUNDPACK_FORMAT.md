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

The `CoverArt/` folder holds the cover assets. Before staging, Solstice validates the cover image size, format, and crop state. Phase 0 records the file formats, required dimensions, crop structure, and thumbnail behavior for cover art.

## Manifest grammar

The manifest root is `<SoundPack>`. Its attributes are `name`, `version`, `roliSoundpacksVersion`, `id`, and `publicId`. Before staging, Solstice validates the pack name, ID, public ID, and version. The manifest must use UTF-8 and valid escaping.

Each `<Preset>` entry has `engine="Equator2"`, `name`, `path`, and `uuid`. The `path` is relative to the pack root and points to a file within it. The `uuid` is a 32-character lowercase hexadecimal value. It matches the UUID in the root metadata of the preset file.

Phase 0 records the exact manifest bytes from `5D EDM` and `Equator2 Fundamentals`. The evidence includes the encoding, byte order mark (BOM), newline form, attribute order, optional fields, escaping, and accepted version strings.

## Host discovery

The discovery test starts a fresh ROLI Studio Player process with the pack installed. ROLI Studio Player must find the pack and show the expected preset names and UUIDs.

Phase 0 tests three layouts: one MPE-only pack, one Standard-only pack, and one mixed pack. The tests also cover duplicate display names with unique UUIDs, duplicate UUIDs, invalid IDs, missing cover art, and missing relative files.

The [Soundpack installation specification](SOUNDPACKS.md) describes how Solstice builds these packages from workspace files, validates a batch, and protects installed packs during replacement.
