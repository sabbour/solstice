"""Package and stream only the public PRISM scratch training contract."""

import argparse
from collections import OrderedDict
import gzip
import hashlib
import json
from pathlib import Path
import re
import shutil
import tempfile

import numpy as np

import scratch_model as model


FORMAT = "prism-scratch-transfer-v1"
FORMAT2 = "prism-scratch-transfer-v2"
PROBE_SHA256 = "37aba90f0bca04fbdf96937df3b4fc497109dadcaea43999c34eca83b10bcf72"
ARRAYS = {"features", "valid", "patches", "plans", "valid_frames"}
MANIFEST = {
    "version", "seed", "schema_sha256", "schema_version", "outputs", "frames", "rate",
    "feature_frames", "feature_bands", "feature_hop", "feature_window", "feature_layout",
    "validation_fraction", "held_out_families", "pitches", "velocities", "assets",
    "native_unison", "wavetable_position", "filter_drive", "energy_policy",
}
ROW = {
    "patch", "plan", "split", "family", "values", "active", "validated", "valid",
    "frames", "audio_peak", "audio_note_rms",
}
SCHEMAS = ("2.0.11.document.json", "2.0.11.field-values.json")


def hash_bytes(value):
    return hashlib.sha256(value).hexdigest()


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    with (gzip.open(path, "wt", encoding="utf-8") if path.suffix == ".gz"
          else path.open("w", encoding="utf-8")) as stream:
        json.dump(value, stream, separators=(",", ":"), sort_keys=True)


def safe_manifest(value):
    model.evaluation_only(value)
    if set(value) - MANIFEST or set(value) < {
            "version", "seed", "schema_sha256", "schema_version", "outputs",
            "energy_policy", "feature_frames", "feature_bands", "feature_hop",
            "feature_window", "feature_layout"}:
        raise ValueError("scratch manifest has unknown or missing fields")
    if value.get("assets") not in (None, "built-in wavetables and noise"):
        raise ValueError("scratch manifest contains an external asset")
    return value


def safe_row(row, contract):
    model.evaluation_only(row)
    if row.get("split") not in ("train", "validation"):
        raise ValueError("invalid scratch transfer split: " + str(row.get("split")))
    if set(row) - ROW - {"id", "patch_id", "output_values", "output_active", "theta",
                         "draw_attempt", "draw_rejections", "pitch", "velocity", "notes",
                         "seed", "release_tail_seconds"}:
        raise ValueError("scratch label has unknown fields")
    values, active = model.values_for(row, contract)
    if set(values) - {item["id"] for item in contract["outputs"]} or set(active) != {
            item["id"] for item in contract["outputs"]}:
        raise ValueError("scratch label has unknown output IDs")
    if not isinstance(row.get("family"), str) or not row["family"].startswith("wavetable:"):
        raise ValueError("scratch label has an invalid family")
    if row["family"].split(":", 1)[1] not in next(
            item for item in contract["outputs"] if item["id"] == "Source 1 Wavetable Asset")["choices"]:
        raise ValueError("scratch label has an unknown family")
    categorical = {item["id"]: item for item in contract["outputs"] if item["kind"] != "continuous"}
    encoded = {key: model.category_index(categorical[key], value) if key in categorical else value
               for key, value in values.items()}
    family = row["family"].split(":", 1)[1]
    family_index = model.category_index(categorical["Source 1 Wavetable Asset"], family)
    return {key: row[key] for key in ROW if key in row and key not in ("split", "family", "values", "active")} | {
        "split": int(row["split"] == "validation"), "family": family_index,
        "values": encoded, "active": {key: bool(value) for key, value in active.items()}}


def decode_row(row, contract):
    model.evaluation_only(row)
    if set(row) - ROW or not ROW - {"frames"} <= set(row) or type(row["split"]) is not int or row["split"] not in (0, 1):
        raise ValueError("invalid numeric scratch transfer label")
    if type(row["family"]) is not int:
        raise ValueError("invalid numeric scratch family")
    outputs = {item["id"]: item for item in contract["outputs"]}
    if set(row["active"]) != set(outputs) or set(row["values"]) - set(outputs):
        raise ValueError("scratch transfer label output IDs differ")
    if any(type(value) is not bool for value in row["active"].values()):
        raise ValueError("scratch transfer masks must be boolean")
    categorical = {key: item for key, item in outputs.items() if item["kind"] != "continuous"}
    values = {}
    for key, value in row["values"].items():
        if key in categorical:
            if type(value) is not int or not 0 <= value < len(categorical[key]["choices"]):
                raise ValueError("invalid numeric scratch choice: " + key)
            value = model.choice_id(categorical[key]["choices"][value])
        values[key] = value
    asset = categorical["Source 1 Wavetable Asset"]
    if not 0 <= row["family"] < len(asset["choices"]):
        raise ValueError("invalid scratch family")
    decoded = dict(row, split=("train", "validation")[row["split"]],
                   family="wavetable:" + model.choice_id(asset["choices"][row["family"]]),
                   values=values)
    model.values_for(decoded, contract)
    return decoded


def validate_documents(dataset, prefix, record):
    source = dataset / "documents" / (prefix + ".json.gz")
    documents = model.read_json(source)
    expected = list(range(record["start"], record["end"]))
    if not isinstance(documents, list) or [row.get("patch") for row in documents] != expected:
        raise ValueError("native document patch identities differ: " + prefix)
    for row in documents:
        text, expected_hash = row.get("document"), row.get("document_sha256")
        if (not isinstance(text, str) or not isinstance(expected_hash, str) or
                not re.fullmatch("[0-9a-f]{64}", expected_hash) or
                expected_hash not in (hash_bytes(text.encode("utf-8")),
                                      hash_bytes(text.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8")))):
            raise ValueError("native document hash differs: " + prefix)
        if row.get("validated") is not True:
            raise ValueError("native document is not validated: " + prefix)


def package(dataset, target, contract, patch_count=None, shard_size=100):
    dataset, target = Path(dataset), Path(target)
    if patch_count is not None and (patch_count < 0 or patch_count % shard_size or shard_size <= 0):
        raise ValueError("patch count must be a positive multiple of shard size")
    target.mkdir(parents=True, exist_ok=False)
    manifest = model.read_json(dataset / "manifest.json")
    safe_manifest(manifest)
    model.compatible(manifest, contract)
    model.validate_policy(manifest.get("energy_policy"))
    selected = [f"{index:06d}" for index in range(patch_count // shard_size)] if patch_count is not None else None
    if patch_count == 0:
        selected = []
        while (dataset / "completion" / f"{len(selected):06d}.json").is_file():
            selected.append(f"{len(selected):06d}")
        if not selected:
            raise ValueError("no completed scratch shards")
    native = model.validated_shards(dataset, manifest, contract, selected)
    if patch_count is not None and patch_count > 0 and len(native["shards"]) != patch_count // shard_size:
        raise ValueError("native corpus does not yet have the requested completed shards")
    schemas = {}
    for name in SCHEMAS:
        value = (model.ROOT / "preset-schema" / name).read_bytes()
        schemas[name] = hash_bytes(value)
        (target / "contracts").mkdir(exist_ok=True)
        (target / "contracts" / name).write_bytes(value)
    if schemas[SCHEMAS[0]] != manifest["schema_sha256"] or schemas[SCHEMAS[0]] != contract["schema_sha256"]:
        raise ValueError("native and packaged schema bytes differ")
    if schemas[SCHEMAS[1]] != contract["field_schema_sha256"]:
        raise ValueError("native and packaged field schema bytes differ")
    vocabulary = model.VOCABULARY.read_bytes()
    (target / "contracts" / "scratch-model.json").write_bytes(vocabulary)
    if hash_bytes(vocabulary) != contract["vocabulary_sha256"]:
        raise ValueError("packaged vocabulary bytes differ")
    shutil.copyfile(dataset / "manifest.json", target / "manifest.json")
    transfer = {"format": FORMAT, "manifest_sha256": native["manifest"],
                "native_manifest": manifest, "schemas": schemas,
                "vocabulary_sha256": hash_bytes(vocabulary), "shards": {}}
    for prefix, shard in native["shards"].items():
        validate_documents(dataset, prefix, shard)
        completion = dataset / "completion" / (prefix + ".json")
        (target / "completion").mkdir(exist_ok=True)
        shutil.copyfile(completion, target / "completion" / completion.name)
        labels = model.read_json(dataset / (prefix + ".json.gz"))
        sanitized = [safe_row(row, contract) for row in labels]
        for row in sanitized:
            model.validate_energy(row, model.ENERGY_POLICY)
        labels_path = target / (prefix + ".json.gz")
        write(labels_path, sanitized)
        archive_path = dataset / (prefix + ".npz")
        with np.load(archive_path, allow_pickle=False) as source:
            if set(source.files) - ARRAYS - {"grids"}:
                raise ValueError("native archive has unknown fields: " + prefix)
            if not ARRAYS <= set(source.files):
                raise ValueError("native archive has missing fields: " + prefix)
            arrays = {key: source[key] for key in sorted(ARRAYS)}
        expected = (len(sanitized), contract["feature_frames"], 2, contract["feature_bands"])
        if arrays["features"].shape != expected or arrays["features"].dtype != np.float16 or not np.isfinite(arrays["features"]).all():
            raise ValueError("native features must be finite FP16 at the exact contract shape: " + prefix)
        if (arrays["valid"].shape != (len(sanitized),) or not np.issubdtype(arrays["valid"].dtype, np.integer) or
                arrays["patches"].shape != (len(sanitized),) or not np.issubdtype(arrays["patches"].dtype, np.integer) or
                arrays["plans"].shape != (len(sanitized),) or not np.issubdtype(arrays["plans"].dtype, np.integer) or
                arrays["valid_frames"].shape != (len(sanitized), contract["feature_frames"]) or
                arrays["valid_frames"].dtype != np.bool_):
            raise ValueError("native numeric metadata has invalid shape or type: " + prefix)
        for index, row in enumerate(sanitized):
            if (int(arrays["patches"][index]) != row["patch"] or int(arrays["plans"][index]) != row["plan"] or
                    int(arrays["valid"][index]) != row["valid"]):
                raise ValueError("native numeric identities differ: " + prefix)
            _, count = model.frame_mask(arrays["valid_frames"][index], contract)
            if count != row["valid"]:
                raise ValueError("native frame masks differ: " + prefix)
        archive_target = target / (prefix + ".npz")
        with archive_target.open("wb") as stream:
            np.savez(stream, **arrays)
        transfer["shards"][prefix] = {
            "completion_sha256": shard["completion"], "native": shard["files"],
            "labels_sha256": model.digest(labels_path), "npz_sha256": model.digest(archive_target),
            "rows": len(sanitized), "start": shard["start"], "end": shard["end"],
            "feature_shape": list(expected), "feature_dtype": "float16",
        }
    write(target / "transfer.json", transfer)
    return transfer


def read_transfer(dataset, contract):
    dataset = Path(dataset)
    transfer = model.read_json(dataset / "transfer.json")
    if set(transfer) != {"format", "manifest_sha256", "native_manifest", "schemas", "vocabulary_sha256", "shards"} or transfer["format"] not in (FORMAT, FORMAT2):
        raise ValueError("invalid scratch transfer format")
    manifest = model.read_json(dataset / "manifest.json")
    if manifest != transfer["native_manifest"] or model.digest(dataset / "manifest.json") != transfer["manifest_sha256"]:
        raise ValueError("scratch transfer manifest differs")
    safe_manifest(manifest)
    model.compatible(manifest, contract)
    model.validate_policy(manifest.get("energy_policy"))
    if set(transfer["schemas"]) != set(SCHEMAS) or transfer["schemas"][SCHEMAS[0]] != contract["schema_sha256"] or transfer["schemas"][SCHEMAS[1]] != contract["field_schema_sha256"]:
        raise ValueError("scratch transfer schema hashes differ")
    for name, expected in transfer["schemas"].items():
        path = dataset / "contracts" / name
        if not path.is_file() or model.digest(path) != expected:
            raise ValueError("scratch transfer schema bytes differ: " + name)
    vocabulary = dataset / "contracts" / "scratch-model.json"
    if not vocabulary.is_file() or model.digest(vocabulary) != transfer["vocabulary_sha256"] or transfer["vocabulary_sha256"] != contract["vocabulary_sha256"]:
        raise ValueError("scratch transfer vocabulary bytes differ")
    if not transfer["shards"]:
        raise ValueError("scratch transfer has no shards")
    for prefix, shard in transfer["shards"].items():
        if not re.fullmatch("[0-9]+", prefix) or set(shard) != {
                "completion_sha256", "labels_sha256", "npz_sha256", "rows",
                "start", "end", "feature_shape", "feature_dtype"} | {"native"} and set(shard) != {
                "completion_sha256", "labels_sha256", "npz_sha256", "rows",
                "start", "end", "feature_shape", "feature_dtype"} | {"source"}:
            raise ValueError("invalid scratch transfer shard")
        if "native" in shard and set(shard["native"]) != {prefix + ".json", prefix + ".json.gz", prefix + ".npz", "documents/" + prefix + ".json.gz"}:
            raise ValueError("scratch transfer native file identities differ")
        if "source" in shard and (transfer["format"] != FORMAT2 or set(shard["source"]) != {
                "start", "end", "schema_sha256", "probe_sha256", "seed", "version",
                "features_sha256", "labels_sha256", "source_completion_sha256"}):
            raise ValueError("invalid cloud shard provenance")
        if "source" in shard and shard["source"]["probe_sha256"] != PROBE_SHA256:
            raise ValueError("cloud probe identity differs: " + prefix)
        for value in [shard["completion_sha256"], shard["labels_sha256"], shard["npz_sha256"],
                      *(shard.get("native", {}).values()), *(shard.get("source", {}).get(key) for key in (
                          "schema_sha256", "probe_sha256", "features_sha256", "labels_sha256", "source_completion_sha256")
                          if key in shard.get("source", {}))]:
            if not isinstance(value, str) or not re.fullmatch("[0-9a-f]{64}", value):
                raise ValueError("invalid scratch transfer hash")
        if shard["feature_dtype"] != "float16" or shard["feature_shape"] != [
                shard["rows"], contract["feature_frames"], 2, contract["feature_bands"]]:
            raise ValueError("scratch transfer feature contract differs")
        marker = dataset / "completion" / (prefix + ".json")
        labels = dataset / (prefix + ".json.gz")
        if not marker.is_file() or model.digest(marker) != shard["completion_sha256"]:
            raise ValueError("scratch transfer completion hash differs: " + prefix)
        if not labels.is_file() or model.digest(labels) != shard["labels_sha256"]:
            raise ValueError("scratch transfer label hash differs: " + prefix)
        archive = dataset / (prefix + ".npz")
        if archive.is_file() and model.digest(archive) != shard["npz_sha256"]:
            raise ValueError("scratch transfer shard hash differs: " + prefix)
        record = model.read_json(marker)
        if "source" in shard:
            if record != shard["source"] or record["start"] != shard["start"] or record["end"] != shard["end"]:
                raise ValueError("scratch transfer cloud completion differs: " + prefix)
        elif set(record) != {"version", "mode", "start", "end", "seed", "schema_sha256", "feature_contract", "probe_sha256", "files"} or record["files"] != shard["native"]:
            raise ValueError("scratch transfer native completion differs: " + prefix)
        if ("native" in shard and record["mode"] != "render") or record["start"] != shard["start"] or record["end"] != shard["end"] or record["seed"] != manifest["seed"] or record["version"] != manifest["version"] or record["schema_sha256"] != contract["schema_sha256"] or ("native" in shard and record["feature_contract"] != {key: contract[key] for key in model.FEATURE_KEYS}):
            raise ValueError("scratch transfer completion contract differs: " + prefix)
        if not isinstance(record["probe_sha256"], str) or not re.fullmatch("[0-9a-f]{64}", record["probe_sha256"]):
            raise ValueError("scratch transfer probe hash differs: " + prefix)
    return transfer


class BlobStore:
    def __init__(self, client, container, prefix, transfer, directory, capacity=2, temporary=False):
        self.client = client.get_container_client(container)
        self.prefix = prefix.strip("/")
        self.transfer = transfer
        self.directory = Path(directory)
        self.owner = None
        if temporary:
            self.directory.parent.mkdir(parents=True, exist_ok=True)
            self.owner = tempfile.TemporaryDirectory(dir=self.directory.parent, prefix=self.directory.name + "-")
            self.directory = Path(self.owner.name)
        else:
            self.directory.mkdir(parents=True, exist_ok=True)
        self.cache = OrderedDict()
        self.capacity = capacity

    @property
    def capacity(self):
        return self._capacity

    @capacity.setter
    def capacity(self, value):
        self._capacity = value
        while len(self.cache) > value:
            _, old = self.cache.popitem(last=False)
            old.unlink(missing_ok=True)

    def close(self):
        if self.owner is not None:
            self.owner.cleanup()

    def owns(self, prefix):
        return prefix in self.transfer["shards"]

    def get(self, path):
        prefix = path.name.split(".")[0]
        if prefix in self.cache:
            self.cache.move_to_end(prefix)
            return self.cache[prefix]
        while len(self.cache) >= self.capacity:
            _, old = self.cache.popitem(last=False)
            old.unlink(missing_ok=True)
        expected = self.transfer["shards"][prefix]["npz_sha256"]
        with tempfile.TemporaryDirectory(dir=self.directory, prefix=".scratch-shard-") as temporary:
            staging = Path(temporary) / path.name
            target = self.directory / (prefix + ".npz")
            with staging.open("wb") as stream:
                self.client.download_blob(self.prefix + "/" + prefix + ".npz", max_concurrency=8).readinto(stream)
            if model.digest(staging) != expected:
                raise ValueError("scratch blob shard hash differs: " + prefix)
            staging.replace(target)
        self.cache[prefix] = target
        return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("package", "validate"))
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--patch-count", type=int)
    parser.add_argument("--shard-size", type=int, default=100)
    parser.add_argument("--available", action="store_true")
    args = parser.parse_args()
    contract = model.vocabulary()
    if args.action == "package":
        if not args.output:
            parser.error("package requires --output")
        if args.available and args.patch_count is not None:
            parser.error("--available and --patch-count are exclusive")
        value = package(args.dataset, args.output, contract,
                        0 if args.available else args.patch_count, args.shard_size)
    else:
        value = read_transfer(args.dataset, contract)
    print(json.dumps({"format": value["format"], "shards": len(value["shards"]),
                      "rows": sum(item["rows"] for item in value["shards"].values()),
                      "manifest_sha256": value["manifest_sha256"]}))


if __name__ == "__main__":
    main()
