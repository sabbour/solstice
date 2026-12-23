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
It stops product work if fewer than 32 of 40 clean targets close 80% of the gap.
