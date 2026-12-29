"""Train and export a PRISM absolute patch model from sanitized local shards."""

import argparse
import gzip
import hashlib
import json
import math
from pathlib import Path

import numpy as np


ROOT = Path(__file__).resolve().parents[3]
VOCABULARY = Path(__file__).resolve().parents[1] / "scratch-model.json"
KINDS = ("continuous", "categorical", "topology")
FEATURE_KEYS = ("feature_frames", "feature_bands", "feature_hop", "feature_window", "feature_layout")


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
    if isinstance(value, bool):
        value = int(value)
    ident = str(int(value)) if isinstance(value, float) and value.is_integer() else str(value)
    if ident in choices:
        return choices.index(ident)
    if isinstance(value, (int, float)):
        for index, choice in enumerate(output["choices"]):
            if isinstance(choice, dict) and isinstance(choice.get("value"), (int, float)):
                if math.isclose(value, choice["value"], abs_tol=1e-7):
                    return index
    raise ValueError("unsupported choice for %s: %s" % (output["id"], value))


def compatible(dataset, contract):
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
    return values, active


def rows(dataset, contract):
    dataset = Path(dataset)
    manifest = read_json(dataset / "manifest.json")
    compatible(manifest, contract)
    out, patches, row_ids = [], {}, set()
    paths = sorted({path.with_suffix("") if path.suffix == ".gz" else path
                    for path in dataset.glob("[0-9]*.json*") if path.suffix in (".json", ".gz")})
    paths = [path.with_suffix(".json.gz") if path.with_suffix(".json.gz").exists()
             else path.with_suffix(".json") for path in paths]
    if not paths:
        raise ValueError("no scratch dataset shards")
    for path in paths:
        archive = path.with_suffix("") if path.suffix == ".gz" else path
        archive = archive.with_suffix(".npz")
        labels = read_json(path)
        if isinstance(labels, dict):
            labels = labels["rows"]
        if labels and isinstance(labels[0].get("plans"), list) and "split" in labels[0]:
            labels = [dict(patch, split=patch.get("split", plan.get("split")), plan=plan)
                      for patch in labels for plan in patch["plans"]]
            for row in labels:
                row.pop("plans", None)
        with np.load(archive, allow_pickle=False) as data:
            if "features" not in data or "valid" not in data:
                raise ValueError("missing features or valid frames: " + str(archive))
            features, valid = data["features"], data["valid"]
        if features.shape != (len(labels), contract["feature_frames"], 2, contract["feature_bands"]):
            raise ValueError("feature shape differs: " + str(archive))
        if features.dtype not in (np.float16, np.float32) or not np.isfinite(features).all():
            raise ValueError("nonfinite or invalid feature type: " + str(archive))
        if valid.shape != (len(labels),) or not np.issubdtype(valid.dtype, np.integer):
            raise ValueError("invalid frame mask: " + str(archive))
        if ((valid < 1) | (valid > contract["feature_frames"])).any():
            raise ValueError("invalid frame count: " + str(archive))
        for index, row in enumerate(labels):
            if not isinstance(row.get("patch"), (str, int)) or row.get("split") not in ("train", "validation"):
                raise ValueError("invalid patch or split: " + str(path))
            if "id" in row:
                if row["id"] in row_ids:
                    raise ValueError("duplicate row ID: " + str(row["id"]))
                row_ids.add(row["id"])
            if patches.setdefault(row["patch"], row["split"]) != row["split"]:
                raise ValueError("patch crosses train/validation: " + str(row["patch"]))
            values_for(row, contract)
            out.append((row, features[index], int(valid[index])))
    if {row["split"] for row, _, _ in out} != {"train", "validation"}:
        raise ValueError("training and validation rows required")
    return out


def batch(examples, contract):
    by_kind = groups(contract)
    features = np.stack([feature for _, feature, _ in examples]).astype(np.float32)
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


def model_setup(contract):
    import torch
    from torch import nn

    by_kind = groups(contract)

    class Model(nn.Module):
        def __init__(self):
            super().__init__()
            self.encoder = nn.Sequential(
                nn.Conv2d(2, 8, 3, padding=1), nn.ReLU(),
                nn.Conv2d(8, 16, 3, padding=1), nn.ReLU())
            self.continuous = nn.Linear(160, len(by_kind["continuous"]))
            self.active = nn.Linear(160, len(contract["outputs"]))
            self.category = nn.Linear(160, sum(len(output["choices"]) for output in by_kind["categorical"]))
            self.topology = nn.Linear(160, sum(len(output["choices"]) for output in by_kind["topology"]))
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
            encoded = encoded.reshape(encoded.shape[0], 16, 10, 20, 128)
            counts = mask.reshape(-1, 10, 20).sum(2).clamp_min(1)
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
    return {ident: value for ident, value in result.items() if masks[ident]}, masks


def train(examples, contract, output, epochs=1, batch_size=8, learning_rate=.001, seed=68, device="cpu"):
    import torch
    torch.manual_seed(seed)
    model = model_setup(contract).to(device)
    optimizer = torch.optim.Adam(model.parameters(), lr=learning_rate)
    train_rows = [row for row in examples if row[0]["split"] == "train"]
    valid_rows = [row for row in examples if row[0]["split"] == "validation"]
    generator = torch.Generator().manual_seed(seed)
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    for epoch in range(epochs):
        model.train()
        indices = torch.randperm(len(train_rows), generator=generator).tolist()
        total = 0
        for start in range(0, len(indices), batch_size):
            selected = [train_rows[i] for i in indices[start:start+batch_size]]
            features, valid, active, targets = tensors(batch(selected, contract), device)
            optimizer.zero_grad()
            value = loss(model(features, valid), active, targets, contract)
            value.backward()
            optimizer.step()
            total += float(value.detach()) * len(selected)
        model.eval()
        with torch.no_grad():
            total_valid = 0
            for start in range(0, len(valid_rows), batch_size):
                selected = valid_rows[start:start+batch_size]
                features, valid, active, targets = tensors(batch(selected, contract), device)
                total_valid += float(loss(model(features, valid), active, targets, contract)) * len(selected)
        record = {"epoch": epoch+1, "train_loss": total/len(train_rows),
                  "validation_loss": total_valid/len(valid_rows)}
        with (output / "metrics.jsonl").open("a") as stream:
            stream.write(json.dumps(record) + "\n")
    torch.save({"model": model.state_dict(), "contract": contract}, output / "checkpoint.pt")
    model.cpu().eval()
    return model


def export(model, contract, output, check=True):
    import torch
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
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
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--epochs", type=int, default=1)
    parser.add_argument("--batch-size", type=int, default=8)
    parser.add_argument("--learning-rate", type=float, default=.001)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--device", default="cpu")
    parser.add_argument("--vocabulary", type=Path, default=VOCABULARY)
    args = parser.parse_args()
    if min(args.epochs, args.batch_size, args.learning_rate) <= 0:
        parser.error("epochs, batch size and learning rate must be positive")
    contract = vocabulary(args.vocabulary)
    examples = rows(args.dataset, contract)
    model = train(examples, contract, args.output, args.epochs, args.batch_size,
                  args.learning_rate, args.seed, args.device)
    export(model, contract, args.output)


if __name__ == "__main__":
    main()
