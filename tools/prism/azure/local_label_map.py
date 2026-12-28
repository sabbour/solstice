"""Creates and validates the local preset and asset map for one rendered dataset."""
import argparse
import hashlib
import json
from pathlib import Path


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def opaque_asset_id(ident):
    return hashlib.sha256(ident.encode()).hexdigest()


def asset_identity(path):
    with path.open("rb") as stream:
        header = stream.read(40)
    if len(header) != 40 or header[:4] != b"ROLI":
        return None
    ident = header[8:40].decode("ascii", errors="ignore")
    if len(ident) != 32 or not all(
            value in "0123456789abcdefABCDEF" for value in ident):
        return None
    if path.suffix.lower() == ".roliinstrument":
        ident = (ident[:8] + "-" + ident[8:12] + "-" + ident[12:16] + "-"
                 + ident[16:20] + "-" + ident[20:])
    return ident


def preset_paths(roots):
    paths = []
    for root_index, root in enumerate(roots):
        root = Path(root)
        for path in sorted(root.rglob("*.equatorpreset")):
            paths.append((root_index, path, path.relative_to(root).as_posix()))
    return paths


def class_key(row):
    root_index, path, relative = row
    if path.parent.name.casefold() in ("mpe", "standard"):
        return path.parent.parent.name.casefold(), path.stem.casefold()
    return root_index, relative.casefold()


def snapshot(preset_roots, asset_root):
    classes = {}
    presets = {}
    for index, row in enumerate(sorted(
            preset_paths(preset_roots),
            key=lambda item: (item[2].casefold(), str(item[1]).casefold()))):
        identity = class_key(row)
        if identity in classes:
            continue
        class_id = index
        classes[identity] = class_id
        root_index, path, relative = row
        presets[str(class_id)] = {
            "root": root_index,
            "relative": relative,
            "name": path.stem,
            "sha256": digest(path),
        }
    assets = {}
    root = Path(asset_root)
    for kind, folder, pattern in (
            ("wavetable", "Wavetables", "*.equatorwavetable"),
            ("sampler", "Samples", "*.roliinstrument")):
        for path in sorted((root / folder).rglob(pattern)):
            if kind == "sampler" and "granular" in path.parts:
                continue
            identity = asset_identity(path)
            if identity:
                assets[f"{kind}:{opaque_asset_id(identity)}"] = {
                    "kind": kind,
                    "relative": path.relative_to(root).as_posix(),
                    "identity": identity,
                    "sha256": digest(path),
                }
    return {"version": 1, "presets": presets, "assets": assets}


def current_or_fail(saved, preset_roots, asset_root):
    current = snapshot(preset_roots, asset_root)
    if current["presets"] != saved["presets"]:
        raise ValueError("factory preset library changed after the render")
    for key, row in saved["assets"].items():
        found = current["assets"].get(key)
        if found != row:
            raise ValueError(f"factory asset changed after the render: {key}")
    return saved


def save(path, preset_roots, asset_root):
    value = snapshot(preset_roots, asset_root)
    Path(path).write_text(json.dumps(value, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("snapshot", "validate"))
    parser.add_argument("--output", type=Path)
    parser.add_argument("--map", type=Path)
    parser.add_argument("--preset-root", action="append", required=True)
    parser.add_argument("--asset-root", type=Path, required=True)
    args = parser.parse_args()
    if args.action == "snapshot":
        if not args.output:
            parser.error("snapshot requires --output")
        save(args.output, args.preset_root, args.asset_root)
    else:
        if not args.map:
            parser.error("validate requires --map")
        saved = json.loads(args.map.read_text())
        current_or_fail(saved, args.preset_root, args.asset_root)
        print(f"validated {len(saved['presets'])} classes and {len(saved['assets'])} assets")


if __name__ == "__main__":
    main()
