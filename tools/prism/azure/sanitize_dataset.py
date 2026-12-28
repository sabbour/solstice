"""Creates sanitized pooled transfer data and a local label map."""
import argparse
import ast
import hashlib
import json
import shutil
from pathlib import Path

import numpy as np

import local_label_map


PRIVATE_FIELDS = {
    "audio_sha256", "original_sha256", "preset_name", "replayed",
}
FEATURE_CONTRACT = {
    "bands": 128,
    "feature_frames": 200,
    "feature_hop": 960,
    "feature_window": 2048,
}
ROW_FIELDS = {
    "preset", "variant", "notes", "velocity", "changes", "asset", "split",
    "validation", "controls", "categorical", "choices", "slots", "class_id",
    "separation", "separated", "stem", "stem_similarity", "bed_db",
    "bed_preset",
}


def write_json(path, value):
    Path(path).write_text(json.dumps(value))


def transfer_row(row, opaque=False):
    value = {key: item for key, item in row.items()
             if key not in PRIVATE_FIELDS}
    if value.get("asset"):
        slot, kind, identity = value["asset"][:3]
        if not opaque:
            identity = hashlib.sha256(identity.encode()).hexdigest()
        value["asset"] = [slot, kind, identity]
    return value


def transfer_manifest(value, binding):
    for key, expected in FEATURE_CONTRACT.items():
        if int(value.get(key, 0)) != expected:
            raise ValueError(
                f"dataset {key} must be {expected} for native compatibility")
    allowed = (
        "version", "seed", "shard_size", "frames", "rate", "bands",
        "feature_frames", "feature_hop", "feature_window",
        "controls", "categorical", "count",
        "separation_fraction", "dense_fraction", "splits", "class_count",
        "duplicate_names",
    )
    output = {key: value[key] for key in allowed if key in value}
    output["dataset_binding"] = binding
    output["feature_mode"] = "fine"
    return output


def validate_rows(source, metadata, saved, binding):
    if binding != saved.get("binding"):
        raise ValueError("dataset does not match the render label map")
    roots = metadata.get("preset_root")
    if isinstance(roots, str) and roots.startswith("["):
        try:
            roots = ast.literal_eval(roots)
        except (SyntaxError, ValueError) as error:
            raise ValueError("invalid rendered preset roots") from error
    roots = roots if isinstance(roots, list) else [roots]
    current_roots = saved["preset_roots"]
    if [str(Path(root).resolve()) for root in roots] != current_roots:
        raise ValueError("dataset preset roots differ from the render map")
    asset_root = metadata.get("asset_root")
    local_label_map.current_or_fail(saved, current_roots, asset_root)
    representatives = {}
    for path in sorted(Path(source).glob("[0-9][0-9][0-9][0-9].json")):
        for row in json.loads(path.read_text()):
            preset = str(row["preset"])
            if preset not in saved["preset_files"]:
                raise ValueError(f"row preset {preset} is outside the render map")
            expected = saved["preset_files"][preset]["sha256"]
            if row.get("original_sha256") != expected:
                raise ValueError(
                    f"preset {preset} changed after the dataset was rendered")
            class_id = str(row.get("class_id", row["preset"]))
            preset_id = int(preset)
            if saved["preset_files"][preset].get("class_id") != int(class_id):
                raise ValueError(
                    f"class {class_id} has conflicting preset file {preset}")
            previous = representatives.setdefault(class_id, preset_id)
            if previous != preset_id:
                continue
    return {"binding": binding, "presets": representatives}


def sanitize(source, target, manifest_path=None, label_map=None, binding=None):
    source, target = Path(source), Path(target)
    target.mkdir(parents=True, exist_ok=False)
    for path in sorted(source.glob("[0-9][0-9][0-9][0-9].npz")):
        with np.load(path) as archive:
            arrays = sanitize_arrays(archive)
            if "features" not in arrays:
                raise ValueError(f"{path} has no fine features")
        np.savez(target / path.name, **arrays)
    for path in sorted(source.glob("[0-9][0-9][0-9][0-9].json")):
        write_json(
            target / path.name,
            [transfer_row(row) for row in json.loads(path.read_text())])
    manifest = Path(manifest_path) if manifest_path else source / "manifest.json"
    if not manifest.exists():
        raise ValueError("missing manifest.json")
    metadata = json.loads(manifest.read_text())
    if label_map:
        local_label_map.validate_record(label_map, source)
        saved = json.loads(Path(label_map).read_text())
        binding = binding or saved["binding"]
        representative_map = validate_rows(
            source, metadata, saved, binding)
    else:
        raise ValueError("sanitization requires the render-time label map")
    write_json(target / "manifest.json", transfer_manifest(metadata, binding))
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
        "artifact": "prism-training",
        "binding": binding,
    })
    record = json.loads((source / "render-binding.json").read_text())
    write_json(target / "render-binding.json", {
        "binding": record["binding"],
        "map_sha256": record["map_sha256"],
    })
    return metadata


def sanitize_arrays(archive, strict=False):
    known = (
        "features", "grids", "features_other", "features_combined",
    )
    arrays = {key: archive[key] for key in known
              if key in archive.files}
    if "features" not in arrays:
        raise ValueError("feature archive has no fine features")
    if strict and set(archive.files) - set(arrays):
        raise ValueError("feature archive has unexpected fields")
    return arrays


def copy_sanitized(source, target, label_map):
    source, target = Path(source), Path(target)
    target.mkdir(parents=True, exist_ok=False)
    source, label_map = Path(source), Path(label_map)
    saved = local_label_map.validate_record(label_map, source)
    privacy = json.loads((source / "privacy.json").read_text())
    local_label_map.verify_privacy(privacy, saved)
    manifest = json.loads((source / "manifest.json").read_text())
    expected_manifest = transfer_manifest(manifest, saved["binding"])
    if manifest != expected_manifest:
        raise ValueError("sanitized manifest contains private or unknown metadata")
    expected_privacy = {
        "version": 1, "artifact": "prism-training",
        "binding": saved["binding"],
    }
    if privacy != expected_privacy:
        raise ValueError("sanitized privacy record contains unknown metadata")
    write_json(target / "manifest.json", expected_manifest)
    allowed_files = {
        "manifest.json", "privacy.json", "render-binding.json",
        "skipped.json",
    }
    for path in sorted(source.glob("[0-9][0-9][0-9][0-9].json")):
        rows = json.loads(path.read_text())
        for row in rows:
            if set(row) - ROW_FIELDS:
                private = sorted(set(row) - ROW_FIELDS)
                raise ValueError(
                    f"{path} contains private or unknown fields {private}")
            asset = row.get("asset")
            if asset and (len(asset) != 3
                          or not isinstance(asset[2], str)
                          or len(asset[2]) != 64
                          or any(value not in "0123456789abcdef"
                                 for value in asset[2])):
                raise ValueError(f"{path} contains a private asset name or ID")
        write_json(
            target / path.name,
            [transfer_row(row, opaque=True) for row in rows])
        allowed_files.add(path.name)
        archive = path.with_suffix(".npz")
        if not archive.exists():
            raise ValueError(f"{path} has no matching feature shard")
        with np.load(archive) as loaded:
            np.savez(target / archive.name,
                     **sanitize_arrays(loaded, strict=True))
        allowed_files.add(archive.name)
    for path in sorted(source.glob("*.jsonl")):
        for line in path.read_text().splitlines():
            row = json.loads(line)
            if set(row) - {"preset", "variant"}:
                raise ValueError(f"{path} contains private metadata")
        shutil.copy2(path, target / path.name)
        allowed_files.add(path.name)
    skipped = source / "skipped.json"
    if skipped.exists():
        value = json.loads(skipped.read_text())
        if set(value) != {"count", "presets"}:
            raise ValueError("skipped records contain private or unknown metadata")
        rows = [{"preset": int(row["preset"])}
                for row in value.get("presets", [])]
        if (value["count"] != len(rows)
                or any(set(row) != {"preset"} for row in value["presets"])):
            raise ValueError("skipped records contain private or unknown metadata")
        write_json(target / "skipped.json",
                   {"count": len(rows), "presets": rows})
    write_json(target / "privacy.json", expected_privacy)
    record = json.loads((source / "render-binding.json").read_text())
    expected_record = {
        "binding": record["binding"],
        "map_sha256": record["map_sha256"],
    }
    if record != expected_record:
        raise ValueError("render binding contains unknown metadata")
    write_json(target / "render-binding.json", expected_record)
    unknown = [path.name for path in source.iterdir()
               if path.name not in allowed_files]
    if unknown:
        raise ValueError(f"collected folder has unknown files: {unknown}")
    return privacy


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--map", type=Path, required=True)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--binding", required=True)
    parser.add_argument("--copy-sanitized", action="store_true")
    args = parser.parse_args()
    if args.copy_sanitized:
        copy_sanitized(args.source, args.target, args.map)
    else:
        sanitize(args.source, args.target, args.manifest, args.map, args.binding)


if __name__ == "__main__":
    main()
