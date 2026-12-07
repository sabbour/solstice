# Soundpack format

Solstice writes a Soundpack so that ROLI Studio Player 1.4.1 lists the pack card, its cover art, and its Equator2 presets. This document gives the exact files and bytes that Solstice writes and the host behavior that sets each rule. Each preset uses the separate [Equator2 `.equatorpreset` format](PRESET_FORMAT.md).

## Background

Studio Player has no install command for a pack. At startup, it reads each pack folder under the Soundpacks root and builds its pack cards and preset list. It shows no message for a pack or a preset that it cannot use. It leaves the card or the preset out of the list. Because the host does not report errors, Solstice must write output that the host accepts and validate the input before it writes.

The facts in this document come from discovery tests on the patched Studio Player 1.4.1 with the [synthetic test packs](#synthetic-test-packs). Each test started a fresh Studio Player process and read the pack cards and the preset list. The Soundpacks root on the test machine also held installed factory packs. Their manifests use the same grammar and confirm the factory forms that this document names.

## Pack root

Studio Player lists packs from `%PUBLIC%\Documents\ROLI\Soundpacks\` and from no other folder. In the root test, a synthetic pack in that folder showed its card and presets. After the pack moved to `Documents\ROLI\Soundpacks\` in the user profile, a restart removed the card and the presets from the list. A pack in `%PUBLIC%\Documents\ROLI\.solstice-soundpacks\backups\` was also absent. Thus the holding folder beside the root keeps stages and backups out of the host list, and Solstice installs only to the Public Documents root.

## Pack layout

Each pack is one folder directly under the root:

```text
<Pack Name>/
  <Pack Name>.manifest
  CoverArt/<Pack Name>.jpg
  CoverArt/<Pack Name> Thumbnail.jpg
  Equator2/Presets/MPE/<file>.equatorpreset
  Equator2/Presets/Standard/<file>.equatorpreset
```

Solstice uses the same pack name for the folder, the manifest file name, the `name` attribute, and the cover file names. The host reads the cover by the `name` attribute, so these values must agree. Studio Player accepted a manifest file name that differed from the folder name, but Solstice does not write that form.

Studio Player lists every preset file in the `Equator2/Presets/` folders of a pack. It also lists a file that has no manifest entry. Thus the installed folder must contain only the planned files. A stray file in a staged pack becomes a preset in the host list.

## Manifest bytes

The manifest is an XML document in UTF-8 without a byte order mark (BOM). Lines end with LF, and the file has no final newline. The declaration comes first, followed by one empty line. Elements have no indentation, and an empty element ends with `/>` with no space before it. The installed factory manifests use the same form. Solstice writes this exact layout:

```xml
<?xml version="1.0" encoding="UTF-8"?>

<SoundPack name="<name>" version="<version>" roliSoundpacksVersion="1.0.2" id="<pack id>" publicId="<pack id>">
<CoverArt mainPath="CoverArt/<name>.jpg" thumbnailPath="CoverArt/<name> Thumbnail.jpg"/>
<Author><author></Author>
<Dimension>Both</Dimension>
<Colour1>FF9f62cc</Colour1>
<Colour2>FF9f62cc</Colour2>
<Description lang="en"><description></Description>
<Preset engine="Equator2" name="<display name>" path="Equator2/Presets/<MPE or Standard>/<file>.equatorpreset" uuid="<uuid>"/>
</SoundPack>
```

There is one `<Preset>` line for each selected preset. The element order and the attribute order are fixed. The writer escapes `&`, `<`, `>`, and `"` in attribute values. It escapes `&`, `<`, and `>` in element text. Studio Player shows the decoded text. For example, a preset named `A & B <C> "D" 'E'` appeared with those characters in the list.

Studio Player also accepted a BOM, CRLF line ends, single-quoted attributes, a lowercase `utf-8` declaration, no declaration, and UTF-16 LE with a BOM. These forms are valid input for **Import**. Solstice writes only the form above, so a byte comparison can check the output.

### Root attributes

The `<SoundPack>` element carries five attributes. Studio Player needs `name` and `publicId`. Without `name` or without `publicId`, it showed no pack card. A malformed document, for example one without the closing tag, also gave no card.

The host accepted every value that the tests gave to the other attributes. Solstice sets stricter rules so that its packs match the factory form and stay unique:

| Attribute | Host behavior | Solstice rule |
| --- | --- | --- |
| `name` | Required. The card shows this text. The host reads the cover files by this text. | A safe Windows path component. It is the folder name, the manifest file name, and the cover file stem. |
| `version` | Accepted `1.0.0`, `1.0`, `1`, `1.0.0.4`, `v1.0.0-beta`, and no attribute. | Three dot-separated decimal numbers, for example `1.0.0`. |
| `roliSoundpacksVersion` | Accepted `1.0.1`, `1.0.2`, `2.0.0`, and no attribute. | Always `1.0.2`, the value in the Equator2 factory packs. |
| `id` | Accepted a value with no dots, a value that differs from `publicId`, and no attribute. Two packs with the same `id` both showed a card. | The pack ID. Two or more dot-separated labels of lowercase ASCII letters, digits, and hyphens, for example `com.example.mypack`. |
| `publicId` | Required. | The same value as `id`. |

The host does not stop two packs that share an ID. Solstice enforces unique pack IDs in a batch and against installed manifests, as [Soundpacks](SOUNDPACKS.md#rules) requires.

### Metadata elements

The card shows `by <Author>`. Without an `<Author>` element, the card showed `by ROLI`. Solstice writes the author from the pack details. `<Dimension>Both</Dimension>` and the two colour elements are the values of the Equator2 factory packs. Studio Player accepted them for MPE-only, Standard-only, and mixed packs. The `<Description>` element carries the description from the pack details with `lang="en"`.

### Preset entries

Each `<Preset>` element has `engine`, `name`, `path`, and `uuid` in that order. The `path` is relative to the pack folder and uses `/`. The `uuid` is the 32-character lowercase hexadecimal UUID from the root of the preset file. The `name` is the display name. Studio Player shows the manifest name, not the file name.

The host drops an entry in these cases and shows no message:

- The `uuid` uses uppercase letters.
- The `engine` is a value other than `Equator2`, for example `Equator`.
- The `path` points to a file that does not exist.
- Another preset in the Soundpacks root has the same UUID. The host keeps one of the presets and hides the other. This occurs in one pack and across packs.

The host accepted a manifest UUID that differed from the file UUID, a `path` with backslashes, and an entry with no `engine`. Solstice does not write these forms. It reads the UUID from the copied preset bytes and rejects duplicates before it writes. Two presets can have the same display name when their UUIDs differ. The list then shows two rows with that name.

## Preset type

Studio Player marks each preset as MPE or Standard from the last tag in the root `tags` attribute of the preset file. The tag `5D` marks an MPE preset, and `2D` marks a Standard preset. The folder has no effect on this mark. A `2D` preset in the `MPE` folder showed the Standard mark. A `5D` preset in the `Standard` folder showed the MPE mark. In the Equator2 Fundamentals factory pack, all 70 MPE presets end with `5D` and all 70 Standard presets end with `2D`.

Solstice reads the type from this tag and writes the file to the folder of the same type. A type change in Solstice edits the tag and changes the folder. The [preset format](PRESET_FORMAT.md#structural-fixtures) lists the preset type among the structural transitions.

## Cover art

Studio Player shows cover art on the pack card when three conditions are true. The manifest has a `<CoverArt>` element. The file `CoverArt/<name>.jpg` exists, where `<name>` is the `name` attribute. The file is a JPEG image. The host does not use the file names in `mainPath` and `thumbnailPath`. A pack with `mainPath="CoverArt/Main.jpg"` and that file showed no art. A pack whose `name` differed from the folder name showed art only when the files used the `name` text.

The card showed no art in these cases: no `<CoverArt>` element, no main image file, and PNG files with the expected names. Without a `<CoverArt>` element, the card also showed `by ROLI` in place of the author. A main image with no thumbnail showed art.

The host accepted main images of 512 × 512, 520 × 520, 520 × 800, 1024 × 1024, and 1040 × 1600 pixels. Each of these sizes shows art, but the host does not show each one complete. The card has a fixed portrait shape, and the host fills that shape with the main image. The numbers below come from the drawn host windows at 150% display scale. They are converted to 100% scale.

Studio Player 1.4.1 draws each pack card at about 84 × 114 px, a ratio of about 0.74. Equator2 2.0.11 draws each tile in its sound pack browser at about 92 × 131 px, a ratio of about 0.70. Both hosts round the corners. Both hosts scale the main image to the card width and cut the same height from the top and the bottom. Thus a 520 × 800 cover loses about 6% of its height at each end in Studio Player and about 3% in Equator2. A square main image fills the card height, so Studio Player cuts about 13% of the width from each side. This is why a square cover does not show the crop that the user chose.

Both hosts draw a black gradient over the full card. It is about 7% opaque at the top edge and about 70% opaque at the bottom edge, and it changes linearly. The pack name is white and centred over the lower part of the card. In Studio Player, the last name line is centred at about 77% of the card height, and the gray line y <author> is centred at about 90%. In Equator2, the last name line is centred at about 80% of the tile height, and the tile shows no author. In both hosts, a name that does not fit on one line adds a line above the last line.

The installed factory packs use a matching shape. 22 of the 24 factory covers are 520 × 800, a 13:20 portrait. One is 518 × 799, and one is 1040 × 1600. Each thumbnail is a square, and in most packs it shows the centre square of the main image. Fourteen factory packs also have two `<Crop>` children with `x`, `y`, `width`, and `height` attributes: a 520 × 520 square and a 520 × 325 strip. Neither host uses them for the card. A factory pack whose crops start at the top of the image still shows the centre of the image on the card.

Solstice therefore crops a 13:20 portrait from the source. It writes the crop as a 1040 × 1600 JPEG main image and writes the centre square of the crop as a 100 × 100 JPEG thumbnail. The default cover files are 520 × 800. The writer upscales the crop of a default cover to the 1040 × 1600 main image. It writes no `<Crop>` children, because the hosts do not use them. The crop modal shows the crop on a Studio Player card and on an Equator2 tile, so the user sees the part that each host cuts and the part under the name. Solstice keeps the uncropped source in the workspace.

## Synthetic test packs

[`tools/soundpacks/make_test_packs.py`](../../tools/soundpacks/make_test_packs.py) writes the test packs from repository data. Each pack name starts with `Solstice Test`, and each pack ID starts with `com.solstice.test.`. The preset files are copies of `test-data/equator2-2.0.11/init-mpe.equatorpreset` with a new root UUID. The covers are solid colours with the variant code. Variant `V14` has a colour ramp in place of the code: red and green give the source row, and blue gives the source column. Code can then read which part of the cover a host draws. Thus the packs contain no ROLI content, and the tests do not use vendor files.

The command `write --root <folder> [codes]` writes packs, and `remove --root <folder>` removes every `Solstice Test` folder from that root. The baseline pack `L1` uses the manifest bytes above with a 520 × 800 main image. Variant `V10` uses the earlier square 1024 × 1024 output size, and `V14` uses the current 1040 × 1600 output size. Each other variant changes one item of the baseline. The table gives what Studio Player 1.4.1 listed for each variant:

| Code | Change from the baseline | Studio Player result |
| --- | --- | --- |
| `L1` | Two MPE and two Standard presets | Card, art, and four presets |
| `L2` | MPE presets only | Card, art, and two presets |
| `L3` | Standard presets only | Card, art, and two presets |
| `R1` | No `roliSoundpacksVersion` | Accepted |
| `R2` | `roliSoundpacksVersion="1.0.1"` | Accepted |
| `R3` | `roliSoundpacksVersion="2.0.0"` | Accepted |
| `R4` | `version="1.0"` | Accepted |
| `R5` | `version="1"` | Accepted |
| `R6` | `version="1.0.0.4"` | Accepted |
| `R7` | `version="v1.0.0-beta"` | Accepted |
| `R8` | No `version` | Accepted |
| `R9` | `id` and `publicId` with no dots | Accepted |
| `R10` | `publicId` differs from `id` | Accepted |
| `R11` | No `publicId` | No card. The presets are listed. |
| `R12` | No `id` | Accepted |
| `R13` | `name` differs from the folder name | Card with the `name` text and no art |
| `R14` | No `name` | No card. The presets are listed. |
| `R15` | Manifest file name differs from the folder name | Accepted |
| `R16` | Root attributes in reverse order | Accepted |
| `E1` | UTF-8 with a BOM | Accepted |
| `E2` | CRLF line ends | Accepted |
| `E3` | No XML declaration | Accepted |
| `E4` | UTF-16 LE with a BOM | Accepted |
| `E5` | Non-ASCII pack and preset names | Accepted. The list shows the manifest names. |
| `E6` | `&`, `<`, `>`, `"`, and `'` in a preset name | Accepted. The list shows the decoded name. |
| `E7` | Single quotes and a lowercase `utf-8` declaration | Accepted |
| `E8` | No closing `</SoundPack>` tag | No card. The presets are listed. |
| `E9` | No `Author`, `Dimension`, `Colour`, or `Description` | Card shows `by ROLI` |
| `P1` | Manifest UUID differs from the file UUID | Accepted |
| `P2` | Uppercase manifest UUID | Preset absent |
| `P3` | Manifest entry with no file | Preset absent |
| `P4` | `path` with backslashes | Accepted |
| `P5` | Display name differs from the file name | The list shows the manifest name |
| `P6` | Same display name in MPE and Standard, different UUIDs | Two rows with the same name |
| `P7` | Two presets in one pack share a UUID | One row |
| `P8` | Preset file with no manifest entry | Preset listed |
| `P9` | No `engine` attribute | Accepted |
| `P10` | `engine="Equator"` | Preset absent |
| `P11`, `P12` | One UUID in two packs | One row, from `P12` |
| `P13`, `P14` | One pack ID in two packs | Two cards |
| `P15` | Standard presets with the `2D` tag | Standard mark |
| `P16` | A `2D` preset in the `MPE` folder | Standard mark |
| `V1` | No `<CoverArt>` element and no files | No art. Card shows `by ROLI`. |
| `V2` | `<CoverArt>` element and no files | No art |
| `V3` | 520 × 520 main image | Art |
| `V4` | PNG main image and thumbnail | No art |
| `V5` | 1040 × 1600 main image and 200 × 200 thumbnail | Art |
| `V6` | Main image only, no `thumbnailPath` | Art |
| `V7` | Two `<Crop>` children | Art |
| `V8` | 512 × 512 main image and 192 × 192 thumbnail | Art |
| `V9` | Cover files and no `<CoverArt>` element | No art. Card shows `by ROLI`. |
| `V10` | 1024 × 1024 main image and 100 × 100 thumbnail | Art |
| `V11` | Thumbnail file only | No art |
| `V12` | Cover files named `Main.jpg` and `Thumb.jpg` | No art |
| `V13` | `name` differs from the folder, and the cover files use the `name` text | Art |
| `V14` | 1040 × 1600 ramp main image and 100 × 100 centre-square thumbnail | Art. The card shows the full width and the centre 90% of the height. The scale is the same on both axes. |

The format and validation tests in Phase 5 Slice C compare generated manifests and covers with the bytes and sizes in this document. They also reject the error cases above before Solstice writes a pack.

## Host discovery

The discovery test starts a fresh Studio Player process with the pack installed. Studio Player must show the pack card with its cover art and author. It must list the expected preset names with the expected MPE or Standard marks.

The [Soundpack installation specification](SOUNDPACKS.md) describes how Solstice builds these packages from workspace files, validates a batch, and protects installed packs during replacement.
