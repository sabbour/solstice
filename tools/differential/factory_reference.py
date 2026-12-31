"""Record settled Factory references with the local Equator2 JSON-lines probe."""

import argparse
import csv
import hashlib
import json
import subprocess
import time
from contextlib import contextmanager
from itertools import groupby
from pathlib import Path

import numpy as np


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


@contextmanager
def host(executable):
    with subprocess.Popen([executable], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True) as process:
        try:
            yield process
        finally:
            process.stdin.close()
            try:
                process.wait(timeout=15)
            except subprocess.TimeoutExpired:
                process.kill()


def record(process, request, output):
    # The probe resets and reapplies the preset after the last readiness note.
    # Silence alone does not clear long releases or effect tails.
    message = dict(request, out=str(output), settle=True)
    print(json.dumps(message), file=process.stdin, flush=True)
    for line in process.stdout:
        if line.startswith("err"):
            raise RuntimeError(line.strip())
        if line.startswith("ok "):
            info = json.loads(line[3:])
            break
    else:
        raise RuntimeError("The Equator2 probe exited before recording.")
    if info.get("settled") is not True:
        raise RuntimeError("The probe did not confirm a preset reset after the readiness note.")
    audio = np.fromfile(output, "<f4").reshape(request["frames"], 2)
    if not np.isfinite(audio).all():
        raise ValueError(f"Nonfinite samples in {output}")
    return audio, info


def warm_up(process, request, sentinel, folder):
    path = folder / "warm-up.f32"
    deadline = time.monotonic() + 180
    consecutive = 0
    while consecutive < 2:
        if time.monotonic() > deadline:
            raise TimeoutError("The Factory wavetables did not reach the warm level.")
        samples, _ = record(process, dict(request, preset=str(sentinel)), path)
        path.unlink()
        rms = np.sqrt(np.mean(samples.astype(float) ** 2))
        consecutive = consecutive + 1 if rms > 10 ** (-16 / 20) else 0


def measure(audio, notes, rate):
    windows = sorted({(round(on * rate), round(off * rate)) for _, on, off in notes})
    return {
        "preNotePeak": float(np.max(np.abs(audio[:windows[0][0]]))),
        "noteGroupPeaks": [float(np.max(np.abs(audio[start:end]))) for start, end in windows],
    }


def capture(probe, manifest, original, folder, sentinel=None):
    frozen = json.loads(original.read_text(encoding="utf-8"))
    if sha(manifest) != frozen["hashes"]["manifest"]:
        raise ValueError("The Factory manifest changed.")
    with manifest.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    for row in rows:
        request = frozen["captures"][row["index"]]["reference"]["request"]
        if request["preset"] != row["path"] or sha(Path(row["path"])) != row["sha256"].lower():
            raise ValueError(f"Factory preset {row['index']} changed.")

    def process_group(row):
        # The fixed run reused a host for consecutive warm rows. The library
        # run started a new host and loaded the sentinel for every preset.
        reference = frozen["captures"][row["index"]]["reference"]
        return "shared" if not sentinel and reference.get("process") == "warm" else row["index"]

    folder.mkdir(parents=True, exist_ok=False)
    provenance = dict(original=sha(original), probe=sha(probe), settle=True,
                      sentinel=sha(sentinel) if sentinel else None)
    (folder / "run.json").write_text(json.dumps(provenance, indent=2), encoding="utf-8")
    with (folder / "captures.jsonl").open("x", encoding="utf-8") as log:
        for _, group in groupby(rows, process_group):
            with host(probe) as process:
                for row in group:
                    index = int(row["index"])
                    request = frozen["captures"][row["index"]]["reference"]["request"]
                    if sentinel:
                        warm_up(process, request, sentinel, folder)
                    output = folder / f"{index:02}-reference.f32"
                    audio, info = record(process, request, output)
                    summary = measure(audio, request["notes"], frozen["sampleRate"])
                    print(json.dumps(dict(index=index, sha256=sha(output), info=info, **summary)),
                          file=log, flush=True)
                    print(index, summary, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("original", type=Path, help="Frozen capture.json")
    parser.add_argument("folder", type=Path, help="New output folder")
    parser.add_argument("--sentinel", type=Path, help="Warm each host with this Factory preset")
    args = parser.parse_args()
    capture(args.probe, args.manifest, args.original, args.folder.resolve(), args.sentinel)
