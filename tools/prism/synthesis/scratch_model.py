"""Train and export a PRISM absolute patch model from sanitized local shards."""

import argparse
from collections import Counter, OrderedDict
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
import random
import re
import shutil
import tempfile

import numpy as np

from scratch_energy import (DATASET_VERSION, ENERGY_POLICY, HOLDOUT_ACCEPTANCE, HOLDOUT_PILOT,
                            HOLDOUT_VERSION, validate_energy, validate_policy)


ROOT = Path(__file__).resolve().parents[3]
VOCABULARY = Path(__file__).resolve().parents[1] / "scratch-model.json"
KINDS = ("continuous", "categorical", "topology")
FEATURE_KEYS = ("feature_frames", "feature_bands", "feature_hop", "feature_window", "feature_layout")
TRAIN_ARTIFACTS = ("checkpoint.pt", "coverage.json", "metrics.jsonl")
EXPORT_ARTIFACTS = ("model.onnx", "manifest.json")
EXPORT_JOURNAL = ".scratch-export-journal.json"


def read_json(path):
    with (gzip.open(path, "rt", encoding="utf-8") if path.suffix == ".gz"
          else path.open(encoding="utf-8")) as stream:
        return json.load(stream)


def choice_id(choice):
    return str(choice["id"] if isinstance(choice, dict) else choice)


def choice_value(choice):
    return choice.get("value", choice["id"]) if isinstance(choice, dict) else choice


def native_choice(output, index):
    choice = output["choices"][index]
    value = choice_value(choice)
    return int(value) if output.get("native") else value


def vocabulary(path=VOCABULARY, schema_path=None):
    path = Path(path)
    data = read_json(path)
    if tuple(data[key] for key in FEATURE_KEYS) != (200, 128, 960, 2048, "frames,mid-side,bands"):
        raise ValueError("scratch model requires 200 frames, 128 bands, hop 960 and window 2048")
    schema_path = schema_path or ROOT / "preset-schema" / (data["schema_version"] + ".field-values.json")
    data["schema_sha256"] = hashlib.sha256(
        (schema_path.parent / (data["schema_version"] + ".document.json")).read_bytes()).hexdigest()
    data["field_schema_sha256"] = hashlib.sha256(schema_path.read_bytes()).hexdigest()
    data["vocabulary_sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
    schema = {field["id"]: field for field in read_json(schema_path)["fields"]}
    ids = set()
    for output in data["outputs"]:
        ident = output["id"]
        if ident in ids:
            raise ValueError("duplicate output ID: " + ident)
        ids.add(ident)
        if output["kind"] not in KINDS:
            raise ValueError("unknown output kind: " + ident)
        if output["kind"] == "continuous":
            field = schema.get(ident, {})
            for key, source in (("min", "rawMin"), ("max", "rawMax"), ("default", "default")):
                if key not in output and field.get(source) is not None:
                    output[key] = field[source]
            if not all(key in output for key in ("min", "max", "default")):
                raise ValueError("missing range/default: " + ident)
            if not output["min"] <= output["default"] <= output["max"] or output["min"] == output["max"]:
                raise ValueError("invalid range/default: " + ident)
            if field and (field["rawMin"] != output["min"] or field["rawMax"] != output["max"]):
                raise ValueError("range differs from schema: " + ident)
        else:
            choices = output.get("choices", [])
            if not choices or len({choice_id(choice) for choice in choices}) != len(choices):
                raise ValueError("missing or duplicate choices: " + ident)
            if ident in schema and not ident.endswith("Unison"):
                native = schema[ident]
                if native["type"] in ("enum", "bool"):
                    if any(int(choice_id(choice)) < native["rawMin"] or
                           int(choice_id(choice)) > native["rawMax"] for choice in choices):
                        raise ValueError("choice outside schema: " + ident)
    for output in data["outputs"]:
        for key in ("depends_on", "depends_any"):
            for dependency in output.get(key, []):
                if dependency["id"] not in ids:
                    raise ValueError("unknown dependency: " + dependency["id"])
                target = next(item for item in data["outputs"] if item["id"] == dependency["id"])
                if any(value not in [choice_id(c) for c in target.get("choices", [])]
                       for value in dependency["choices"]):
                    raise ValueError("invalid dependency choice: " + dependency["id"])
    return data


def groups(contract):
    return {kind: [output for output in contract["outputs"] if output["kind"] == kind]
            for kind in KINDS}


def category_index(output, value):
    choices = [choice_id(choice) for choice in output["choices"]]
    if type(value) is str and value in choices:
        return choices.index(value)
    raise ValueError("unsupported choice for %s: %s" % (output["id"], value))


def compatible(dataset, contract):
    evaluation_only(dataset)
    for key in FEATURE_KEYS:
        if key in dataset and dataset[key] != contract[key]:
            raise ValueError("feature contract differs: " + key)
    if "schema_version" in dataset and dataset["schema_version"] != contract["schema_version"]:
        raise ValueError("schema version differs")
    if "schema_sha256" in dataset and dataset["schema_sha256"] != contract["schema_sha256"]:
        raise ValueError("schema hash differs")
    if "outputs" in dataset:
        outputs = dataset["outputs"]
        ids = [item if isinstance(item, str) else item["id"] for item in outputs]
        if len(ids) != len(set(ids)) or set(ids) != {item["id"] for item in contract["outputs"]}:
            raise ValueError("dataset and model output IDs differ")
        own = {item["id"]: item for item in contract["outputs"]}
        for item in outputs:
            if isinstance(item, str):
                continue
            output = own[item["id"]]
            if "kind" in item and item["kind"] != output["kind"]:
                raise ValueError("dataset output kind differs: " + item["id"])
            if "choices" in item and [choice_id(choice) for choice in item["choices"]] != [
                    choice_id(choice) for choice in output["choices"]]:
                raise ValueError("dataset output choices differ: " + item["id"])
            for key in ("min", "max"):
                if key in item and item[key] != output.get(key):
                    raise ValueError("dataset output range differs: " + item["id"])
    validate_policy(dataset.get("energy_policy"))
    if dataset.get("version") != DATASET_VERSION:
        raise ValueError("legacy or incompatible scratch dataset version; use a new output folder")


def evaluation_only(value):
    if (value.get("version") == HOLDOUT_VERSION or value.get("holdout") or
            value.get("purpose") == "evaluation-only" or value.get("split") == "evaluation" or
            (integer(value.get("patch")) and any(start <= value["patch"] < end
                                                for start, end in (HOLDOUT_PILOT, HOLDOUT_ACCEPTANCE)))):
        raise ValueError("waveform holdout is evaluation-only; training is forbidden")


def active_for(row, contract):
    active = row.get("output_active", row.get("active"))
    if not isinstance(active, dict):
        raise ValueError("missing ID-keyed output active mask")
    missing = set(item["id"] for item in contract["outputs"]) - set(active)
    if missing:
        raise ValueError("missing active masks: " + ", ".join(sorted(missing)))
    return active


def values_for(row, contract):
    values = row.get("output_values", row.get("values"))
    if not isinstance(values, dict):
        raise ValueError("missing ID-keyed output values")
    active = active_for(row, contract)
    for output in contract["outputs"]:
        ident = output["id"]
        if type(active[ident]) not in (bool, int) or active[ident] not in (0, 1):
            raise ValueError("invalid active mask: " + ident)
        if active[ident] and ident not in values:
            raise ValueError("missing active value: " + ident)
        if not active[ident] and ident in values and values[ident] is not None:
            raise ValueError("inactive output has a value: " + ident)
        if output["kind"] == "topology" and not active[ident]:
            raise ValueError("topology must stay active: " + ident)
        if ident in values and values[ident] is not None:
            value = values[ident]
            if output["kind"] == "continuous":
                if not isinstance(value, (int, float)) or not math.isfinite(value):
                    raise ValueError("invalid continuous value: " + ident)
                if not output["min"] <= value <= output["max"]:
                    raise ValueError("value outside range: " + ident)
            else:
                category_index(output, value)
    def matches(dependency):
        parent = dependency["id"]
        return bool(active[parent]) and values.get(parent) in dependency["choices"]
    for output in contract["outputs"]:
        if not active[output["id"]]:
            continue
        if output.get("depends_on") and not all(matches(item) for item in output["depends_on"]):
            raise ValueError("active output violates dependency: " + output["id"])
        if output.get("depends_any") and not any(matches(item) for item in output["depends_any"]):
            raise ValueError("active output violates dependency: " + output["id"])
    return values, active


class Feature:
    cache = OrderedDict()
    capacity = 2

    def __init__(self, path, index, store=None):
        self.path, self.index, self.store = path, index, store

    @staticmethod
    def streamed(store, prefix):
        return store is not None and (not hasattr(store, "owns") or store.owns(prefix))

    @classmethod
    def remember(cls, path, features):
        if path in cls.cache:
            cls.cache.move_to_end(path)
        cls.cache[path] = features
        cls.trim(cls.capacity)

    @classmethod
    def trim(cls, capacity):
        while len(cls.cache) > capacity:
            cls.cache.popitem(last=False)

    def get(self):
        if self.path in self.cache:
            self.cache.move_to_end(self.path)
        else:
            path = self.store.get(self.path) if self.store else self.path
            with np.load(path, allow_pickle=False) as archive:
                features = archive["features"]
                if self.store and (features.dtype != np.float16 or not np.isfinite(features).all()):
                    raise ValueError("scratch shard features must be finite FP16")
                if self.store and list(features.shape) != self.store.transfer["shards"][self.path.name.split(".")[0]]["feature_shape"]:
                    raise ValueError("scratch blob feature shape differs")
                self.remember(self.path, features)
        return self.cache[self.path][self.index]


def integer(value):
    return type(value) is int and value >= 0


def frame_mask(value, contract):
    frames = contract["feature_frames"]
    if not isinstance(value, np.ndarray) or value.shape != (frames,) or not (
            value.dtype == np.bool_ or np.issubdtype(value.dtype, np.integer)):
        raise ValueError("invalid valid_frames mask")
    if not np.isin(value, (0, 1)).all():
        raise ValueError("invalid valid_frames mask")
    mask = value.astype(bool)
    count = int(mask.sum())
    if count == 0 or not mask[:count].all() or mask[count:].any():
        raise ValueError("valid_frames is not a nonempty prefix")
    return mask, count


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def binding_digest(binding):
    return hashlib.sha256(json.dumps(binding, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


class DatasetRows(list):
    def __init__(self, binding):
        super().__init__()
        self.binding = binding


def shard_prefix(path):
    name = path.name.split(".")[0]
    return name if name.isdigit() else None


def validated_shards(dataset, manifest, contract, selected=None):
    dataset = Path(dataset)
    prefixes = set()
    if selected is not None:
        prefixes = set(selected)
        if any(not (dataset / "completion" / (prefix + ".json")).is_file() for prefix in prefixes):
            raise ValueError("missing selected shard completion")
        for prefix in prefixes:
            for name in (prefix + ".json", prefix + ".json.gz", prefix + ".npz",
                         "documents/" + prefix + ".json.gz"):
                if not (dataset / name).is_file():
                    raise ValueError("missing selected shard file: " + name)
        selected = set(prefixes)
    for folder, patterns in ((dataset, ("[0-9]*.json", "[0-9]*.json.gz", "[0-9]*.npz")),
                             (dataset / "completion", ("[0-9]*.json",)),
                             (dataset / "documents", ("[0-9]*.json.gz",))):
        for pattern in patterns:
            for path in folder.glob(pattern):
                if (prefix := shard_prefix(path)) is not None and (selected is None or prefix in selected):
                    prefixes.add(prefix)
    if not prefixes:
        raise ValueError("no scratch dataset shards")
    binding = {"manifest": digest(dataset / "manifest.json"), "shards": {}}
    for prefix in sorted(prefixes):
        marker = dataset / "completion" / (prefix + ".json")
        if not marker.is_file():
            raise ValueError("missing shard completion: " + prefix)
        record = read_json(marker)
        expected_files = {prefix + ".json.gz", prefix + ".json",
                          "documents/" + prefix + ".json.gz", prefix + ".npz"}
        if not isinstance(record, dict) or set(record) != {
                "version", "mode", "start", "end", "seed", "schema_sha256",
                "feature_contract", "probe_sha256", "files"}:
            raise ValueError("invalid shard completion: " + prefix)
        if record["version"] != manifest.get("version"):
            raise ValueError("shard completion version differs: " + prefix + "; use a new output folder")
        if record["mode"] != "render":
            raise ValueError("shard completion is not native rendered: " + prefix)
        if not integer(record["start"]) or not integer(record["end"]) or record["end"] <= record["start"]:
            raise ValueError("invalid shard completion range: " + prefix)
        if not integer(record["seed"]) or record["seed"] != manifest.get("seed"):
            raise ValueError("shard completion seed differs: " + prefix)
        if record["schema_sha256"] != contract["schema_sha256"] or record["feature_contract"] != {
                key: contract[key] for key in FEATURE_KEYS}:
            raise ValueError("shard completion contract differs: " + prefix)
        probe = record["probe_sha256"]
        if not isinstance(probe, str) or not re.fullmatch("[0-9a-f]{64}", probe):
            raise ValueError("invalid shard probe identity: " + prefix)
        render_contract = dataset / "render-contract.json"
        if render_contract.exists() and read_json(render_contract).get("probe_sha256") != probe:
            raise ValueError("shard probe differs from render contract: " + prefix)
        if not isinstance(record["files"], dict) or set(record["files"]) != expected_files:
            raise ValueError("shard completion files differ: " + prefix)
        for name, expected in record["files"].items():
            path = dataset / name
            if not path.is_file() or not isinstance(expected, str) or not re.fullmatch("[0-9a-f]{64}", expected):
                raise ValueError("invalid shard file identity: " + name)
            if digest(path) != expected:
                raise ValueError("shard file hash differs: " + name)
        if read_json(dataset / (prefix + ".json")) != read_json(dataset / (prefix + ".json.gz")):
            raise ValueError("shard label copies differ: " + prefix)
        binding["shards"][prefix] = {"completion": digest(marker), "files": record["files"],
                                     "start": record["start"], "end": record["end"],
                                     "probe_sha256": probe}
    return binding


def rows(dataset, contract, store=None):
    import scratch_transfer as transfer
    dataset = Path(dataset)
    manifest = read_json(dataset / "manifest.json")
    compatible(manifest, contract)
    if (dataset / "holdout.json").is_file():
        raise ValueError("waveform holdout is evaluation-only; training is forbidden")
    packaged = (dataset / "transfer.json").is_file()
    if packaged:
        metadata = transfer.read_transfer(dataset, contract)
        binding = {"manifest": metadata["manifest_sha256"], "shards": {}}
        for prefix, shard in metadata["shards"].items():
            record = read_json(dataset / "completion" / (prefix + ".json"))
            binding["shards"][prefix] = {
                "completion": shard["completion_sha256"], "files": shard.get("native", shard.get("source")),
                "start": shard["start"], "end": shard["end"],
                "probe_sha256": record["probe_sha256"]}
        if not all((dataset / (prefix + ".npz")).is_file() or Feature.streamed(store, prefix)
                   for prefix in binding["shards"]):
            raise ValueError("scratch transfer requires --stream or local FP16 shards")
    else:
        binding = validated_shards(dataset, manifest, contract)
    out, patches, row_ids, patch_shards = DatasetRows(binding), {}, set(), {}
    for prefix, shard in binding["shards"].items():
        path = dataset / (prefix + ".json.gz")
        archive = dataset / (prefix + ".npz")
        labels = read_json(path)
        if isinstance(labels, dict):
            labels = labels["rows"]
        if labels and isinstance(labels[0].get("plans"), list) and "split" in labels[0]:
            labels = [dict({key: value for key, value in patch.items() if key not in ("audio_peak", "audio_note_rms")},
                           split=patch.get("split", plan.get("split")), plan=plan["plan"],
                           valid=plan.get("valid", patch.get("valid")),
                           validated=patch.get("validated", plan.get("validated")),
                           **{key: plan[key] for key in ("audio_peak", "audio_note_rms") if key in plan})
                      for patch in labels for plan in patch["plans"]]
            for row in labels:
                row.pop("plans", None)
        if packaged and len(labels) != metadata["shards"][prefix]["rows"]:
            raise ValueError("scratch transfer row count differs: " + prefix)
        if packaged and Feature.streamed(store, prefix):
            for index, row in enumerate(labels):
                row = transfer.decode_row(row, contract)
                labels[index] = row
                evaluation_only(row)
                if not integer(row.get("patch")) or not integer(row.get("plan")) or row.get("split") not in ("train", "validation"):
                    raise ValueError("invalid patch, plan or split: " + str(path))
                if row.get("validated") is not True:
                    raise ValueError("unvalidated row: " + str(path))
                validate_energy(row, ENERGY_POLICY)
                if not integer(row.get("valid")) or not 0 < row["valid"] <= contract["feature_frames"]:
                    raise ValueError("invalid frame mask: " + str(path))
                if "frames" in row and (not integer(row["frames"]) or row["frames"] == 0 or
                        row["valid"] != min(contract["feature_frames"], math.ceil(row["frames"] / contract["feature_hop"]))):
                    raise ValueError("render frames differ from valid_frames: " + str(path))
                ident = (row["patch"], row["plan"])
                if ident in row_ids:
                    raise ValueError("duplicate row ID: " + str(ident))
                row_ids.add(ident)
                if patches.setdefault(row["patch"], row["split"]) != row["split"]:
                    raise ValueError("patch crosses train/validation: " + str(row["patch"]))
                if patch_shards.setdefault(row["patch"], prefix) != prefix:
                    raise ValueError("patch appears in multiple shards: " + str(row["patch"]))
                values_for(row, contract)
                out.append((row, Feature(archive, index, store), row["valid"]))
            if sorted({row["patch"] for row in labels}) != list(range(shard["start"], shard["end"])):
                raise ValueError("shard patch range differs: " + prefix)
            continue
        if packaged:
            labels = [transfer.decode_row(row, contract) for row in labels]
            if digest(archive) != metadata["shards"][prefix]["npz_sha256"]:
                raise ValueError("scratch transfer shard hash differs: " + prefix)
        with np.load(archive, allow_pickle=False) as data:
            if not {"features", "valid", "patches", "plans", "valid_frames"} <= set(data.files):
                raise ValueError("missing features, identities or valid frames: " + str(archive))
            valid = data["valid"]
            array_patches, plans, masks = data["patches"], data["plans"], data["valid_frames"]
            if valid.shape != (len(labels),) or not np.issubdtype(valid.dtype, np.integer):
                raise ValueError("invalid frame mask: " + str(archive))
            if array_patches.shape != (len(labels),) or plans.shape != (len(labels),) or not (
                    np.issubdtype(array_patches.dtype, np.integer) and np.issubdtype(plans.dtype, np.integer)):
                raise ValueError("invalid patch or plan identities: " + str(archive))
            if masks.shape != (len(labels), contract["feature_frames"]):
                raise ValueError("invalid valid_frames mask: " + str(archive))
            for index, row in enumerate(labels):
                evaluation_only(row)
                if not integer(row.get("patch")) or not integer(row.get("plan")) or row.get("split") not in ("train", "validation"):
                    raise ValueError("invalid patch, plan or split: " + str(path))
                if row.get("validated") is not True:
                    raise ValueError("unvalidated row: " + str(path))
                validate_energy(row, ENERGY_POLICY)
                if not integer(row.get("valid")) or int(valid[index]) != row["valid"]:
                    raise ValueError("valid frame count differs: " + str(path))
                if "patch_id" in row and row["patch_id"] != row["patch"]:
                    raise ValueError("patch ID differs: " + str(path))
                if "id" in row and row["id"] != f"{row['patch']:06d}-{row['plan']}":
                    raise ValueError("row ID differs: " + str(path))
                if int(array_patches[index]) != row["patch"] or int(plans[index]) != row["plan"]:
                    raise ValueError("patch or plan identity differs: " + str(archive))
                _, count = frame_mask(masks[index], contract)
                if count != int(valid[index]):
                    raise ValueError("valid_frames differs: " + str(archive))
                if "valid_frames" in row and np.asarray(row["valid_frames"]).tolist() != masks[index].tolist():
                    raise ValueError("label valid_frames differs: " + str(path))
                if "frames" in row:
                    if not integer(row["frames"]) or row["frames"] == 0:
                        raise ValueError("invalid render frames: " + str(path))
                    expected = min(contract["feature_frames"], math.ceil(row["frames"] / contract["feature_hop"]))
                    if count != expected:
                        raise ValueError("render frames differ from valid_frames: " + str(path))
                row_id = (row["patch"], row["plan"])
                if row_id in row_ids:
                    raise ValueError("duplicate row ID: " + str(row_id))
                row_ids.add(row_id)
                if patches.setdefault(row["patch"], row["split"]) != row["split"]:
                    raise ValueError("patch crosses train/validation: " + str(row["patch"]))
                if patch_shards.setdefault(row["patch"], prefix) != prefix:
                    raise ValueError("patch appears in multiple shards: " + str(row["patch"]))
                values_for(row, contract)
            if sorted({row["patch"] for row in labels}) != list(range(shard["start"], shard["end"])):
                raise ValueError("shard patch range differs: " + prefix)
            features = data["features"]
            if features.shape != (len(labels), contract["feature_frames"], 2, contract["feature_bands"]):
                raise ValueError("feature shape differs: " + str(archive))
            if (features.dtype != np.float16 if packaged else features.dtype not in (np.float16, np.float32)) or not np.isfinite(features).all():
                raise ValueError("nonfinite or invalid feature type: " + str(archive))
            for index, row in enumerate(labels):
                out.append((row, Feature(archive, index), int(valid[index])))
            Feature.remember(archive, features)
    if {row["split"] for row, _, _ in out} != {"train", "validation"}:
        raise ValueError("training and validation rows required")
    return out


def batch(examples, contract):
    by_kind = groups(contract)
    features = np.stack([feature.get() if isinstance(feature, Feature) else feature
                         for _, feature, _ in examples]).astype(np.float32)
    valid = np.array([frames for _, _, frames in examples], dtype=np.int64)
    targets = {}
    for kind, outputs in by_kind.items():
        width = max([len(output["choices"]) for output in outputs] or [1]) if kind != "continuous" else len(outputs)
        targets[kind] = np.zeros((len(examples), len(outputs), width), dtype=np.float32) if kind != "continuous" else np.zeros(
            (len(examples), len(outputs)), dtype=np.float32)
    active = np.zeros((len(examples), len(contract["outputs"])), dtype=np.float32)
    for row_index, (row, _, _) in enumerate(examples):
        values, masks = values_for(row, contract)
        for index, output in enumerate(contract["outputs"]):
            active[row_index, index] = masks[output["id"]]
        for kind, outputs in by_kind.items():
            for index, output in enumerate(outputs):
                ident = output["id"]
                if not masks[ident]:
                    continue
                if kind == "continuous":
                    targets[kind][row_index, index] = (
                        values[ident] - output["min"]) / (output["max"] - output["min"])
                else:
                    targets[kind][row_index, index, category_index(output, values[ident])] = 1
    return features, valid, active, targets


def tensors(batch_values, device):
    import torch
    features, valid, active, targets = batch_values
    return (torch.as_tensor(features, device=device), torch.as_tensor(valid, device=device),
            torch.as_tensor(active, device=device),
            {key: torch.as_tensor(value, device=device) for key, value in targets.items()})


def coverage(examples, contract):
    result = {}
    for output in contract["outputs"]:
        ident = output["id"]
        counts = {split: {choice_id(choice): 0 for choice in output.get("choices", [])}
                  for split in ("train", "validation")}
        active = {split: 0 for split in counts}
        for row, _, _ in examples:
            values, masks = values_for(row, contract)
            if not masks[ident]:
                continue
            split = row["split"]
            active[split] += 1
            if output["kind"] != "continuous":
                counts[split][str(values[ident])] += 1
        result[ident] = {"active": active}
        if output["kind"] != "continuous":
            result[ident]["choices"] = counts
            result[ident]["missing"] = {split: [choice for choice, count in values.items() if not count]
                                        for split, values in counts.items()}
    return result


def training_shards(examples):
    shards = {}
    for index, (_, feature, _) in enumerate(examples):
        key = feature.path if isinstance(feature, Feature) else None
        shards.setdefault(key, []).append(index)
    return list(shards.values())


def training_order(examples, generator):
    import torch
    shards = training_shards(examples)
    keys = list(range(len(shards)))
    keys = [keys[index] for index in torch.randperm(len(keys), generator=generator).tolist()]
    return [[shards[key][index] for index in torch.randperm(len(shards[key]), generator=generator).tolist()]
            for key in keys]


def training_family(row):
    family = row.get("family")
    if family is None:
        values = row.get("output_values", row.get("values", {}))
        asset = values.get("Source 1 Wavetable Asset")
        if isinstance(asset, str) and asset:
            family = "wavetable:" + asset
    if not isinstance(family, str) or not family:
        raise ValueError("family-mixed requires a training row family")
    return family


def pulse_capped_rows(examples, seed):
    pulse_patches = Counter(row["patch"] for row, _, _ in examples
                            if training_family(row) == "wavetable:pulse")
    budget = (len(examples) - sum(pulse_patches.values())) // 5
    keep = set()
    for patch in sorted(pulse_patches, key=lambda ident: hashlib.sha256(f"{seed}:{ident}".encode()).digest()):
        if pulse_patches[patch] <= budget:
            keep.add(patch)
            budget -= pulse_patches[patch]
    return [example for example in examples if example[0]["patch"] in keep
            or training_family(example[0]) != "wavetable:pulse"]


def pulse_v1_control_rows(examples, seed):
    def row_id(example):
        row = example[0]
        return row["patch"], row["plan"]

    pulse = [item for item in examples if training_family(item[0]) == "wavetable:pulse"]
    if len(pulse) != 3600 or {row_id(item) for item in pulse} != {
            (patch, plan) for patch in range(500000, 501200) for plan in range(3)}:
        raise ValueError("Pulse v1 control requires all 1,200 train-only Pulse v1 patches")
    reference = [item for item in examples if training_family(item[0]) != "wavetable:pulse"]
    # These slots reconstruct the frozen v2 shard order. They never load features.
    for first in range(510000, 520000, 100):
        shard = Feature(Path(f"{first // 100:06d}.npz"), 0)
        reference.extend((dict(patch=patch, plan=plan, family="wavetable:pulse"), shard, 0)
                         for patch in range(first, first + 100) for plan in range(3))
    schedule = pulse_capped_rows(reference, seed)
    v2_ids = sorted({item[0]["patch"] for item in schedule if training_family(item[0]) == "wavetable:pulse"})
    v1 = {row_id(item): item for item in pulse_capped_rows(examples, seed)
          if training_family(item[0]) == "wavetable:pulse"}
    source = dict(zip(v2_ids, sorted({patch for patch, _ in v1}), strict=True))
    control = []
    for item in schedule:
        patch, plan = row_id(item)
        control.append(v1[source[patch], plan] if patch in source else item)
    return schedule, control


def mixed_stream_capacity(examples, contract):
    stores = {id(feature.store): feature.store for _, feature, _ in examples
              if isinstance(feature, Feature) and feature.store is not None}
    if not stores:
        return None, ()
    asset = next(item for item in contract["outputs"] if item["id"] == "Source 1 Wavetable Asset")
    # Each family can straddle two shards; keep those boundaries in memory and on disk.
    capacity = max(Feature.capacity, 2 * len(asset["choices"]))
    return capacity, stores.values()


def family_mixed_batches(examples, order, generator, batch_size, steps=None):
    import torch
    batches = [indices[start:start+batch_size] for indices in order
               for start in range(0, len(indices), batch_size)]
    if steps is not None:
        batches = batches[:steps]
    queues = {}
    for indices in batches:
        for index in indices:
            queues.setdefault(training_family(examples[index][0]), []).append(index)
    if len(queues) < 2:
        return batches
    families = sorted(queues)
    # Clone the seeded state so mixing cannot change future shard or row permutations.
    mix_generator = torch.Generator().set_state(generator.get_state())
    shuffled = [families[index] for index in torch.randperm(len(families), generator=mix_generator).tolist()]
    priority = {family: index for index, family in enumerate(shuffled)}
    counts = {family: len(queues[family]) for family in families}
    used = dict.fromkeys(families, 0)
    mixed = []
    for indices in batches:
        group = []
        for _ in indices:
            available = [family for family in families if used[family] < counts[family]]
            # Spread each family's exact quota across the selected rows, without changing batch boundaries.
            family = min(available, key=lambda key: (
                (used[key] + (priority[key] + .5) / len(families)) / counts[key], priority[key]))
            group.append(queues[family][used[family]])
            used[family] += 1
        mixed.append(group)
    return mixed


def training_strata(examples):
    if not examples or any(row["split"] != "train" for row, _, _ in examples):
        raise ValueError("strata require training rows only")
    attacks = {row["patch"]: row["values"]["Amp Envelope Attack"] for row, _, _ in examples}
    threshold = float(np.quantile(list(attacks.values()), .25))
    keys = []
    for row, _, _ in examples:
        values = row["values"]
        attack = "fast" if values["Amp Envelope Attack"] <= threshold else "slow"
        noise = values["Source 2 Enabled"] == "1" and values.get("Source 2 Type") == "2"
        keys.append(f"{training_family(row)}/{attack}/{'noise' if noise else 'clean'}")
    if len(set(keys)) != 24:
        raise ValueError("stratified pilot needs both attacks and noise states in all six families")
    return threshold, keys


def stratified_batches(keys, queues, order, batch_size, steps, seed):
    sizes = [min(batch_size, len(indices) - start) for indices in order
             for start in range(0, len(indices), batch_size)][:steps]
    groups = {}
    for indices in order:
        for index in indices:
            groups.setdefault(keys[index], []).append(index)
    # Keep the optimizer budget. Shorten the last few batches to finish on a full round.
    quota, excess = divmod(sum(sizes), len(groups))
    for i in reversed(range(len(sizes))):
        if not excess:
            break
        trim = min(excess, sizes[i] - 1)
        sizes[i] -= trim
        excess -= trim
    if excess or not quota:
        raise ValueError("too few rows for an equal stratified draw at this batch size")
    draws = []
    rng = random.Random(seed)
    strata = sorted(groups)
    for _ in range(quota):
        rng.shuffle(strata)
        for key in strata:
            queue = queues.setdefault(key, [])
            if not queue:
                queue.extend(groups[key])
            draws.append(queue.pop())
    offset = 0
    for size in sizes:
        yield draws[offset:offset + size]
        offset += size


def output_directory(output):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    return output


def new_output(output):
    output = Path(output)
    if output.exists() and any(output.iterdir()):
        raise ValueError("output directory contains existing artifacts: " + str(output))
    return output_directory(output)


def known_output(output):
    output = Path(output)
    recover_pair(output)
    if output.exists():
        unknown = sorted(path.name for path in output.iterdir()
                         if path.name not in TRAIN_ARTIFACTS + EXPORT_ARTIFACTS)
        if unknown:
            raise ValueError("output directory contains unrelated artifacts: " + ", ".join(unknown))
    return output


def path_exists(path):
    return path.exists() or path.is_symlink()


def file_record(path):
    if path.is_symlink() or not path.is_file():
        raise ValueError("export artifact is not a regular file: " + path.name)
    return {"sha256": digest(path), "bytes": path.stat().st_size}


def sync_file(path):
    with path.open("r+b") as stream:
        os.fsync(stream.fileno())


def sync_directory(path):
    if os.name == "nt":
        return
    descriptor = os.open(path, os.O_RDONLY | getattr(os, "O_DIRECTORY", 0))
    try:
        os.fsync(descriptor)
    finally:
        os.close(descriptor)


def cleanup_stage(stage):
    if not stage.is_dir() or stage.is_symlink():
        return
    for name in (*EXPORT_ARTIFACTS, "journal.json",
                 *(name + ".backup" for name in EXPORT_ARTIFACTS)):
        path = stage / name
        if path.is_file() and not path.is_symlink():
            path.unlink()
    if not any(stage.iterdir()):
        stage.rmdir()


def recover_pair(output):
    output = Path(output)
    journal = output / EXPORT_JOURNAL
    if not path_exists(journal):
        return
    if journal.is_symlink() or not journal.is_file():
        raise ValueError("invalid export recovery journal")
    try:
        record = read_json(journal)
        stage_name = record["stage"]
        if (record["version"] != 1 or not isinstance(stage_name, str) or
                not re.fullmatch(r"\.scratch-export-[A-Za-z0-9_-]+", stage_name) or
                set(record["files"]) != set(EXPORT_ARTIFACTS)):
            raise ValueError()
        for entry in record["files"].values():
            if set(entry) != {"old", "new"}:
                raise ValueError()
            for value in entry.values():
                if value is not None and (set(value) != {"sha256", "bytes"} or
                        not isinstance(value["sha256"], str) or
                        not re.fullmatch("[0-9a-f]{64}", value["sha256"]) or
                        not integer(value["bytes"])):
                    raise ValueError()
            if entry["new"] is None:
                raise ValueError()
    except (KeyError, TypeError, ValueError, OSError):
        raise ValueError("invalid export recovery journal") from None
    stage = output / stage_name
    if path_exists(stage) and (stage.is_symlink() or not stage.is_dir()):
        raise ValueError("invalid export recovery staging directory")
    current = {}
    backups = {}
    for name in EXPORT_ARTIFACTS:
        target = output / name
        entry = record["files"][name]
        current[name] = file_record(target) if path_exists(target) else None
        if (current[name] not in (entry["old"], entry["new"]) and
                not (current[name] is None and entry["old"] is not None)):
            raise ValueError("export recovery conflicts with unrelated artifact: " + name)
        if entry["old"] is not None and current[name] != entry["old"]:
            backup = stage / (name + ".backup")
            if not path_exists(backup) or file_record(backup) != entry["old"]:
                raise ValueError("missing or changed export recovery backup: " + name)
            backups[name] = backup
    if not any(entry["old"] is not None for entry in record["files"].values()) and all(
            current[name] == record["files"][name]["new"] for name in EXPORT_ARTIFACTS):
        manifest = read_json(output / "manifest.json")
        model = record["files"]["model.onnx"]["new"]
        if (manifest.get("model", {}).get("file") != "model.onnx" or
                manifest["model"].get("sha256") != model["sha256"] or
                manifest["model"].get("bytes") != model["bytes"]):
            raise ValueError("invalid complete export recovery pair")
    else:
        for name in reversed(EXPORT_ARTIFACTS):
            entry = record["files"][name]
            if current[name] == entry["old"]:
                continue
            target = output / name
            if entry["old"] is None:
                target.unlink()
            else:
                backup = backups[name]
                try:
                    os.replace(backup, target)
                except OSError:
                    shutil.copy2(backup, target)
                    backup.unlink()
            sync_directory(output)
    journal.unlink()
    sync_directory(output)
    cleanup_stage(stage)


def atomic_text(path, text):
    path = Path(path)
    with tempfile.TemporaryDirectory(dir=path.parent, prefix=".scratch-write-") as temporary:
        staged = Path(temporary) / path.name
        staged.write_text(text)
        os.replace(staged, path)


def metrics_text(metrics):
    return "".join(json.dumps(item) + "\n" for item in metrics)


def verified_export(output, contract, checkpoint_hash):
    output = Path(output)
    model, manifest = output / "model.onnx", output / "manifest.json"
    if not path_exists(model) and not path_exists(manifest):
        return False
    if (model.is_symlink() or manifest.is_symlink() or not model.is_file() or
            not manifest.is_file() or not checkpoint_hash):
        raise ValueError("incomplete or unrelated export artifacts")
    hashes = {checkpoint_hash} if isinstance(checkpoint_hash, str) else set(checkpoint_hash)
    try:
        record = read_json(manifest)
        valid = (record.get("checkpoint_sha256") in hashes and
                 record.get("model", {}).get("file") == model.name and
                 record.get("model", {}).get("sha256") == digest(model) and
                 record.get("model", {}).get("bytes") == model.stat().st_size and
                 record.get("version") == contract["version"] and
                 record.get("vocabulary_sha256") == contract["vocabulary_sha256"] and
                 record.get("schema_sha256") == contract["schema_sha256"])
    except (OSError, ValueError, TypeError):
        valid = False
    if not valid:
        raise ValueError("export artifacts do not match the checkpoint")
    return True


def checkpoint_hashes(path, contract):
    path = Path(path)
    state = load_checkpoint(path, contract)
    history = state.get("checkpoint_history", [])
    if not isinstance(history, list) or any(not isinstance(item, str) or
                                             not re.fullmatch("[0-9a-f]{64}", item) for item in history):
        raise ValueError("invalid checkpoint history")
    return [digest(path)] + history


def checkpoint(path, model, optimizer, generator, contract, epoch, metrics, settings):
    import torch
    path = Path(path)
    history = []
    if path.exists():
        previous = load_checkpoint(path, contract, settings)
        history = checkpoint_hashes(path, contract)
        if previous.get("epoch") != epoch - 1:
            raise ValueError("checkpoint epoch differs")
    state = {"model": model.state_dict(), "optimizer": optimizer.state_dict(),
             "contract": contract, "epoch": epoch, "metrics": metrics,
             "settings": settings, "generator": generator.get_state(),
             "torch_rng": torch.get_rng_state(), "dataset_binding": settings.get("dataset_binding"),
             "checkpoint_history": history}
    if settings.get("max_steps") is not None:
        state["optimizer_steps"] = metrics[-1]["optimizer_steps"]
    with tempfile.TemporaryDirectory(dir=path.parent, prefix=".scratch-checkpoint-") as temporary:
        staged = Path(temporary) / path.name
        torch.save(state, staged)
        os.replace(staged, path)


def load_checkpoint(path, contract, settings=None):
    import torch
    try:
        state = torch.load(path, map_location="cpu", weights_only=True)
    except Exception as error:
        raise ValueError("invalid checkpoint: " + str(path)) from error
    if not isinstance(state, dict) or "contract" not in state or "model" not in state:
        raise ValueError("invalid checkpoint: " + str(path))
    if state["contract"] != contract:
        raise ValueError("checkpoint vocabulary or schema differs")
    if (settings is not None and isinstance(state.get("settings"), dict) and
            state["settings"].get("family_mixed") and not settings.get("family_mixed")):
        raise ValueError("family-mixed does not support resume")
    if settings is not None and isinstance(state.get("settings"), dict) and (
            state["settings"].get("max_steps") is not None and settings.get("max_steps") is None):
        raise ValueError("max-steps does not support resume")
    if settings is not None and (state["settings"] != settings or
                                 (settings.get("dataset_binding") is not None and
                                  state.get("dataset_binding") != settings["dataset_binding"])):
        raise ValueError("checkpoint training settings or dataset differ")
    return state


def resume_output(output, contract, settings, examples):
    output = Path(output)
    if not (output / "checkpoint.pt").is_file():
        raise ValueError("resume requires a matching checkpoint")
    state = load_checkpoint(output / "checkpoint.pt", contract, settings)
    if "optimizer" not in state or "generator" not in state or "metrics" not in state:
        raise ValueError("checkpoint has no resumable state")
    if (output / "coverage.json").exists():
        try:
            existing = read_json(output / "coverage.json")
        except (OSError, ValueError):
            raise ValueError("coverage artifacts do not match the checkpoint run") from None
        if existing != coverage(examples, contract):
            raise ValueError("coverage artifacts do not match the checkpoint run")
    if (output / "metrics.jsonl").exists():
        try:
            metrics = [json.loads(line) for line in (output / "metrics.jsonl").read_text().splitlines() if line]
        except ValueError:
            raise ValueError("metrics artifacts do not match the checkpoint run") from None
        if metrics != state["metrics"][:len(metrics)]:
            raise ValueError("metrics artifacts do not match the checkpoint run")
    recover_pair(output)
    verified_export(output, contract, checkpoint_hashes(output / "checkpoint.pt", contract))
    return state


def model_setup(contract, large=False, compact=False):
    import torch
    from torch import nn

    by_kind = groups(contract)
    if large and compact:
        raise ValueError("select one Scratch architecture")

    class Model(nn.Module):
        def __init__(self):
            super().__init__()
            self.encoder = nn.Sequential(
                nn.Conv2d(2, 8, 3, padding=1), nn.ReLU(),
                nn.Conv2d(8, 16, 3, padding=1), nn.ReLU())
            width = 944 if large else 640 if compact else 160
            if large:
                self.projection = nn.Sequential(nn.Linear(160 * 32, width), nn.LayerNorm(width), nn.GELU())
            if compact:
                self.frequency = nn.Sequential(nn.Conv2d(16, 8, (1, 3), padding=(0, 1), bias=False), nn.GELU())
            self.continuous = nn.Linear(width, len(by_kind["continuous"]))
            self.active = nn.Linear(width, len(contract["outputs"]))
            self.category = nn.Linear(width, sum(len(output["choices"]) for output in by_kind["categorical"]))
            self.topology = nn.Linear(width, sum(len(output["choices"]) for output in by_kind["topology"]))
            self.register_buffer("frame_index", torch.arange(contract["feature_frames"]))

        def forward(self, features, valid_frames):
            if not torch.jit.is_tracing():
                if features.ndim != 4 or features.shape[1:] != (200, 2, 128):
                    raise ValueError("features must have shape [batch,200,2,128]")
                if valid_frames.ndim != 1 or valid_frames.shape[0] != features.shape[0]:
                    raise ValueError("valid_frames must have shape [batch]")
            mask = self.frame_index[None, :] < valid_frames[:, None]
            features = features.masked_fill(~mask[:, :, None, None], 0)
            encoded = self.encoder(features.transpose(1, 2))
            encoded = encoded.masked_fill(~mask[:, None, :, None], 0)
            counts = mask.reshape(-1, 10, 20).sum(2).clamp_min(1)
            if large or compact:
                bands = 8 if compact else 32
                size = 128 // bands
                encoded = encoded.reshape(encoded.shape[0], 16, 10, 20, bands, size)
                pooled = encoded.sum((3, 5)) / (counts[:, None, :, None] * size)
                pooled = self.frequency(pooled).flatten(1) if compact else self.projection(pooled.flatten(1))
            else:
                encoded = encoded.reshape(encoded.shape[0], 16, 10, 20, 128)
                pooled = (encoded.sum((3, 4)) / (counts[:, None, :] * 128)).flatten(1)
            continuous = self.continuous(pooled).sigmoid()
            categorical = self.category(pooled)
            topology = self.topology(pooled)
            return continuous, categorical, topology, self.active(pooled)

    return Model()


def split_heads(values, contract, kind):
    import torch
    outputs = groups(contract)[kind]
    if not outputs:
        return torch.zeros((values.shape[0], 0, 1), device=values.device)
    result = []
    index = 0
    width = max(len(output["choices"]) for output in outputs)
    for output in outputs:
        size = len(output["choices"])
        logits = values[:, index:index+size]
        if size < width:
            logits = torch.cat((logits, torch.full_like(logits[:, :1], -torch.inf).expand(-1, width-size)), 1)
        result.append(logits)
        index += size
    return torch.stack(result, 1)


def loss(outputs, active, targets, contract):
    import torch
    from torch.nn import functional as F
    continuous, categorical, topology, active_logits = outputs
    by_kind = groups(contract)
    active = active.bool()
    loss_value = F.binary_cross_entropy_with_logits(active_logits, active.float())
    for kind, logits in (("categorical", categorical), ("topology", topology)):
        outputs = by_kind[kind]
        if not outputs:
            continue
        logits = split_heads(logits, contract, kind)
        for index, output in enumerate(outputs):
            position = next(i for i, item in enumerate(contract["outputs"]) if item["id"] == output["id"])
            mask = active[:, position]
            size = len(output["choices"])
            if mask.any():
                target = targets[kind][mask, index, :size]
                if target.sum() == 0:
                    continue
                loss_value = loss_value + F.cross_entropy(logits[mask, index, :size], target.argmax(1))
    for index, output in enumerate(by_kind["continuous"]):
        position = next(i for i, item in enumerate(contract["outputs"]) if item["id"] == output["id"])
        mask = active[:, position]
        if mask.any():
            loss_value = loss_value + F.l1_loss(continuous[mask, index], targets["continuous"][mask, index])
    return loss_value


def decode(continuous, categorical, topology, active_logits, contract):
    by_kind = groups(contract)
    continuous, categorical, topology, active_logits = [
        np.asarray(value) for value in (continuous, categorical, topology, active_logits)]
    if continuous.shape != (len(by_kind["continuous"]),) or categorical.shape != (
            sum(len(item["choices"]) for item in by_kind["categorical"]),) or topology.shape != (
            sum(len(item["choices"]) for item in by_kind["topology"]),) or active_logits.shape != (
            len(contract["outputs"]),):
        raise ValueError("invalid prediction shape")
    if not all(np.isfinite(item).all() for item in (continuous, categorical, topology, active_logits)):
        raise ValueError("nonfinite prediction")
    if np.any((continuous < 0) | (continuous > 1)):
        raise ValueError("continuous prediction outside [0,1]")
    result, selected, masks = {}, {}, {}
    offsets = {"continuous": 0, "categorical": 0, "topology": 0}
    for position, output in enumerate(contract["outputs"]):
        ident, kind = output["id"], output["kind"]
        offset = offsets[kind]
        if kind == "continuous":
            value = output["min"] + (output["max"] - output["min"]) * float(continuous[offset])
            offsets[kind] += 1
        else:
            logits = (categorical if kind == "categorical" else topology)[offset:offset+len(output["choices"])]
            index = int(logits.argmax())
            value = native_choice(output, index)
            selected[ident] = choice_id(output["choices"][index])
            offsets[kind] += len(output["choices"])
        result[ident] = value
        masks[ident] = kind == "topology" or active_logits[position] >= 0
    masks["Source 1 Wavetable Position"] = selected["Source 1 Wavetable Asset"] == "scratch-morph"
    for output in contract["outputs"]:
        ident = output["id"]
        if output["kind"] == "categorical" and ident.endswith(" Type"):
            parent = ident[:-5] + " Enabled"
            if selected.get(parent) == "1":
                masks[ident] = True
                if ident in ("Source 1 Type", "Source 2 Type") and selected[ident] == "2":
                    masks[ident[:-5] + " Level"] = True
    for _ in range(len(contract["outputs"])):
        for output in contract["outputs"]:
            ident = output["id"]
            def matches(dependency):
                parent = dependency["id"]
                return masks[parent] and selected.get(parent) in dependency["choices"]
            if output.get("depends_on") and not all(matches(item) for item in output["depends_on"]):
                masks[ident] = False
            if output.get("depends_any") and not any(matches(item) for item in output["depends_any"]):
                masks[ident] = False
    for output in contract["outputs"]:
            ident = output["id"]
            if ident.startswith("route:enabled:") and selected[ident] == "1":
                # The topology choice owns the route; its weight is a continuous tensor.
                route = ident[len("route:enabled:"):]
                if not any(item["id"] == route and item["kind"] == "continuous" for item in contract["outputs"]):
                    raise ValueError("missing active route weight: " + route)
                masks[route] = True
    return {ident: value for ident, value in result.items() if masks[ident]}, masks


def train(examples, contract, output, epochs=1, batch_size=8, learning_rate=.001, seed=68, device="cpu",
          resume=False, dataset_hash=None, max_steps=None, family_mixed=False, cap_pulse=False,
          pulse_v1_control=False, large=False, compact=False, stratified=False):
    for row, _, _ in examples:
        evaluation_only(row)
        if row.get("split") not in ("train", "validation"):
            raise ValueError("invalid scratch training split: " + str(row.get("split")))
    capacity, stores = mixed_stream_capacity(examples, contract) if (family_mixed or stratified) and not resume else (None, ())
    previous = Feature.capacity
    store_capacities = []
    try:
        if capacity is not None:
            Feature.capacity = capacity
            for store in stores:
                old = getattr(store, "capacity", None)
                if old is not None:
                    store_capacities.append((store, old))
                    store.capacity = max(old, capacity)
        return _train(examples, contract, output, epochs, batch_size, learning_rate, seed, device,
                      resume, dataset_hash, max_steps, family_mixed, cap_pulse, pulse_v1_control, large, compact, stratified)
    finally:
        for store, old in store_capacities:
            store.capacity = old
        Feature.capacity = previous
        if capacity is not None:
            Feature.trim(previous)


def _train(examples, contract, output, epochs, batch_size, learning_rate, seed, device,
           resume, dataset_hash, max_steps, family_mixed, cap_pulse, pulse_v1_control, large, compact, stratified):
    import torch
    if max_steps is not None and (type(max_steps) is not int or max_steps <= 0):
        raise ValueError("max steps must be a positive integer")
    if resume and max_steps is not None:
        raise ValueError("max-steps does not support resume")
    if family_mixed and resume:
        raise ValueError("family-mixed does not support resume")
    if stratified and (max_steps is None or family_mixed or cap_pulse or resume):
        raise ValueError("stratified requires a bounded run without other samplers")
    if cap_pulse and max_steps is None:
        raise ValueError("cap-pulse requires max-steps")
    if pulse_v1_control and (not cap_pulse or family_mixed):
        raise ValueError("pulse-v1-control requires cap-pulse and the default shard sampler")
    if any(row.get("validated") is not True for row, _, _ in examples):
        raise ValueError("training requires native-validated rows")
    train_rows = [row for row in examples if row[0]["split"] == "train"]
    valid_rows = [row for row in examples if row[0]["split"] == "validation"]
    if pulse_v1_control:
        schedule, train_rows = pulse_v1_control_rows(train_rows, seed)
    else:
        if cap_pulse:
            train_rows = pulse_capped_rows(train_rows, seed)
        schedule = train_rows
    if not train_rows or not valid_rows:
        raise ValueError("training and validation rows required")
    if max_steps is not None:
        per_epoch = sum((len(shard) + batch_size - 1) // batch_size for shard in training_shards(schedule))
        capacity = epochs * per_epoch
        if max_steps > capacity:
            raise ValueError(f"max-steps {max_steps} exceeds {epochs} epoch{'s' if epochs != 1 else ''}: "
                             f"{capacity} optimizer updates available "
                             f"({per_epoch} per epoch); increase --epochs")
    torch.manual_seed(seed)
    model = model_setup(contract, large, compact).to(device)
    optimizer = torch.optim.Adam(model.parameters(), lr=learning_rate)
    generator = torch.Generator().manual_seed(seed)
    output = Path(output)
    if isinstance(dataset_hash, dict):
        settings = dict(batch_size=batch_size, learning_rate=learning_rate, seed=seed,
                        dataset_hash=binding_digest(dataset_hash), dataset_binding=dataset_hash)
    else:
        settings = dict(batch_size=batch_size, learning_rate=learning_rate, seed=seed, dataset_hash=dataset_hash)
    if max_steps is not None:
        settings["max_steps"] = max_steps
    if family_mixed:
        settings["family_mixed"] = True
    if cap_pulse:
        settings["cap_pulse"] = True
    if pulse_v1_control:
        settings["pulse_v1_control"] = True
    if large:
        settings["large"] = True
    if compact:
        settings["compact"] = True
    if stratified:
        settings["attack_threshold"], keys = training_strata(train_rows)
        settings["stratified"] = True
        queues, draws = {}, Counter()
        patches = {key: set() for key in sorted(set(keys))}
        sequence = hashlib.sha256()
    first, metrics = 0, []
    if resume:
        state = resume_output(output, contract, settings, examples)
        model.load_state_dict(state["model"])
        optimizer.load_state_dict(state["optimizer"])
        generator.set_state(state["generator"])
        torch.set_rng_state(state["torch_rng"])
        first, metrics = state["epoch"], state["metrics"]
        atomic_text(output / "metrics.jsonl", metrics_text(metrics))
    else:
        new_output(output)
    covered = train_rows + valid_rows if cap_pulse else examples
    atomic_text(output / "coverage.json", json.dumps(coverage(covered, contract), indent=2))
    steps = 0
    for epoch in range(first, epochs):
        model.train()
        total, seen, epoch_steps = 0, 0, 0
        seen_families = Counter()
        order = training_order(schedule, generator)
        if family_mixed:
            order = family_mixed_batches(train_rows, order, generator, batch_size,
                                         max_steps - steps if max_steps is not None else None)
        if stratified:
            order = stratified_batches(keys, queues, order, batch_size, max_steps - steps, seed + epoch)
        for indices in order:
            for start in range(0, len(indices), batch_size):
                selected = [train_rows[i] for i in indices[start:start+batch_size]]
                features, valid, active, targets = tensors(batch(selected, contract), device)
                optimizer.zero_grad()
                value = loss(model(features, valid), active, targets, contract)
                value.backward()
                optimizer.step()
                steps += 1
                epoch_steps += 1
                seen += len(selected)
                if cap_pulse:
                    seen_families.update(training_family(row) for row, _, _ in selected)
                if stratified:
                    for index in indices:
                        row = train_rows[index][0]
                        draws[keys[index]] += 1
                        patches[keys[index]].add(row["patch"])
                        sequence.update(f"{row['patch']}:{row['plan']}\n".encode())
                total += float(value.detach()) * len(selected)
                if max_steps is not None and steps >= max_steps:
                    break
            if max_steps is not None and steps >= max_steps:
                break
        model.eval()
        with torch.no_grad():
            total_valid = 0
            for start in range(0, len(valid_rows), batch_size):
                selected = valid_rows[start:start+batch_size]
                features, valid, active, targets = tensors(batch(selected, contract), device)
                total_valid += float(loss(model(features, valid), active, targets, contract)) * len(selected)
        record = {"epoch": epoch+1, "train_loss": total/seen,
                  "validation_loss": total_valid/len(valid_rows)}
        if max_steps is not None:
            record.update(optimizer_steps=steps, epoch_steps=epoch_steps, train_examples=seen)
        if cap_pulse:
            record["train_family_examples"] = dict(sorted(seen_families.items()))
        if stratified:
            record.update(draws=dict(draws), unique_patches={k: len(v) for k, v in patches.items()},
                          draw_sha256=sequence.hexdigest())
        metrics.append(record)
        checkpoint(output / "checkpoint.pt", model, optimizer, generator, contract, epoch+1, metrics, settings)
        atomic_text(output / "metrics.jsonl", metrics_text(metrics))
        if max_steps is not None and steps >= max_steps:
            break
    model.cpu().eval()
    return model


def publish_pair(stage, output, replace):
    journal = output / EXPORT_JOURNAL
    if path_exists(journal):
        raise ValueError("export recovery journal already exists")
    if path_exists(stage / "journal.json"):
        raise ValueError("export recovery staging artifact already exists: journal.json")
    files = {}
    for name in EXPORT_ARTIFACTS:
        target = output / name
        source = stage / name
        old = None
        if path_exists(target):
            if not replace:
                raise ValueError("export artifact already exists: " + name)
            old = file_record(target)
            backup = stage / (name + ".backup")
            if path_exists(backup):
                raise ValueError("export recovery staging artifact already exists: " + backup.name)
            shutil.copy2(target, backup)
            sync_file(backup)
        files[name] = {"old": old, "new": file_record(source)}
    sync_directory(stage)
    staged_journal = stage / "journal.json"
    staged_journal.write_text(json.dumps({"version": 1, "stage": stage.name, "files": files}))
    sync_file(staged_journal)
    os.link(staged_journal, journal)
    sync_directory(output)
    try:
        for name in EXPORT_ARTIFACTS:
            source, target = stage / name, output / name
            if path_exists(target):
                if not replace:
                    raise ValueError("export artifact already exists: " + name)
                os.replace(source, target)
            else:
                os.link(source, target)
            sync_directory(output)
    except Exception:
        recover_pair(output)
        raise
    journal.unlink()
    sync_directory(output)


def export(model, contract, output, check=True, checkpoint_path=None, replace_hash=None, coverage_path=None,
           allow_unrelated=False):
    output = Path(output)
    recover_pair(output)
    if not allow_unrelated:
        known_output(output)
    output = output_directory(output)
    if any(path_exists(output / name) for name in EXPORT_ARTIFACTS):
        if not checkpoint_path or not replace_hash:
            raise ValueError("export artifact already exists or does not match the checkpoint")
        hashes = checkpoint_hashes(checkpoint_path, contract)
        if replace_hash not in hashes or not verified_export(output, contract, hashes):
            raise ValueError("export artifact already exists or does not match the checkpoint")
    stage = Path(tempfile.mkdtemp(dir=output, prefix=".scratch-export-"))
    try:
        manifest = export_staged(model, contract, stage, check,
                                 coverage_path or output / "coverage.json", checkpoint_path)
        publish_pair(stage, output, replace_hash is not None)
    finally:
        if not path_exists(output / EXPORT_JOURNAL):
            cleanup_stage(stage)
    return manifest


def export_staged(model, contract, output, check, coverage_path, checkpoint_path):
    import torch
    output = Path(output)
    model.cpu().eval()
    path = output / "model.onnx"
    features = torch.zeros(1, contract["feature_frames"], 2, contract["feature_bands"])
    valid = torch.tensor([contract["feature_frames"]], dtype=torch.int64)
    names = ["continuous", "categorical_logits", "topology_logits", "active_logits"]
    torch.onnx.export(model, (features, valid), str(path),
                      input_names=["features", "valid_frames"], output_names=names,
                      dynamic_axes={name: {0: "batch"} for name in ["features", "valid_frames"] + names},
                      opset_version=17, dynamo=False)
    manifest = dict(contract)
    if Path(coverage_path).exists():
        manifest["training_coverage"] = read_json(coverage_path)
    if checkpoint_path is not None:
        manifest["checkpoint_sha256"] = digest(Path(checkpoint_path))
    offsets = {"continuous": 0, "categorical": 0, "topology": 0}
    positions = {}
    for position, item in enumerate(contract["outputs"]):
        kind = item["kind"]
        positions[item["id"]] = {"kind": kind, "active_index": position, "offset": offsets[kind]}
        offsets[kind] += len(item["choices"]) if kind != "continuous" else 1
    manifest["model"] = {"format": "onnx", "opset": 17, "file": "model.onnx",
                         "sha256": hashlib.sha256(path.read_bytes()).hexdigest(), "bytes": path.stat().st_size,
                         "positions": positions,
                         "inputs": {"features": ["batch", contract["feature_frames"], 2, contract["feature_bands"]],
                                    "valid_frames": ["batch"]},
                         "outputs": {"continuous": [len(groups(contract)["continuous"])],
                                     "categorical_logits": [sum(len(item["choices"]) for item in groups(contract)["categorical"])],
                                     "topology_logits": [sum(len(item["choices"]) for item in groups(contract)["topology"])],
                                     "active_logits": [len(contract["outputs"])]}}
    if check:
        import onnx
        import onnxruntime as ort
        onnx.checker.check_model(str(path))
        options = ort.SessionOptions()
        options.intra_op_num_threads = 2
        session = ort.InferenceSession(str(path), options, providers=["CPUExecutionProvider"])
        assert session.get_inputs()[0].name == "features"
        assert session.get_inputs()[1].name == "valid_frames"
        assert [item.name for item in session.get_outputs()] == names
        generator = torch.Generator().manual_seed(68)
        for batch_size, lengths in ((1, [200]), (2, [47, 163])):
            features = torch.randn(batch_size, 200, 2, 128, generator=generator)
            valid = torch.tensor(lengths, dtype=torch.int64)
            with torch.no_grad():
                expected = model(features, valid)
            actual = session.run(names, {"features": features.numpy(), "valid_frames": valid.numpy()})
            for left, right in zip(expected, actual):
                np.testing.assert_allclose(left.numpy(), right, atol=2e-5, rtol=2e-5)
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2))
    return manifest


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dataset", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--epochs", type=int, default=1)
    parser.add_argument("--large", action="store_true", help="train the five-million-parameter frequency-group pilot")
    parser.add_argument("--compact", action="store_true", help="share a convolution across eight frequency groups")
    parser.add_argument("--stratified", action="store_true", help="equal draws per waveform, attack and noise group")
    parser.add_argument("--batch-size", type=int, default=8)
    parser.add_argument("--max-steps", type=int, help="maximum total optimizer updates; does not support resume")
    parser.add_argument("--family-mixed", action="store_true", help="mix training families in local or streamed batches; does not support resume")
    parser.add_argument("--cap-pulse", action="store_true",
                        help="limit the training pool to at most one-sixth Pulse; requires --max-steps")
    parser.add_argument("--pulse-v1-control", action="store_true",
                        help="fill the frozen capped Pulse v2 shard schedule with Pulse v1 examples")
    parser.add_argument("--learning-rate", type=float, default=.001)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--device", default="cpu")
    parser.add_argument("--stream", action="store_true", help="stream packaged FP16 shards from Azure")
    parser.add_argument("--shard-cache", type=int, default=2, help="number of decoded shards kept in memory")
    parser.add_argument("--vocabulary", type=Path, default=VOCABULARY)
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--export-only", action="store_true")
    parser.add_argument("--export-output", type=Path, help="separate empty destination for model and manifest")
    args = parser.parse_args()
    if min(args.epochs, args.batch_size, args.learning_rate) <= 0:
        parser.error("epochs, batch size and learning rate must be positive")
    if args.max_steps is not None and args.max_steps <= 0:
        parser.error("max steps must be a positive integer")
    if args.max_steps is not None and (args.resume or args.export_only):
        parser.error("max-steps does not support resume or export-only")
    if args.family_mixed and (args.resume or args.export_only):
        parser.error("family-mixed does not support resume or export-only")
    if args.cap_pulse and args.max_steps is None:
        parser.error("--cap-pulse requires --max-steps")
    if args.pulse_v1_control and (not args.cap_pulse or args.family_mixed):
        parser.error("--pulse-v1-control requires --cap-pulse and the default shard sampler")
    if args.shard_cache <= 0:
        parser.error("shard cache must be positive")
    Feature.capacity = args.shard_cache
    contract = vocabulary(args.vocabulary)
    if args.export_only:
        if args.resume or args.dataset:
            parser.error("--export-only does not accept --resume or --dataset")
        checkpoint_path = args.output / "checkpoint.pt"
        destination = args.export_output or args.output
        known_output(destination)
        checkpoint_hash = digest(checkpoint_path)
        state = load_checkpoint(checkpoint_path, contract)
        settings = state.get("settings", {})
        model = model_setup(contract, settings.get("large", False), settings.get("compact", False))
        model.load_state_dict(state["model"])
        export(model, contract, destination, checkpoint_path=checkpoint_path,
               replace_hash=checkpoint_hash if destination == args.output else None,
               coverage_path=args.output / "coverage.json")
        return
    if not args.dataset:
        parser.error("--dataset is required unless --export-only is used")
    if not args.resume and args.max_steps is None:
        new_output(args.output)
    elif args.resume:
        if not (args.output / "checkpoint.pt").is_file():
            parser.error("--resume requires a matching checkpoint")
    destination = args.export_output or args.output
    if not args.resume or destination != args.output:
        known_output(destination)
    prior_hash = digest(args.output / "checkpoint.pt") if args.resume else None
    store = None
    if args.stream:
        import scratch_transfer as transfer
        from azure.identity import ManagedIdentityCredential
        from azure.storage.blob import BlobServiceClient
        if not (args.dataset / "transfer.json").is_file():
            parser.error("--stream requires a packaged scratch dataset")
        metadata = transfer.read_transfer(args.dataset, contract)
        account = os.environ["PRISM_STORAGE_ACCOUNT"]
        client = BlobServiceClient(f"https://{account}.blob.core.windows.net",
                                   credential=ManagedIdentityCredential(client_id=os.environ["AZURE_CLIENT_ID"]))
        store = transfer.BlobStore(client, "data", os.environ["PRISM_DATASET"], metadata,
                                   args.output.parent / ".scratch-shards")
    examples = rows(args.dataset, contract, store)
    model = train(examples, contract, args.output, args.epochs, args.batch_size,
                  args.learning_rate, args.seed, args.device, args.resume, examples.binding,
                  **({"large": True} if args.large else {}),
                  **({"compact": True} if args.compact else {}),
                  **({"stratified": True} if args.stratified else {}),
                  **({"max_steps": args.max_steps} if args.max_steps is not None else {}),
                  **({"family_mixed": True} if args.family_mixed else {}),
                  **({"cap_pulse": True} if args.cap_pulse else {}),
                  **({"pulse_v1_control": True} if args.pulse_v1_control else {}))
    export(model, contract, destination, checkpoint_path=args.output / "checkpoint.pt",
           replace_hash=prior_hash if destination == args.output else None,
           coverage_path=args.output / "coverage.json",
           allow_unrelated=args.resume and destination == args.output)


if __name__ == "__main__":
    main()
