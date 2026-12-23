"""Separates one PRISM clip with DeFormer-S on the CPU.

Solstice starts this script with the private Python runtime that
Setup-DeFormer.ps1 installs. The input is a raw file of 32-bit float samples at
44.1 kHz: the left channel, then the right channel. The output has the same
layout for each of the 12 DeFormer stems, in model order. The script writes the
output to a temporary file and renames it at the end, so Solstice never reads a
partial file. While the model runs, the script writes the completed fraction
to the progress file. Exit code 0 means success. Each error goes to stderr.
"""
import argparse
import os
import sys

parser = argparse.ArgumentParser()
parser.add_argument("--checkpoint", required=True)
parser.add_argument("--input", required=True)
parser.add_argument("--frames", type=int, required=True)
parser.add_argument("--output", required=True)
parser.add_argument("--progress")
parser.add_argument("--threads", type=int, default=1)
args = parser.parse_args()
for name in ("OMP_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ[name] = str(max(1, args.threads))

import numpy as np  # noqa: E402
import torch  # noqa: E402
from deformer import SLOT_NAMES, Separator, load_model  # noqa: E402
from deformer.model.blocks import JointFusionLayer  # noqa: E402

SAMPLE_RATE = 44_100

# The decoder folds the 12 stems into one batch. A fusion layer then holds a
# tensor of about 10 GB. The rows are independent, so one stem at a time gives
# the same samples with less memory.
_fuse = JointFusionLayer._fuse
JointFusionLayer._fuse = lambda self, x, skip: torch.cat(
    [_fuse(self, a, b) for a, b in zip(x.split(1), skip.split(1))])


def report_progress(model) -> None:
    """Writes the completed fraction after each large block of the model.

    The weights are the measured share of the CPU time of each block.
    """
    if not args.progress:
        return
    blocks = [(block, 1.0) for block in model.encoder]
    for layer in model.bottleneck.blocks:
        blocks += [(layer.time_attn, 11.0), (layer.freq_attn, 11.0), (layer.mlp, 6.0)]
    blocks += [(fusion, 29.0) for fusion in model.fusions]
    total = sum(weight for _, weight in blocks)
    state = {"done": 0.0}

    def done(weight):
        def hook(*_):
            state["done"] += weight
            # Solstice reads the file while the model runs. A failed write only skips one update.
            try:
                partial = args.progress + ".partial"
                with open(partial, "w", encoding="ascii") as file:
                    file.write(f"{min(1.0, state['done'] / total):.4f}")
                os.replace(partial, args.progress)
            except OSError:
                pass
        return hook

    for block, weight in blocks:
        block.register_forward_hook(done(weight))


def main() -> int:
    torch.set_num_threads(max(1, args.threads))
    mix = np.fromfile(args.input, dtype="<f4")
    if args.frames <= 0 or mix.size != 2 * args.frames or not np.isfinite(mix).all():
        print("The input audio does not have the expected size.", file=sys.stderr)
        return 2
    model = load_model(args.checkpoint, device="cpu")
    if int(model.cfg.sample_rate) != SAMPLE_RATE or list(model.cfg.sources) != list(SLOT_NAMES):
        print("The checkpoint does not have the expected stems.", file=sys.stderr)
        return 3
    report_progress(model)
    stems = Separator(model, overlap=0.5, batch_size=1).separate_tensor(
        torch.from_numpy(mix.reshape(2, args.frames).copy())).numpy()
    if stems.shape != (len(SLOT_NAMES), 2, args.frames) or not np.isfinite(stems).all():
        print("DeFormer returned stems of an unexpected size.", file=sys.stderr)
        return 4
    partial = args.output + ".partial"
    stems.astype("<f4").tofile(partial)
    os.replace(partial, args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
