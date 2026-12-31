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
SCHEMA_FILES = {"schema_sha256": "preset-schema/2.0.11.document.json",
                "field_schema_sha256": "preset-schema/2.0.11.field-values.json",
                "vocabulary_sha256": "tools/prism/scratch-model.json"}
ROOT = Path(__file__).resolve().parents[2]
# The bundled model predates the effects routing and Voice Count edits. Neither is a model output.
TRAINING_DOCUMENT = {"dfc57be12d6d64747d76d764067cc0a176d2f85f80eb9c24e2bc5291f1a4ed35",
                     "7afc88518c311ec357edaf89509c3ade34c1b6edc04d6929e3d481e51b3dd425"}
TRAINING_FIELDS = {"580fe263e3915ebf8ea438f8e12ce255d8e38877fb5eed0e774634d459708c29",
                   "f28f4f503f3e195749d995195a144d6d3071c5ed76c754585fd5d9ecd4898bfe"}
TENSORS = (("features", 1, (-1, 200, 2, 128)), ("valid_frames", 7, (-1,)),
           ("continuous", 1, (-1, 40)), ("categorical_logits", 1, (-1, 42)),
           ("topology_logits", 1, (-1, 20)), ("active_logits", 1, (-1, 58)))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def valid_hash(value):
    return isinstance(value, str) and len(value) == 64 and all(
        character in "0123456789abcdef" for character in value)


def supported_hashes(path):
    data = (ROOT / path).read_bytes().replace(b"\r\n", b"\n")
    return {hashlib.sha256(data).hexdigest(),
            hashlib.sha256(data.replace(b"\n", b"\r\n")).hexdigest()}


def canonical_manifest(path):
    return path.read_bytes().replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def fields(data):
    position = 0

    def varint():
        nonlocal position
        value = shift = 0
        while position < len(data) and shift < 70:
            byte = data[position]
            position += 1
            value |= (byte & 127) << shift
            if not byte & 128:
                return value
            shift += 7
        raise ValueError("invalid ONNX varint")

    while position < len(data):
        key = varint()
        field, wire = key >> 3, key & 7
        if wire == 0:
            value = varint()
        elif wire == 2:
            size = varint()
            value = data[position:position + size]
            position += size
            if len(value) != size:
                raise ValueError("invalid ONNX field length")
        elif wire in (1, 5):
            size = 8 if wire == 1 else 4
            value = data[position:position + size]
            position += size
            if len(value) != size:
                raise ValueError("invalid ONNX field length")
        else:
            raise ValueError("unsupported ONNX wire type")
        yield field, wire, value


def field(data, number, wire):
    return next((value for key, kind, value in fields(data)
                 if key == number and kind == wire), None)


def check_onnx(path):
    try:
        data = path.read_bytes()
        graph = field(data, 7, 2)
        if graph is None:
            raise ValueError("missing graph")
        for key, wire, value in fields(graph):
            if key == 5 and wire == 2:
                if field(value, 13, 2) is not None or field(value, 14, 0) == 1:
                    raise ValueError("external tensor data")
        tensors = []
        for number in (11, 12):
            values = []
            for key, wire, value in fields(graph):
                if key != number or wire != 2:
                    continue
                name = field(value, 1, 2).decode("utf-8")
                tensor = field(field(value, 2, 2), 1, 2)
                element = field(tensor, 1, 0)
                shape = field(tensor, 2, 2)
                dimensions = []
                for key, wire, dimension in fields(shape):
                    if key != 1 or wire != 2:
                        continue
                    fixed, dynamic = field(dimension, 1, 0), field(dimension, 2, 2)
                    if fixed is not None:
                        dimensions.append(fixed)
                    elif dynamic:
                        dimensions.append(-1)
                    else:
                        raise ValueError("unknown tensor dimension")
                values.append((name, element, tuple(dimensions)))
            tensors.append(values)
        if tensors != [list(TENSORS[:2]), list(TENSORS[2:])]:
            raise ValueError("input/output name, type or shape differs")
    except (AttributeError, TypeError, ValueError) as error:
        raise ValueError("The PRISM scratch ONNX tensor contract differs: " + str(error)) from error


def check_manifest(metadata):
    if not isinstance(metadata, dict) or not isinstance(metadata.get("version"), str):
        raise ValueError("The PRISM scratch model version is missing.")
    if metadata.get("schema_version") != "2.0.11" or any(
            metadata.get(key) != value for key, value in FEATURES.items()):
        raise ValueError("The PRISM scratch model feature or schema contract differs.")
    if not all(valid_hash(metadata.get(key)) for key in (
            "schema_sha256", "field_schema_sha256", "vocabulary_sha256", "checkpoint_sha256")):
        raise ValueError("The PRISM scratch model metadata hashes are invalid.")
    document, fields = metadata["schema_sha256"], metadata["field_schema_sha256"]
    if not ((document in TRAINING_DOCUMENT and fields in TRAINING_FIELDS)
            or (document in supported_hashes(SCHEMA_FILES["schema_sha256"])
                and fields in supported_hashes(SCHEMA_FILES["field_schema_sha256"]))):
        raise ValueError("The PRISM scratch model schema pair is unsupported.")
    if metadata["vocabulary_sha256"] not in supported_hashes(SCHEMA_FILES["vocabulary_sha256"]):
        raise ValueError("The PRISM scratch model vocabulary is unsupported.")
    vocabulary = json.loads((ROOT / SCHEMA_FILES["vocabulary_sha256"]).read_bytes())
    if metadata.get("version") != vocabulary["version"] or len(metadata.get("outputs", [])) != len(vocabulary["outputs"]):
        raise ValueError("The PRISM scratch model vocabulary differs.")
    field_values = {field["id"]: field for field in json.loads(
        (ROOT / SCHEMA_FILES["field_schema_sha256"]).read_bytes())["fields"]}
    for expected, actual in zip(vocabulary["outputs"], metadata["outputs"]):
        if not isinstance(actual, dict) or any(actual.get(key) != value for key, value in expected.items()):
            raise ValueError("The PRISM scratch model vocabulary differs: " + expected["id"])
        if expected["kind"] == "continuous":
            field = field_values.get(expected["id"], {})
            for key, source in (("min", "rawMin"), ("max", "rawMax"), ("default", "default")):
                if key not in expected and field.get(source) is not None:
                    expected = dict(expected, **{key: field[source]})
            if any(actual.get(key) != expected.get(key) for key in ("min", "max", "default")):
                raise ValueError("The PRISM scratch model vocabulary range differs: " + expected["id"])
        if set(actual) - set(expected):
            raise ValueError("The PRISM scratch model vocabulary differs: " + expected["id"])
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
            or outputs["active_logits"] != [len(items)]
            or [outputs["continuous"][0], outputs["categorical_logits"][0],
                outputs["topology_logits"][0], outputs["active_logits"][0]] != [40, 42, 20, 58]):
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
    check_onnx(model_path)
    return pin


def pin(source, output):
    source, output = Path(source), Path(output)
    metadata_path = source / "manifest.json"
    metadata_bytes = canonical_manifest(metadata_path)
    metadata = json.loads(metadata_bytes)
    model = check_manifest(metadata)
    model_path = source / "model.onnx"
    if model_path.stat().st_size != model["bytes"] or digest(model_path) != model["sha256"]:
        raise ValueError("The exported PRISM scratch model size or checksum differs.")
    check_onnx(model_path)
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
