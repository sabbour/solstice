"""Compare two Scratch exports on frozen validation rows and fresh synthetic phrases."""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import time

import numpy as np

import factory_dataset
import joint_precision as joint
import lab
import scratch_dataset as data
import scratch_model as model
from scratch_starts import ASSET, operations


def validate(examples, sessions):
    rows = [item for item in examples if item[0]["split"] == "validation"]
    results = {name: np.zeros((6, 6), dtype=int) for name in sessions}
    for start in range(0, len(rows), 16):
        batch = rows[start:start + 16]
        features = np.stack([feature.get() for _, feature, _ in batch]).astype(np.float32)
        lengths = np.array([valid for _, _, valid in batch], np.int64)
        truth = [data.WAVES.index(row["values"][ASSET]) for row, _, _ in batch]
        for name, session in sessions.items():
            logits = session.run(["categorical_logits"], {"features": features, "valid_frames": lengths})[0]
            if not np.isfinite(logits).all():
                raise ValueError("nonfinite validation prediction")
            np.add.at(results[name], (truth, logits[:, :6].argmax(1)), 1)
    return {name: matrix.tolist() for name, matrix in results.items()}


def proposals(values, logits):
    waves = [data.WAVES[i] for i in np.argsort(-logits[:6], kind="stable")[:4]]
    if waves[0] != values[ASSET]:
        raise ValueError("waveform rank differs from decoded patch")
    single = [operations(values, waves[0])]
    for field in ("Amp Envelope Attack", "Amp Envelope Decay", "Amp Envelope Release"):
        adjusted = dict(values)
        adjusted[field] = values[field] * .5
        single.append(operations(adjusted, waves[0]))
    return {"one": single, "four": [operations(values, wave) for wave in waves]}


def render(renderer, plan, ops, **kwargs):
    audio = renderer.render(ops, plan["notes"], plan["frames"], seed=plan["seed"],
                            velocity=plan["velocity"], **kwargs)
    if audio.shape != (plan["frames"], 2) or not np.isfinite(audio).all():
        raise ValueError("invalid native audio")
    return audio


def development(renderer, per_wave):
    counts = Counter()
    for index in range(300000, 301000):
        theta = data.patch(1040, index)
        wave = theta["wave"]
        if counts[wave] == per_wave:
            continue
        fit, replay, _ = data.plans(1040, index, "validation")
        replay["notes"] = [[65, .1, .35], [69, .56, 1.28]]
        refs = [render(renderer, plan, data.operations(theta)) for plan in (fit, replay)]
        if any(peak > 1 or rms < data.MIN_NOTE_RMS
               for peak, rms in (data.audio_energy(audio, plan["notes"])
                                 for audio, plan in zip(refs, (fit, replay)))):
            continue
        counts[wave] += 1
        yield index, wave, fit, replay, refs
        if sum(counts.values()) == per_wave * len(data.WAVES):
            return
    raise ValueError("too few usable development patches")


def compare(renderer, folder, candidates, fit, replay, refs):
    scores = []
    for index, ops in enumerate(candidates):
        path = folder / f"{index}.equatorpreset"
        audio = render(renderer, fit, ops, save=path)
        peak = float(np.max(np.abs(audio)))
        if peak <= 1:
            scores.append((joint.distances(refs[0], audio), index, path, audio, peak))
    if not scores:
        return dict(winner=None, rejected=len(candidates))
    distance, index, path, fitted, peak = min(scores, key=lambda item: item[0][0])
    if not np.array_equal(fitted, render(renderer, fit, [], preset=path)):
        raise ValueError("saved winner changed on reopen")
    audio = render(renderer, replay, [], preset=path)
    return dict(winner=index, fit=distance, replay=joint.distances(refs[1], audio),
                fit_peak=peak, replay_peak=float(np.max(np.abs(audio))), rejected=len(candidates) - len(scores))


def benchmark(renderer, sessions, contract, folder, per_wave):
    for index, wave, fit, replay, refs in development(renderer, per_wave):
        features = factory_dataset.pooled(refs[0], 128, 960, 2048)
        inputs = {"features": features[None].astype(np.float32), "valid_frames": np.array([100], np.int64)}
        results = {}
        for name, session in sessions.items():
            start = time.perf_counter()
            outputs = session.run(None, inputs)
            seconds = time.perf_counter() - start
            values, _ = model.decode(*(head[0] for head in outputs), contract)
            arms = proposals(values, outputs[1][0])
            results[name] = dict(seconds=seconds, predicted=values[ASSET])
            for arm, ops in arms.items():
                with TemporaryDirectory(dir=folder) as directory:
                    results[name][arm] = compare(renderer, Path(directory), ops, fit, replay, refs)
        yield dict(patch=index, wave=wave, results=results)


def run(args):
    args.output = args.output.resolve()
    root = args.dataset / "contracts"
    contract = model.vocabulary(root / "scratch-model.json", root / "2.0.11.field-values.json")
    examples = model.rows(args.dataset, contract)
    probe = model.digest(Path(lab.PROBE))
    if {record["probe_sha256"] for record in examples.binding["shards"].values()} != {probe}:
        raise ValueError("native probe differs from training renders")
    if {row["patch"] for row, _, _ in examples}.intersection(range(300000, 301000)):
        raise ValueError("development patches overlap the supplied transfer")
    sessions, hashes = {}, {}
    for name in ("small", "large", "compact", "previous_small"):
        folder = getattr(args, name)
        if not folder:
            continue
        manifest = model.read_json(folder / "manifest.json")
        path = folder / "model.onnx"
        hashes[name] = model.digest(path)
        if (hashes[name] != manifest["model"]["sha256"] or
                any(manifest[key] != value for key, value in contract.items()) or
                manifest["checkpoint_sha256"] != model.digest(folder / "checkpoint.pt")):
            raise ValueError("model, checkpoint or contract differs: " + name)
        sessions[name] = joint.session(path)
    if args.bundled:
        path = model.VOCABULARY.with_suffix(".onnx")
        if model.vocabulary()["outputs"] != contract["outputs"]:
            raise ValueError("bundled output contract differs")
        hashes["bundled"] = model.digest(path)
        sessions["bundled"] = joint.session(path)
    args.output.mkdir(parents=True, exist_ok=False)
    report = dict(models=hashes, probe=probe, families=data.WAVES,
                  transfer=model.digest(args.dataset / "transfer.json"), validation=validate(examples, sessions))
    (args.output / "validation.json").write_text(json.dumps(report, indent=2))
    with closing(lab.Renderer(1)) as renderer, (args.output / "replay.jsonl").open("w") as stream:
        data.require_seed_capability(renderer)
        for row in benchmark(renderer, sessions, contract, args.output, args.per_wave):
            print(json.dumps(row, allow_nan=False), file=stream, flush=True)
            print(row["patch"], row["wave"], renderer.count, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("dataset", "small", "output"):
        parser.add_argument("--" + argument, type=Path, required=True)
    comparison = parser.add_mutually_exclusive_group(required=True)
    comparison.add_argument("--large", type=Path)
    comparison.add_argument("--compact", type=Path)
    parser.add_argument("--previous-small", type=Path, help="include the frozen family-mixed control")
    parser.add_argument("--bundled", action="store_true", help="include the installed pilot")
    parser.add_argument("--per-wave", type=int, choices=range(1, 51), default=6)
    run(parser.parse_args())
