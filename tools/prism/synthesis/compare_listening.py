"""Compare PRISM checkpoints on the same held-out, separated local diagnosis clips."""
import argparse
import json
from pathlib import Path

import numpy as np
import onnxruntime as ort

import factory_dataset as data


def session(path):
    options = ort.SessionOptions()
    options.intra_op_num_threads = 2
    options.inter_op_num_threads = 1
    return ort.InferenceSession(str(path / "model.onnx"), options, providers=["CPUExecutionProvider"])


def features(labels, archive, row):
    if labels.get("feature_mode") == "fine":
        fine = archive["fine"][row].astype(np.float32)
        feature = np.full((data.feature_frames(labels["feature_hop"]), 2, labels["feature_bands"]),
                          np.log(1e-5), dtype=np.float32)
        feature[:len(fine)] = fine
        return feature
    return archive["pooled"][row].astype(np.float32)


def grid(labels, archive, row):
    packed = archive["grids"][row]
    if labels.get("feature_mode") == "fine":
        frames = data.feature_frames(labels["feature_hop"])
        return packed[np.arange(frames) * len(packed) // frames]
    return packed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--domain", type=Path, required=True)
    parser.add_argument("--v1", type=Path, required=True)
    parser.add_argument("--v2", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    results = {"preprocessing": {
        "v1": "Exact diagnosis pooled features: 40 frames, 64 bands, hop 4800, window 1200.",
        "v2": "Approximate: diagnosis fine features are centered with 175 frames; the model uses 200 frames and uncentered features. The last 25 frames are silence; no raw separated audio remains locally."
    }}
    for name, path in (("v1", args.v1), ("v2", args.v2)):
        labels = json.loads((path / "labels.json").read_text())
        allowed = sorted(int(k) for k in labels["presets"])
        model = session(path)
        ranks = {}
        for metadata in sorted(args.domain.glob("[0-9][0-9][0-9][0-9].json")):
            meta = json.loads(metadata.read_text())
            if meta.get("skipped"):
                continue
            with np.load(metadata.with_suffix(".npz")) as archive:
                for row, item in enumerate(meta["rows"]):
                    if item["part"] != "test" or item["condition"] not in ("sepbed", "seponly"):
                        continue
                    f = features(labels, archive, row)[None]
                    g = np.unpackbits(grid(labels, archive, row), axis=1).astype(np.float32)[None]
                    logits = model.run(["class_logits"], {"features": f, "notes": g,
                                       "proposed_class": np.zeros(1, dtype=np.int64)})[0][0]
                    rank = 1 + sum(logits[c] > logits[meta["cls"]] for c in allowed)
                    ranks.setdefault(item["kind"] + "/" + item["condition"], []).append(int(rank))
        results[name] = {key: dict(n=len(value), top1=float(np.mean(np.asarray(value) == 1)),
                                   top4=float(np.mean(np.asarray(value) <= 4)),
                                   median_rank=float(np.median(value))) for key, value in sorted(ranks.items())}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(results, indent=2))
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
