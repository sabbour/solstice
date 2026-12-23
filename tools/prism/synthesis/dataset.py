"""Generate and verify labeled blank-based PRISM data outside Git."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import glob
import hashlib
import json
import os
import shutil
import time

import numpy as np

import lab


def digest(data):
    return hashlib.sha256(data).hexdigest()


def write_json(path, value):
    temporary = path + ".tmp"
    with open(temporary, "w") as f:
        json.dump(value, f, indent=2)
    os.replace(temporary, path)


def metadata():
    with open(lab.PROBE, "rb") as f:
        probe = hashlib.file_digest(f, "sha256").hexdigest()
    return dict(version=lab.FEATURE_VERSION, seed=68, rate=lab.RATE, frames=lab.MAX_FRAMES,
                feature_frames=lab.FEATURE_FRAMES, feature_bands=lab.FEATURE_BANDS,
                feature_hop=lab.FEATURE_HOP, feature_window=lab.FEATURE_WINDOW,
                probe_sha256=probe, control_map=lab.control_map(), assets="built-in wavetables and noise",
                feature_layout="channels,frames,bands", note_grid="packed uint8, frames,16 bytes")


def render(renderer, theta, notes, frames):
    audio = lab.render_theta(renderer, theta, notes, frames)
    if audio.shape != (frames, 2) or not np.isfinite(audio).all():
        raise ValueError("invalid native render")
    if np.max(np.abs(audio)) <= 1e-4:
        raise ValueError("silent native render")
    return audio


def example(renderer, seed, index, verify):
    for attempt in range(10):
        theta = lab.instrument(seed, index) if attempt == 0 else lab.instrument(seed + attempt, index)
        phrases = [lab.phrase(seed, index, variant) for variant in (0, 1)]
        if phrases[0] == phrases[1]:
            continue
        audio = []
        try:
            for notes in phrases:
                audio.append(render(renderer, theta, notes, lab.clip_frames(notes)))
        except (RuntimeError, ValueError):
            if attempt == 9:
                raise
            continue
        if verify:
            for notes, original in zip(phrases, audio):
                replay = render(renderer, theta, notes, len(original))
                if not np.array_equal(original, replay):
                    raise ValueError("native replay differs for instrument %d" % index)
        rows = []
        for variant, (notes, samples) in enumerate(zip(phrases, audio)):
            bands, grid, valid = lab.features(samples, notes)
            rows.append(dict(variant=variant, notes=notes, frames=valid, bands=bands, grid=grid,
                                 replayed=verify, draw_seed=seed + attempt,
                             audio_sha256=digest(samples.astype(np.float32).tobytes())))
        return theta, rows
    raise ValueError("could not generate two phrases for instrument %d" % index)


def shard_path(output, shard):
    return os.path.join(output, "%05d" % shard)


def generate(args):
    os.makedirs(args.output, exist_ok=True)
    free = shutil.disk_usage(args.output).free
    if free < args.min_free_gb * 1024 ** 3:
        raise RuntimeError("free disk below requested reserve: %.2f GB" % (free / 1024 ** 3))
    manifest_path = os.path.join(args.output, "manifest.json")
    meta = metadata()
    meta["seed"] = args.seed
    if os.path.exists(manifest_path):
        with open(manifest_path) as f:
            previous = json.load(f)
        if previous != meta:
            raise ValueError("dataset manifest changed; use a new output folder")
    else:
        write_json(manifest_path, meta)
    renderer = lab.Renderer(workers=args.workers)
    started = time.monotonic()
    completed = 0
    generated = 0
    try:
        for shard in range((args.count + args.shard_size - 1) // args.shard_size):
            prefix = shard_path(args.output, shard)
            if os.path.exists(prefix + ".npz") and os.path.exists(prefix + ".json"):
                completed += min(args.shard_size, args.count - shard * args.shard_size) * 2
                continue
            instruments = []
            bands, grids, frames, ids, phrases = [], [], [], [], []
            indexes = range(shard * args.shard_size, min(args.count, (shard + 1) * args.shard_size))
            with ThreadPoolExecutor(max_workers=args.workers) as pool:
                examples = pool.map(lambda index: example(renderer, args.seed, index, args.verify), indexes)
                examples = list(examples)
            for index, (theta, rows) in zip(indexes, examples):
                values, switches = lab.encode_controls(theta)
                instruments.append(dict(index=index, theta=theta, ops=lab.ops_from(theta),
                                        continuous=values.tolist(), switches=switches.tolist(),
                                        active=lab.active_controls(theta),
                                        draw_seed=rows[0]["draw_seed"],
                                        phrases=[dict(variant=r["variant"], notes=r["notes"],
                                                      frames=r["frames"], replayed=r["replayed"],
                                                      audio_sha256=r["audio_sha256"])
                                                 for r in rows]))
                for row in rows:
                    bands.append(row["bands"])
                    grids.append(row["grid"])
                    frames.append(row["frames"])
                    ids.append(index)
                    phrases.append(row["variant"])
                completed += 2
                generated += 2
                if completed % 20 == 0:
                    print(json.dumps(progress(args.output, started, completed, generated)), flush=True)
            temporary = prefix + ".tmp"
            np.savez(temporary, bands=np.asarray(bands), grids=np.asarray(grids),
                     frames=np.asarray(frames, dtype=np.int32), instruments=np.asarray(ids, dtype=np.int32),
                     phrases=np.asarray(phrases, dtype=np.uint8))
            os.replace(temporary + ".npz", prefix + ".npz")
            write_json(prefix + ".json", instruments)
    finally:
        renderer.close()
    return progress(args.output, started, completed, generated)


def progress(output, started, completed, generated=None):
    files = [os.path.join(output, n) for n in os.listdir(output) if n.endswith(".npz")]
    size = sum(os.path.getsize(path) for path in files)
    elapsed = time.monotonic() - started
    return dict(clips=completed, new_clips=completed if generated is None else generated,
                elapsed=elapsed, clips_per_second=(completed if generated is None else generated)
                / max(elapsed, 1e-9),
                bytes=size, free_bytes=shutil.disk_usage(output).free)


def instrument_split(count, seed, validation=2500):
    ids = np.random.default_rng(seed).permutation(count).tolist()
    validation = min(validation, max(1, count // 10))
    return dict(train=ids[validation:], validation=ids[:validation])


def split(output, count, validation=2500):
    with open(os.path.join(output, "manifest.json")) as f:
        meta = json.load(f)
    return instrument_split(count, meta["seed"], validation)


def verify(output, count):
    manifest = os.path.join(output, "manifest.json")
    with open(manifest) as f:
        meta = json.load(f)
    if meta["version"] != lab.FEATURE_VERSION:
        raise ValueError("feature version mismatch")
    found = {}
    replayed = 0
    for path in sorted(glob.glob(os.path.join(output, "[0-9]*.json"))):
        prefix = os.path.splitext(path)[0]
        if not os.path.exists(prefix + ".npz"):
            continue
        with open(prefix + ".json") as f:
            instruments = json.load(f)
        with np.load(prefix + ".npz") as data:
            for row in instruments:
                index = row["index"]
                if index >= count or index in found:
                    raise ValueError("duplicate or out-of-range instrument")
                if row["ops"] != lab.ops_from(row["theta"]):
                    raise ValueError("recipe does not match its edits")
                if len(row["phrases"]) != 2 or row["phrases"][0]["notes"] == row["phrases"][1]["notes"]:
                    raise ValueError("two distinct phrases required")
                for phrase in row["phrases"]:
                    replayed += bool(phrase.get("replayed"))
                    positions = np.flatnonzero((data["instruments"] == index) &
                                               (data["phrases"] == phrase["variant"]))
                    if len(positions) != 1:
                        raise ValueError("phrase missing or duplicated")
                    pos = positions[0]
                    if data["bands"][pos].shape != (2, 400, 128) or data["bands"][pos].dtype != np.float16:
                        raise ValueError("feature shape or type mismatch")
                    if not np.isfinite(data["bands"][pos]).all():
                        raise ValueError("nonfinite feature")
                    if data["frames"][pos] != phrase["frames"]:
                        raise ValueError("valid frame mismatch")
                    if not np.array_equal(np.unpackbits(data["grids"][pos], axis=1),
                                          lab.note_grid(phrase["notes"])):
                        raise ValueError("note grid mismatch")
                found[index] = row
    if len(found) != count:
        raise ValueError("expected %d instruments, found %d" % (count, len(found)))
    return dict(instruments=count, clips=count * 2, replayed=replayed, split=split(output, count))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default=os.path.join(lab.LAB, "flow-data"))
    parser.add_argument("--count", type=int, default=100, help="number of instruments, two clips each")
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--workers", type=int, default=8)
    parser.add_argument("--shard-size", type=int, default=100)
    parser.add_argument("--min-free-gb", type=float, default=2)
    parser.add_argument("--verify", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if args.count <= 0 or args.shard_size <= 0 or args.workers <= 0:
        parser.error("count, shard size and workers must be positive")
    if args.check:
        result = verify(args.output, args.count)
        print(json.dumps(result), flush=True)
        if os.path.exists(os.path.join(args.output, "verification.json")):
            write_json(os.path.join(args.output, "verification.json"), result)
    else:
        print(json.dumps(generate(args)), flush=True)
        if args.verify:
            result = verify(args.output, args.count)
            write_json(os.path.join(args.output, "verification.json"), result)
            print(json.dumps(result), flush=True)


if __name__ == "__main__":
    main()
