"""Exports and verifies an ONNX model from a PRISM training checkpoint."""
import argparse
import copy
import hashlib
import json
from pathlib import Path

import numpy as np


class ExportAdaptiveAvgPool2d:
    def __new__(cls, output_rows=4):
        from torch import nn

        class Pool(nn.Module):
            def __init__(self):
                super().__init__()
                self.output_rows = output_rows

            def forward(self, value):
                import torch
                height = value.shape[-2]
                rows = []
                for index in range(self.output_rows):
                    start = index * height // self.output_rows
                    end = ((index + 1) * height + self.output_rows - 1) // self.output_rows
                    rows.append(value[..., start:end, :].mean(
                        dim=(-2, -1), keepdim=True))
                return torch.cat(rows, dim=-2)

        return Pool()


def make_exportable(model):
    from torch import nn
    pool = model.encoder[-1]
    if not isinstance(pool, nn.AdaptiveAvgPool2d):
        return model
    size = pool.output_size
    if size[1] != 1:
        raise ValueError(f"unsupported export pool size: {size}")
    model.encoder[-1] = ExportAdaptiveAvgPool2d(size[0])
    return model


def load_checkpoint(path):
    import torch
    return torch.load(path, map_location="cpu", weights_only=False)


def make_model(checkpoint):
    import train
    pool = checkpoint.get("pool", "adaptive")
    encoder = checkpoint.get("encoder", "baseline")
    model = train.model_setup(
        checkpoint["classes"], len(checkpoint["assets"]),
        len(checkpoint["controls"]),
        categorical=checkpoint["categorical"],
        encoder=encoder, pool=pool)
    if pool == "exact-bin":
        make_exportable(model)
    model.load_state_dict(checkpoint["model"])
    return model.eval()


def sample_inputs(checkpoint, dataset):
    import torch
    dataset = Path(dataset)
    paths = sorted(dataset.glob("[0-9][0-9][0-9][0-9].npz"))
    if not paths:
        raise ValueError("dataset has no feature shards")
    import train
    metadata = json.loads((dataset / "manifest.json").read_text())
    train.data.configure(
        metadata.get("bands"), metadata.get("feature_hop"),
        metadata.get("feature_window"))
    mode = checkpoint["feature_mode"]
    bands = metadata.get("bands") if mode == "fine" else metadata.get("pooled_bands")
    key = "pooled_other" if mode == "pooled" else "features_other"
    with np.load(paths[0]) as archive:
        if key not in archive and (
                "pooled" if mode == "pooled" else "features") in archive:
            key = "pooled" if mode == "pooled" else "features"
        feature = (
            archive[key][0].astype(np.float32) if key in archive else None)
    expected = (
        train.data.feature_frames(
            metadata["feature_hop"] if mode == "fine"
            else metadata["pooled_hop"]),
        2, bands)
    if feature is None:
        feature = np.random.default_rng(68).normal(
            -4.0, 1.0, expected).astype(np.float32)
    if feature.shape != expected:
        raise ValueError(f"unexpected checkpoint input shape: {feature.shape}")
    proposed = torch.as_tensor(
        [0, min(1, checkpoint["classes"] - 1)], dtype=torch.long)
    features = torch.as_tensor(np.stack((feature, feature)))
    notes = torch.zeros(2, 1, 128)
    return features, notes, proposed


def max_difference(expected, actual):
    largest = 0.0
    for left, right in zip(expected, actual):
        left, right = np.asarray(left), np.asarray(right)
        if np.shape(left) != np.shape(right) or np.any(
                np.isfinite(left) != np.isfinite(right)):
            return float("inf")
        finite = np.isfinite(left)
        if finite.any():
            largest = max(
                largest, float(np.max(np.abs(left[finite] - right[finite]))))
        if np.any(left[~finite] != right[~finite]):
            return float("inf")
    return largest


def to_numpy(values):
    return [value.detach().cpu().numpy() for value in values]


def write_labels(checkpoint, output, metadata):
    import train
    mode = checkpoint["feature_mode"]
    bands = train.data.BANDS if mode == "fine" else train.data.POOLED_BANDS
    hop = train.data.HOP if mode == "fine" else train.data.POOLED_HOP
    window = train.data.WINDOW if mode == "fine" else train.data.POOLED_WINDOW
    labels = {
        "classes": checkpoint["classes"],
        "assets": {
            key: value
            for key, value in sanitized_assets(checkpoint["assets"]).items()
        },
        "presets": {
            str(class_id): {
                "preset": row.get("preset", class_id),
                "name": None,
                "sha256": None,
            }
            for class_id, row in checkpoint["presets"].items()
        },
        "controls": checkpoint["controls"],
        "categorical": checkpoint["categorical"],
        "feature_bands": bands,
        "feature_hop": hop,
        "feature_window": window,
        "feature_mode": mode,
        "notes": "off",
        "stem_set": checkpoint["stem_set"],
        "encoder": checkpoint.get("encoder", "baseline"),
        "pool": checkpoint.get("pool", "adaptive"),
    }
    if "dataset_binding" in metadata:
        labels["dataset_binding"] = metadata["dataset_binding"]
    (output / "labels.json").write_text(json.dumps(labels) + "\n")


def sanitized_assets(assets):
    result = {}
    for key, value in assets.items():
        if key == "keep":
            result[key] = value
            continue
        kind, identity = key.split(":", 1)
        if len(identity) != 64 or any(
                character not in "0123456789abcdef" for character in identity):
            identity = hashlib.sha256(identity.encode()).hexdigest()
        result[f"{kind}:{identity}"] = value
    return result


def export(checkpoint_path, dataset, output, threshold=1e-4):
    import onnx
    import onnxruntime as ort
    import torch

    checkpoint_path, output = Path(checkpoint_path), Path(output)
    output.mkdir(parents=True, exist_ok=True)
    checkpoint = load_checkpoint(checkpoint_path)
    metadata = json.loads(
        (Path(dataset) / "manifest.json").read_text())
    inputs = sample_inputs(checkpoint, dataset)
    native = make_model(checkpoint)
    exportable = make_exportable(copy.deepcopy(native)).eval()
    with torch.no_grad():
        native_outputs = native(*inputs)
        exportable_outputs = exportable(*inputs)
    native_delta = max_difference(
        to_numpy(native_outputs), to_numpy(exportable_outputs))
    if native_delta > threshold:
        raise ValueError(
            f"ONNX export model differs from checkpoint: {native_delta}")
    model_path = output / "model.onnx"
    output_names = [
        "class_logits", "slot_logits", "asset_logits", "edits", "choices",
    ]
    torch.onnx.export(
        exportable, inputs, str(model_path),
        input_names=["features", "notes", "proposed_class"],
        output_names=output_names,
        dynamic_axes={
            name: ({0: "batch", 1: "frames"} if name == "notes"
                   else {0: "batch"})
            for name in [
                "features", "notes", "proposed_class", *output_names
            ]
        },
        opset_version=17, dynamo=False)
    onnx.checker.check_model(onnx.load(model_path))
    options = ort.SessionOptions()
    options.intra_op_num_threads = 1
    options.inter_op_num_threads = 1
    session = ort.InferenceSession(
        str(model_path), options, providers=["CPUExecutionProvider"])
    ort_inputs = {
        "features": inputs[0].numpy(),
        "notes": inputs[1].numpy(),
        "proposed_class": inputs[2].numpy(),
    }
    ort_outputs = session.run(output_names, ort_inputs)
    runtime_delta = max_difference(
        to_numpy(exportable_outputs), ort_outputs)
    if runtime_delta > threshold:
        raise ValueError(
            f"ONNX runtime differs from checkpoint: {runtime_delta}")
    write_labels(checkpoint, output, metadata)
    parity = {
        "checkpoint_sha256": hashlib.sha256(
            checkpoint_path.read_bytes()).hexdigest(),
        "model_sha256": hashlib.sha256(
            model_path.read_bytes()).hexdigest(),
        "checkpoint_epoch": checkpoint["epoch"],
        "encoder": checkpoint.get("encoder", "baseline"),
        "native_export_max_abs": native_delta,
        "export_onnx_max_abs": runtime_delta,
        "threshold": threshold,
        "input_shape": list(inputs[0].shape),
        "sample": "first matching feature or deterministic local sample",
        "provider": "CPUExecutionProvider",
        "opset": 17,
    }
    (output / "parity.json").write_text(
        json.dumps(parity, indent=2) + "\n")
    print(json.dumps(parity), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--checkpoint", type=Path, required=True)
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--threshold", type=float, default=1e-4)
    args = parser.parse_args()
    export(args.checkpoint, args.dataset, args.output, args.threshold)


if __name__ == "__main__":
    main()
