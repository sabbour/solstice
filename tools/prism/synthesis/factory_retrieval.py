"""Compare Factory starts on local development clips with a single offline probe."""
import argparse
from contextlib import closing
import hashlib
import json
from pathlib import Path

import numpy as np

import factory_dataset as data
import joint_precision as joint
import lab
import listening


MODEL = Path(__file__).resolve().parents[1]
CENTERS = data.mel_bank(1200, 64).argmax(axis=1) * lab.RATE / 1200
TREBLE = (CENTERS >= 3000) & (CENTERS <= 8000)


def strikes(notes):
    # Count simultaneous notes once. Keep the first 300 ms clear of the next strike.
    ends = {}
    for _, start, end in notes:
        ends[start] = max(end, ends.get(start, 0))
    starts = sorted(ends)
    for start, following in zip(starts, starts[1:] + [4.]):
        stop = min(ends[start], following, start + .3)
        if stop - start >= .15:
            yield start, stop


def describe(features, notes):
    """Pool stereo log-mel magnitudes into attack and body spectra plus decay."""
    x = np.maximum(np.exp(features.astype(float)) - 1e-5, 0)
    power = np.sum(x * x, axis=1)
    windows = []
    for start, stop in strikes(notes):
        i = round(start * 10)
        j = min(40, max(i + 2, round(stop * 10)))
        if i + 1 < j:
            windows.append([power[i], power[i+1:j].mean(axis=0)])
    if not windows:
        raise ValueError("need a strike at least 150 ms long")
    levels = np.mean(windows, axis=0)
    total = levels.sum(axis=1)
    if not np.isfinite(x).all() or x.max() < 1e-5:
        raise ValueError("invalid or silent features")
    # Two slow swells in the cache start after the entire attack window.
    scale = max(total.max(), 1e-10)
    spectrum = levels / np.maximum(total[:, None], scale * 1e-8)
    # Square roots preserve quiet upper bands alongside the pitch-bearing bands.
    brightness = np.log10(spectrum[:, TREBLE].sum(axis=1) + 1e-6)
    decay = np.diff(np.log10(total / scale + 1e-6))
    return np.r_[np.sqrt(spectrum).ravel(), brightness / 3, decay / 3]


def load_index(folder, ids):
    manifest = json.loads((folder / "manifest.json").read_text())
    if (manifest["version"], manifest["rate"], manifest["feature_hop"], manifest["bands"]) != (
            "factory-stereo-logmel-64-v2", lab.RATE, 4800, 64):
        raise ValueError("expected the 64-band Factory v2 cache")
    rows, vectors = [], []
    for path in sorted(folder.glob("*.npz")):
        meta = json.loads(path.with_suffix(".json").read_text())
        with np.load(path) as shard:
            features = shard["features"]
        if features.shape != (len(meta), 40, 2, 64):
            raise ValueError("incompatible feature shard: " + path.name)
        for row, feature in zip(meta, features):
            key = row["original_sha256"]
            if key in ids and row["variant"] < 9 and not row["changes"] and not row["asset"]:
                rows.append(ids[key])
                vectors.append(describe(feature, row["notes"]))
    if set(rows) != set(ids.values()):
        raise ValueError("missing eligible presets in the feature cache")
    return np.array(rows), np.stack(vectors), manifest["probe_sha256"]


def ranked(rows, vectors, target):
    distance = np.sum((vectors - target) ** 2, axis=1)
    return list(dict.fromkeys(rows[np.argsort(distance, kind="stable")].tolist()))


def compare(index, reference, notes, logits):
    rows, vectors, _ = index
    ids = sorted(set(rows.tolist()))
    if logits.ndim != 1 or len(logits) <= ids[-1] or not np.isfinite(logits).all():
        raise ValueError("invalid class logits")
    if reference.shape[1:] != (2,) or not 0 < len(reference) <= 4 * lab.RATE:
        raise ValueError("expected at most four seconds of stereo audio")
    if not notes or any(not 0 <= start < end <= len(reference) / lab.RATE
                        or not 0 <= pitch <= 127 for pitch, start, end in notes):
        raise ValueError("invalid notes for this clip")
    classifier = sorted(ids, key=lambda k: -logits[k])
    target = describe(data.pooled(reference, 64, 4800, 1200), notes)
    features = ranked(rows, vectors, target)
    return classifier, features


def note_shape(audio, notes):
    """Measure stereo level and 3–8 kHz energy at the original strike times."""
    windows = []
    for start, stop in strikes(notes):
        clip = audio[round(start * lab.RATE):round(stop * lab.RATE)]
        frames = clip[:len(clip)//480*480].reshape(-1, 480, 2)
        level = np.mean(frames**2, axis=(1, 2))
        peak = np.argmax(level)
        decay = 10 * np.log10((level[-5:].mean() + 1e-12) / (level.max() + 1e-12))
        attack = frames[:8]
        power = np.abs(np.fft.rfft(attack * np.hanning(480)[None, :, None], axis=1))**2
        treble = 10 * np.log10((power[:, 30:81].sum() + 1e-12) / (power.sum() + 1e-12))
        windows.append([peak * 10, decay, treble])
    return np.array(windows)


def score(reference, shape, audio, notes):
    peak = float(np.abs(audio).max())
    if not np.isfinite(peak) or not 1e-8 < peak <= 1:
        return None
    spectral, mel = joint.distances(reference, audio)
    delta = note_shape(audio, notes) - shape
    attack, decay, treble = np.mean(np.abs(delta), axis=0)
    return dict(spectral=spectral, mel=mel, attack_ms=attack, decay_db=decay,
                treble_db=treble, treble_bias_db=delta[:, 2].mean(), peak=peak)


def evaluate(index, paths, renderer, reference, notes, logits, velocity=100):
    classifier, features = compare(index, reference, notes, logits)
    arms = dict(classifier4=classifier[:4], feature4=features[:4], feature16=features[:16])
    shape = note_shape(reference, notes)
    scores = {}
    for key in dict.fromkeys(classifier[:4] + features[:16]):
        audio = renderer.render([], notes, len(reference), preset=paths[key], velocity=velocity, seed=68)
        scores[key] = score(reference, shape, audio, notes)
    results = {}
    for method, keys in arms.items():
        valid = [k for k in keys if scores[k] is not None]
        if not valid:
            results[method] = None
            continue
        best = min(valid, key=lambda k: scores[k]["spectral"])
        results[method] = dict(best=best, classifier_rank=classifier.index(best)+1,
                               feature_rank=features.index(best)+1, **scores[best])
    return dict(starts=arms, scores=scores, results=results)


def replay(paths, renderer, truth, results):
    """Open unchanged copies on a new phrase after the fit winners are fixed."""
    notes = [[47, .1, .85], [59, .1, .85], [71, 1., 1.25], [66, 1.35, 2.45]]

    def play(path):
        return renderer.render([], notes, data.FRAMES, preset=path, velocity=113, seed=69)

    reference = play(paths[truth])
    if not 1e-8 < np.abs(reference).max() <= 1:
        return None
    shape = note_shape(reference, notes)
    scores = {}
    for winner in results.values():
        if winner is None or winner["best"] in scores:
            continue
        key = winner["best"]
        copy = Path(lab.LAB).resolve() / "scratch" / f"replay-{key}.equatorpreset"
        output = copy.open("xb")
        try:
            with output:
                output.write(paths[key].read_bytes())
            scores[key] = score(reference, shape, play(copy), notes)
        finally:
            copy.unlink()
    return scores


def recall(index, paths, renderer, count, replay_count):
    if not 0 <= replay_count <= count <= len(paths):
        raise ValueError("expected replay count <= known queries <= library size")
    if not count:
        return []
    model = joint.session(MODEL / "model.onnx")
    notes = [[55, .1, .55], [67, .65, 1.1], [62, 1.2, 1.8], [64, 1.95, 2.7]]
    rows = []
    for position, k in enumerate(np.linspace(0, len(paths)-1, count, dtype=int)):
        key = sorted(paths)[k]
        reference = renderer.render([], notes, data.FRAMES, preset=paths[key], velocity=92, seed=68)
        peak = np.abs(reference).max()
        if not 1e-8 < peak <= 1:
            rows.append(dict(truth=key, rejected=True))
            continue
        logits = model.run(["class_logits"], {
            "features": data.pooled(reference, 128, 960, 2048)[None].astype(np.float32),
            "notes": np.zeros((1, 200, 128), np.float32),
            "proposed_class": np.array([0], np.int64)})[0][0]
        classifier, features = compare(index, reference, notes, logits)
        row = dict(truth=key, classifier_rank=classifier.index(key)+1,
                   feature_rank=features.index(key)+1)
        if position < replay_count:
            fit = evaluate(index, paths, renderer, reference, notes, logits, velocity=92)
            row["fit"] = fit
            row["reopened"] = replay(paths, renderer, key, fit["results"])
        rows.append(row)
    return rows


def run(args):
    if args.output.exists():
        raise FileExistsError(args.output)
    labels = joint.factory_labels(MODEL)
    ids = {row["sha256"]: int(key) for key, row in labels.items()}
    paths = {}
    for path in data.preset_paths(args.presets.resolve()):
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if digest in ids:
            paths[ids[digest]] = path
    if set(paths) != set(ids.values()):
        raise ValueError("install all labeled presets for the equal-library comparison")
    index = load_index(args.cache, ids)
    report = dict(presets=len(paths), renders=len(index[0]), cache_probe=index[2], notes=args.notes,
                  probe=hashlib.sha256(Path(lab.PROBE).read_bytes()).hexdigest(), clips=[])
    with closing(lab.Renderer(1)) as renderer:
        if not renderer.capabilities().get("seed"):
            raise ValueError("the offline probe must support a fixed seed")
        for folder in args.clips:
            stems = json.loads((folder / "separation.json").read_text())["stems"]
            reference = listening.read_audio(next(s["path"] for s in stems if s["id"] == "keys"))
            notes = [[pitch, start, end] for start, end, pitch, *_ in
                     json.loads((folder / args.notes).read_text())]
            logits = np.loadtxt(folder / "logits.txt")
            result = evaluate(index, paths, renderer, reference, notes, logits)
            report["clips"].append(result)
            print(json.dumps(result["results"]), flush=True)
        report["recall"] = recall(index, paths, renderer, args.known, args.replay)
    with args.output.open("x") as output:
        json.dump(report, output, allow_nan=False, indent=2)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cache", "presets", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--known", type=int, default=32)
    parser.add_argument("--replay", type=int, default=0)
    parser.add_argument("--notes", default="large-keys.json")
    parser.add_argument("clips", type=Path, nargs="*")
    run(parser.parse_args())
