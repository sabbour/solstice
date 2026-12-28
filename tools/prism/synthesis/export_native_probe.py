"""Write Python features and ONNX outputs for the native PRISM model probe."""
import argparse
import json
from pathlib import Path

import numpy as np
import onnxruntime as ort

import factory_dataset as data


def audio():
    sample = np.arange(data.FRAMES, dtype=np.float64) / 48000
    return np.column_stack((
        .2 * np.sin(2 * np.pi * 440 * sample),
        .1 * np.sin(2 * np.pi * 660 * sample),
    )).astype(np.float32)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--labels", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    labels = json.loads(args.labels.read_text())
    if (labels.get("feature_mode"), labels.get("feature_bands"),
            labels.get("feature_hop"), labels.get("feature_window")) != (
            "fine", 128, 960, 2048):
        raise ValueError("labels do not use the native fine feature format")
    features = data.pooled(audio()).astype(np.float32)
    session = ort.InferenceSession(str(args.model), providers=["CPUExecutionProvider"])
    logits = session.run(
        ["class_logits"],
        {
            "features": features[None],
            "notes": np.zeros((1, 1, 128), dtype=np.float32),
            "proposed_class": np.asarray([0], dtype=np.int64),
        })[0][0]
    args.output.write_text(json.dumps({
        "feature_mode": "fine",
        "features": features.reshape(-1).tolist(),
        "class_logits": np.asarray(logits).reshape(-1).tolist(),
    }))


if __name__ == "__main__":
    main()
