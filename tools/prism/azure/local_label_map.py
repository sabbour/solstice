"""Creates and validates the local preset and asset map for one rendered dataset."""
import argparse
import hashlib
import json
import secrets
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


def snapshot(preset_roots, asset_root, binding=None):
    classes = {}
    presets = {}
    preset_files = {}
    for index, row in enumerate(sorted(
            preset_paths(preset_roots),
            key=lambda item: (item[2].casefold(), str(item[1]).casefold()))):
        root_index, path, relative = row
        identity = class_key(row)
        class_id = classes.get(identity, index)
        preset_files[str(index)] = {
            "root": root_index,
            "relative": relative,
            "name": path.stem,
            "sha256": digest(path),
            "class_id": class_id,
        }
        if identity in classes:
            continue
        classes[identity] = class_id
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
    return {
        "version": 2,
        "binding": binding or secrets.token_hex(16),
        "preset_roots": [str(Path(root).resolve()) for root in preset_roots],
        "asset_root": str(Path(asset_root).resolve()),
        "presets": presets,
        "preset_files": preset_files,
        "assets": assets,
    }


def current_or_fail(saved, preset_roots, asset_root):
    roots = [str(Path(root).resolve()) for root in preset_roots]
    asset = str(Path(asset_root).resolve())
    if saved.get("preset_roots") != roots or saved.get("asset_root") != asset:
        raise ValueError("label map roots differ from the supplied library")
    current = snapshot(preset_roots, asset_root, saved.get("binding"))
    if current["binding"] != saved.get("binding"):
        raise ValueError("label map has no valid binding")
    if (current["presets"] != saved["presets"]
            or current["preset_files"] != saved.get("preset_files")):
        raise ValueError("factory preset library changed after the render")
    if current["assets"] != saved["assets"]:
        raise ValueError("factory asset library changed after the render")
    return saved


def save(path, preset_roots, asset_root):
    value = snapshot(preset_roots, asset_root)
    Path(path).write_text(json.dumps(value, indent=2) + "\n")


def verify_privacy(value, saved):
    if value.get("binding") != saved.get("binding"):
        raise ValueError("dataset does not match the local render label map")
    if value.get("artifact") != "prism-training":
        raise ValueError("dataset is not a sanitized PRISM training dataset")


def record(map_path, dataset):
    map_path, dataset = Path(map_path), Path(dataset)
    value = json.loads(map_path.read_text())
    (dataset / "render-binding.json").write_text(json.dumps({
        "binding": value["binding"],
        "map_sha256": digest(map_path),
    }, indent=2) + "\n")


def validate_record(map_path, dataset):
    map_path, dataset = Path(map_path), Path(dataset)
    record_path = dataset / "render-binding.json"
    if not record_path.exists():
        raise ValueError("dataset has no render-time label map record")
    saved = json.loads(map_path.read_text())
    recorded = json.loads(record_path.read_text())
    if recorded.get("binding") != saved.get("binding"):
        raise ValueError("dataset render binding differs from the label map")
    if recorded.get("map_sha256") != digest(map_path):
        raise ValueError("label map changed after the dataset render")
    return saved


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=(
        "snapshot", "validate", "verify-dataset", "record", "validate-record"))
    parser.add_argument("--output", type=Path)
    parser.add_argument("--map", type=Path)
    parser.add_argument("--preset-root", action="append")
    parser.add_argument("--asset-root", type=Path)
    parser.add_argument("--privacy", type=Path)
    parser.add_argument("--binding")
    args = parser.parse_args()
    if args.action == "snapshot":
        if not args.preset_root or not args.asset_root:
            parser.error("snapshot requires --preset-root and --asset-root")
        if not args.output:
            parser.error("snapshot requires --output")
        if args.binding:
            Path(args.output).write_text(json.dumps(
                snapshot(args.preset_root, args.asset_root, args.binding),
                indent=2) + "\n")
        else:
            save(args.output, args.preset_root, args.asset_root)
    elif args.action == "validate":
        if not args.preset_root or not args.asset_root:
            parser.error("validate requires --preset-root and --asset-root")
        if not args.map:
            parser.error("validate requires --map")
        saved = json.loads(args.map.read_text())
        current_or_fail(saved, args.preset_root, args.asset_root)
        if args.privacy:
            verify_privacy(json.loads(args.privacy.read_text()), saved)
        print(f"validated {len(saved['presets'])} classes and {len(saved['assets'])} assets")
    elif args.action == "verify-dataset":
        if not args.map or not args.privacy:
            parser.error("verify-dataset requires --map and --privacy")
        saved = json.loads(args.map.read_text())
        current_or_fail(saved, saved["preset_roots"], saved["asset_root"])
        verify_privacy(json.loads(args.privacy.read_text()), saved)
        print(f"verified dataset binding {saved['binding']}")
    elif args.action == "record":
        if not args.map or not args.output:
            parser.error("record requires --map and --output")
        record(args.map, args.output)
    else:
        if not args.map or not args.output:
            parser.error("validate-record requires --map and --output")
        saved = validate_record(args.map, args.output)
        print(f"validated render binding {saved['binding']}")


if __name__ == "__main__":
    main()
