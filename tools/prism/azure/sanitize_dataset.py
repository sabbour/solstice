"""Creates sanitized pooled transfer data and a local label map."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

import local_label_map


PRIVATE_FIELDS = {
    "audio_sha256", "original_sha256", "preset_name", "replayed",
}


def write_json(path, value):
    Path(path).write_text(json.dumps(value))


def transfer_row(row):
    value = {key: item for key, item in row.items()
             if key not in PRIVATE_FIELDS}
    if value.get("asset"):
        slot, kind, identity = value["asset"][:3]
        value["asset"] = [slot, kind, hashlib.sha256(identity.encode()).hexdigest()]
    return value


def transfer_manifest(value):
    allowed = (
        "version", "seed", "shard_size", "frames", "rate", "bands",
        "feature_frames", "feature_hop", "feature_window", "pooled_bands",
        "pooled_hop", "pooled_window", "controls", "categorical", "count",
        "separation_fraction", "dense_fraction", "splits", "class_count",
        "duplicate_names",
    )
    return {key: value[key] for key in allowed if key in value}


def sanitize(source, target, manifest_path=None):
    source, target = Path(source), Path(target)
    target.mkdir(parents=True, exist_ok=False)
    for path in sorted(source.glob("[0-9][0-9][0-9][0-9].npz")):
        with np.load(path) as archive:
            arrays = {
                key: archive[key] for key in archive.files
                if key.startswith("pooled")
            }
            if "pooled" not in arrays:
                raise ValueError(f"{path} has no pooled features")
        np.savez(target / path.name, **arrays)
    for path in sorted(source.glob("[0-9][0-9][0-9][0-9].json")):
        write_json(
            target / path.name,
            [transfer_row(row) for row in json.loads(path.read_text())])
    manifest = Path(manifest_path) if manifest_path else source / "manifest.json"
    if not manifest.exists():
        raise ValueError("missing manifest.json")
    metadata = json.loads(manifest.read_text())
    write_json(target / "manifest.json", transfer_manifest(metadata))
    skipped = source / "skipped.json"
    if skipped.exists():
        value = json.loads(skipped.read_text())
        rows = [{"preset": row["preset"]} for row in value.get("presets", [])
                if "preset" in row]
        write_json(target / "skipped.json", {"count": len(rows), "presets": rows})
    for path in sorted(source.glob("*.jsonl")):
        rows = []
        for line in path.read_text().splitlines():
            if line:
                row = json.loads(line)
                rows.append({
                    key: row[key] for key in ("preset", "variant")
                    if key in row
                })
        (target / path.name).write_text(
            "".join(json.dumps(row) + "\n" for row in rows))
    write_json(target / "privacy.json", {
        "version": 1,
        "artifact": "prism-pooled-training",
    })
    return metadata


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--map", type=Path, required=True)
    parser.add_argument("--manifest", type=Path)
    args = parser.parse_args()
    metadata = sanitize(args.source, args.target, args.manifest)
    roots = metadata.get("preset_root")
    roots = roots if isinstance(roots, list) else [roots]
    if not roots or not metadata.get("asset_root"):
        raise ValueError("manifest lacks local preset or asset roots")
    local_label_map.save(args.map, roots, metadata["asset_root"])


if __name__ == "__main__":
    main()
