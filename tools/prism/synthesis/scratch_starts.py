"""Fit a waveform proposal head and replay fixed Scratch starts on new notes."""
import argparse
from contextlib import closing
import json
from pathlib import Path
import time

import numpy as np

import factory_dataset
import joint_precision as joint
import lab
import scratch_dataset as data
import scratch_model
from scratch_transfer import validate_documents


ASSET = "Source 1 Wavetable Asset"
POSITION = "Source 1 Wavetable Position"


def descriptor(features):
    # Both training and query notes sustain through these frames. Ignore padded tails.
    mid = features[10:40, 0].astype(np.float64)
    if mid.shape != (30, 128) or not np.isfinite(mid).all():
        raise ValueError("invalid Scratch note features")
    level = mid.mean(axis=0)
    return np.r_[level - level.mean(), np.diff(level), mid.std(axis=0), 1.]


def fit(examples):
    features, labels = zip(*examples)
    x = np.stack(features)
    y = np.eye(len(data.WAVES))[[data.WAVES.index(wave) for wave in labels]]
    counts = y.sum(axis=0)
    if not counts.all():
        raise ValueError("training needs all six waveform families")
    # Give each family equal weight in the ridge fit.
    weighted = x.T * (len(x) / (len(counts) * (y @ counts)))
    weights = np.linalg.solve(weighted @ x + len(x) * .1 * np.eye(x.shape[1]), weighted @ y)
    return weights, dict(zip(data.WAVES, counts.astype(int).tolist()))


def training_rows(base, pulse, probe, fingerprints):
    for shard in [*range(8), 5000]:
        supplement = "pulse-v1" if shard == 5000 else None
        root = pulse if supplement else base
        prefix = root / f"{shard:06d}"
        start = shard * 100
        if not data.completed(root, prefix, "render", start, start + 100, 68, probe):
            raise ValueError("invalid native training shard: " + prefix.name)
        validate_documents(root, prefix.name, data.read_json(data.completion_path(prefix)))
        docs = data.read_json(root / "documents" / (prefix.name + ".json.gz"))
        with np.load(prefix.with_suffix(".npz")) as archive:
            features = archive["features"]
            ids = list(zip(archive["patches"], archive["plans"]))
        if ids != [(i, j) for i in range(start, start + 100) for j in range(3)] or len(features) != len(ids):
            raise ValueError("training feature identities differ")
        for index, doc in enumerate(docs):
            patch = doc["patch"]
            expected = data.split(68, patch, doc["theta"], .1, supplement)
            if doc["split"] != expected:
                raise ValueError("unexpected split for patch " + str(patch))
            if expected != "train":
                continue
            if supplement:
                data.validate_supplement_row(doc, data.SUPPLEMENTS[supplement], rendered=True)
            fingerprint = data.parameter_fingerprint(doc["ops"])
            if fingerprint in fingerprints:
                raise ValueError("duplicate training or pilot parameters")
            fingerprints.add(fingerprint)
            plans = data.plans(68, patch, "train")
            if len(doc["plans"]) != len(plans) or any(
                    doc["plans"][i].get(key) != value for i, plan in enumerate(plans) for key, value in plan.items()):
                raise ValueError("unexpected training notes")
            for i in range(3):
                yield descriptor(features[3 * index + i]), doc["theta"]["wave"]


def starts(values, scores, pins=()):
    wave = values[ASSET]
    if set(pins).intersection((ASSET, "Source 1 Wavetable", POSITION)):
        return [wave]
    ranked = [data.WAVES[i] for i in np.argsort(-scores, kind="stable")]
    return list(dict.fromkeys([wave, "pulse", *ranked]))[:3]


def operations(values, wave):
    proposal = dict(values, **{ASSET: wave})
    if wave != "scratch-morph":
        proposal.pop(POSITION, None)
    elif values[ASSET] != wave:
        proposal[POSITION] = .5
    return joint.scratch_ops(proposal)


def compare(arms, score):
    # Freeze the winners before asking for the second passage.
    fit_scores = {wave: score(0, wave) for wave in dict.fromkeys(w for waves in arms.values() for w in waves)}
    winners = {name: min(waves, key=lambda w: fit_scores[w][0]) for name, waves in arms.items()}
    replay = {wave: score(1, wave) for wave in dict.fromkeys(winners.values())}
    return {name: dict(starts=arms[name], winner=w, fit=fit_scores[w], replay=replay[w])
            for name, w in winners.items()}


def evaluate(renderer, model, contract, weights, doc, pins):
    def render(plan, ops):
        return renderer.render(ops, plan["notes"], plan["frames"], velocity=plan["velocity"], seed=plan["seed"])

    def reference(plan):
        audio = render(plan, doc["ops"])
        if data.digest(audio.astype("<f4").tobytes()) != plan["audio_sha256"]:
            raise ValueError("native reference replay differs")
        return audio

    plans = doc["plans"]
    refs = {0: reference(plans[0])}
    features = factory_dataset.pooled(refs[0], 128, 960, 2048)
    prediction = model.run(None, {"features": features[None].astype(np.float32),
                                  "valid_frames": np.array([100], np.int64)})
    values, _ = scratch_model.decode(*(p[0] for p in prediction), contract)
    calibrated = descriptor(features) @ weights
    arms = {"single": [values[ASSET]], "logits": starts(values, prediction[1][0, :6], pins),
            "trained": starts(values, calibrated, pins)}
    ops = {wave: operations(values, wave) for wave in dict.fromkeys(w for waves in arms.values() for w in waves)}

    def score(index, wave):
        if index not in refs:
            refs[index] = reference(plans[index])
        return joint.distances(refs[index], render(plans[index], ops[wave]))

    return dict(patch=doc["patch"], truth=doc["theta"]["wave"], predicted=data.WAVES[calibrated.argmax()],
                arms=compare(arms, score))


def run(args):
    import onnxruntime as ort

    start = time.monotonic()
    probe = data.file_digest(Path(lab.PROBE))
    data.check_holdout(args.pilot, part="pilot")
    if data.read_json(args.pilot / "render-contract.json")["probe_sha256"] != probe:
        raise ValueError("pilot probe differs")
    docs = data.read_json(args.pilot / "documents" / "006000.json.gz")
    fingerprints = {doc["parameter_fingerprint"] for doc in docs}
    weights, counts = fit(training_rows(args.base, args.pulse, probe, fingerprints))
    args.output.mkdir(parents=True, exist_ok=False)
    np.save(args.output / "weights.npy", weights)
    print("training rows", counts, flush=True)
    options = ort.SessionOptions()
    options.intra_op_num_threads = options.inter_op_num_threads = 1
    path = Path(__file__).resolve().parents[1] / "scratch-model.onnx"
    model = ort.InferenceSession(str(path), options, providers=["CPUExecutionProvider"])
    contract = scratch_model.vocabulary()
    rows = []
    report = dict(probe=probe, model=data.file_digest(path), training=counts, pins=args.pin, rows=rows)
    with closing(lab.Renderer(1)) as renderer:
        data.require_seed_capability(renderer)
        for doc in docs[:args.patches]:
            if time.monotonic() - start >= args.seconds:
                break
            row = evaluate(renderer, model, contract, weights, doc, args.pin)
            rows.append(row)
            report.update(seconds=time.monotonic() - start, renders=renderer.count)
            (args.output / "results.json").write_text(json.dumps(report, indent=2, allow_nan=False))
            print(row["patch"], row["truth"], row["predicted"], report["seconds"], flush=True)
    if len(rows) != args.patches:
        raise SystemExit("time budget reached before the requested pilot completed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("base", "pulse", "pilot", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--pin", action="append", default=[], choices=(ASSET, "Source 1 Wavetable", POSITION))
    parser.add_argument("--patches", type=int, choices=range(6, 61, 6), default=12)
    parser.add_argument("--seconds", type=int, default=300)
    run(parser.parse_args())
