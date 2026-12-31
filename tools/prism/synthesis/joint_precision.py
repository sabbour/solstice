"""Compare model starts on the same native waveform pilot renders."""
import argparse
from contextlib import closing
import json
from pathlib import Path

import numpy as np

import factory_dataset as factory
import lab
import objectives
import scratch_dataset as dataset
import scratch_model


def scratch_ops(values):
    ops = []
    effects = {4: "Chorus", 5: "SimpleDelay", 8: "RoomReverb"}
    for name, value in values.items():
        if name.startswith("route:enabled:"):
            continue
        if "->" in name:
            if int(values["route:enabled:" + name]):
                ops.append(["route", *name.split("->"), lab.fmt(value)])
        elif name == "Source 1 Wavetable Asset":
            ops.extend([["wavetable", 1, value], ["param", "Source 1 Wavetable Morph", "1.0"]])
        elif name.startswith("Source ") and name.endswith(" Type"):
            ops.insert(0, ["source", int(name.split()[1]), {0: "Wavetable", 2: "Noise"}[int(value)]])
        elif name.startswith("Effect ") and name.endswith(" Type"):
            ops.insert(0, ["effect", int(name.split()[1]), effects[int(value)]])
        else:
            ops.append(["param", name, lab.fmt(value)])
    return ops


def distances(reference, candidate):
    # The shared metric caches by array identity. Probe buffers expire after each comparison.
    objectives._gain.clear()
    objectives._memo.clear()
    aligned, _, _ = objectives.align(reference, candidate)
    ratios = []
    for n in (512, 1024, 2048):
        for a, b in zip(reference.T, aligned.T):
            x = objectives.stft(a, n, n // 4)
            y = objectives.stft(b, n, n // 4)
            ratios.append(np.sqrt(((x - y) ** 2).sum() / max((x ** 2).sum(), 1e-12)))
    return [float(np.mean(ratios)), float(objectives.mel_loss(reference, candidate))]


def session(path, threads=2):
    import onnxruntime as ort

    options = ort.SessionOptions()
    options.intra_op_num_threads = threads
    return ort.InferenceSession(str(path), options, providers=["CPUExecutionProvider"])


def benchmark(args):
    models = Path(__file__).resolve().parents[1]
    dataset.check_holdout(args.pilot, part="pilot")
    probe = dataset.digest(Path(lab.PROBE).read_bytes())
    if dataset.read_json(args.pilot / "render-contract.json")["probe_sha256"] != probe:
        raise ValueError("pilot probe differs")
    labels = factory_labels(models)
    previous = factory_labels(args.previous)
    if len(labels) != 1042 or any(previous.get(k) != v for k, v in labels.items()):
        raise ValueError("Factory class identities differ")
    paths = {dataset.digest(p.read_bytes()): p for p in factory.preset_paths(args.presets)}
    ids = sorted(map(int, labels))
    presets = [paths[labels[str(i)]["sha256"]] for i in ids]
    files = {"factory_old": args.previous / "model.onnx", "factory_new": models / "model.onnx",
             "scratch_7500": models / "scratch-model.onnx", "scratch_1": args.epoch1,
             "scratch_8": args.epoch8}
    sessions = {name: session(path) for name, path in files.items()}
    contract = scratch_model.vocabulary()
    rows = dataset.read_json(args.pilot / "documents" / "006000.json.gz")
    if [row["patch"] for row in rows] != list(range(600000, 600060)):
        raise ValueError("expected the complete waveform development pilot")
    report = {"models": {k: dataset.digest(p.read_bytes()) for k, p in files.items()},
              "probe": probe, "rows": []}
    with closing(lab.Renderer(1)) as renderer:
        dataset.require_seed_capability(renderer)
        for row in rows[:args.patches]:
            for plan in row["plans"]:
                def render(ops, preset=None):
                    return renderer.render(ops, plan["notes"], plan["frames"], preset=preset,
                                           velocity=plan["velocity"], seed=plan["seed"])

                ref = render(row["ops"])
                if dataset.digest(ref.astype("<f4").tobytes()) != plan["audio_sha256"]:
                    raise ValueError("reference replay differs")
                features = factory.pooled(ref, 128, 960, 2048)[None].astype(np.float32)
                result = {}
                factory_scores = {}
                for name, model in sessions.items():
                    if name.startswith("factory"):
                        logits = model.run(["class_logits"], {
                            "features": features, "notes": np.zeros((1, 200, 128), np.float32),
                            "proposed_class": np.array([0], np.int64)})[0][0, ids]
                        if not np.isfinite(logits).all():
                            raise ValueError("nonfinite Factory prediction")
                        ranked = np.argsort(-logits, kind="stable")[:4]
                        for i in ranked:
                            if i not in factory_scores:
                                factory_scores[i] = distances(ref, render([], presets[i]))
                        scores = [factory_scores[i] for i in ranked]
                        result[name] = scores[0]
                        result[name + "_rerank"] = min(scores, key=lambda s: s[0])
                    else:
                        predictions = model.run(None, {"features": features,
                                                       "valid_frames": np.array([100], np.int64)})
                        values, _ = scratch_model.decode(*(p[0] for p in predictions), contract)
                        result[name] = distances(ref, render(scratch_ops(values)))
                report["rows"].append(dict(patch=row["patch"], family=row["family"],
                                           plan=plan["plan"], sha256=plan["audio_sha256"], scores=result))
                print(row["patch"], plan["plan"], result, flush=True)
    report["mean"] = {key: np.mean([r["scores"][key] for r in report["rows"]], axis=0).tolist()
                      for key in report["rows"][0]["scores"]}
    args.output.write_text(json.dumps(report, indent=2, allow_nan=False))
    print(report["mean"])


def factory_labels(folder):
    labels = dataset.read_json(folder / "factory-match-labels.json")
    if labels["model_sha256"] != dataset.digest((folder / "model.onnx").read_bytes()):
        raise ValueError("Factory labels do not match model")
    return labels["presets"]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("pilot", "previous", "epoch1", "epoch8", "output", "presets"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--patches", type=int, choices=range(6, 61, 6), default=60)
    benchmark(parser.parse_args())
