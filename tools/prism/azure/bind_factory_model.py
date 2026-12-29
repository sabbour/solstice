"""Binds a trained factory model to local render provenance without publishing it."""
import argparse
import hashlib
import json
from pathlib import Path
import re

import numpy as np


def digest(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def opaque(identity):
    return hashlib.sha256(identity.encode()).hexdigest()


def runtime_assets(labels):
    if any(key != "keep" and not re.fullmatch(r"(wavetable|sampler):[0-9a-f]{64}", key)
           for key in labels):
        raise ValueError("runtime asset keys must use opaque identities")
    return dict(labels)


def shards(folder):
    return {path.stem: path for path in sorted(Path(folder).glob("[0-9][0-9][0-9][0-9].json"))}


def validate(source, sanitized, saved, labels, expected_variations=0):
    source, sanitized = shards(source), shards(sanitized)
    if not source or source.keys() != sanitized.keys():
        raise ValueError("source and training label shards differ")
    classes = {}
    assets = {}
    render_hashes = {}
    variations = []
    for shard, path in source.items():
        originals = json.loads(path.read_text())
        training = json.loads(sanitized[shard].read_text())
        if len(originals) != len(training):
            raise ValueError(f"source and training row counts differ in {shard}")
        for index, (original, trained) in enumerate(zip(originals, training)):
            if (original["preset"], original["variant"], original.get("class_id")) != (
                    trained["preset"], trained["variant"], trained.get("class_id")):
                raise ValueError(f"source and training row differ in {shard}:{index}")
            if original.get("original_sha256") != saved["preset_files"][str(original["preset"])]["sha256"]:
                raise ValueError(f"source preset hash differs in {shard}:{index}")
            if len(original.get("audio_sha256", "")) != 64:
                raise ValueError(f"source render hash is missing in {shard}:{index}")
            key = (original["preset"], original["variant"])
            if key in render_hashes:
                raise ValueError(f"duplicate render in {shard}:{index}")
            render_hashes[key] = original["audio_sha256"]
            class_id = str(original["class_id"])
            if class_id not in classes or original["preset"] < classes[class_id]["preset"]:
                classes[class_id] = {
                    "preset": original["preset"],
                    "sha256": original["original_sha256"],
                }
            trained_asset = trained.get("asset")
            if original.get("asset"):
                slot, kind, identity = original["asset"][:3]
                if trained_asset and trained_asset != [slot, kind, opaque(identity)]:
                    raise ValueError(f"source and training asset differ in {shard}:{index}")
                asset = saved["assets"].get(f"{kind}:{opaque(identity)}")
                if not asset or asset["identity"] != identity or len(asset.get("sha256", "")) != 64:
                    raise ValueError(f"source asset has no exact local identity in {shard}:{index}")
                assets[f"{kind}:{identity}"] = asset["sha256"]
            elif trained_asset:
                slot, kind, identity = trained_asset
                asset = saved["assets"].get(f"{kind}:{identity}")
                if not asset or len(asset.get("sha256", "")) != 64:
                    raise ValueError(f"corrected asset has no exact local identity in {shard}:{index}")
                assets[f"{kind}:{asset['identity']}"] = asset["sha256"]
                variations.append({
                    "shard": shard, "row": index, "preset": original["preset"],
                    "variant": original["variant"], "asset": f"{kind}:{identity}",
                    "source_render_sha256": original["audio_sha256"],
                })
    if len(variations) != expected_variations:
        raise ValueError(f"expected {expected_variations} corrected asset variations, found {len(variations)}")
    if set(labels["presets"]) != set(classes):
        raise ValueError("model classes differ from source render classes")
    if any(row.get("preset") != classes[key]["preset"] for key, row in labels["presets"].items()):
        raise ValueError("model preset representative differs from the source render")
    model_assets = set(labels["assets"]) - {"keep"}
    source_assets = {f"{key.split(':', 1)[0]}:{opaque(key.split(':', 1)[1])}"
                     for key in assets}
    if model_assets != source_assets:
        raise ValueError("model assets differ from source render assets")
    for key, row in classes.items():
        if saved["preset_files"][str(row["preset"])]["class_id"] != int(key):
            raise ValueError(f"model class {key} differs from local class identity")
    return classes, assets, render_hashes, variations


def feature_binding(source, training, shard, rows):
    if not source or not training:
        raise ValueError("both original and training fine feature archives are required")
    with np.load(source) as original, np.load(training) as trained:
        for key in ("features", "grids"):
            if key not in original or key not in trained or not np.array_equal(original[key], trained[key]):
                raise ValueError(f"source and training {key} differ in {shard}")
        features = original["features"]
        if features.shape != (len(rows), 200, 2, 128):
            raise ValueError(f"fine feature rows differ from source renders in {shard}")
        for index, row in enumerate(rows):
            if len(row.get("audio_sha256", "")) != 64:
                raise ValueError(f"fine feature row has no source render hash in {shard}:{index}")
        return {
            "shard": shard, "rows": len(rows),
            "sha256": hashlib.sha256(features.tobytes()).hexdigest(),
            "render_sha256": hashlib.sha256(json.dumps(
                [[row["preset"], row["variant"], row["audio_sha256"]] for row in rows],
                separators=(",", ":")).encode()).hexdigest(),
        }


def variation_features(folder, source, variations):
    if not folder:
        raise ValueError("the corrected asset variations need fine feature archives")
    folder = Path(folder)
    for shard in sorted({row["shard"] for row in variations}):
        rows = json.loads((Path(source) / f"{shard}.json").read_text())
        proof = feature_binding(folder / f"{shard}-original.npz",
                                folder / f"{shard}-training.npz", shard, rows)
        with np.load(folder / f"{shard}-original.npz") as archive:
            for variation in variations:
                if variation["shard"] == shard:
                    index = variation["row"]
                    variation["feature_sha256"] = hashlib.sha256(
                        archive["features"][index].tobytes()).hexdigest()
                    variation["feature_shard_sha256"] = proof["sha256"]


def bind(source, sanitized, map_path, labels_path, model, output,
         feature_source, feature_training, feature_shard, expected_variations=0,
         feature_proof=None, provenance=None):
    saved = json.loads(Path(map_path).read_text())
    labels = json.loads(Path(labels_path).read_text())
    classes, assets, renders, variations = validate(
        source, sanitized, saved, labels, expected_variations)
    feature_rows = json.loads((Path(source) / f"{feature_shard}.json").read_text())
    feature = feature_binding(feature_source, feature_training, feature_shard, feature_rows)
    variation_features(feature_proof, source, variations)
    labels["presets"] = {
        key: {"sha256": row["sha256"]} for key, row in classes.items()
    }
    labels["assets"] = runtime_assets(labels["assets"])
    labels["model_version"] = "factory-v2-valid-cosine-epoch-27"
    labels["model_sha256"] = digest(model)
    labels["model_size"] = Path(model).stat().st_size
    labels["license"] = "unspecified"
    labels.pop("dataset_binding", None)
    if provenance:
        provenance = Path(provenance)
        provenance.parent.mkdir(parents=True, exist_ok=True)
        provenance.write_text(json.dumps({
            "feature_binding": feature, "render_hashes": len(renders),
            "render_binding_sha256": hashlib.sha256(json.dumps(
                sorted((preset, variant, value) for (preset, variant), value in renders.items()),
                separators=(",", ":")).encode()).hexdigest(),
            "corrected_asset_variations": variations,
        }, indent=2) + "\n")
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(labels, separators=(",", ":")) + "\n")
    return len(classes), len(assets), len(renders)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "sanitized", "map", "labels", "model", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--feature-source", type=Path, required=True)
    parser.add_argument("--feature-training", type=Path, required=True)
    parser.add_argument("--feature-shard", default="0000")
    parser.add_argument("--expected-variations", type=int, default=0)
    parser.add_argument("--feature-proof", type=Path)
    parser.add_argument("--provenance", type=Path)
    args = parser.parse_args()
    classes, assets, renders = bind(
        args.source, args.sanitized, args.map, args.labels, args.model, args.output,
        args.feature_source, args.feature_training, args.feature_shard,
        args.expected_variations, args.feature_proof, args.provenance)
    print(json.dumps({"classes": classes, "assets": assets, "render_hashes": renders}))


if __name__ == "__main__":
    main()
