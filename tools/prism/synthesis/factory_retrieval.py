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


def attack_vector(features, notes):
    """Keep the first two 100 ms stereo frames of each distinct strike."""
    starts = [round(start * 10) for start, _ in strikes(notes)]
    if not starts or max(starts) + 1 >= len(features):
        raise ValueError("need two feature frames per strike")
    frames = features[np.array(starts)[:, None] + [0, 1]]
    vector = frames.mean(axis=0, dtype=np.float64).ravel()
    return np.maximum(vector - vector.max(), -10)


def fit_metric(rows, vectors, held_out):
    """Estimate within-preset variation without using the query identities."""
    keys, counts = np.unique(rows, return_counts=True)
    if np.any(counts != 9):
        raise ValueError("expected nine performances per preset")
    gallery = np.asarray(vectors)[np.argsort(rows)].reshape(len(keys), 9, -1)
    centers = gallery.mean(axis=1)
    train = ~np.isin(keys, held_out)
    if not train.any():
        raise ValueError("no training presets remain")
    residual = (gallery[train] - centers[train, None]).reshape(-1, centers.shape[1])
    scatter = residual.T @ residual
    # A ridge keeps quiet or redundant bands from dominating the distance.
    ridge = .1 * np.trace(scatter) / len(scatter)
    if not np.isfinite(ridge) or ridge <= 0:
        raise ValueError("invalid within-preset variation")
    factor = np.linalg.cholesky(scatter + ridge * np.eye(len(scatter)))
    return keys, centers, centers[train].mean(axis=0), factor


def metric_rank(metric, target):
    keys, centers, mean, factor = metric
    vectors = np.vstack((target, centers)) - mean

    def order(x):
        similarity = (x[1:] @ x[0]) / np.maximum(np.linalg.norm(x[1:], axis=1), 1e-12)
        return keys[np.argsort(-similarity, kind="stable")].tolist()

    return order(vectors), order(np.linalg.solve(factor, vectors.T).T)


def cache_rows(folder, ids):
    for path in sorted(folder.glob("*.npz")):
        meta = json.loads(path.with_suffix(".json").read_text())
        with np.load(path) as shard:
            features = shard["features"]
        if features.shape != (len(meta), 40, 2, 64):
            raise ValueError("incompatible feature shard: " + path.name)
        for row, feature in zip(meta, features):
            key = row["original_sha256"]
            if key in ids and not row["changes"] and not row["asset"]:
                yield ids[key], row, feature


def load_index(folder, ids, metric_vectors=None):
    manifest = json.loads((folder / "manifest.json").read_text())
    if (manifest["version"], manifest["rate"], manifest["feature_hop"], manifest["bands"]) != (
            "factory-stereo-logmel-64-v2", lab.RATE, 4800, 64):
        raise ValueError("expected the 64-band Factory v2 cache")
    rows, vectors = [], []
    seen = set()
    patterns = data.base_notes()
    for key, row, feature in cache_rows(folder, ids):
        variant = row["variant"]
        if not 0 <= variant < 9:
            continue
        rows.append(key)
        vectors.append(describe(feature, row["notes"]))
        if metric_vectors is not None:
            if (key, variant) in seen or (row["notes"], row["velocity"]) != patterns[variant]:
                raise ValueError("duplicate or unexpected gallery performance")
            seen.add((key, variant))
            metric_vectors.append(attack_vector(feature, row["notes"]))
    if set(rows) != set(ids.values()):
        raise ValueError("missing eligible presets in the feature cache")
    return np.array(rows), np.stack(vectors), manifest["probe_sha256"]


def ranked(rows, vectors, target):
    distance = np.sum((vectors - target) ** 2, axis=1)
    return list(dict.fromkeys(rows[np.argsort(distance, kind="stable")].tolist()))


def cached_recall(folder, ids, index, metric_vectors, held_out):
    """Check separate identities and performances on the original cache engine."""
    rows, vectors, _ = index
    available = np.setdiff1d(rows, held_out)
    # Every twelfth remaining identity was used to choose the strike window.
    extra = np.setdiff1d(available, available[::12])[::5].tolist()
    metric = fit_metric(rows, metric_vectors, held_out + extra)
    pending = {(k, variant) for k in extra for variant in (9, 10, 11)}
    results = []
    for key, row, feature in cache_rows(folder, ids):
        variant = row["variant"]
        if (key, variant) not in pending:
            continue
        pending.remove((key, variant))
        base = ranked(rows, vectors, describe(feature, row["notes"]))
        raw, learned = metric_rank(metric, attack_vector(feature, row["notes"]))
        results.append(dict(truth=key, variant=variant, feature_rank=base.index(key)+1,
                            centroid_rank=raw.index(key)+1, learned_rank=learned.index(key)+1))
    if pending:
        raise ValueError("missing cached query performances")
    return results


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


def evaluate(index, paths, renderer, reference, notes, logits, velocity=100, learned=None):
    classifier, features = compare(index, reference, notes, logits)
    arms = dict(classifier4=classifier[:4], feature4=features[:4])
    if learned is None:
        arms["feature16"] = features[:16]
    else:
        arms["learned4"] = learned[:4]
    shape = note_shape(reference, notes)
    scores = {}
    for key in dict.fromkeys(k for keys in arms.values() for k in keys):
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


def recall(index, paths, renderer, count, replay_count, metric_vectors=None):
    if not 0 <= replay_count <= count <= len(paths):
        raise ValueError("expected replay count <= known queries <= library size")
    if not count:
        return []
    held_out = [sorted(paths)[k] for k in np.linspace(0, len(paths)-1, count, dtype=int)]
    metric = fit_metric(index[0], metric_vectors, held_out) if metric_vectors is not None else None
    model = joint.session(MODEL / "model.onnx", threads=1)
    notes = [[55, .1, .55], [67, .65, 1.1], [62, 1.2, 1.8], [64, 1.95, 2.7]]
    rows = []
    for position, key in enumerate(held_out):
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
        learned = None
        if metric is not None:
            vector = attack_vector(data.pooled(reference, 64, 4800, 1200), notes)
            raw, learned = metric_rank(metric, vector)
            row.update(centroid_rank=raw.index(key)+1, learned_rank=learned.index(key)+1)
        if position < replay_count:
            fit = evaluate(index, paths, renderer, reference, notes, logits, velocity=92, learned=learned)
            row["fit"] = fit
            row["reopened"] = replay(paths, renderer, key, fit["results"])
        rows.append(row)
    return rows


def run(args):
    if args.output.exists():
        raise FileExistsError(args.output)
    if args.metric and (args.clips or not args.known):
        raise ValueError("the metric comparison needs known queries without song clips")
    labels = joint.factory_labels(MODEL)
    ids = {row["sha256"]: int(key) for key, row in labels.items()}
    paths = {}
    for path in data.preset_paths(args.presets.resolve()):
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if digest in ids:
            paths[ids[digest]] = path
    if set(paths) != set(ids.values()):
        raise ValueError("install all labeled presets for the equal-library comparison")
    metric_vectors = [] if args.metric else None
    index = load_index(args.cache, ids, metric_vectors)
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
        report["recall"] = recall(index, paths, renderer, args.known, args.replay, metric_vectors)
    if args.metric:
        held_out = [row["truth"] for row in report["recall"]]
        report["cached_recall"] = cached_recall(args.cache, ids, index, metric_vectors, held_out)
    with args.output.open("x") as output:
        json.dump(report, output, allow_nan=False, indent=2)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cache", "presets", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--known", type=int, default=32)
    parser.add_argument("--replay", type=int, default=0)
    parser.add_argument("--metric", action="store_true", help="fit a distance outside the known query identities")
    parser.add_argument("--notes", default="large-keys.json")
    parser.add_argument("clips", type=Path, nargs="*")
    run(parser.parse_args())
