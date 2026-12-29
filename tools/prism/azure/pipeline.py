"""Runs PRISM training from features rendered and separated locally.

runner.py starts this script with --data and --out. Extra arguments go to
train.py.
"""
import argparse
import json
import subprocess
import sys
from pathlib import Path


def run(*command):
    print("running:", " ".join(map(str, command)), flush=True)
    subprocess.run([sys.executable, "-u", *map(str, command)],
                   cwd=Path(__file__).parent, check=True)


def optional_directory(root, name):
    path = root / name
    return path if path.is_dir() else None


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--feature-mode", choices=("fine",), default="fine")
    args, train_args = parser.parse_known_args(argv)
    code = Path(__file__).parent
    features = args.data / "factory-data"
    if not features.is_dir():
        raise SystemExit("missing required dataset folder: factory-data")
    privacy = json.loads((features / "privacy.json").read_text())
    binding = privacy.get("binding")
    if not isinstance(binding, str) or not binding:
        raise SystemExit("missing required dataset binding")
    command = [code / "train_and_export.py", "--dataset", features,
               "--feature-mode", args.feature_mode, "--output", args.out]
    separated = optional_directory(args.data, "factory-separated")
    if separated:
        command.extend(("--augmentation", separated))
    run(*command, *train_args)
    labels_path = args.out / "labels.json"
    labels = json.loads(labels_path.read_text())
    labels["dataset_binding"] = binding
    labels_path.write_text(json.dumps(labels))


if __name__ == "__main__":
    main()
