"""Run real HTDemucs separation on the selected factory training WAVs."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

import numpy as np

import factory_dataset as data


STEMS = ("drums", "bass", "other", "vocals", "guitar", "piano")
MODEL_SAMPLES, MODEL_RATE = 343980, 44100


def read(path):
    raw = Path(path).read_bytes()
    if raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise ValueError("invalid WAV: " + str(path))
    pos = 12
    fmt, payload = None, None
    while pos + 8 <= len(raw):
        kind, size = struct.unpack_from("<4sI", raw, pos)
        if kind == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", raw, pos+8)
        if kind == b"data":
            payload = raw[pos+8:pos+8+size]
        pos += 8 + size + size % 2
    if not fmt or payload is None or fmt[0] != 3 or fmt[1] != 2 or fmt[2] != data.lab.RATE or fmt[5] != 32:
        raise ValueError("expected 48 kHz stereo float32 WAV: " + str(path))
    return np.frombuffer(payload, "<f4").reshape(-1, 2).copy()


def best_stem(clean, stems):
    scores = []
    for stem in stems:
        score = np.sum(clean * stem) / max(np.linalg.norm(clean) * np.linalg.norm(stem), 1e-12)
        scores.append(score)
    return int(np.argmax(scores)), float(max(scores))


def drums(rng, frames):
    time = np.arange(frames) / data.lab.RATE
    audio = np.zeros(frames, dtype=np.float32)
    for beat in np.arange(.05, frames/data.lab.RATE, .5):
        pos = time-beat
        active = (pos >= 0) & (pos < .35)
        kick = np.sin(2*np.pi*(48*pos + 65*(1-np.exp(-pos*25))/25)) * np.exp(-pos*14)
        audio[active] += kick[active]
        if int(round(beat*2)) % 2:
            active = (pos >= 0) & (pos < .22)
            audio[active] += rng.normal(0, .12, int(active.sum())) * np.exp(-pos[active]*24)
    for hit in np.arange(.15, frames/data.lab.RATE, .125):
        pos = time-hit
        active = (pos >= 0) & (pos < .07)
        audio[active] += rng.normal(0, .08, int(active.sum())) * np.exp(-pos[active]*70)
    return np.column_stack((audio, audio * .97))


def mix(clean, other, rng, db=None):
    db = float(rng.uniform(-15, 4)) if db is None else db
    bed = drums(rng, len(clean))
    if other is not None:
        bed += other * .6
    target = np.sqrt(np.mean(clean**2))
    level = np.sqrt(np.mean(bed**2))
    if level > 1e-8:
        bed *= target / level / 10 ** (db/20)
    return clean + bed, db


def session(model, device="cpu", threads=2):
    import onnxruntime as ort
    options = ort.SessionOptions()
    options.intra_op_num_threads = threads
    options.inter_op_num_threads = 1
    options.execution_mode = ort.ExecutionMode.ORT_SEQUENTIAL
    options.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_EXTENDED
    options.enable_mem_pattern = False
    providers = ["CUDAExecutionProvider", "CPUExecutionProvider"] if device == "cuda" else ["CPUExecutionProvider"]
    return ort.InferenceSession(str(model), options, providers=providers)


def infer(model, audio):
    from scipy.signal import resample_poly
    samples = resample_poly(audio, 147, 160, axis=0)
    mix = np.zeros((1, 2, MODEL_SAMPLES), dtype=np.float32)
    size = min(len(samples), MODEL_SAMPLES)
    mix[0, :, :size] = samples[:size].T
    stems = model.run(["stems"], {"mix": mix})[0][0]
    if stems.shape != (6, 2, MODEL_SAMPLES):
        raise ValueError("unexpected HTDemucs 6s output: " + str(stems.shape))
    result = resample_poly(stems[:, :, :size], 160, 147, axis=2)
    if result.shape[2] < len(audio):
        result = np.pad(result, ((0, 0), (0, 0), (0, len(audio)-result.shape[2])))
    return result[:, :, :len(audio)].transpose(0, 2, 1)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--device", choices=("cpu", "cuda"), default="cpu")
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--raw", type=Path)
    parser.add_argument("--threads", type=int, default=2)
    parser.add_argument("--shard-start", type=int, default=0)
    parser.add_argument("--shard-end", type=int, default=10000)
    parser.add_argument("--stem-set", choices=("other", "combined"), default="other")
    parser.add_argument("--limit", type=int, default=0)
    args = parser.parse_args()
    if args.threads <= 0:
        parser.error("threads must be positive")
    manifest = json.loads((args.input / "manifest.json").read_text())
    data.configure(manifest.get("bands"), manifest.get("feature_hop"), manifest.get("feature_window"))
    with args.model.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    if digest != "7ce55792e2231c93fbf92de95f5fd5b3a5e6c89f7db690dfd693e8f1dce56869":
        raise ValueError("HTDemucs 6s model hash differs from the app manifest")
    model = session(args.model, args.device, args.threads)
    args.output.mkdir(parents=True, exist_ok=True)
    raw = args.raw or args.input / "raw"
    folders = sorted(raw.glob("[0-9][0-9][0-9][0-9]"))
    paths = sorted(path for folder in folders for path in folder.glob("*.wav"))
    labels = {}
    for folder in folders:
        source = args.input / (folder.name + ".json")
        if source.exists():
            labels.update({(row["preset"], row["variant"]): row for row in json.loads(source.read_text())})
    grouped = {"train": [], "held": []}
    for path in paths:
        key = tuple(map(int, path.stem.split("-")))
        if key in labels:
            group = "train" if labels[key].get("split") == "train" else "held"
            grouped[group].append(path)
    for folder in folders:
        shard = int(folder.name)
        if not args.shard_start <= shard < args.shard_end:
            continue
        source = args.input / (folder.name + ".json")
        out = args.output / (folder.name + ".json")
        if out.exists() and out.with_suffix(".npz").exists():
            continue
        results, features, grids, pooled, pooled_grids = [], [], [], [], []
        other_features, combined_features, other_pooled, combined_pooled = [], [], [], []
        for path in sorted(folder.glob("*.wav")):
            if args.limit and len(results) >= args.limit:
                break
            preset, variant = map(int, path.stem.split("-"))
            clean = read(path)
            row = labels[(preset, variant)]
            group = "train" if row.get("split") == "train" else "held"
            pool = [p for p in grouped[group] if p != path and int(p.stem.split("-")[0]) != preset]
            other_path = pool[int(hashlib.sha256(path.stem.encode()).hexdigest()[:8], 16) % len(pool)] if pool else None
            other = read(other_path) if other_path else None
            rng = np.random.default_rng(np.random.SeedSequence([manifest["seed"], preset, variant, 6]))
            mixed, db = mix(clean, other, rng)
            stems = infer(model, mixed)
            selected = 2 if args.stem_set == "other" else None
            audio = stems[selected] if selected is not None else stems[2] + stems[4] + stems[5]
            _, similarity = best_stem(clean, stems)
            row = dict(row, separated=True, stem=STEMS[selected] if selected is not None else "other+guitar+piano",
                       stem_similarity=similarity, bed_db=db,
                       bed_preset=int(other_path.stem.split("-")[0]) if other_path else None)
            results.append(row)
            other_features.append(data.pooled(stems[2]))
            combined_features.append(data.pooled(stems[2]+stems[4]+stems[5]))
            other_pooled.append(data.pooled(stems[2], data.POOLED_BANDS, data.POOLED_HOP, data.POOLED_WINDOW))
            combined_pooled.append(data.pooled(stems[2]+stems[4]+stems[5], data.POOLED_BANDS, data.POOLED_HOP, data.POOLED_WINDOW))
            features.append(other_features[-1] if selected is not None else combined_features[-1])
            pooled.append(other_pooled[-1] if selected is not None else combined_pooled[-1])
            grids.append(data.note_grid(row["notes"]))
            pooled_grids.append(data.note_grid(row["notes"], data.POOLED_HOP))
        temporary = args.output / (folder.name + ".tmp")
        np.savez(temporary, features=np.asarray(features), grids=np.asarray(grids),
                 pooled=np.asarray(pooled), pooled_grids=np.asarray(pooled_grids),
                 features_other=np.asarray(other_features), features_combined=np.asarray(combined_features),
                 pooled_other=np.asarray(other_pooled), pooled_combined=np.asarray(combined_pooled))
        temporary.with_suffix(".tmp.npz").replace(out.with_suffix(".npz"))
        data.write_json(out, results)
        print(json.dumps(dict(shard=shard, clips=len(results))), flush=True)


if __name__ == "__main__":
    main()
