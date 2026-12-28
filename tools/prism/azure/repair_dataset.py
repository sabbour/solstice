"""Repairs labels from host-upgraded presets before cloud training."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import sys

from sanitize_dataset import transfer_manifest, transfer_row, write_json


def load_training_code(path):
    path = Path(path)
    sys.path.insert(0, str(path))
    import factory_dataset
    import settings
    return factory_dataset, settings


def validation_variants(rows):
    by_class = defaultdict(set)
    for row in rows:
        class_id = row["class_id"] if "class_id" in row else row["preset"]
        by_class[class_id].add(row["variant"])
    output = {}
    for class_id, variants in by_class.items():
        if len(variants) < 2:
            raise ValueError(
                f"class {class_id} needs training and validation rows")
        phrase = {variant for variant in variants if variant >= 60}
        if phrase:
            output[class_id] = phrase
            continue
        ordered = sorted(variants)
        count = min(4, max(1, len(ordered) // 4))
        output[class_id] = set(ordered[-count:])
    return output


def current_choices(path, data, settings):
    fields = data.params(path)
    text = path.read_text(encoding="utf-8", errors="replace")
    return {
        field: (1 + int(round(settings.value(field, fields, text) * 4))
                if field.endswith("Unison")
                else int(round(settings.value(field, fields, text))))
        for field in settings.CATEGORICAL
    }


def repair_rows(source, output, paths, upgraded, catalog, data, settings,
                held):
    output.mkdir(parents=True, exist_ok=True)
    mask_cache, variation_cache = {}, {}
    for source_path in sorted(source.glob("[0-9][0-9][0-9][0-9].json")):
        repaired = []
        for row in json.loads(source_path.read_text()):
            preset = row["preset"]
            original = paths[preset]
            updated = upgraded / f"{preset:04d}.equatorpreset"
            if preset not in mask_cache:
                controls, slots, categorical = data.masks(updated)
                mask_cache[preset] = (
                    controls, slots, categorical, current_choices(
                        updated, data, settings))
            controls, slots, categorical, choices = mask_cache[preset]
            variant = row["variant"]
            secondary_valid = True
            changes, asset = {}, None
            if variant >= 12:
                key = (preset, (variant - 12) // 2)
                if key not in variation_cache:
                    before = data.variation(
                        original, 68, preset, key[1], catalog)
                    after = data.variation(
                        updated, 68, preset, key[1], catalog)
                    variation_cache[key] = (before == after, after)
                secondary_valid, (_, changes, asset) = variation_cache[key]
            value = dict(row)
            class_id = row.get("class_id", preset)
            validation = variant in held[class_id]
            value.update(
                controls=list(controls),
                slots=list(slots),
                categorical=dict(categorical),
                choices=dict(choices),
                changes=dict(changes) if secondary_valid else {},
                asset=list(asset) if secondary_valid and asset else None,
                split="phrase" if validation else "train",
                validation=validation,
                secondary_valid=secondary_valid,
            )
            repaired.append(transfer_row(value))
        write_json(
            output / source_path.name, repaired)


def repair(source, output, code, upgraded, preset_root, asset_root,
           label_map):
    data, settings = load_training_code(code)
    paths = data.preset_paths(preset_root)
    clean = source / "factory-data"
    clean_rows = []
    for path in sorted(clean.glob("[0-9][0-9][0-9][0-9].json")):
        clean_rows.extend(json.loads(path.read_text()))
    held = validation_variants(clean_rows)
    catalog = data.assets(Path(asset_root))
    output = Path(output)
    for name in ("factory-data", "factory-separated"):
        folder = source / name
        if not folder.is_dir():
            continue
        target = output / name
        repair_rows(
            folder, target, paths, Path(upgraded), catalog,
            data, settings, held)
        metadata = transfer_manifest(
            json.loads((clean / "manifest.json").read_text()))
        write_json(
            target / "manifest.json", dict(
                metadata, feature_mode="fine"))
        write_json(target / "privacy.json", {
            "version": 2,
            "artifact": "prism-fine-repaired-training",
            "secondary_heads": "exact-upgrade-rows-only",
        })
    (output / "privacy.json").write_text(json.dumps({
        "version": 2,
        "artifact": "prism-fine-repaired-training",
    }))
    import local_label_map
    local_label_map.save(
        label_map, clean, preset_root, asset_root)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--code", type=Path, required=True)
    parser.add_argument("--upgraded", type=Path, required=True)
    parser.add_argument("--preset-root", type=Path, action="append",
                        required=True)
    parser.add_argument("--asset-root", type=Path, required=True)
    parser.add_argument("--map", type=Path, required=True)
    args = parser.parse_args()
    repair(
        args.source, args.output, args.code, args.upgraded,
        args.preset_root, args.asset_root, args.map)


if __name__ == "__main__":
    main()
