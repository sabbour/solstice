"""Adds a validated local render map to a labels file from cloud training."""
import argparse
import json
from pathlib import Path

from local_label_map import current_or_fail


def hydrate(labels_path, label_map_path, preset_roots, asset_root):
    labels_path = Path(labels_path)
    labels = json.loads(labels_path.read_text())
    saved = json.loads(Path(label_map_path).read_text())
    binding = labels.get("dataset_binding")
    if not isinstance(binding, str) or not binding or binding != saved.get("binding"):
        raise ValueError("model labels do not match the render label map")
    saved = current_or_fail(saved, preset_roots, asset_root)
    presets = {}
    for class_id, model_label in labels["presets"].items():
        if "preset" not in model_label:
            raise ValueError(
                f"model class {class_id} has no rendered preset index")
        preset_id = str(model_label["preset"])
        try:
            row = saved["preset_files"][preset_id]
        except KeyError as error:
            raise ValueError(
                f"class {class_id} representative preset {preset_id} "
                "is outside the render map") from error
        if row.get("class_id") != int(class_id):
            raise ValueError(
                f"class {class_id} representative preset {preset_id} "
                "has a different render class")
        presets[class_id] = {"name": row["name"], "sha256": row["sha256"]}
    assets = {}
    for key, value in labels.get("assets", {}).items():
        if key == "keep":
            assets[key] = value
            continue
        try:
            row = saved["assets"][key]
        except KeyError as error:
            raise ValueError(f"asset is outside the render map: {key}") from error
        assets[f"{row['kind']}:{row['identity']}"] = value
    labels["presets"] = presets
    labels["assets"] = assets
    labels_path.write_text(json.dumps(labels, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--labels", type=Path, required=True)
    parser.add_argument("--map", type=Path, required=True)
    parser.add_argument("--preset-root", action="append", required=True)
    parser.add_argument("--asset-root", type=Path, required=True)
    args = parser.parse_args()
    hydrate(args.labels, args.map, args.preset_root, args.asset_root)


if __name__ == "__main__":
    main()
