"""Write the synthetic Soundpacks for the Studio Player discovery tests.

Each variant is a copy of the baseline pack with one change. The packs use
pack names that start with "Solstice Test", IDs under com.solstice.test, and
preset UUIDs from an MD5 of the variant code and preset name unless the variant
sets a UUID. The preset bytes come from
test-data/equator2-2.0.11/init-mpe.equatorpreset with a new root UUID and, for
some variants, a 2D root tag. Each cover is a solid colour with the variant
code on it. A ramp cover has no text. Its red and green channels give the
source row and its blue channel gives the source column, so code can read
which part of the cover a host draws.

docs/specs/SOUNDPACK_FORMAT.md records the result of each variant.

Usage:
    python tools/soundpacks/make_test_packs.py list
    python tools/soundpacks/make_test_packs.py write --root DIR [CODE ...]
    python tools/soundpacks/make_test_packs.py remove --root DIR

The write command needs Pillow for the JPEG and PNG covers. The remove
command deletes only folders whose names start with "Solstice Test".
"""

from __future__ import annotations

import argparse
import hashlib
import io
import re
import shutil
import sys
from dataclasses import dataclass, field, replace
from pathlib import Path
from xml.sax.saxutils import escape

REPO = Path(__file__).resolve().parents[2]
SOURCE_PRESET = REPO / "test-data" / "equator2-2.0.11" / "init-mpe.equatorpreset"
PREFIX = "Solstice Test"


@dataclass(frozen=True)
class Entry:
    name: str
    kind: str  # "MPE" or "Standard"
    file_stem: str | None = None
    manifest_uuid: str | None = None
    file_uuid: str | None = None
    write_file: bool = True
    in_manifest: bool = True
    engine: str | None = "Equator2"
    separator: str = "/"
    dimension_tag: str = "5D"  # last root tag: 5D for MPE content, 2D for Standard content


@dataclass(frozen=True)
class Cover:
    main: tuple[int, int] | None = (520, 800)
    thumb: tuple[int, int] | None = (100, 100)
    fmt: str = "jpg"
    element: bool = True
    thumb_attr: bool = True
    crops: tuple[tuple[int, int, int, int], ...] = ()
    main_name: str | None = None  # file name stem; None uses the folder name
    thumb_name: str | None = None
    ramp: bool = False  # colour ramp; the thumbnail is the centre square of the main image


@dataclass(frozen=True)
class Variant:
    code: str
    summary: str
    folder: str = ""
    manifest_stem: str | None = None
    root_attrs: tuple[tuple[str, str], ...] = ()
    entries: tuple[Entry, ...] = ()
    cover: Cover = field(default_factory=Cover)
    metadata: bool = True
    declaration: str = '<?xml version="1.0" encoding="UTF-8"?>\n\n'
    newline: str = "\n"
    encoding: str = "utf-8"
    bom: bool = False
    quote: str = '"'
    corrupt: bool = False


def uid(code: str, name: str) -> str:
    return hashlib.md5(f"solstice-test/{code}/{name}".encode("utf-8")).hexdigest()


def default_attrs(name: str, code: str) -> tuple[tuple[str, str], ...]:
    pack_id = f"com.solstice.test.{code.lower()}"
    return (
        ("name", name),
        ("version", "1.0.0"),
        ("roliSoundpacksVersion", "1.0.2"),
        ("id", pack_id),
        ("publicId", pack_id),
    )


def with_attr(attrs, key, value):
    """Replace, remove (value None), or append one root attribute."""
    out, found = [], False
    for k, v in attrs:
        if k == key:
            found = True
            if value is not None:
                out.append((k, value))
        else:
            out.append((k, v))
    if not found and value is not None:
        out.append((key, value))
    return tuple(out)


def entries_for(code: str, kinds=("MPE", "MPE", "Standard", "Standard")) -> tuple[Entry, ...]:
    counts: dict[str, int] = {}
    out = []
    for kind in kinds:
        counts[kind] = counts.get(kind, 0) + 1
        label = "Std" if kind == "Standard" else "MPE"
        out.append(Entry(f"{PREFIX} {code} {label} {chr(64 + counts[kind])}", kind))
    return tuple(out)


def base(code: str, summary: str, **changes) -> Variant:
    folder = changes.pop("folder", f"{PREFIX} {code}")
    v = Variant(code=code, summary=summary, folder=folder,
                root_attrs=default_attrs(folder, code), entries=entries_for(code))
    return replace(v, **changes)


def variants() -> list[Variant]:
    out: list[Variant] = []
    add = out.append

    # Layouts.
    add(base("L1", "Baseline: two MPE and two Standard presets"))
    add(base("L2", "MPE presets only", entries=entries_for("L2", ("MPE", "MPE"))))
    add(base("L3", "Standard presets only", entries=entries_for("L3", ("Standard", "Standard"))))

    # Root attributes, one at a time.
    def attr(code, summary, key, value):
        v = base(code, summary)
        add(replace(v, root_attrs=with_attr(v.root_attrs, key, value)))

    def ids(code, summary, value):
        v = base(code, summary)
        add(replace(v, root_attrs=with_attr(with_attr(v.root_attrs, "id", value), "publicId", value)))

    attr("R1", "roliSoundpacksVersion omitted", "roliSoundpacksVersion", None)
    attr("R2", 'roliSoundpacksVersion="1.0.1"', "roliSoundpacksVersion", "1.0.1")
    attr("R3", 'roliSoundpacksVersion="2.0.0"', "roliSoundpacksVersion", "2.0.0")
    attr("R4", 'version="1.0"', "version", "1.0")
    attr("R5", 'version="1"', "version", "1")
    attr("R6", 'version="1.0.0.4"', "version", "1.0.0.4")
    attr("R7", 'version="v1.0.0-beta"', "version", "v1.0.0-beta")
    attr("R8", "version omitted", "version", None)
    ids("R9", 'id and publicId "solstice-test-r9" without dots', "solstice-test-r9")
    attr("R10", "publicId differs from id", "publicId", "com.solstice.test.r10.public")
    attr("R11", "publicId omitted", "publicId", None)
    attr("R12", "id omitted", "id", None)
    attr("R13", "name attribute differs from the folder name", "name", f"{PREFIX} R13 Manifest Name")
    attr("R14", "name attribute omitted", "name", None)
    add(base("R15", "manifest file name differs from the folder name",
             manifest_stem=f"{PREFIX} R15 Other"))
    v = base("R16", "root attributes in reverse order")
    add(replace(v, root_attrs=tuple(reversed(v.root_attrs))))

    # Encoding and XML form.
    add(base("E1", "UTF-8 with a byte order mark", bom=True))
    add(base("E2", "CRLF line ends", newline="\r\n"))
    add(base("E3", "no XML declaration", declaration=""))
    add(base("E4", "UTF-16 LE with a byte order mark", encoding="utf-16-le", bom=True,
             declaration='<?xml version="1.0" encoding="UTF-16"?>\n\n'))
    add(base("E5", "non-ASCII pack and preset names", folder=f"{PREFIX} E5 Ünïcødé",
             entries=(Entry(f"{PREFIX} E5 Café Ñ MPE", "MPE"),
                      Entry(f"{PREFIX} E5 Straße 日本 Std", "Standard"))))
    add(base("E6", "escaped characters in a preset name",
             entries=(Entry(f"{PREFIX} E6 A & B <C> \"D\" 'E'", "MPE", file_stem=f"{PREFIX} E6 A and B"),
                      Entry(f"{PREFIX} E6 Std A", "Standard"))))
    add(base("E7", "single quotes and a lowercase utf-8 declaration", quote="'",
             declaration="<?xml version='1.0' encoding='utf-8'?>\n"))
    add(base("E8", "malformed XML: the closing tag is missing", corrupt=True))
    add(base("E9", "no Author, Dimension, Colour, or Description elements", metadata=False))

    # Preset entries.
    def entry(code, summary, index, **changes):
        p = list(entries_for(code))
        p[index] = replace(p[index], **changes)
        add(base(code, summary, entries=tuple(p)))

    entry("P1", "MPE A manifest UUID differs from the file UUID", 0, manifest_uuid=uid("P1", "other"))
    entry("P2", "MPE A manifest UUID is uppercase", 0,
          manifest_uuid=uid("P2", f"{PREFIX} P2 MPE A").upper())
    entry("P3", "MPE A has a manifest entry and no file", 0, write_file=False)
    entry("P4", "MPE A path uses backslashes", 0, separator="\\")
    entry("P5", "MPE A display name differs from its file name", 0, file_stem=f"{PREFIX} P5 File Stem")
    p6 = {kind: uid("P6", kind) for kind in ("MPE", "Standard")}
    add(base("P6", "the same display name in MPE and Standard with different UUIDs",
             entries=tuple(Entry(f"{PREFIX} P6 Shared", kind, manifest_uuid=u, file_uuid=u)
                           for kind, u in p6.items())))
    same = uid("P7", f"{PREFIX} P7 MPE A")
    entry("P7", "MPE B uses the UUID of MPE A", 1, manifest_uuid=same, file_uuid=same)
    entry("P8", "MPE B file exists with no manifest entry", 1, in_manifest=False)
    entry("P9", "MPE A has no engine attribute", 0, engine=None)
    entry("P10", 'MPE A uses engine="Equator"', 0, engine="Equator")
    shared = uid("P11", "shared")
    add(base("P11", "MPE A uses the same UUID as P12 MPE A",
             entries=(Entry(f"{PREFIX} P11 MPE A", "MPE", manifest_uuid=shared, file_uuid=shared),)))
    add(base("P12", "MPE A uses the same UUID as P11 MPE A",
             entries=(Entry(f"{PREFIX} P12 MPE A", "MPE", manifest_uuid=shared, file_uuid=shared),)))
    ids("P13", "pack ID matches P14", "com.solstice.test.p13p14")
    ids("P14", "pack ID matches P13", "com.solstice.test.p13p14")
    add(base("P15", "Standard presets with the 2D root tag",
             entries=tuple(replace(e, dimension_tag="2D") if e.kind == "Standard" else e
                           for e in entries_for("P15"))))
    entry("P16", "MPE A has the 2D root tag in the MPE folder", 0, dimension_tag="2D")

    # Cover art.
    add(base("V1", "no CoverArt element and no files", cover=Cover(main=None, thumb=None, element=False)))
    add(base("V2", "CoverArt element and no files", cover=Cover(main=None, thumb=None)))
    add(base("V3", "520 x 520 main image", cover=Cover(main=(520, 520))))
    add(base("V4", "PNG main and thumbnail", cover=Cover(fmt="png")))
    add(base("V5", "1040 x 1600 main and 200 x 200 thumbnail", cover=Cover(main=(1040, 1600), thumb=(200, 200))))
    add(base("V6", "main image only and no thumbnailPath", cover=Cover(thumb=None, thumb_attr=False)))
    add(base("V7", "Crop children for a square and a wide crop",
             cover=Cover(crops=((0, 140, 520, 520), (0, 237, 520, 325)))))
    add(base("V8", "512 x 512 main and 192 x 192 thumbnail", cover=Cover(main=(512, 512), thumb=(192, 192))))
    add(base("V9", "cover files and no CoverArt element", cover=Cover(element=False)))
    add(base("V10", "1024 x 1024 main and 100 x 100 thumbnail", cover=Cover(main=(1024, 1024))))
    add(base("V11", "thumbnail file only, mainPath file missing", cover=Cover(main=None)))
    add(base("V12", "cover files named Main and Thumb, not after the pack",
             cover=Cover(main_name="Main", thumb_name="Thumb")))
    v = base("V13", "name attribute differs from the folder; covers named after the name attribute",
             cover=Cover(main_name=f"{PREFIX} V13 Manifest Name", thumb_name=f"{PREFIX} V13 Manifest Name Thumbnail"))
    add(replace(v, root_attrs=with_attr(v.root_attrs, "name", f"{PREFIX} V13 Manifest Name")))
    add(base("V14", "1040 x 1600 ramp main and 100 x 100 thumbnail, the Solstice cover output",
             cover=Cover(main=(1040, 1600), ramp=True)))
    return out


def preset_bytes(source: bytes, uuid: str, dimension_tag: str = "5D") -> bytes:
    new, count = re.subn(rb'(<EQUATOR_PRESET\b[^>]*?\suuid=")[0-9a-f]{32}(")',
                         lambda m: m.group(1) + uuid.encode() + m.group(2), source, count=1)
    if count != 1:
        raise SystemExit("The source preset has no root uuid attribute.")
    new, count = re.subn(rb'(<EQUATOR_PRESET\b[^>]*?\stags="[^"]*,)5D(")',
                         lambda m: m.group(1) + dimension_tag.encode() + m.group(2), new, count=1)
    if count != 1:
        raise SystemExit("The source preset root tags do not end with 5D.")
    return new


def cover_bytes(code: str, size: tuple[int, int], fmt: str) -> bytes:
    from PIL import Image, ImageDraw, ImageFont

    digest = hashlib.md5(code.encode()).digest()
    image = Image.new("RGB", size, (40 + digest[0] % 120, 40 + digest[1] % 120, 40 + digest[2] % 120))
    draw = ImageDraw.Draw(image)
    w, h = size
    draw.rectangle((0, 0, w - 1, h - 1), outline=(255, 255, 255), width=max(2, w // 64))
    try:
        font = ImageFont.truetype("arialbd.ttf", max(12, min(w, h) // 3))
    except OSError:
        font = ImageFont.load_default()
    draw.text((w / 2, h / 2), code, fill=(255, 255, 0), font=font, anchor="mm")
    out = io.BytesIO()
    image.save(out, format="PNG" if fmt == "png" else "JPEG", quality=90)
    return out.getvalue()


def ramp_bytes(main: tuple[int, int], size: tuple[int, int], square: bool, fmt: str) -> bytes:
    from PIL import Image

    w, h = main
    # Red plus green is constant, so red / (red + green) is the row and blue / (red + green) is the column.
    rows = Image.linear_gradient("L").resize((w, h))
    columns = Image.linear_gradient("L").rotate(90, expand=True).resize((w, h))
    image = Image.merge("RGB", (rows, rows.point(lambda value: 255 - value), columns))
    if square:
        image = image.crop((0, (h - w) // 2, w, (h - w) // 2 + w))
    out = io.BytesIO()
    image.resize(size, Image.Resampling.LANCZOS).save(out, format="PNG" if fmt == "png" else "JPEG", quality=95)
    return out.getvalue()


def cover_names(v: Variant) -> tuple[str, str]:
    c = v.cover
    return (f"{c.main_name or v.folder}.{c.fmt}", f"{c.thumb_name or v.folder + ' Thumbnail'}.{c.fmt}")


def manifest_bytes(v: Variant) -> bytes:
    q, nl = v.quote, v.newline
    entities = {'"': "&quot;"} if q == '"' else {"'": "&apos;"}

    def a(key, value):
        return f"{key}={q}{escape(value, entities)}{q}"

    main, thumb = cover_names(v)
    lines = ["<SoundPack " + " ".join(a(k, val) for k, val in v.root_attrs) + ">"]
    if v.cover.element:
        attrs = [a("mainPath", f"CoverArt/{main}")]
        if v.cover.thumb_attr:
            attrs.append(a("thumbnailPath", f"CoverArt/{thumb}"))
        if v.cover.crops:
            lines.append("<CoverArt " + " ".join(attrs) + ">")
            for x, y, w, h in v.cover.crops:
                lines.append(f"<Crop {a('x', str(x))} {a('y', str(y))} {a('width', str(w))} {a('height', str(h))}/>")
            lines.append("</CoverArt>")
        else:
            lines.append("<CoverArt " + " ".join(attrs) + "/>")
    if v.metadata:
        lines += [
            f"<Author>T-{v.code}</Author>",
            "<Dimension>Both</Dimension>",
            "<Colour1>FF9f62cc</Colour1>",
            "<Colour2>FF9f62cc</Colour2>",
            f"<Description {a('lang', 'en')}>{escape(f'Synthetic test pack {v.code}: {v.summary}.')}</Description>",
        ]
    for e in v.entries:
        if not e.in_manifest:
            continue
        path = e.separator.join(["Equator2", "Presets", e.kind, f"{e.file_stem or e.name}.equatorpreset"])
        attrs = ([a("engine", e.engine)] if e.engine else []) + [
            a("name", e.name), a("path", path), a("uuid", e.manifest_uuid or uid(v.code, e.name))]
        lines.append("<Preset " + " ".join(attrs) + "/>")
    if not v.corrupt:
        lines.append("</SoundPack>")
    data = (v.declaration.replace("\n", nl) + nl.join(lines)).encode(v.encoding)
    return "\ufeff".encode(v.encoding) + data if v.bom else data


def files_for(v: Variant, source: bytes) -> dict[str, bytes]:
    files = {f"{v.manifest_stem or v.folder}.manifest": manifest_bytes(v)}
    for e in v.entries:
        if e.write_file:
            files[f"Equator2/Presets/{e.kind}/{e.file_stem or e.name}.equatorpreset"] = preset_bytes(
                source, e.file_uuid or uid(v.code, e.name), e.dimension_tag)
    c = v.cover
    main, thumb = cover_names(v)
    if c.main:
        files[f"CoverArt/{main}"] = (ramp_bytes(c.main, c.main, False, c.fmt) if c.ramp
                                     else cover_bytes(v.code, c.main, c.fmt))
    if c.thumb:
        files[f"CoverArt/{thumb}"] = (ramp_bytes(c.main, c.thumb, True, c.fmt) if c.ramp
                                      else cover_bytes(v.code, c.thumb, c.fmt))
    return files


def write(root: Path, codes: list[str]) -> None:
    source = SOURCE_PRESET.read_bytes()
    chosen = [v for v in variants() if not codes or v.code in codes]
    unknown = set(codes) - {v.code for v in chosen}
    if unknown:
        raise SystemExit(f"Unknown variant codes: {', '.join(sorted(unknown))}")
    for v in chosen:
        pack = root / v.folder
        if pack.exists():
            raise SystemExit(f"{pack} exists. Run remove first.")
        for rel, data in files_for(v, source).items():
            path = pack / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        print(f"{v.code}\t{pack}")


def remove(root: Path) -> None:
    for pack in sorted(root.iterdir()):
        if pack.is_dir() and pack.name.startswith(PREFIX):
            shutil.rmtree(pack)
            print(f"removed\t{pack}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("list")
    w = sub.add_parser("write")
    w.add_argument("--root", type=Path, required=True)
    w.add_argument("codes", nargs="*")
    r = sub.add_parser("remove")
    r.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    if args.command == "list":
        for v in variants():
            print(f"{v.code}\t{v.folder}\t{v.summary}")
    elif args.command == "write":
        write(args.root, args.codes)
    else:
        remove(args.root)
    return 0


if __name__ == "__main__":
    sys.exit(main())
