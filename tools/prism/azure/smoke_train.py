"""Smoke test for the PRISM training job.

It proves that the job sees the GPU, reads the downloaded features, trains, and
writes a model that the runner uploads. It is not the PRISM model.
"""
import argparse
import json
import time
from pathlib import Path

import numpy as np
import torch

parser = argparse.ArgumentParser()
parser.add_argument("--data", type=Path, required=True)
parser.add_argument("--out", type=Path, required=True)
parser.add_argument("--steps", type=int, default=200)
args = parser.parse_args()

device = "cuda" if torch.cuda.is_available() else "cpu"
print("device", device, torch.cuda.get_device_name(0) if device == "cuda" else "")
files = sorted(args.data.rglob("*.npz"))
if not files:
    raise SystemExit("no .npz files in the dataset")
z = np.load(files[0], allow_pickle=False)
x = torch.tensor(z["X"], dtype=torch.float32, device=device)
y = torch.tensor(z["C"], dtype=torch.float32, device=device)
x = (x - x.mean(0)) / (x.std(0) + 1e-6)
model = torch.nn.Sequential(torch.nn.Linear(x.shape[1], 256), torch.nn.GELU(),
                            torch.nn.Linear(256, y.shape[1])).to(device)
opt = torch.optim.AdamW(model.parameters(), lr=1e-3)
start = time.time()
for step in range(args.steps):
    i = torch.randint(0, x.shape[0], (64,), device=device)
    loss = torch.nn.functional.l1_loss(model(x[i]), y[i])
    opt.zero_grad()
    loss.backward()
    opt.step()
    if step % 50 == 0:
        print(f"step {step} loss {loss.item():.4f}")
seconds = time.time() - start
args.out.mkdir(parents=True, exist_ok=True)
torch.save(model.state_dict(), args.out / "model.pt")
(args.out / "metrics.json").write_text(json.dumps({
    "device": device, "steps": args.steps, "final_loss": loss.item(),
    "steps_per_second": args.steps / seconds, "files": [f.name for f in files],
}, indent=2))
print("done", json.dumps({"loss": loss.item(), "steps_per_second": args.steps / seconds}))
