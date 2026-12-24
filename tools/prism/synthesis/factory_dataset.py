"""Render factory-preset training data and local listening examples; NumPy only."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
import hashlib
import json
import os
from pathlib import Path
import re
import time
import wave

import numpy as np

import lab


FRAMES = 168000
FIELDS = ("Filter 1 Cutoff", "Filter 1 Resonance", "Amp Envelope Attack",
          "Amp Envelope Decay", "Amp Envelope Sustain", "Amp Envelope Release")
SHARD_SIZE = 10
PARAM = re.compile(r'<PARAM id="([^"]+)" value="([^"]+)"')
VERSION = "factory-stereo-logmel-64-v2"


def preset_paths(root):
    return sorted(Path(root).rglob("*.equatorpreset"),
                  key=lambda p: p.relative_to(root).as_posix().casefold())


def class_ids(paths):
    classes = {}
    for index, path in enumerate(paths):
        if path.parent.name.casefold() in ("mpe", "standard"):
            key = (path.parent.parent.name.casefold(), path.stem.casefold())
        else:
            key = path.as_posix().casefold()
        classes.setdefault(key, index)
    return [classes[(path.parent.parent.name.casefold(), path.stem.casefold())
                    if path.parent.name.casefold() in ("mpe", "standard")
                    else path.as_posix().casefold()] for path in paths]


def params(path):
    text = Path(path).read_text(encoding="utf-8", errors="replace")
    return dict(PARAM.findall(text))


def uuid(text):
    return text[:8] + "-" + text[8:12] + "-" + text[12:16] + "-" + text[16:20] + "-" + text[20:]


def assets(root):
    root = Path(root)
    out = {"wavetable": [], "sampler": []}
    for kind, pattern in (("wavetable", "*.equatorwavetable"), ("sampler", "*.roliinstrument")):
        folder = root / ("Wavetables" if kind == "wavetable" else "Samples")
        for path in sorted(folder.rglob(pattern)):
            if kind == "sampler" and "granular" in path.parts:
                continue
            with path.open("rb") as f:
                header = f.read(40)
            if len(header) != 40 or header[:4] != b"ROLI":
                continue
            ident = header[8:40].decode("ascii", errors="ignore")
            if len(ident) == 32 and all(c in "0123456789abcdefABCDEF" for c in ident):
                out[kind].append((ident if kind == "wavetable" else uuid(ident), path.stem))
    return out


@lru_cache(maxsize=1)
def mel_bank(n=1200, bands=64):
    def hz2mel(f):
        return 2595 * np.log10(1 + f / 700)
    def mel2hz(m):
        return 700 * (10 ** (m / 2595) - 1)
    edges = mel2hz(np.linspace(hz2mel(30), hz2mel(16000), bands + 2))
    freqs = np.fft.rfftfreq(n, 1 / lab.RATE)
    bank = np.zeros((bands, len(freqs)))
    for b in range(bands):
        bank[b] = np.maximum(0, np.minimum((freqs - edges[b]) / (edges[b+1] - edges[b]),
                                           (edges[b+2] - freqs) / (edges[b+2] - edges[b+1])))
    for b in range(bands):
        if bank[b].sum() == 0:
            bank[b, np.argmin(abs(freqs - edges[b+1]))] = 1
    return bank


def pooled(audio):
    if audio.ndim != 2 or audio.shape[1] != 2 or not np.isfinite(audio).all():
        raise ValueError("invalid stereo render")
    valid = min(len(audio), FRAMES)
    x = np.zeros((FRAMES, 2))
    x[:valid] = audio[:valid]
    mid, side = (x[:, 0] + x[:, 1]) / 2, (x[:, 0] - x[:, 1]) / 2
    idx = np.arange(1200)[None, :] + 480 * np.arange(400)[:, None]
    padded = np.pad(np.column_stack((mid, side)), ((0, 25000), (0, 0)))
    bank = mel_bank()
    result = []
    for channel in range(2):
        spectrum = np.abs(np.fft.rfft(padded[idx, channel] * np.hanning(1200), axis=1))
        bands = np.log(np.einsum("ij,kj->ik", spectrum, bank) + 1e-5)
        result.append(bands.reshape(40, 10, 64).mean(axis=1))
    return np.asarray(result, dtype=np.float16).transpose(1, 0, 2)


def note_grid(notes):
    grid = np.zeros((40, 128), dtype=np.uint8)
    for note in notes:
        pitch, start, end = note[:3]
        lo = max(0, int(np.ceil(start * 10)))
        hi = min(40, int(np.ceil(end * 10)))
        grid[lo:hi, int(pitch)] = 1
    return np.packbits(grid, axis=1)


def base_notes():
    notes = []
    for pitch in (48, 60, 72):
        for velocity in (48, 80, 112):
            notes.append(([[pitch, .1, 1.0]], velocity))
    notes.extend([
        ([[60, .1, .5], [64, .65, 1.05], [67, 1.2, 1.6], [72, 1.75, 2.15]], 100),
        ([[60, .1, .3], [60, .5, .7], [60, .9, 1.1], [60, 1.3, 1.5]], 100),
        ([[60, .1, 1.0], [64, .1, 1.0], [67, .1, 1.0]], 100)])
    return notes


def phrase(seed, index, variation, phrase_index):
    rng = np.random.default_rng(np.random.SeedSequence([seed, index, variation, phrase_index]))
    base = int(rng.integers(48, 73))
    notes = []
    start = .05
    for i in range(int(rng.integers(2, 6))):
        pitch = int(np.clip(base + rng.integers(-7, 8), 36, 84))
        end = min(start + float(rng.uniform(.15, .6)), 2.8)
        notes.append([pitch, round(start, 6), round(end, 6)])
        if i == 1 and rng.random() < .4:
            notes.append([min(84, pitch + 4), notes[-1][1], notes[-1][2]])
        start = end + float(rng.uniform(.05, .3))
    return notes, int(rng.choice([48, 80, 112]))


def variation(path, seed, index, variant, catalog):
    rng = np.random.default_rng(np.random.SeedSequence([seed, index, variant]))
    fields = params(path)
    available = [field for field in FIELDS if field in fields]
    if float(fields.get("Filter 1 Enabled", "0")) == 0:
        available = [field for field in available if not field.startswith("Filter")]
    ops, changes = [], {}
    for field in (rng.choice(available, size=min(len(available), int(rng.integers(1, 4))), replace=False)
                  if available else []):
        original = float(fields[field])
        delta = float(rng.uniform(-.2, .2))
        value = float(np.clip(original + delta, 0, 1))
        actual = value - original
        if abs(actual) > 1e-8:
            ops.append(["param", field, "%.7f" % value])
            changes[field] = actual
    asset = None
    if variant % 2 == 0:
        slots = []
        for slot in range(1, 7):
            if float(fields.get("Source %d Enabled" % slot, "0")) > 0:
                kind = fields.get("Source %d Type" % slot)
                if kind is not None and float(kind) in (0, 1):
                    slots.append((slot, "wavetable" if float(kind) == 0 else "sampler"))
        if slots:
            slot, kind = slots[int(rng.integers(len(slots)))]
            if catalog[kind]:
                ident, name = catalog[kind][int(rng.integers(len(catalog[kind])))]
                if kind == "wavetable":
                    ops.append(["wavetable", slot, ident])
                else:
                    ops.append(["sampler", slot, ident, name])
                asset = [slot, kind, ident, name]
    return ops, changes, asset


def masks(path):
    fields = params(path)
    controls = [field in fields and (not field.startswith("Filter") or
                float(fields.get("Filter 1 Enabled", "0")) > 0) for field in FIELDS]
    slots = []
    for slot in range(1, 7):
        kind = fields.get("Source %d Type" % slot)
        if float(fields.get("Source %d Enabled" % slot, "0")) > 0 and kind is not None and float(kind) in (0, 1):
            slots.append(slot)
    return controls, slots


def render(renderer, path, notes, velocity, ops=None):
    audio = lab.render_preset(renderer, path, notes, FRAMES, velocity, ops)
    if audio.shape != (FRAMES, 2) or not np.isfinite(audio).all() or np.max(np.abs(audio)) <= 1e-5:
        raise ValueError("silent render" if audio.shape == (FRAMES, 2) and np.isfinite(audio).all()
                         else "invalid render")
    return audio


def playable(renderer, path):
    audible = set()
    failure = None
    for pitch in (48, 60, 72):
        try:
            render(renderer, path, [[pitch, .1, .7]], 80)
            audible.add(pitch)
        except RuntimeError as error:
            return set(), error
        except ValueError as error:
            failure = error
    if not audible:
        for pitch in range(36, 85):
            if pitch in (48, 60, 72):
                continue
            try:
                render(renderer, path, [[pitch, .1, .7]], 80)
                audible.add(pitch)
                break
            except RuntimeError as error:
                return set(), error
            except ValueError as error:
                failure = error
    return audible, failure


def move_notes(notes, audible):
    if not audible or len(audible) == 3:
        return notes
    return [[min(audible, key=lambda p: abs(p - n[0])), n[1], n[2]] for n in notes]


def examples(renderer, path, variant, notes, velocity, ops, changes, asset, index, verify=False):
    audio = render(renderer, path, notes, velocity, ops)
    if verify:
        replay = render(renderer, path, notes, velocity, ops)
        if not np.array_equal(audio, replay):
            raise ValueError("native replay differs for preset %d variation %d" % (index, variant))
    return dict(preset=index, variant=variant, notes=notes, velocity=velocity, changes=changes,
                asset=asset, features=pooled(audio), grid=note_grid(notes),
                audio_sha256=hashlib.sha256(audio.astype(np.float32).tobytes()).hexdigest(),
                replayed=verify)


def write_wav(path, audio):
    audio = np.asarray(audio, dtype=np.float32)
    audio = np.clip(audio, -1, 1)
    with wave.open(str(path), "wb") as f:
        f.setnchannels(2)
        f.setsampwidth(2)
        f.setframerate(lab.RATE)
        f.writeframes((audio * 32767).astype("<i2").tobytes())


def listening_examples(args):
    from index import read_index
    rows = [row for row in read_index(args.index).values() if "features" in row]
    preferred = ("90s Chord", "Abyss Pad", "Clean EDM Pluck", "Bass Pluck 5th", "Big Trance Stack")
    selected = [next((r for r in rows if r["name"] == n), None) for n in preferred]
    selected = [r for r in selected if r]
    for row in rows:
        if len(selected) >= 5:
            break
        if row["name"] not in {r["name"] for r in selected}:
            selected.append(row)
    if len(selected) < 5:
        raise ValueError("need five playable factory presets")
    renderer = lab.Renderer(workers=args.workers)
    output = Path(args.output)
    output.mkdir(parents=True, exist_ok=True)
    notes = [[60, .1, .7], [64, .9, 1.5], [67, 1.7, 2.3]]
    lines = ["Factory-preset training examples", "Notes: " + json.dumps(notes), "Velocity: 100"]
    try:
        for i, row in enumerate(selected):
            base = render(renderer, row["path"], notes, 100)
            write_wav(output / ("%02d-base.wav" % (2*i+1)), base)
            lines.append("%02d-base.wav: %s" % (2*i+1, row["name"]))
            for field, value in (("Amp Envelope Release", "0.25"), ("Amp Envelope Attack", "0.15"),
                                 ("Source 1 Level", "0.35")):
                try:
                    changed = render(renderer, row["path"], notes, 100, [["param", field, value]])
                except (RuntimeError, ValueError):
                    continue
                if np.max(np.abs(base - changed)) > 1e-5:
                    break
            else:
                raise ValueError("variation did not change " + row["name"])
            write_wav(output / ("%02d-variation.wav" % (2*i+2)), changed)
            lines.append("%02d-variation.wav: %s; %s = %s" % (2*i+2, row["name"], field, value))
    finally:
        renderer.close()
    (output / "examples.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines), flush=True)


def generate(args):
    paths = preset_paths(args.preset_root)
    if not paths:
        raise ValueError("no factory presets found")
    classes = class_ids(paths)
    targets = set(args.preset_index)
    if any(index < 0 or index >= len(paths) for index in targets):
        raise ValueError("preset index outside the factory list")
    catalog = assets(args.asset_root)
    os.makedirs(args.output, exist_ok=True)
    skipped_report = Path(args.output) / "skipped.json"
    if not skipped_report.exists():
        write_json(skipped_report, dict(count=0, presets=[]))
    manifest = Path(args.output) / "manifest.json"
    meta = dict(version=VERSION, seed=args.seed, preset_root=str(Path(args.preset_root).resolve()),
                asset_root=str(Path(args.asset_root).resolve()), shard_size=SHARD_SIZE,
                frames=FRAMES, rate=lab.RATE, bands=64, feature_frames=40,
                feature_hop=4800, controls=list(FIELDS), count=len(paths),
                class_count=len(set(classes)), duplicate_names=len(paths)-len(set(classes)))
    if Path(lab.PROBE).exists():
        with open(lab.PROBE, "rb") as f:
            meta["probe_sha256"] = hashlib.file_digest(f, "sha256").hexdigest()
    if manifest.exists():
        previous = json.loads(manifest.read_text())
        if previous != meta:
            previous.setdefault("class_count", meta["class_count"])
            previous.setdefault("duplicate_names", meta["duplicate_names"])
            if previous.get("version") == "factory-stereo-logmel-64-v1":
                previous["version"] = VERSION
            if previous != meta:
                raise ValueError("dataset manifest changed; use a new output folder")
            write_json(manifest, meta)
    else:
        write_json(manifest, meta)
    renderer = lab.Renderer(workers=args.workers)
    started = time.monotonic()
    produced = 0
    try:
        shards = (sorted({index // SHARD_SIZE for index in targets}) if targets else
                  range(args.shard_start, min(args.shard_end, (len(paths)+SHARD_SIZE-1)//SHARD_SIZE)))
        for shard in shards:
            prefix = Path(args.output) / ("%04d" % shard)
            rows, features, grids = [], [], []
            if prefix.with_suffix(".npz").exists() and prefix.with_suffix(".json").exists():
                if not targets:
                    continue
                rows = json.loads(prefix.with_suffix(".json").read_text())
                with np.load(prefix.with_suffix(".npz")) as previous:
                    features = list(previous["features"])
                    grids = list(previous["grids"])
            skipped = 0
            for index in range(shard*SHARD_SIZE, min(len(paths), (shard+1)*SHARD_SIZE)):
                if targets and index not in targets:
                    continue
                if targets and any(row["preset"] == index for row in rows):
                    continue
                path = paths[index]
                original = hashlib.sha256(path.read_bytes()).hexdigest()
                controls, slots = masks(path)
                audible, failure = playable(renderer, path)
                if not audible:
                    skip(args.output, index, path, failure)
                    skipped += 1
                    continue
                jobs = [(v, move_notes(notes, audible), velocity, [], {}, None)
                        for v, (notes, velocity) in enumerate(base_notes())]
                for variant in range(30):
                    ops, changes, asset = variation(path, args.seed, index, variant, catalog)
                    for p in range(2):
                        notes, velocity = phrase(args.seed, index, variant, p)
                        jobs.append((12 + variant*2 + p, notes, velocity, ops, changes, asset))
                with ThreadPoolExecutor(max_workers=args.workers) as pool:
                    futures = [pool.submit(examples, renderer, path, *j, index, args.verify) for j in jobs]
                    results = []
                    for job, future in zip(jobs, futures):
                        try:
                            results.append(future.result())
                        except (RuntimeError, ValueError) as error:
                            log_error(args.output, index, path, job[0], error)
                            if job[0] < 12:
                                continue
                            if str(error) == "silent render" and len(audible) < 3:
                                moved = move_notes(job[1], audible)
                                if moved != job[1]:
                                    try:
                                        results.append(examples(renderer, path, job[0], moved, job[2],
                                                                job[3], job[4], job[5], index, args.verify))
                                        continue
                                    except (RuntimeError, ValueError) as moved_error:
                                        log_error(args.output, index, path, job[0], moved_error)
                            clean = [op for op in job[3] if op[0] == "param"]
                            if not clean:
                                continue
                            try:
                                results.append(examples(renderer, path, job[0], job[1], job[2],
                                                        clean, job[4], None, index, args.verify))
                            except (RuntimeError, ValueError) as clean_error:
                                log_error(args.output, index, path, job[0], clean_error)
                                continue
                for result in results:
                    features.append(result.pop("features"))
                    grids.append(result.pop("grid"))
                    result.update(original_sha256=original, preset_name=path.stem,
                                  validation=12+24*2 <= result["variant"] < 72,
                                  controls=controls, slots=slots, class_id=classes[index])
                    rows.append(result)
            temporary = str(prefix) + ".tmp"
            np.savez(temporary, features=np.asarray(features), grids=np.asarray(grids))
            os.replace(temporary + ".npz", str(prefix) + ".npz")
            write_json(str(prefix) + ".json", rows)
            produced += len(rows)
            print(json.dumps(dict(shard=shard, clips=len(rows), elapsed=time.monotonic()-started,
                                  clips_per_second=produced/max(time.monotonic()-started, 1e-9),
                                  bytes=os.path.getsize(str(prefix)+".npz"), skipped=skipped)), flush=True)
    finally:
        renderer.close()


def write_json(path, value):
    path = str(path)
    with open(path + ".tmp", "w") as f:
        json.dump(value, f)
    os.replace(path + ".tmp", path)


def log_error(output, index, path, variant, error):
    with open(Path(output) / "errors.jsonl", "a") as f:
        f.write(json.dumps(dict(preset=index, path=str(path), variant=variant, error=str(error))) + "\n")


def skip(output, index, path, error):
    row = dict(preset=index, path=str(path), name=path.stem, reason=str(error))
    path = Path(output) / "skipped.jsonl"
    rows = [json.loads(line) for line in path.read_text().splitlines() if line] if path.exists() else []
    if not any(item["preset"] == index for item in rows):
        rows.append(row)
        with path.open("a") as f:
            f.write(json.dumps(row) + "\n")
    write_json(Path(output) / "skipped.json", dict(count=len(rows), presets=rows))


def verify(args):
    manifest = json.loads((Path(args.output) / "manifest.json").read_text())
    if manifest["version"] != VERSION:
        raise ValueError("feature version mismatch")
    classes = class_ids(preset_paths(args.preset_root))
    found, replayed = {}, 0
    for shard in range(args.shard_start, args.shard_end):
        prefix = Path(args.output) / ("%04d" % shard)
        if not prefix.with_suffix(".json").exists():
            continue
        rows = json.loads(prefix.with_suffix(".json").read_text())
        with np.load(prefix.with_suffix(".npz")) as data:
            if len(rows) != len(data["features"]) or len(rows) != len(data["grids"]):
                raise ValueError("row count differs from features")
            for i, row in enumerate(rows):
                key = row["preset"], row["variant"]
                if key in found or not 0 <= row["variant"] < 72:
                    raise ValueError("duplicate or invalid variant")
                if row.get("class_id") != classes[row["preset"]]:
                    raise ValueError("class label mismatch")
                if data["features"][i].shape != (40, 2, 64) or data["features"][i].dtype != np.float16:
                    raise ValueError("feature shape or type mismatch")
                if not np.isfinite(data["features"][i]).all():
                    raise ValueError("nonfinite feature")
                if not np.array_equal(data["grids"][i], note_grid(row["notes"])):
                    raise ValueError("note grid mismatch")
                if row["validation"] != (60 <= row["variant"] < 72):
                    raise ValueError("validation split mismatch")
                if row.get("replayed"):
                    replayed += 1
                found[key] = row
    skipped = Path(args.output) / "skipped.jsonl"
    count = len(skipped.read_text().splitlines()) if skipped.exists() else 0
    if not found and not count:
        raise ValueError("no generated clips found")
    if args.verify and replayed != len(found):
        raise ValueError("only %d of %d clips were replayed" % (replayed, len(found)))
    return dict(clips=len(found), presets=len({key[0] for key in found}), replayed=replayed, skipped=count)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("generate", "examples", "verify"))
    parser.add_argument("--preset-root", default=r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library\Presets")
    parser.add_argument("--asset-root", default=r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library")
    parser.add_argument("--output", default=r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\factory-data")
    parser.add_argument("--index", default=r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\index")
    parser.add_argument("--shard-start", type=int, default=0)
    parser.add_argument("--shard-end", type=int, default=1)
    parser.add_argument("--workers", type=int, default=os.cpu_count() or 8)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--verify", action="store_true", help="replay each generated clip exactly")
    parser.add_argument("--preset-index", type=int, action="append", default=[],
                        help="render only these global preset indexes; repeat for more presets")
    args = parser.parse_args()
    if args.workers <= 0 or args.shard_start < 0 or args.shard_end <= args.shard_start:
        parser.error("workers must be positive and shard range must be nonempty")
    if args.action == "examples":
        if args.output == r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\factory-data":
            args.output = r"C:\Users\asabbour\Documents\SolsticeParityWavs\training-examples"
        listening_examples(args)
    elif args.action == "verify":
        print(json.dumps(verify(args)), flush=True)
    else:
        generate(args)
        if args.verify:
            result = verify(args)
            write_json(Path(args.output) / "verification.json", result)
            print(json.dumps(result), flush=True)


if __name__ == "__main__":
    main()
