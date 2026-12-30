"""Report paired pilot differences with whole-patch bootstrap intervals."""
import argparse
import json
from pathlib import Path

import numpy as np

import joint_precision as joint
import scratch_dataset as dataset
import scratch_model


def bootstrap(patches_per_family, samples):
    # Use the same patch draws for all models and keep each family equally represented.
    rng = np.random.default_rng(68)
    n = patches_per_family
    draws = rng.multinomial(n, [1 / n] * n, (samples, len(dataset.WAVES)))
    return np.concatenate([np.ones((1, len(dataset.WAVES), n), dtype=int), draws])


def interval(series):
    if not np.isfinite(series[0]):
        return None
    finite = series[1:][np.isfinite(series[1:])]
    bounds = np.quantile(finite, [.025, .975]).tolist() if len(finite) else None
    return {"estimate": float(series[0]), "ci95": bounds, "defined_draws": len(finite)}


def compare(series, baseline):
    return {model: {"value": interval(values), "delta": interval(values - series[baseline])}
            for model, values in series.items()}


def waveform_stats(predictions, draws):
    # Each patch contributes three votes. The axes are true family, patch and predicted family.
    result = {family: {} for family in [*dataset.WAVES, "macro"]}
    stats = {}
    for model, choices in predictions.items():
        counts = np.eye(len(dataset.WAVES), dtype=int)[choices].sum(axis=2)
        matrix = np.einsum("dfp,fpc->dfc", draws, counts)
        correct = matrix.diagonal(axis1=1, axis2=2)
        predicted = matrix.sum(axis=1)
        precision = np.divide(correct, predicted, out=np.full(correct.shape, np.nan), where=predicted > 0)
        recall = correct / matrix.sum(axis=2)
        stats[model] = {"precision": precision, "recall": recall}
        for i, family in enumerate(dataset.WAVES):
            result[family].setdefault("counts", {})[model] = matrix[0, i].tolist()
    for key in ("precision", "recall"):
        for i, family in enumerate(dataset.WAVES):
            result[family][key] = compare({k: v[key][:, i] for k, v in stats.items()}, "scratch_7500")
        result["macro"][key] = compare({k: np.nan_to_num(v[key]).mean(axis=1)
                                        for k, v in stats.items()}, "scratch_7500")
    return result


def audio_stats(rows, draws):
    result = {family: {} for family in [*dataset.WAVES, "macro"]}
    for prefix, baseline in (("factory", "factory_new"), ("scratch", "scratch_7500")):
        metrics = {}
        for key in rows[0]["scores"]:
            if not key.startswith(prefix):
                continue
            scores = np.array([row["scores"][key] for row in rows])
            if not np.isfinite(scores).all():
                raise ValueError("nonfinite audio score")
            patches = scores.reshape(-1, len(dataset.WAVES), 3, 2).mean(axis=2)
            metrics[key] = np.einsum("dfp,pfm->dfm", draws, patches) / patches.shape[0]
        for i, name in enumerate(("spectral", "log_mel")):
            for j, family in enumerate(dataset.WAVES):
                result[family][prefix + "_" + name] = compare(
                    {k: v[:, j, i] for k, v in metrics.items()}, baseline)
            result["macro"][prefix + "_" + name] = compare(
                {k: v[:, :, i].mean(axis=1) for k, v in metrics.items()}, baseline)
    return result


def report(args):
    proof = dataset.check_holdout(args.pilot, bases=args.base, part="pilot")
    scores = dataset.read_json(args.scores)
    rows = scores["rows"]
    docs = dataset.read_json(args.pilot / "documents" / "006000.json.gz")
    expected = [(r["patch"], r["family"], p["plan"], p["audio_sha256"])
                for r in docs for p in r["plans"]]
    observed = [(r["patch"], r["family"], r["plan"], r["sha256"]) for r in rows]
    if observed != expected or len(rows) != 180 or observed != sorted(observed):
        raise ValueError("expected all 180 pilot scores in native plan order")
    bundled = Path(__file__).resolve().parents[1]
    if dataset.digest((bundled / "model.onnx").read_bytes()) != scores["models"]["factory_new"]:
        raise ValueError("Factory bundle differs")
    if scores["probe"] != dataset.read_json(args.pilot / "render-contract.json")["probe_sha256"]:
        raise ValueError("pilot probe differs")
    models = {"scratch_7500": bundled / "scratch-model.onnx",
              "scratch_1": args.epoch1, "scratch_8": args.epoch8}
    predictions = {}
    contract = scratch_model.vocabulary()
    with np.load(args.pilot / "006000.npz") as data:
        if list(zip(data["patches"], data["plans"])) != [(r["patch"], r["plan"]) for r in rows]:
            raise ValueError("pilot feature order differs")
        features = data["features"].astype(np.float32)
        valid = data["valid_frames"].sum(axis=1, dtype=np.int64)
    for name, path in models.items():
        if dataset.digest(path.read_bytes()) != scores["models"][name]:
            raise ValueError("model differs: " + name)
        session = joint.session(path)
        choices = []
        for feature, length in zip(features, valid):
            outputs = session.run(None, {"features": feature[None], "valid_frames": np.array([length])})
            values, _ = scratch_model.decode(*(v[0] for v in outputs), contract)
            choices.append(dataset.WAVES.index(values["Source 1 Wavetable Asset"]))
        predictions[name] = np.array(choices).reshape(-1, len(dataset.WAVES), 3).transpose(1, 0, 2)
    draws = bootstrap(10, 10000)
    summary = dict(proof=proof, models=scores["models"], families=dataset.WAVES,
                   waveform=waveform_stats(predictions, draws), audio=audio_stats(rows, draws))
    args.output.write_text(json.dumps(summary, indent=2, allow_nan=False))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("pilot", "scores", "epoch1", "epoch8", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--base", action="append", type=Path, default=[])
    report(parser.parse_args())
