"""Create and check the bundled PRISM From scratch delivery pin."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil


PIN = "scratch-match-model.json"
MODEL = "scratch-model.onnx"
MANIFEST = "scratch-match-manifest.json"
FEATURES = {"feature_frames": 200, "feature_bands": 128, "feature_hop": 960,
            "feature_window": 2048, "feature_layout": "frames,mid-side,bands"}
OUTPUTS = {"continuous", "categorical_logits", "topology_logits", "active_logits"}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def valid_hash(value):
    return isinstance(value, str) and len(value) == 64 and all(
        character in "0123456789abcdef" for character in value)


def check_manifest(metadata):
    if not isinstance(metadata, dict) or not isinstance(metadata.get("version"), str):
        raise ValueError("The PRISM scratch model version is missing.")
    if metadata.get("schema_version") != "2.0.11" or any(
            metadata.get(key) != value for key, value in FEATURES.items()):
        raise ValueError("The PRISM scratch model feature or schema contract differs.")
    if not all(valid_hash(metadata.get(key)) for key in (
            "schema_sha256", "field_schema_sha256", "vocabulary_sha256", "checkpoint_sha256")):
        raise ValueError("The PRISM scratch model metadata hashes are invalid.")
    model = metadata.get("model")
    if not isinstance(model, dict) or model.get("format") != "onnx" or model.get("opset") != 17:
        raise ValueError("The PRISM scratch model format is invalid.")
    if model.get("file") != "model.onnx" or not valid_hash(model.get("sha256")) or (
            type(model.get("bytes")) is not int or model["bytes"] <= 0):
        raise ValueError("The PRISM scratch model size or checksum is invalid.")
    if model.get("inputs") != {"features": ["batch", 200, 2, 128], "valid_frames": ["batch"]}:
        raise ValueError("The PRISM scratch model inputs differ.")
    outputs = model.get("outputs")
    if not isinstance(outputs, dict) or set(outputs) != OUTPUTS or any(
            not isinstance(shape, list) or len(shape) != 1 or type(shape[0]) is not int
            or shape[0] <= 0 for shape in outputs.values()):
        raise ValueError("The PRISM scratch model outputs differ.")
    positions = model.get("positions")
    items = metadata.get("outputs")
    if not isinstance(items, list) or not items or not isinstance(positions, dict) or (
            set(positions) != {item["id"] for item in items}):
        raise ValueError("The PRISM scratch model output positions differ.")
    offsets = {"continuous": 0, "categorical": 0, "topology": 0}
    for index, item in enumerate(items):
        kind = item["kind"]
        position = positions[item["id"]]
        if position != {"kind": kind, "active_index": index, "offset": offsets[kind]}:
            raise ValueError("The PRISM scratch model output position differs: " + item["id"])
        offsets[kind] += len(item["choices"]) if kind != "continuous" else 1
    if (outputs["continuous"] != [offsets["continuous"]]
            or outputs["categorical_logits"] != [offsets["categorical"]]
            or outputs["topology_logits"] != [offsets["topology"]]
            or outputs["active_logits"] != [len(items)]):
        raise ValueError("The PRISM scratch model output sizes differ.")
    return model


def verify(directory):
    directory = Path(directory)
    pin = json.loads((directory / PIN).read_bytes())
    if (pin.get("schemaVersion") != 1 or pin.get("id") != "prism-scratch-match"
            or pin.get("delivery") != "bundled" or pin.get("fileName") != MODEL
            or pin.get("manifest") != MANIFEST or not valid_hash(pin.get("sha256"))
            or not valid_hash(pin.get("manifest_sha256")) or type(pin.get("sizeBytes")) is not int
            or pin["sizeBytes"] <= 0):
        raise ValueError("The bundled PRISM scratch model pin is invalid.")
    metadata_path = directory / MANIFEST
    metadata_bytes = metadata_path.read_bytes()
    if b"\r" in metadata_bytes:
        raise ValueError("The bundled PRISM scratch model metadata must use LF.")
    if hashlib.sha256(metadata_bytes).hexdigest() != pin["manifest_sha256"]:
        raise ValueError("The bundled PRISM scratch model metadata checksum differs.")
    metadata = json.loads(metadata_bytes)
    model = check_manifest(metadata)
    if (pin.get("version") != metadata["version"]
            or pin.get("checkpoint_sha256") != metadata["checkpoint_sha256"]
            or pin["sha256"] != model["sha256"] or pin["sizeBytes"] != model["bytes"]):
        raise ValueError("The bundled PRISM scratch model and metadata do not match.")
    model_path = directory / MODEL
    if model_path.stat().st_size != pin["sizeBytes"] or digest(model_path) != pin["sha256"]:
        raise ValueError("The bundled PRISM scratch model size or checksum differs.")
    return pin


def pin(source, output):
    source, output = Path(source), Path(output)
    metadata_path = source / "manifest.json"
    metadata_bytes = metadata_path.read_bytes().replace(b"\r\n", b"\n").replace(b"\r", b"\n")
    metadata = json.loads(metadata_bytes)
    model = check_manifest(metadata)
    model_path = source / "model.onnx"
    if model_path.stat().st_size != model["bytes"] or digest(model_path) != model["sha256"]:
        raise ValueError("The exported PRISM scratch model size or checksum differs.")
    output.mkdir(parents=True, exist_ok=True)
    if any((output / name).exists() for name in (PIN, MODEL, MANIFEST)):
        raise ValueError("The PRISM scratch delivery output already exists.")
    pin = {"schemaVersion": 1, "id": "prism-scratch-match", "version": metadata["version"],
           "delivery": "bundled", "fileName": MODEL, "sha256": model["sha256"],
           "sizeBytes": model["bytes"], "manifest": MANIFEST,
           "manifest_sha256": hashlib.sha256(metadata_bytes).hexdigest(),
           "checkpoint_sha256": metadata["checkpoint_sha256"]}
    shutil.copyfile(model_path, output / MODEL)
    (output / MANIFEST).write_bytes(metadata_bytes)
    (output / PIN).write_bytes((json.dumps(pin, indent=2) + "\n").encode("utf-8"))
    return verify(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("pin", "verify"))
    parser.add_argument("--source", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--directory", type=Path)
    args = parser.parse_args()
    if args.action == "pin":
        if not args.source or not args.output:
            parser.error("pin requires --source and --output")
        pin(args.source, args.output)
    else:
        if not args.directory:
            parser.error("verify requires --directory")
        verify(args.directory)
