# Solstice Soundpack Format

## Scope

Solstice writes Soundpack manifests consumed by ROLI Studio Player 1.4.1. The format is separate from the Equator2 `.equatorpreset` format.

## Initial observed layout

```text
<Pack Name>/
  <Pack Name>.manifest
  CoverArt/
  Equator2/Presets/MPE/*.equatorpreset
  Equator2/Presets/Standard/*.equatorpreset
```

The manifest root is `<SoundPack>` with `name`, `version`, `roliSoundpacksVersion`, `id`, and `publicId`. A `<Preset>` entry has `engine="Equator2"`, `name`, relative `path`, and the preset's 32-character lowercase hexadecimal `uuid`.

## Phase 0 evidence work

- Record the exact `5D EDM` and `Equator2 Fundamentals` manifest bytes.
- Record encoding, BOM, newline, attribute order, optional fields, escaping, and accepted version strings.
- Record CoverArt file formats, required dimensions, crop structure, and thumbnail behavior.
- Test one MPE-only pack, one Standard-only pack, and one mixed pack.
- Test duplicate display names with unique UUIDs, duplicate UUIDs, invalid IDs, missing cover art, and missing relative files.
- Prove Studio Player discovers the pack after a fresh process start and exposes the expected preset names and UUIDs.

## Validation

Before staging, Solstice validates:

- pack name, ID, public ID, and version;
- manifest UTF-8 form and escaping;
- each preset UUID against its root preset metadata;
- unique UUIDs in the pack and selected batch;
- unique target directory, pack ID, and manifest path across selected packs;
- relative paths below the pack root;
- readable preset files;
- cover image size, format, and crop state.

## Multiple packs

Each pack stores copied preset payloads and cover assets under a stable workspace ID. Display-name changes do not move another pack's workspace. Duplicate creates a new pack ID and rewrites every copied preset UUID. Delete removes workspace data only.
