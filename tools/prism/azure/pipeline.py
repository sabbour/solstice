"""Runs HTDemucs separation and then training in one GPU job.

runner.py starts this script with --data and --out. The separated features go
to <out>/separated, so the runner uploads them with the model. Extra
arguments go to train.py.
"""
import argparse
import subprocess
import sys
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("--data", type=Path, required=True)
parser.add_argument("--out", type=Path, required=True)
args, train_args = parser.parse_known_args()
code = Path(__file__).parent
separated = args.out / "separated"


def run(*command):
    print("running:", " ".join(map(str, command)), flush=True)
    subprocess.run([sys.executable, "-u", *map(str, command)], cwd=code, check=True)


if (args.data / "raw").is_dir():
    run(code / "separate.py", "--input", args.data, "--output", separated, "--device", "cuda")
    train_args += ["--augmentation", str(separated)]
run(code / "train.py", "--dataset", args.data, "--output", args.out, *train_args)
