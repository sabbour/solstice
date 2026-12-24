"""Index installed presets and render listening comparisons without copying factory files."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shutil
import time

import numpy as np
from scipy.io import wavfile

import lab
import objectives as ob


PITCHES = [48, 60, 72]
NOTES = [[pitch, .05 + i * .75, .35 + i * .75] for i, pitch in enumerate(PITCHES)]
FRAMES = 105600
SONGS = {
    "Instant Crush": ("C26829C526106E0FB017186320C0D237E4E22733ECED7B4E0733EEECAE8F50ED",
                      "2880000-3048000", "Guitar"),
    "Veridis Quo": ("4BD8B64CCCD6D50758AD5964222435F2B5BD8A469F72F200E7801AFEB7D6D5BE",
                    "2160000-2328000", "Other"),
}


def paths(root):
    return sorted(Path(root).rglob("*.equatorpreset"))


def summary(audio, pitch, start, end):
    lo = max(0, int(start * lab.RATE))
    hi = min(len(audio), int(end * lab.RATE))
    if hi - lo < 1200:
        return None
    x = audio[lo:hi].mean(axis=1)
    n, hop = 4096, 480
    padded = np.pad(x, (0, max(0, n - len(x))))
    frames = max(1, 1 + (len(padded) - n) // hop)
    idx = np.arange(n)[None, :] + hop * np.arange(frames)[:, None]
    spectrum = np.abs(np.fft.rfft(padded[idx] * np.hanning(n), axis=1))
    f0 = 440 * 2 ** ((pitch - 69) / 12)
    freqs = np.fft.rfftfreq(n, 1 / lab.RATE)
    harmonics = []
    for k in range(1, 25):
        f = k * f0
        band = (freqs >= f * 2 ** (-.6 / 12)) & (freqs <= f * 2 ** (.6 / 12))
        harmonics.append(float(spectrum[:, band].max()) if band.any() else 0)
    harmonics = np.log(np.asarray(harmonics) + 1e-6)
    harmonics -= harmonics.max()
    bank = ob.mel_bank(1200, 128)
    idx = np.arange(1200)[None, :] + 480 * np.arange(max(1, (len(x) - 1200) // 480 + 1))[:, None]
    xx = np.pad(x, (0, max(0, int(idx[-1, -1] + 1 - len(x)))))
    mel = np.log(np.abs(np.fft.rfft(xx[idx] * np.hanning(1200), axis=1)) @ bank.T + 1e-5).mean(axis=0)
    mel -= mel.mean()
    return np.concatenate((harmonics, mel)).astype(np.float32)


def one(renderer, path):
    try:
        audio = lab.render_preset(renderer, path, NOTES, FRAMES)
        notes = NOTES
        if not np.isfinite(audio).all() or np.max(np.abs(audio)) <= 1e-5:
            if not np.isfinite(audio).all():
                return dict(path=str(path), name=path.stem, error="invalid render")
            audible = None
            for pitch in range(36, 85):
                probe = lab.render_preset(renderer, path, [[pitch, .1, .7]], FRAMES)
                if np.max(np.abs(probe)) > 1e-5:
                    audible = pitch
                    break
            if audible is None:
                return dict(path=str(path), name=path.stem, error="inaudible")
            notes = [[audible, start, end] for _, start, end in NOTES]
            audio = lab.render_preset(renderer, path, notes, FRAMES)
        features = [summary(audio, pitch, start + .03, end + .12)
                    for pitch, start, end in notes]
        if any(value is None for value in features):
            return dict(path=str(path), name=path.stem, error="short")
        return dict(path=str(path), name=path.stem, collection=path.parent.parent.name,
                    sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                    features=[value.tolist() for value in features])
    except (RuntimeError, ValueError) as error:
        return dict(path=str(path), name=path.stem, error=str(error))


def read_index(output):
    path = Path(output) / "entries.jsonl"
    if not path.exists():
        return {}
    with path.open() as f:
        return {row["path"]: row for line in f if (row := json.loads(line))}


def append(path, row):
    with open(path, "a") as f:
        f.write(json.dumps(row) + "\n")


def index(args):
    os.makedirs(args.output, exist_ok=True)
    existing = read_index(args.output)
    presets = paths(args.root)
    presets = [p for p in presets if str(p) not in existing or "features" not in existing[str(p)]]
    if args.limit:
        presets = presets[:args.limit]
    renderer = lab.Renderer(workers=args.workers)
    started = time.monotonic()
    passed = 0
    try:
        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            for i, row in enumerate(pool.map(lambda p: one(renderer, p), presets), 1):
                append(Path(args.output) / "entries.jsonl", row)
                if "features" in row:
                    passed += 1
                if i % 50 == 0:
                    print(json.dumps(dict(done=i, playable=passed, elapsed=time.monotonic()-started,
                                          presets_per_second=i/max(time.monotonic()-started,1e-9))),
                          flush=True)
    finally:
        renderer.close()
    print(json.dumps(dict(done=len(presets), playable=passed, elapsed=time.monotonic()-started)),
          flush=True)


def song(cache, name):
    source, clip, stem = SONGS[name]
    root = Path(cache) / "cache" / "sources" / source
    analysis = next((root / "analysis" / clip).glob(stem + "-*.json"))
    data = json.loads(analysis.read_text())
    notes = []
    for note in data["notes"]:
        if note["confidence"] < .55 or note["endSeconds"] - note["startSeconds"] < .08:
            continue
        n = [note["midiNote"], note["startSeconds"], note["endSeconds"]]
        if notes and notes[-1][0] == n[0] and notes[-1][2] > n[1]:
            notes[-1][2] = max(notes[-1][2], n[2])
        else:
            notes.append(n)
    wav = next((root / "clips").glob(clip + "-*/" + stem.lower() + ".wav"))
    rate, audio = wavfile.read(wav)
    if np.issubdtype(audio.dtype, np.integer):
        audio = audio.astype(np.float32) / np.iinfo(audio.dtype).max
    audio = audio.astype(np.float64)
    if audio.ndim == 1:
        audio = np.column_stack((audio, audio))
    return str(wav), audio, notes, rate


def target_features(audio, notes):
    targets = []
    for pitch in range(48, 85):
        ranges = [(s, e) for p, s, e in notes if p == pitch and e - s >= .12]
        if not ranges:
            continue
        values = [summary(audio, pitch, s + .025, min(e, s + .4)) for s, e in ranges]
        values = [v for v in values if v is not None]
        if values:
            targets.append((pitch, sum(e - s for s, e in ranges), np.mean(values, axis=0)))
    if not targets:
        raise ValueError("no clear target pitch")
    return sorted(targets, key=lambda row: row[1], reverse=True)[:2]


def distance(a, b):
    return float(.7 * np.mean((a[:24] - b[:24]) ** 2) +
                 .3 * np.mean((a[24:] - b[24:]) ** 2))


def ranked(index, audio, notes, count=20):
    targets = target_features(audio, notes)
    rows = []
    for row in read_index(index).values():
        if "features" not in row:
            continue
        total = 0
        weight = 0
        for pitch, duration, ref in targets:
            pos = min(range(len(PITCHES)), key=lambda i: abs(PITCHES[i] - pitch))
            total += duration * distance(ref, np.asarray(row["features"][pos]))
            weight += duration
        rows.append((total / weight, row))
    return sorted(rows, key=lambda item: item[0])[:count]


def write_wav(path, audio, rate):
    audio = np.asarray(audio, dtype=np.float32)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    wavfile.write(path, rate, audio)


def listening(args):
    renderer = lab.Renderer(workers=args.workers)
    try:
        for name in args.songs.split(","):
            ref_path, ref, notes, rate = song(args.cache, name)
            if rate != lab.RATE:
                raise ValueError("reference must be 48 kHz")
            candidates = ranked(args.index, ref, notes, args.rerank)
            if not candidates:
                raise ValueError("index is empty")
            reranked = []
            for _, row in candidates:
                try:
                    audio = lab.render_preset(renderer, row["path"], notes, len(ref))
                    if np.max(np.abs(audio)) <= 1e-5:
                        continue
                    aligned, gain, offset = ob.align(ref, audio)
                    score = ob.fit_loss(ref, audio, notes)
                    reranked.append((score, row, aligned, gain, offset))
                except (RuntimeError, ValueError):
                    continue
            reranked.sort(key=lambda item: item[0])
            distinct = []
            names = set()
            for item in reranked:
                if item[1]["name"] not in names:
                    distinct.append(item)
                    names.add(item[1]["name"])
            if len(distinct) < 3:
                raise ValueError("fewer than three playable matches for " + name)
            output = Path(args.output) / name
            output.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ref_path, output / "1-reference.wav")
            lines = [name, "Stem: " + SONGS[name][2], "Clip: " + SONGS[name][1],
                     "Notes: " + json.dumps(notes)]
            for i, (score, row, audio, gain, offset) in enumerate(distinct[:3]):
                write_wav(output / ("%d-match-%s.wav" % (i + 2, "abc"[i])), audio, rate)
                lines.append("%d-match-%s.wav: %s | %s | distance %.6f | gain %.4f | offset %.4f" %
                             (i + 2, "abc"[i], row["name"], row.get("collection", ""),
                              score, gain, offset))
            (output / "matches.txt").write_text("\n".join(lines) + "\n")
            print("\n".join(lines), flush=True)
    finally:
        renderer.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("index", "songs"))
    parser.add_argument("--root", default=r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library\Presets")
    parser.add_argument("--output", default=r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\index")
    parser.add_argument("--index", default=r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\index")
    parser.add_argument("--cache", default=r"C:\Users\asabbour\SolsticeLocal\prism-youtube-song-validation")
    parser.add_argument("--songs", default="Instant Crush,Veridis Quo")
    parser.add_argument("--workers", type=int, default=8)
    parser.add_argument("--limit", type=int)
    parser.add_argument("--retry-errors", action="store_true", help="accepted for compatibility; errors retry by default")
    parser.add_argument("--rerank", type=int, default=20)
    args = parser.parse_args()
    if args.action == "index":
        index(args)
    else:
        if args.output == r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\index":
            args.output = r"C:\Users\asabbour\Documents\SolsticeParityWavs\prism-try"
        listening(args)


if __name__ == "__main__":
    main()
