#!/usr/bin/env python3
"""Record VST3 Voice Count readback for explicitly supplied integer candidates.

Replace WORKTREE with its absolute path:
    python "WORKTREE/tools/vst3-probe/voice_count_readback.py" --probe PATH --output NEW_DIR 2 16

NEW_DIR must be a new directory outside the repository and all Git worktrees.
The script writes copied init presets, state dumps, logs, and a JSON report there.
Each fresh reopen process loads a separate init copy before it restores the saved state.
VST3 state readback does not establish Equator2 menu choices or Equator2 preset save behavior.
Run the plugin in a disposable Windows profile after checking its file access.

Run focused tests from any directory:
    python "WORKTREE/tools/vst3-probe/test_voice_count_readback.py"
"""

import argparse
import hashlib
import json
import os
import re
import subprocess
from decimal import Decimal, InvalidOperation
from pathlib import Path

from effect_readback import ROOT, SOURCES, loaded_preset, make_preset


def new_output(path):
    paths = (Path(os.path.abspath(path)), path.resolve())
    if any((parent / ".git").exists() for candidate in paths for parent in (candidate, *candidate.parents)):
        raise ValueError("Output must be a new directory outside the repository and Git worktrees.")
    if path.exists() or path.is_symlink():
        raise FileExistsError(f"Output already exists: {path}")
    path = paths[1]
    path.mkdir()
    return path


def read_voice_count(path, expected_uuid):
    try:
        root, params = loaded_preset(path)
    except StopIteration as error:
        raise ValueError(f"{path}: state does not contain a readable Equator2 preset tree.") from error
    if root.get("uuid") != expected_uuid:
        raise ValueError(f"{path}: preset UUID does not match the input.")
    values = [value for field, value in params if field == "Voice Count"]
    if len(values) != 1:
        raise ValueError(f"{path}: expected one Voice Count record, got {len(values)}.")
    value = str(values[0])
    try:
        numeric = Decimal(value)
    except InvalidOperation as error:
        raise ValueError(f"{path}: invalid Voice Count value {value!r}.") from error
    if not numeric.is_finite():
        raise ValueError(f"{path}: invalid Voice Count value {value!r}.")
    return value


def run_probe(probe, work, candidates):
    results = []
    for index, value in enumerate(candidates):
        prefix = work / f"case-{index:03d}"
        preset = prefix.with_suffix(".equatorpreset")
        bootstrap = prefix.with_suffix(".bootstrap.equatorpreset")
        first = prefix.with_suffix(".state")
        reopened = prefix.with_suffix(".reopened.state")
        data = make_preset("init", {"Voice Count": str(value)})
        preset.write_bytes(data)
        bootstrap.write_bytes(make_preset("init"))
        uuid = re.search(rb'<EQUATOR_PRESET [^>]*?uuid="([0-9a-f]+)"', data).group(1).decode()

        for label, args in (
            ("load", ["--load-preset", str(preset), "--dump-state", str(first)]),
            # A fresh Studio Player process has no Equator2 node until a preset loads.
            ("reopen", ["--load-preset", str(bootstrap), "--set-state-file", str(first),
                        "--pump-ms", "8000", "--dump-state", str(reopened)]),
        ):
            with prefix.with_suffix(f".{label}.log").open("w", encoding="utf-8") as log:
                subprocess.run([str(probe), *args], cwd=ROOT, stdout=log,
                               stderr=subprocess.STDOUT, check=True, timeout=600)

        loaded = read_voice_count(first, uuid)
        reloaded = read_voice_count(reopened, uuid)
        results.append({
            "candidate": value,
            "loaded": loaded,
            "reloaded": reloaded,
            "loadMatches": Decimal(loaded) == value,
            "reloadMatches": Decimal(reloaded) == value,
        })

    report = {
        "fixtureSha256": hashlib.sha256(SOURCES["init"].read_bytes()).hexdigest(),
        "cases": results,
    }
    (work / "readback.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True, help="Path to solstice-vst3-probe.exe")
    parser.add_argument("--output", type=Path, required=True, help="New directory outside the repository and Git worktrees")
    parser.add_argument("candidates", type=int, nargs="+", help="Candidate integer counts")
    args = parser.parse_args()
    if len(set(args.candidates)) != len(args.candidates):
        parser.error("Candidate counts must be distinct.")
    probe = args.probe.resolve(strict=True)
    if not probe.is_file():
        parser.error("The probe must be a file.")
    try:
        output = new_output(args.output)
        report = run_probe(probe, output, args.candidates)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
