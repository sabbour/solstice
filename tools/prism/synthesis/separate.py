"""Run real HTDemucs separation on the selected factory training WAVs."""
import argparse
import json
from pathlib import Path
import struct

import numpy as np

import factory_dataset as data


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


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--device", default="cuda")
    parser.add_argument("--shard-start", type=int, default=0)
    parser.add_argument("--shard-end", type=int, default=10000)
    parser.add_argument("--mix", type=float, default=.08)
    args = parser.parse_args()
    if not 0 <= args.mix <= 1:
        parser.error("mix must be between 0 and 1")
    manifest = json.loads((args.input / "manifest.json").read_text())
    data.configure(manifest.get("bands"), manifest.get("feature_hop"), manifest.get("feature_window"))
    import torch
    from demucs import pretrained
    from demucs.apply import apply_model
    model = pretrained.get_model("htdemucs").to(args.device).eval()
    args.output.mkdir(parents=True, exist_ok=True)
    folders = sorted((args.input / "raw").glob("[0-9][0-9][0-9][0-9]"))
    paths = sorted(path for folder in folders for path in folder.glob("*.wav"))
    for folder in folders:
        shard = int(folder.name)
        if not args.shard_start <= shard < args.shard_end:
            continue
        source = args.input / (folder.name + ".json")
        labels = { (row["preset"], row["variant"]): row for row in json.loads(source.read_text()) }
        out = args.output / (folder.name + ".json")
        if out.exists() and out.with_suffix(".npz").exists():
            continue
        results, features, grids = [], [], []
        for path in sorted(folder.glob("*.wav")):
            preset, variant = map(int, path.stem.split("-"))
            clean = read(path)
            mix = clean.copy()
            if args.mix and len(paths) > 1:
                other = paths[(paths.index(path) + 17) % len(paths)]
                bleed = read(other)
                mix += args.mix * bleed * np.sqrt(np.mean(clean**2)) / max(np.sqrt(np.mean(bleed**2)), 1e-8)
            with torch.no_grad():
                tensor = torch.from_numpy(mix.T.copy()).unsqueeze(0).to(args.device)
                if data.lab.RATE != model.samplerate:
                    from julius.resample import resample_frac
                    tensor = resample_frac(tensor, data.lab.RATE, model.samplerate)
                stems = apply_model(model, tensor, shifts=0, split=True, overlap=.25,
                                    device=args.device, num_workers=0)[0]
                if data.lab.RATE != model.samplerate:
                    from julius.resample import resample_frac
                    stems = resample_frac(stems, model.samplerate, data.lab.RATE)
                stems = stems.cpu().numpy().transpose(0, 2, 1)
                if stems.shape[1] < len(clean):
                    stems = np.pad(stems, ((0, 0), (0, len(clean)-stems.shape[1]), (0, 0)))
                stems = stems[:, :len(clean)]
            selected, similarity = best_stem(clean, stems)
            row = dict(labels[(preset, variant)], separated=True, stem=model.sources[selected],
                       stem_similarity=similarity)
            results.append(row)
            features.append(data.pooled(stems[selected]))
            grids.append(data.note_grid(row["notes"]))
        temporary = args.output / (folder.name + ".tmp")
        np.savez(temporary, features=np.asarray(features), grids=np.asarray(grids))
        temporary.with_suffix(".tmp.npz").replace(out.with_suffix(".npz"))
        data.write_json(out, results)
        print(json.dumps(dict(shard=shard, clips=len(results))), flush=True)


if __name__ == "__main__":
    main()
