"""Adds the local preset map to a labels file downloaded from cloud training."""
import argparse
import hashlib
import json
from pathlib import Path


def preset_paths(root):
    paths = list(Path(root).rglob("*.equatorpreset"))
    return sorted(paths, key=lambda path: (
        path.relative_to(root).as_posix().casefold(), str(path).casefold()))


def opaque_asset_id(ident):
    return hashlib.sha256(ident.encode()).hexdigest()


def asset_ids(root):
    root = Path(root)
    out = {}
    for kind, folder, pattern in (
            ("wavetable", "Wavetables", "*.equatorwavetable"),
            ("sampler", "Samples", "*.roliinstrument")):
        for path in sorted((root / folder).rglob(pattern)):
            if kind == "sampler" and "granular" in path.parts:
                continue
            with path.open("rb") as stream:
                header = stream.read(40)
            if len(header) != 40 or header[:4] != b"ROLI":
                continue
            ident = header[8:40].decode("ascii", errors="ignore")
            if len(ident) != 32 or not all(
                    character in "0123456789abcdefABCDEF" for character in ident):
                continue
            if kind == "sampler":
                ident = (
                    ident[:8] + "-" + ident[8:12] + "-" + ident[12:16] + "-"
                    + ident[16:20] + "-" + ident[20:])
            out[f"{kind}:{opaque_asset_id(ident)}"] = f"{kind}:{ident}"
    return out


def hydrate(labels_path, preset_root, asset_root=None):
    labels_path = Path(labels_path)
    labels = json.loads(labels_path.read_text())
    paths = preset_paths(Path(preset_root))
    for class_id in labels["presets"]:
        index = int(class_id)
        if index >= len(paths):
            raise ValueError(f"class {index} is outside the local factory library")
        path = paths[index]
        labels["presets"][class_id] = {
            "name": path.stem,
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        }
    opaque_assets = asset_ids(asset_root) if asset_root else {}
    assets = {}
    for key, value in labels.get("assets", {}).items():
        if key == "keep":
            assets[key] = value
            continue
        try:
            assets[opaque_assets[key]] = value
        except KeyError as error:
            raise ValueError(f"asset is outside the local factory library: {key}") from error
    labels["assets"] = assets
    labels_path.write_text(json.dumps(labels, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--labels", type=Path, required=True)
    parser.add_argument("--preset-root", type=Path, required=True)
    parser.add_argument("--asset-root", type=Path, required=True)
    args = parser.parse_args()
    hydrate(args.labels, args.preset_root, args.asset_root)


if __name__ == "__main__":
    main()
