# PRISM matching lab

The lab renders only edits from the blank init MPE document. It uses the native
`solstice_prism_synth_probe` target and keeps audio and reports outside Git.

Build the probe from the repository root:

```powershell
./tools/dev.ps1 configure -Preset x64-release
cmake --build build/x64-release --target solstice_prism_synth_probe -j 2
```

Run the score checks and the clean baseline:

```powershell
python -m unittest discover -s tools/prism/synthesis -p test_objectives.py -v
python tools/prism/synthesis/baseline.py --budget 200 --long-budget 5000 --seeds 5
```

Set `PRISM_LAB_DIR` to change the local report folder. Set `PRISM_PROBE` to use
a probe from another build. Set `PRISM_WORKERS` to change the render worker count.
The baseline writes each result to `baseline.jsonl` and resumes from that file.
It reports gaps without a pass threshold or a stop rule.

Generate and verify joint-flow training data:

```powershell
python tools/prism/synthesis/dataset.py --count 100 --workers 4 --verify
python tools/prism/synthesis/dataset.py --count 25000 --workers 8
python tools/prism/synthesis/dataset.py --count 25000 --check
```

Each instrument has two phrases. The pilot checks native replay and labels.
The full run resumes completed shards in `C:\Users\asabbour\SolsticeLocal\prism-synthesis\flow-data`.
It stores settings, note grids, stereo 128-band log-mel features, and render hashes.
It does not store raw audio. The current generator uses the blank init MPE base
with built-in sine, triangle, square, pulse, and sawtooth wavetables and built-in
noise. It uses no factory or user presets, samples, or external wavetables.

Generate factory training data with installed presets and assets:

```powershell
python tools/prism/synthesis/factory_dataset.py generate --shard-start 0 --shard-end 10 --workers 8 --verify
python tools/prism/synthesis/factory_dataset.py verify --shard-start 0 --shard-end 10 --verify
python tools/prism/synthesis/factory_dataset.py examples
```

The x64 VM and ARM64 build each provide `solstice_prism_factory_probe`.
Set `PRISM_PROBE` to its executable when it is outside the default x64 build.
For native ARM64 rendering without the full app, build `solstice_prism_render_probe`:

```powershell
./tools/dev.ps1 configure -Preset arm64-release
cmake --build build/arm64-release --target solstice_prism_render_probe -j 2
```

Each shard holds ten presets and up to 72 clips per preset. The last six
variations per preset are reserved for validation. Shards do not overlap across
machines; give each machine an exclusive range and the same seed.
The script records the seed, source roots, and probe version in its manifest.
Factory files and generated audio stay outside Git.
MPE and Standard copies share one class ID. The generator scans the installed
factory files with the current native probe and writes skipped presets to
`skipped.json` and `skipped.jsonl`.

Train on Linux with PyTorch and export ONNX:

```bash
python -m pip install numpy torch onnx
python tools/prism/synthesis/train.py --dataset /data/factory-data --output /data/prism-model --epochs 40
```

The output contains a checkpoint, metrics, `model.onnx`, and the class and asset
label map. The trainer uses CUDA when available. Set `--device cpu` to force CPU.

Run a trained-model listening test on local references:

```powershell
python tools/prism/synthesis/listening.py --model <model-folder> --candidates <references> --output <listening-folder>
```

The script reads Basic Pitch notes from the selected stem and uses the trained
model's top four available factory classes. It renders each original and
predicted edit, then refines the best copy. The distance adds an onset envelope,
an octave penalty, and a penalty for gain above 6 dB to the design distance.
Each folder holds the reference, level-matched result, predicted audio, the
saved presets, notes, and the model and refinement evidence. The script does not
build the probe. Set `--probe` to an existing factory probe. Set `--render-probe`
to an existing native render-only probe when the note probe uses another architecture.
