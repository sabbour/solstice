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

## From scratch GPU training

The scratch trainer uses a separate frozen dataset and the existing
`rg-solstice-prism-train` T4 job. It does not use factory data or labels.
The package contains finite FP16 `features`, integer `patches`, `plans`,
`valid`, boolean `valid_frames`, and numeric labels and masks. It excludes
native documents, note grids, raw audio, assets, private maps, and credentials.
It retains native completion and document hashes, plus exact public schema
bytes and the native manifest. The package encodes categorical IDs, family and
split as integers. The trainer restores the public IDs and fixed split.

Run the package command from the repository root. Set `--patch-count 7500` for
the 7,500-patch run, or to the number of fully completed 100-patch shards
available when Azure is ready. The command refuses incomplete or changed shards.
Use `--available` instead of `--patch-count 7500` to freeze all contiguous
completed shards if Azure is ready sooner.
Use a new immutable prefix for each frozen dataset. Keep the final full-corpus
run separate and use a different output run ID.

Replace the path placeholders with your local folders. Keep the native corpus
and output folders outside Git. Choose a new, empty output folder and unique
dataset and run IDs. The code folder must not exist.

```powershell
$root = (git rev-parse --show-toplevel)
$native = 'C:\path\to\native-corpus'
$work = 'C:\path\to\empty-run-folder'
$package = Join-Path $work 'frozen-package'
$code = Join-Path $work 'public-code'
$python = 'python'
$resourceGroup = 'rg-solstice-prism-train'
$prefix = 'scratch-frozen-7500-unique-prefix'
$runId = 'scratch-7500-unique-run'
$registry = az acr list -g $resourceGroup --query '[0].name' -o tsv
$imageTag = 'scratch-unique-image-tag'
$image = "$registry.azurecr.io/prism-train:$imageTag"
& $python "$root\tools\prism\synthesis\scratch_transfer.py" package --dataset $native --output $package --patch-count 7500
& $python "$root\tools\prism\synthesis\scratch_transfer.py" validate --dataset $package
& "$root\tools\prism\azure\scratch-cloud.ps1" -Action code -Root $root -Code $code
az acr build -r $registry -t "prism-train:$imageTag" --no-logs "$root\tools\prism\azure"
& "$root\tools\prism\azure\scratch-cloud.ps1" -Action upload -Package $package -Prefix $prefix -ResourceGroup $resourceGroup
& "$root\tools\prism\azure\scratch-cloud.ps1" -Action launch -Package $package -Code $code -Prefix $prefix -RunId $runId -ResourceGroup $resourceGroup -Image $image -Epochs 40 -BatchSize 8
```

To reuse an image, list tags with `az acr repository show-tags -n $registry --repository prism-train -o tsv`.
Select an image built from this branch with `scratch_bootstrap.py`. The existing
job image does not include that file. Use the full image name for `-Image`.

The runner downloads metadata and compressed numeric labels, not feature shards.
It downloads FP16 shards on demand and verifies each blob hash before loading.
The cache keeps two shards on disk and two in memory. The job writes
`checkpoint.pt`, `metrics.jsonl`, `coverage.json`, `model.onnx` and `manifest.json`.
The launch overrides the command to load the public runner from the code prefix.
The launch does not update the shared job definition.
Use the same immutable prefix and run ID to resume; use a new run ID for a
different frozen dataset. The 7,500-patch run is not full-corpus proof.
Add `-Resume` to the launch command to restore the checkpoint and metrics from
the same run ID.

### Bounded isolated Scratch pilot

The opt-in pilot leaves the shared `job-prism-train` and its defaults unchanged.
It requires a separately provisioned Manual ACA job, an empty output run ID,
an immutable dataset prefix, an explicit storage account, and a full image digest.
The launcher checks that exact account in the selected resource group and
Azure subscription. It never selects the first account for a pilot.
If the job names a storage account, it must match the explicit account.
It refuses an active or unknown job execution and any existing code or output
under the run ID. It also refuses an output ID equal to the dataset prefix.
The job must use a user-assigned managed identity with storage access.
The caller uses standard Azure login and needs blob read and code write access.
The caller must independently provision the job, quota and registry access.
Use a new run ID for each attempt. The pilot does not support resume.
Add `-FamilyMixed` to the pilot launch to forward `--family-mixed` once.
It keeps the grouped row selection and cap. Streamed mixing bounds decoded and
disk caches to twice the waveform choices for that training call, then restores
the prior limits. Default and non-pilot launches keep their existing behavior.

Generate the public code folder and manifest from the exact commit. Keep the
manifest outside the code folder. Pin the exact bytes of the sanitized v1
`transfer.json` and the generated manifest. The launcher checks both local and
remote transfer hashes and all public files before it uploads code or starts
the job. The bootstrap then checks the downloaded public runner against the
manifest before execution. The runner checks the full code and transfer again.
No data upload is part of this launch.

```powershell
$pilotJob = 'job-prism-pilot-829-unique'
$storageAccount = '<approved-storage-account>'
$runId = 'scratch-pilot-829-unique'
$code = Join-Path $work 'pilot-public-code'
$codeManifest = Join-Path $work 'public-code-manifest.json'
& "$root\tools\prism\azure\scratch-cloud.ps1" -Action code -Root $root -Code $code -CodeManifest $codeManifest
$transferSha = (Get-FileHash (Join-Path $package 'transfer.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$codeSha = (Get-FileHash $codeManifest -Algorithm SHA256).Hash.ToLowerInvariant()
# Resolve the separately built image tag to its immutable digest before launch.
$image = az acr repository show -n $registry --image "prism-train:$imageTag" --query digest -o tsv
$image = "$registry.azurecr.io/prism-train@$image"
& "$root\tools\prism\azure\scratch-cloud.ps1" -Action launch -Pilot -JobName $pilotJob -StorageAccount $storageAccount -Package $package -Code $code -Prefix $prefix -RunId $runId -ResourceGroup $resourceGroup -Image $image -MaxSteps 2500 -TransferSha256 $transferSha -CodeManifest $codeManifest -CodeManifestSha256 $codeSha -Epochs 1 -BatchSize 8
```

Build the pilot image from this candidate's `tools/prism/azure` folder and pin
its digest. The updated `scratch_bootstrap.py` must be present in that image.
An older pinned job image without that file, or with the old unverified
bootstrap, cannot run this pilot. The old bootstrap fails closed when the
downloaded runner sees that no bootstrap verification took place. Do not bypass
that failure with another entry point or edit the shared job. The script does
not inspect image contents; confirm the build and digest independently before
launch.

## Combine 200,000 patches

Run `scratch_combine.py` with a local package for completed patches 0–9,999
and the cloud source for disjoint shards 100–1,999. The command streams one
shard per worker, strips note grids, checks source hashes and fixed splits,
and writes immutable sanitized blobs to the training account. It publishes the
100 local shards and the common manifest, schemas and vocabulary before cloud
work. Pass the retained tail, pilot and final native roots for the cloud
allocations that were rendered before the storage relay. The command verifies
their native completion hashes, reconstructs sanitized descriptors and
reconciles any existing source objects without overwriting them. It keeps a
small state file for resume. A watch run stops at 2,000 shards
without publishing the final manifest. Run `--finalize` separately to verify
every remote file and publish `transfer.json` only after all shards cover
200,000 patches exactly once.

```powershell
& $python "$root\tools\prism\synthesis\scratch_combine.py" --source-account <render-storage> --target-account <training-storage> --target-prefix <new-200k-prefix> --local-package $package --state <state-file> --tail-root <tail-verified> --pilot-root <pilot-verified> --final-root <final-timed> --workers 4 --watch
& $python "$root\tools\prism\synthesis\scratch_combine.py" --source-account <render-storage> --target-account <training-storage> --target-prefix <new-200k-prefix> --local-package $package --state <state-file> --finalize --workers 8
```

Use `--cloud-only --start-shard 500 --end-shard 1999 --reverse` with a copy
of the verified local state for a separate cloud worker. It writes the same
immutable target and never finalizes. Merge its output state with `--merge-state`
before explicit finalization. The merge rejects conflicting shard hashes.
Finalization uses `--workers` to verify shards in parallel. It writes the
transfer manifest after every check passes.

The 7,500-patch T4 pilot took 3m40s including startup. The live run measured
about two minutes per epoch. At that rate, 200,000 patches take about
53 minutes per epoch, or 35 hours for 40 epochs. The 24-hour deadline needs
at least a 1.5x speedup or a shorter epoch budget agreed separately.

Use an isolated A100 job for a benchmark, not a shared Mizan job. The existing
T4 run stays unchanged. Compare batch sizes 8, 32 and 64 on the same frozen
development split and seed. The model is small, so measure before assuming
an A100 speedup. The 200k feature shards occupy about 61.6 GB in memory.
An A100 with 220 GiB can hold all 2,000 decoded shards with `--shard-cache 2000`.
The default cache holds two shards. The disk cache stays bounded at two shards.
The benchmark must report epoch time, validation loss and checkpoint parity.
