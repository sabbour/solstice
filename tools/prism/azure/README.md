# PRISM Azure training

Render factory features and separate clips with `render-local.ps1`. The script
snapshots the local preset and asset map, records that binding in each output
folder, and validates both on resume. Factory files, samples, wavetables, raw
audio, completion markers, and render maps stay local.

```powershell
.\render-local.ps1 `
  -DataFolder 'D:\prism-training\dataset' `
  -PresetRoot 'C:\ROLI\Factory Library\Presets' `
  -AssetRoot 'C:\ROLI\Factory Library' `
  -GeneratorArgs '--workers 8' `
  -Separate `
  -SeparationModel 'D:\models\htdemucs_6s_fp16weights.onnx'
```

Add `-Upload` and `-CodeFolder` to pass the completed local dataset to `run.ps1`.
The wrapper always uses `pipeline.py` as the training entry point. The upload
path sanitizes the data again and sends only NPZ feature arrays plus numeric
JSON and JSONL labels. It keeps existing cloud data unchanged.

After training, download `labels.json` and run `hydrate_labels.py` with the same
local render map, preset roots, and asset root.
