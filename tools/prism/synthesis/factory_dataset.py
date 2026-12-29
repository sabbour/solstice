"""Render factory-preset training data and local listening examples; NumPy only."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import time
import wave

import numpy as np

import lab
import settings


FRAMES = 168000
FIELDS = settings.FIELDS
BASE_FIELDS = settings.BASE
SHARD_SIZE = 10
PARAM = re.compile(r'<PARAM id="([^"]+)" value="([^"]+)"')
VERSION = "factory-stereo-logmel-128-v5"
BANDS = int(os.environ.get("PRISM_FEATURE_BANDS", "128"))
HOP = int(os.environ.get("PRISM_FEATURE_HOP", "960"))
WINDOW = int(os.environ.get("PRISM_FEATURE_WINDOW", "2048"))
POOLED_BANDS, POOLED_HOP, POOLED_WINDOW = 64, 4800, 1200
NOTE_PATTERNS = {}


def configure(bands=None, hop=None, window=None):
    global BANDS, HOP, WINDOW
    if bands is not None:
        BANDS = int(bands)
    if hop is not None:
        HOP = int(hop)
    if window is not None:
        WINDOW = int(window)
    if BANDS < 1 or HOP < 1 or WINDOW < 2:
        raise ValueError("feature bands, hop and window must be positive")


def feature_frames(hop=None):
    return int(np.ceil(4 * lab.RATE / (HOP if hop is None else hop)))


def load_patterns(path):
    global NOTE_PATTERNS
    NOTE_PATTERNS = {}
    if not path:
        return
    rows = json.loads(Path(path).read_text())
    for row in rows:
        notes = row.get("notes", [])
        if notes and not row.get("test", False):
            NOTE_PATTERNS.setdefault(row.get("split", "train"), []).append(notes)


def preset_paths(root):
    roots = [Path(p) for p in (root if isinstance(root, (list, tuple)) else [root])]
    paths = [path for root in roots for path in root.rglob("*.equatorpreset")]
    return sorted(paths, key=lambda p: (p.relative_to(next(r for r in roots if p.is_relative_to(r))).as_posix().casefold(),
                                        str(p).casefold()))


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


@lru_cache(maxsize=8)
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


def pooled(audio, bands=None, hop=None, window=None):
    bands = BANDS if bands is None else bands
    hop = HOP if hop is None else hop
    window = WINDOW if window is None else window
    if audio.ndim != 2 or audio.shape[1] != 2 or not np.isfinite(audio).all():
        raise ValueError("invalid stereo render")
    frames = feature_frames(hop)
    valid = min(len(audio), frames * hop)
    x = np.zeros((max(FRAMES, valid), 2))
    x[:valid] = audio[:valid]
    mid, side = (x[:, 0] + x[:, 1]) / 2, (x[:, 0] - x[:, 1]) / 2
    fft_hop = min(480, hop)
    steps = max(1, int(round(hop / fft_hop)))
    idx = np.arange(window)[None, :] + fft_hop * np.arange(frames * steps)[:, None]
    padded = np.pad(np.column_stack((mid, side)), ((0, max(0, int(idx[-1, -1])+1-len(x))), (0, 0)))
    bank = mel_bank(window, bands)
    result = []
    for channel in range(2):
        spectrum = np.abs(np.fft.rfft(padded[idx, channel] * np.hanning(window), axis=1))
        bands = np.log(np.einsum("ij,kj->ik", spectrum, bank) + 1e-5)
        result.append(bands.reshape(frames, steps, bands.shape[-1]).mean(axis=1))
    return np.asarray(result, dtype=np.float16).transpose(1, 0, 2)


def note_grid(notes, hop=None):
    hop = HOP if hop is None else hop
    frames = feature_frames(hop)
    grid = np.zeros((frames, 128), dtype=np.uint8)
    for note in notes:
        pitch, start, end = note[:3]
        lo = max(0, int(np.ceil(start * lab.RATE / hop)))
        hi = min(frames, int(np.ceil(end * lab.RATE / hop)))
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


def phrase(seed, index, variation, phrase_index, dense_fraction=.85):
    rng = np.random.default_rng(np.random.SeedSequence([seed, index, variation, phrase_index]))
    if rng.random() < dense_fraction:
        group = "test" if split(index, variation*2+12+phrase_index, seed) != "train" else "train"
        patterns = NOTE_PATTERNS.get(group) or NOTE_PATTERNS.get("train")
        if patterns:
            notes = patterns[int(rng.integers(len(patterns)))]
            shift = int(rng.integers(-5, 6))
            start = float(rng.uniform(0, max(.01, max(n[2] for n in notes)-2.8)))
            selected = [[int(np.clip(n[0]+shift, 36, 84)), round(n[1]-start, 6), round(n[2]-start, 6)]
                        for n in notes if n[2] > start and n[1] < start+3.1]
            if len(selected) >= 21:
                return selected, int(rng.integers(40, 128))
        return dense_phrase(rng)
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


def dense_phrase(rng):
    base = int(rng.integers(45, 70))
    count = int(rng.integers(21, 57))
    notes = []
    held = int(rng.integers(1, 5))
    for i in range(held):
        pitch = int(np.clip(base + rng.choice([-12, 0, 3, 7, 12]), 36, 84))
        notes.append([pitch, -float(rng.uniform(.1, .45)), float(rng.uniform(.25, 1.2))])
    for i in range(count-held):
        start = float(rng.uniform(.02, 3.0))
        pitch = int(np.clip(base + int(rng.choice([-12, -7, -5, 0, 3, 4, 7, 12])), 36, 84))
        end = min(3.05, start + float(rng.choice([.08, .15, .3, .6, 1.1])))
        notes.append([pitch, round(start, 6), round(end, 6)])
        if i % 7 == 0:
            chord = int(rng.integers(2, 6))
            for j in range(min(chord, count-held-len(notes))):
                notes.append([int(np.clip(pitch + (j+1)*3, 36, 84)), round(start, 6), round(end, 6)])
            if len(notes) >= count:
                break
    notes.sort(key=lambda note: (note[1], note[0]))
    active = []
    bounded = []
    for note in notes:
        active = [n for n in active if n[2] > note[1]]
        if len(active) >= 9:
            continue
        if note[1] < 3.1:
            bounded.append(note)
            active.append(note)
    for i in range(21-len(bounded)):
        start = .02 + i*.13
        bounded.append([base, round(start, 6), round(start+.06, 6)])
    bounded.sort(key=lambda note: (note[1], note[0]))
    return bounded, int(rng.integers(40, 128))


def variation(path, seed, index, variant, catalog):
    rng = np.random.default_rng(np.random.SeedSequence([seed, index, variant]))
    fields = params(path)
    text = Path(path).read_text(encoding="utf-8", errors="replace")
    active = settings.active(fields, text)
    available = [field for field in FIELDS + tuple(settings.CATEGORICAL) if active.get(field)]
    families = ("Source", "Filter", "Amp", "LFO", "Effect")
    preferred = [f for f in available if f.startswith(families[variant % len(families)])] or available
    ops, changes = [], {}
    selected = set()
    if preferred:
        selected.add(preferred[int(rng.integers(len(preferred)))])
    if available:
        selected.update(str(field) for field in rng.choice(available, size=min(len(available), int(rng.integers(1, 4))), replace=False))
    for field in sorted(selected):
        original = settings.value(field, fields, text)
        low, high = settings.bounds(field)
        if field in settings.CATEGORICAL:
            choices = settings.CATEGORICAL[field]
            current = 1 + int(round(original * 4)) if field.endswith("Unison") else int(round(original))
            alternatives = [choice for choice in choices if choice != current]
            if not alternatives:
                continue
            target = alternatives[int(rng.integers(len(alternatives)))]
            actual = target - current
        else:
            delta = float(rng.uniform(-.2, .2)) * (high-low)
            target = float(np.clip(original + delta, low, high))
            actual = target - original
        if field.startswith("Source") and field.endswith("Coarse"):
            target = round(target * 48) / 48
            actual = target - original
        if field.endswith("Amount") or field.endswith("Depth"):
            target = float(np.clip(target, -.8, .8))
            actual = target - original
        if field.startswith("Filter") and "Envelope" in field and field.endswith("Amount"):
            n = int(field.split()[1]) + 1
            if not any(source == "Envelope %d:0" % n for source, _ in settings.routes(text)):
                ops.extend([["param", "Envelope %d Sustain" % n, "0"]])
        if field.startswith("Filter") and "Envelope" in field and not field.endswith("Amount"):
            n = int(field.split()[1])
            if ("Envelope %d:0" % (n+1), "Filter %d:0" % n) not in settings.routes(text):
                if "Filter %d Envelope Amount" % n not in changes:
                    ops.extend([["route", "Envelope %d:0" % (n+1), "Filter %d:0" % n, "0.3"]])
                    changes["Filter %d Envelope Amount" % n] = .3
        if field.startswith("LFO") and field.endswith("Rate"):
            n = int(field.split()[1])
            if not any(source == "LFO %d:0" % n for source, _ in settings.routes(text)):
                if "LFO %d Depth" % n not in changes:
                    ops.extend([["route", "LFO %d:0" % n, "Source 1:2", "0.3"]])
                    changes["LFO %d Depth" % n] = .3
        if abs(actual) > 1e-8:
            ops.extend(settings.native(field, target, fields, text))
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
    text = Path(path).read_text(encoding="utf-8", errors="replace")
    active = settings.active(fields, text)
    controls = [active.get(field, False) for field in FIELDS]
    categorical = {field: active.get(field, False) for field in settings.CATEGORICAL}
    slots = []
    for slot in range(1, 7):
        kind = fields.get("Source %d Type" % slot)
        if float(fields.get("Source %d Enabled" % slot, "0")) > 0 and kind is not None and float(kind) in (0, 1):
            slots.append(slot)
    return controls, slots, categorical


def render(renderer, path, notes, velocity, ops=None, save=None):
    preroll = .5 if any(n[1] < 0 for n in notes) else 0
    native = [[n[0], n[1]+preroll, n[2]+preroll] for n in notes]
    audio = lab.render_preset(renderer, path, native, FRAMES + int(preroll*lab.RATE), velocity, ops, save)
    if preroll:
        audio = audio[int(preroll*lab.RATE):]
    if audio.shape != (FRAMES, 2) or not np.isfinite(audio).all() or np.max(np.abs(audio)) <= 1e-5:
        raise ValueError("silent render" if audio.shape == (FRAMES, 2) and np.isfinite(audio).all()
                         else "invalid render")
    return audio


def playable(renderer, path, save=None):
    audible = set()
    failure = None
    for pitch in (48, 60, 72):
        try:
            render(renderer, path, [[pitch, .1, .7]], 80, save=save)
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
                render(renderer, path, [[pitch, .1, .7]], 80, save=save)
                audible.add(pitch)
                break
            except RuntimeError as error:
                return set(), error
            except ValueError as error:
                failure = error
    return audible, failure


def inspect_preset(renderer, path, save):
    save = Path(save)
    save.unlink(missing_ok=True)
    audible, failure = playable(renderer, path, save)
    if not audible:
        return dict(audible=audible, failure=failure)
    if not save.exists():
        raise ValueError("probe did not save the upgraded preset")
    controls, slots, categorical = masks(save)
    fields = params(save)
    text = save.read_text(encoding="utf-8", errors="replace")
    choices = {}
    for field in settings.CATEGORICAL:
        current = settings.value(field, fields, text)
        choices[field] = (1 + int(round(current * 4))) if field.endswith("Unison") else int(round(current))
    return dict(path=save, audible=audible, failure=failure, fields=fields, text=text,
                controls=controls, slots=slots, categorical=categorical, choices=choices)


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
                asset=asset, features=pooled(audio), pooled=pooled(audio, POOLED_BANDS, POOLED_HOP, POOLED_WINDOW),
                grid=note_grid(notes), pooled_grid=note_grid(notes, POOLED_HOP),
                audio_sha256=hashlib.sha256(audio.astype(np.float32).tobytes()).hexdigest(),
                replayed=verify), audio


def split(index, variant, seed):
    if variant >= 60:
        return "phrase"
    return "train"


def separation(index, variant, seed, fraction=.5):
    return (int(hashlib.sha256(("%d:%d:%d:demucs" % (seed, index, variant)).encode()).hexdigest()[:8], 16)
            / 2**32) < fraction


def write_wav(path, audio, width=2):
    audio = np.asarray(audio, dtype=np.float32)
    audio = np.clip(audio, -1, 1)
    with wave.open(str(path), "wb") as f:
        f.setnchannels(2)
        f.setsampwidth(width)
        f.setframerate(lab.RATE)
        f.writeframes((audio * (32767 if width == 2 else 2147483647)).astype(
            "<i2" if width == 2 else "<i4").tobytes())


def write_raw(path, audio):
    audio = np.asarray(audio, dtype="<f4")
    payload = audio.tobytes()
    fmt = struct.pack("<HHIIHH", 3, 2, lab.RATE, lab.RATE * 8, 8, 32)
    header = struct.pack("<4sI4s4sI", b"RIFF", 36 + len(payload), b"WAVE", b"fmt ", 16)
    with open(path, "wb") as stream:
        stream.write(header + fmt + struct.pack("<4sI", b"data", len(payload)) + payload)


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


def manifest_value(meta):
    return json.loads(json.dumps(meta))


def completion_path(prefix):
    return Path(str(prefix) + ".complete.json")


def shard_indices(shard, count):
    return list(range(shard * SHARD_SIZE, min(count, (shard + 1) * SHARD_SIZE)))


def pending_presets(indices, rows):
    present = {row["preset"] for row in rows}
    return [index for index in indices if index not in present]


def load_shard(prefix, expected):
    rows, features, grids, pooled_features, pooled_grids = [], [], [], [], []
    complete = False
    if prefix.with_suffix(".npz").exists() and prefix.with_suffix(".json").exists():
        try:
            rows = json.loads(prefix.with_suffix(".json").read_text())
            with np.load(prefix.with_suffix(".npz")) as archive:
                features = list(archive["features"])
                grids = list(archive["grids"])
                pooled_features = list(archive["pooled"])
                pooled_grids = list(archive["pooled_grids"])
            if not all(len(value) == len(rows) for value in
                       (features, grids, pooled_features, pooled_grids)):
                raise ValueError("incomplete shard files")
            marker = completion_path(prefix)
            if marker.exists():
                saved = json.loads(marker.read_text())
                complete = saved.get("version") == VERSION and saved.get("presets") == expected and (
                    saved.get("clips") == len(rows))
        except (OSError, ValueError, KeyError, json.JSONDecodeError):
            rows, features, grids, pooled_features, pooled_grids = [], [], [], [], []
            complete = False
    return rows, features, grids, pooled_features, pooled_grids, complete


def save_shard(prefix, rows, features, grids, pooled_features, pooled_grids, expected, complete):
    completion = completion_path(prefix)
    completion.unlink(missing_ok=True)
    temporary = str(prefix) + ".%d.tmp" % os.getpid()
    np.savez(temporary, features=np.asarray(features), grids=np.asarray(grids),
             pooled=np.asarray(pooled_features), pooled_grids=np.asarray(pooled_grids))
    os.replace(temporary + ".npz", str(prefix) + ".npz")
    write_json(str(prefix) + ".json", rows)
    if complete:
        write_json(completion, dict(version=VERSION, presets=expected, clips=len(rows)))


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
    meta = dict(version=VERSION, seed=args.seed, preset_root=str(args.preset_root),
                asset_root=str(Path(args.asset_root).resolve()), shard_size=SHARD_SIZE,
                frames=FRAMES, rate=lab.RATE, bands=BANDS, feature_frames=feature_frames(),
                feature_hop=HOP, feature_window=WINDOW, pooled_bands=POOLED_BANDS,
                pooled_hop=POOLED_HOP, pooled_window=POOLED_WINDOW,
                controls=list(FIELDS), categorical=settings.CATEGORICAL, count=len(paths),
                separation_fraction=args.separation_fraction, dense_fraction=args.dense_fraction,
                splits=["train", "phrase"],
                class_count=len(set(classes)), duplicate_names=len(paths)-len(set(classes)))
    if Path(lab.PROBE).exists():
        with open(lab.PROBE, "rb") as f:
            meta["probe_sha256"] = hashlib.file_digest(f, "sha256").hexdigest()
    meta = manifest_value(meta)
    if manifest.exists():
        previous = json.loads(manifest.read_text())
        if previous != meta:
            previous.setdefault("class_count", meta["class_count"])
            previous.setdefault("duplicate_names", meta["duplicate_names"])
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
            expected = shard_indices(shard, len(paths))
            rows, features, grids, pooled_features, pooled_grids, complete = load_shard(prefix, expected)
            if complete:
                continue
            skipped = 0
            for index in pending_presets(expected, rows):
                if targets and index not in targets:
                    continue
                path = paths[index]
                original = hashlib.sha256(path.read_bytes()).hexdigest()
                upgraded = Path(lab.LAB) / "scratch" / (
                    "factory-%d-%d.equatorpreset" % (os.getpid(), index))
                state = inspect_preset(renderer, path, upgraded)
                try:
                    if not state["audible"]:
                        skip(args.output, index, path, state["failure"])
                        skipped += 1
                        continue
                    jobs = [(v, move_notes(notes, state["audible"]), velocity, [], {}, None)
                            for v, (notes, velocity) in enumerate(base_notes())]
                    for variant in range(30):
                        ops, changes, asset = variation(state["path"], args.seed, index, variant, catalog)
                        for p in range(2):
                            notes, velocity = phrase(args.seed, index, variant, p, args.dense_fraction)
                            jobs.append((12 + variant*2 + p, notes, velocity, ops, changes, asset))
                    controls = state["controls"]
                    slots = state["slots"]
                    categorical = state["categorical"]
                    choices = state["choices"]
                finally:
                    upgraded.unlink(missing_ok=True)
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
                            if str(error) == "silent render" and len(state["audible"]) < 3:
                                moved = move_notes(job[1], state["audible"])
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
                for result, audio in results:
                    features.append(result.pop("features"))
                    grids.append(result.pop("grid"))
                    pooled_features.append(result.pop("pooled"))
                    pooled_grids.append(result.pop("pooled_grid"))
                    actual = dict(choices)
                    for field, delta in result["changes"].items():
                        if field in choices:
                            actual[field] = choices[field] + int(delta)
                    result.update(original_sha256=original, preset_name=path.stem,
                                  split=split(index, result["variant"], args.seed),
                                  validation=split(index, result["variant"], args.seed) != "train",
                                  controls=controls, categorical=categorical, choices=actual,
                                  slots=slots, class_id=classes[index],
                                  separation=separation(index, result["variant"], args.seed, args.separation_fraction))
                    if result["separation"]:
                        raw = Path(args.raw_output or Path(args.output) / "raw") / ("%04d" % shard)
                        raw.mkdir(parents=True, exist_ok=True)
                        write_raw(raw / ("%d-%d.wav" % (index, result["variant"])), audio)
                    rows.append(result)
            save_shard(prefix, rows, features, grids, pooled_features, pooled_grids,
                       expected, not targets)
            produced += len(rows)
            print(json.dumps(dict(shard=shard, clips=len(rows), elapsed=time.monotonic()-started,
                                  clips_per_second=produced/max(time.monotonic()-started, 1e-9),
                                  bytes=os.path.getsize(str(prefix)+".npz"), skipped=skipped)), flush=True)
    finally:
        renderer.close()


def write_json(path, value):
    path = str(path)
    temporary = path + ".%d.tmp" % os.getpid()
    with open(temporary, "w") as f:
        json.dump(value, f)
    os.replace(temporary, path)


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
    configure(manifest.get("bands"), manifest.get("feature_hop"), manifest.get("feature_window"))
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
            if "pooled" in data and len(rows) != len(data["pooled"]):
                raise ValueError("pooled feature count differs")
            for i, row in enumerate(rows):
                key = row["preset"], row["variant"]
                if key in found or not 0 <= row["variant"] < 72:
                    raise ValueError("duplicate or invalid variant")
                if row.get("class_id") != classes[row["preset"]]:
                    raise ValueError("class label mismatch")
                if data["features"][i].shape != (feature_frames(), 2, BANDS) or data["features"][i].dtype != np.float16:
                    raise ValueError("feature shape or type mismatch")
                if not np.isfinite(data["features"][i]).all():
                    raise ValueError("nonfinite feature")
                if "pooled" in data and data["pooled"][i].shape != (40, 2, 64):
                    raise ValueError("pooled feature shape mismatch")
                if not np.array_equal(data["grids"][i], note_grid(row["notes"])):
                    raise ValueError("note grid mismatch")
                if row["validation"] != (row.get("split", "train") != "train"):
                    raise ValueError("validation split mismatch")
                if row.get("separation") and not args.skip_raw_check and not (Path(args.raw_output or Path(args.output) / "raw") / ("%04d" % shard) /
                                                   ("%d-%d.wav" % (row["preset"], row["variant"]))).exists():
                    raise ValueError("missing raw separation clip")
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
    parser.add_argument("--preset-root", action="append", default=[],
                        help="repeat for each factory preset root; defaults to Equator2 including Equator 1")
    parser.add_argument("--asset-root", default=r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library")
    parser.add_argument("--output", default=r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\factory-data")
    parser.add_argument("--index", default=r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\index")
    parser.add_argument("--shard-start", type=int, default=0)
    parser.add_argument("--shard-end", type=int, default=1)
    parser.add_argument("--workers", type=int, default=os.cpu_count() or 8)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--bands", type=int, default=BANDS)
    parser.add_argument("--hop", type=int, default=HOP)
    parser.add_argument("--window", type=int, default=WINDOW)
    parser.add_argument("--dense-fraction", type=float, default=.85)
    parser.add_argument("--separation-fraction", type=float, default=.5)
    parser.add_argument("--raw-output", type=Path, default=os.environ.get("PRISM_RAW_OUTPUT"))
    parser.add_argument("--note-patterns", type=Path)
    parser.add_argument("--verify", action="store_true", help="replay each generated clip exactly")
    parser.add_argument("--skip-raw-check", action="store_true")
    parser.add_argument("--preset-index", type=int, action="append", default=[],
                        help="render only these global preset indexes; repeat for more presets")
    args = parser.parse_args()
    configure(args.bands, args.hop, args.window)
    load_patterns(args.note_patterns)
    if not args.preset_root:
        args.preset_root = [r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library\Presets"]
    if len(args.preset_root) == 1:
        args.preset_root = args.preset_root[0]
    if args.workers <= 0 or args.shard_start < 0 or args.shard_end <= args.shard_start:
        parser.error("workers must be positive and shard range must be nonempty")
    if not 0 <= args.dense_fraction <= 1 or not 0 <= args.separation_fraction <= 1:
        parser.error("dense and separation fractions must be between 0 and 1")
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
