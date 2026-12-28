"""Runs PRISM training from features rendered and separated on the VM.

runner.py starts this script with --data and --out. Extra arguments go to
train.py.
"""
import argparse
import subprocess
import sys
from pathlib import Path


def run(*command):
    print("running:", " ".join(map(str, command)), flush=True)
    subprocess.run([sys.executable, "-u", *map(str, command)],
                   cwd=Path(__file__).parent, check=True)


def require_directory(root, name):
    path = root / name
    if not path.is_dir():
        raise SystemExit(f"missing required dataset folder: {name}")
    return path


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args, train_args = parser.parse_known_args(argv)
    code = Path(__file__).parent
    features = require_directory(args.data, "factory-data")
    separated = require_directory(args.data, "factory-separated")
    run(code / "train.py", "--dataset", features, "--augmentation", separated,
        "--output", args.out, *train_args)


if __name__ == "__main__":
    main()
