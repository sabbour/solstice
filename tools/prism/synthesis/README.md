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

Generate independent From scratch labels and fixed-pitch plans with
`scratch_dataset.py`. The generator uses the native probe and the existing
schema. It writes patch labels and plans under a local output folder outside Git.
It does not need a factory library, assets, or a cloud account.

```powershell
python tools/prism/synthesis/scratch_dataset.py --output C:\Users\asabbour\SolsticeLocal\prism-scratch-unique --count 4 --workers 1 --verify
python tools/prism/synthesis/scratch_dataset.py --output C:\Users\asabbour\SolsticeLocal\prism-scratch-unique --count 4 --plans-only
python tools/prism/synthesis/scratch_dataset.py --output C:\Users\asabbour\SolsticeLocal\prism-scratch-corpus --count 50000 --workers 8
python -m unittest discover -s tools/prism/synthesis -p test_scratch_dataset.py -v
```

Generate the evaluation-only `waveform-holdout-v1` pilot and check its native baseline disjointness:

```powershell
$pilot = Join-Path $env:PRISM_HOLDOUT_ROOT 'pilot'
python tools/prism/synthesis/scratch_dataset.py --holdout waveform-holdout-v1 --part pilot --output $pilot --workers 1 --verify
python tools/prism/synthesis/scratch_dataset.py --holdout waveform-holdout-v1 --part pilot --output $pilot --check --base $env:PRISM_NATIVE_BASE
```

The pilot has 60 patches in `[600000,600060)`. Acceptance has 6,000 patches in `[601000,607000)`.
Use `--part acceptance` and a separate output folder for acceptance. Each patch has three two-second plans at velocity 100.
The pilot and acceptance use six families in round-robin order: sine, triangle, square, pulse, sawtooth, scratch-morph.
The manifest and rows use `evaluation`, not `train` or `validation`. The trainer and numeric transfer reject evaluation rows.
Repeat `--base` for available native baseline roots. The check reports partial coverage as incomplete.
It checks canonical parameter fingerprints against native documents and their completion hashes. The fingerprint excludes the wavetable.
`--check` requires every requested part ID, native render completion and file hashes, and recorded exact replay for each plan.
Use `--start` and `--count` only to check a smaller explicit range. `--plans-only` writes proposals, not native proof.
Set `PRISM_HOLDOUT_ROOT` outside Git and `PRISM_NATIVE_BASE` to an available native baseline root.

### Compare Factory retrieval on development clips

`factory_retrieval.py` compares the first four classifier choices with four feature matches.
It also tests 16 feature matches. Each list contains distinct installed presets.
The tool reads the local `factory-stereo-logmel-64-v2` cache and matches content hashes to the bundled labels.
It uses nine unedited performances per preset: MIDI pitches 48, 60 and 72 at velocities 48, 80 and 112.

Use a local development folder for each clip. Keep the blind set, pilot and acceptance set separate.
Supply `separation.json` with a `keys` stem path, `logits.txt` with one raw classifier logit per class,
and a JSON array of `[startSeconds, endSeconds, midiNote]` rows. Extra row fields have no effect.
Use the actual note source in the report name. The file name does not identify the transcription model.

Set `PRISM_PROBE` to a seed-capable offline probe. Set `PRISM_LAB_DIR` to a local work folder.
Use a new output path for each run.

```powershell
$env:OPENBLAS_NUM_THREADS = '1'
$env:OMP_NUM_THREADS = '1'
python tools\prism\synthesis\factory_retrieval.py --cache $cache --presets $presets --notes large-keys.json --output $report $clip1 $clip2
python -m unittest discover -s tools\prism\synthesis -p test_factory_retrieval.py
```

The index compares the first 100 ms with the next 200 ms or the rest of the strike, whichever ends first.
It uses normalized stereo mel power, relative 3 to 8 kHz energy and the change in level.
The closest performance sets each preset's rank. The query and index use the same 64 bands and 100 ms hop.

One worker renders each distinct candidate on the supplied notes at velocity 100 with seed 68.
Silent, nonfinite and over-limit renders cannot win. The lowest stereo spectral error from `joint_precision.py` wins each list.
The report also gives the log-mel error and three independent differences at the original note times.
These are time to peak, level drop from peak to the last 50 ms and the treble share in the first 80 ms.
The differences use mean absolute error. Negative treble bias means that the candidate lacks treble.

The default recall check plays a separate four-note phrase at velocity 92 on 32 evenly spaced eligible class IDs.
It compares the known preset's rank with both methods. Use `--known 0` to skip this step on repeat runs.
Songs have no known preset. Their scores measure unedited starts on the same notes.

For a second performance, run `--known 3 --replay 3` without clip folders.
The tool selects each winner on the first phrase, then opens a byte copy on new notes at velocity 113.
It deletes each copy after the render. The second phrase contains a chord and different pitches and durations.
The `reopened` field maps each winning class ID to its errors. A null score marks an invalid render.

#### First development measurements

The first three completed comparisons used 9,378 cached performances from 1,042 eligible presets.
The cached probe hash starts with `ef07bc74` and the evaluation probe hash starts with `94839efe`.
Each cell gives the whole-clip spectral error and the attack treble error in dB. Lower values are better.

| Development clip and note source | Classifier 4 | Features 4 | Features 16 | Wider winner rank, features / classifier |
| --- | --- | --- | --- | --- |
| Repeated keyboard chords, fixed notes | 0.866 / 13.16 | 0.902 / 7.41 | 0.801 / 1.22 | 9 / 197 |
| Lead, Basic Pitch | 0.948 / 12.76 | 0.985 / 10.88 | 0.894 / 5.33 | 8 / 259 |
| Bass, Basic Pitch | 0.833 / 10.12 | 0.729 / 8.77 | 0.729 / 8.77 | 2 / 130 |

Keep the classifier as the control. At equal cost the feature search lost on whole-clip error for the keyboard and lead.
The wider search reduced the keyboard treble error but increased its decay error from 1.02 to 1.98 dB.
On the bass, feature retrieval increased the time-to-peak error from 66 to 116 ms.
The two Basic Pitch comparisons use the original note files, not the later Large transcriptions.

#### Learn a distance from numeric features

Use the same local cache and probe for the held-preset comparison. Choose a new report path.

```powershell
$env:OPENBLAS_NUM_THREADS = '1'
$env:OMP_NUM_THREADS = '1'
python tools\prism\synthesis\factory_retrieval.py --cache $cache --presets $presets --metric --known 32 --replay 6 --output $report
```

The fit excludes all nine performances of each query preset. The search still covers all 1,042 presets.
The classifier already knows these identities. It serves as the control for the installed library.
The query uses a different four-note phrase, velocity and render seed from the index.

The descriptor averages the first two 100 ms frames across strikes. It keeps the mid and side log-mel bands separate.
It subtracts the loudest band and limits the range to ten natural log units. Each preset has one mean descriptor.
The simple comparison centers these descriptors on the training mean and ranks them by cosine similarity.
The trained comparison also scales them by the variation between performances of the same training preset.
It adds 10% of the mean diagonal to the scatter matrix diagonal before the Cholesky solve.

The `recall` rows give one-based ranks. The first six queries compare four starts per method on identical notes.
The spectral score selects each winner before the second phrase. The `reopened` scores use that second phrase.

| Method | First of 32 | First four | First 16 |
| --- | ---: | ---: | ---: |
| Bundled classifier | 25 | 29 | 31 |
| Original feature distance | 2 | 6 | 11 |
| Mean descriptor | 7 | 13 | 17 |
| Trained distance | 12 | 13 | 19 |

The descriptor accounts for the top-four improvement over the original feature distance.
Training improves the first choice but does not close the gap to the classifier.

The `cached_recall` rows use a separate fit. From the other 1,010 sorted identities, the experiment reserved every twelfth for development.
It selected every fifth of the rest for evaluation. Both selections start at the first eligible identity.
The fit excludes the 32 original queries and these 185 evaluation identities.
The three queries per preset use cache variants 9 to 11: a melody, repeated strikes and a chord.
The original distance found 228 of 555 in four starts. The mean descriptor found 247 and the trained distance found 462.
These queries share the cache engine and familiar pitches. They do not predict the improvement on new notes.

### Compare Factory and Scratch starts

`joint_precision.py` renders the same pilot notes through both models before refinement.
It checks each reference against its replay hash. Both Factory models rank the same 1,042 installed presets by class.
The test compares the first choice with the best spectral match among the first four unedited presets.
Scratch uses the bundled 7,500-patch model and two exports from the 200,000-patch run.

Use the pilot folder from the preceding command. Set `PRISM_PROBE` to the same native probe.
Set `$previous` to the epoch 27 Factory folder with `model.onnx` and `factory-match-labels.json`.
Set `$epoch1` and `$epoch8` to the Scratch ONNX files. Install NumPy, SciPy and ONNX Runtime in the lab environment.

```powershell
$presets = 'C:\Users\Public\Documents\ROLI\Equator2\Factory Library\Presets'
python tools\prism\synthesis\joint_precision.py --pilot $pilot --previous $previous --epoch1 $epoch1 --epoch8 $epoch8 --presets $presets --output "$pilot\joint.json"
```

The default run uses all 60 pilot patches. For a short run with one patch per family, add `--patches 6`.
The report gives two errors per clip and their means. Lower values indicate a closer match.
The first is stereo spectral convergence with 512, 1024 and 2048 sample windows after gain and onset alignment.
The second is the lab mid-side log-mel error after gain alignment. The Factory selection uses the first error alone.

For the full pilot, compare both errors and the Scratch waveform choices with the bundled models:

```powershell
python tools\prism\synthesis\joint_report.py --pilot $pilot --scores "$pilot\joint.json" --base $env:PRISM_NATIVE_BASE --epoch1 $epoch1 --epoch8 $epoch8 --output "$pilot\report.json"
```

Use the default 100-patch shard size when you generate the pilot. Repeat `--base` for each available native corpus.
The report checks the pilot hashes, plans and fingerprints. The `proof` field gives the scope of the native overlap check.
The report scores Scratch choices from the pilot feature archive. Each `counts` row gives predictions in `families` order for one true family.
Precision is `null` for a family with no predictions. That family contributes zero to macro precision.

Each delta subtracts the bundled start from the candidate. The report uses 10,000 paired bootstrap draws with seed 68.
Each draw samples ten patches per family with replacement and keeps all three plans together.
The 95% interval uses the 2.5th and 97.5th percentiles of the defined draws. The report gives their count.
The pilot measures uncertainty across these patches. Keep the pilot separate from model selection and the 6,000-patch acceptance run.

### Calibrate Scratch waveform starts

`scratch_starts.py` fits a family-balanced ridge classifier on the first eight native baseline shards and Pulse v1 shard `005000`.
It uses the three training notes per patch. It skips validation patches and rejects duplicate training or pilot parameters.
The input combines the mean-centered mid spectrum, adjacent band differences and variation over frames 10 through 39.

Set `PRISM_PROBE` to the pilot probe. Set `PRISM_LAB_DIR` to a writable local folder.
Use native corpus roots with their `documents` and `completion` folders. Choose a new output folder.

```powershell
$env:OPENBLAS_NUM_THREADS = $env:OMP_NUM_THREADS = $env:MKL_NUM_THREADS = '1'
python tools\prism\synthesis\scratch_starts.py --base $base --pulse $pulse --pilot $pilot --output build\starts-829 --patches 60
```

The default run compares 12 patches. It checks the 300-second budget between patches.
The output contains local `weights.npy` and `results.json`. The bundled ONNX model stays unchanged.
Each patch starts with the bundled prediction. Two more arms keep that start and include Pulse.
Each fills three distinct slots in rank order from the bundled logits or the new classifier.
To lock the decoded waveform, add `--pin "Source 1 Wavetable"`. A position pin also prevents waveform changes.

The test selects the lowest lab spectral error on plan A, then replays the same edits on plan B.
Both plans use known MIDI and verified native reference hashes. Each score pair gives spectral and log-mel errors in that order.
The arms share identical renders. This benchmark compares starts before continuous refinement.

### Pulse supplement

Generate the versioned, train-only Pulse supplement in a separate folder:

```powershell
python tools/prism/synthesis/scratch_dataset.py --output <outside-repository>/pulse-v1 --supplement pulse-v1 --plans-only
python tools/prism/synthesis/scratch_dataset.py --output <outside-repository>/pulse-v1 --supplement pulse-v1 --workers 8
python tools/prism/synthesis/scratch_supplement.py check --dataset <outside-repository>/pulse-v1 --base <outside-repository>/frozen-7500 --base <outside-repository>/frozen-200k
python tools/prism/synthesis/scratch_supplement.py package --dataset <outside-repository>/pulse-v1 --start 500000 --end 501200 --output <new-folder>
python tools/prism/synthesis/scratch_supplement.py train --dataset <outside-repository>/frozen-200k --supplement <outside-repository>/pulse-v1 --output <new-output> --epochs 40
python tools/prism/synthesis/scratch_supplement.py evaluate --dataset <outside-repository>/frozen-200k --supplement <outside-repository>/pulse-v1 --output <training-output>
python -m unittest discover -s tools/prism/synthesis -p test_scratch_supplement.py -v
```

`pulse-v1` reserves 1,200 patches in `[500000,501200)`. The future base corpus
reserves `[0,500000)`. The current base generator still ends at 199,999.
The supplement uses the exact training pitches, velocities, and one-note pattern.
It never relabels frozen base patches or validation plans. The base Pulse family
stays in validation. Every supplement patch is Pulse and train-only, including
energy-gate redraws. Use an empty folder, not a base corpus folder.

### Scale Pulse training data: `pulse-v2`

`pulse-v2` reserves the next 10,000 train-only patches in `[510000,520000)`.
The existing `pulse-v1` keeps `[500000,501200)` and the base keeps `[0,500000)`.
The current base generator still stops at 199,999. The existing 200k job and
frozen 7,500 and 200k splits and note plans stay unchanged.
The supplement uses the same seed, plans, dataset version and canonical fingerprint
as `pulse-v1`. The fingerprint excludes only the wavetable and sorts the other
requested operations with numeric parameter values. It still rejects a collision
with base IDs or parameter fingerprints. The new supplement permits only Pulse
in source 1 and optional built-in Noise in source 2. It permits no external
sample, Sampler, Granular asset or synthetic `scratch-morph` table.
The v2 native render requires `--verify`: each plan must replay sample-identically
through the native probe. The native document and energy gates still apply.
The v2 check and package commands reject a row without native replay verification.
`--plans-only` is a separate deterministic proposal step, not a rendered shard.

Use a new Windows x64 CPU rendering VM. The commands below use only the public
source and an existing native probe. The base engine revision is
`add24611e09d8ab2429f18ae334df25206728ba7`; this slice leaves the engine unchanged.
Set `$probe` to the existing `solstice_prism_synth_probe.exe`, and set `$data`
to a new local folder outside Git. The public v2 transfer pin for the existing
probe is `37aba90f0bca04fbdf96937df3b4fc497109dadcaea43999c34eca83b10bcf72`.
Check the probe hash before rendering. Do not substitute a different probe
or access the active extra-300k worker.

```powershell
$root = 'C:\src\solstice'
git clone --branch prism/829-scale-pulse-data https://github.com/sabbour/solstice.git $root
git -C $root rev-parse HEAD
$python = 'python'
$probe = 'C:\prism\solstice_prism_synth_probe.exe'
$data = 'C:\prism-data\pulse-v2'
$package = 'C:\prism-data\pulse-v2-first-shard'
if ((Get-FileHash $probe -Algorithm SHA256).Hash.ToLower() -ne '37aba90f0bca04fbdf96937df3b4fc497109dadcaea43999c34eca83b10bcf72') { throw 'probe hash differs from the public pin' }
& $python "$root\tools\prism\synthesis\scratch_dataset.py" --output $data --supplement pulse-v2 --start 510000 --count 100 --shard-size 100 --workers 8 --probe $probe --verify
if ($LASTEXITCODE) { throw 'native first shard failed' }
& $python "$root\tools\prism\synthesis\scratch_supplement.py" check --dataset $data
if ($LASTEXITCODE) { throw 'first shard check failed' }
& $python "$root\tools\prism\synthesis\scratch_supplement.py" package --dataset $data --start 510000 --end 510100 --shard-size 100 --output $package
```

The first command writes native shard `005100` with 100 patches and 300 plans.
The `package` command produces a sanitized transfer package for that first shard.
The standalone generic training loader rejects a train-only package with
`training and validation rows required`. It still requires both splits.
Use `preflight` to validate a standalone supplement without changing that loader.
It checks the exact `transfer.json` SHA-256, the transfer file hashes, completion
and ranges, schema and vocabulary, feature shapes and masks, and Pulse source
coverage. It rejects validation rows, held-out patch IDs, missing hashes and
wrong versions. It reports the 300 rows and 100 patches without reading raw data.

Rerun only the preflight for the already rendered first 100 on the VM:

```powershell
& $python "$root\tools\prism\synthesis\scratch_supplement.py" preflight --dataset $package --supplement pulse-v2 --start 510000 --end 510100 --shard-size 100 --transfer-sha256 95f457eb82523386173a6187016f7f9d85c6409f81a28a483b8ebdcedc8c4407
```

The supplied hash identifies the unpublished numeric transfer. The command
does not render, package or publish anything. A changed transfer needs its
exact new hash. For a later package, compute it with
`(Get-FileHash (Join-Path $package 'transfer.json') -Algorithm SHA256).Hash.ToLower()`.
The generic failure comes from `scratch_model.py` loading a standalone
supplement, for example `python tools/prism/synthesis/scratch_model.py --dataset <package> --output <new-empty-folder>`.
The supplement preflight is not a fit or evaluation command. Use the existing
supplement `train` action with a frozen baseline to fit the model.

Use this separate command for the full 10,000 patches:

```powershell
& $python "$root\tools\prism\synthesis\scratch_dataset.py" --output $data --supplement pulse-v2 --start 510000 --count 10000 --shard-size 100 --workers 8 --probe $probe --verify
if ($LASTEXITCODE) { throw 'native 10k render failed' }
& $python "$root\tools\prism\synthesis\scratch_supplement.py" check --dataset $data
if ($LASTEXITCODE) { throw '10k check failed' }
& $python "$root\tools\prism\synthesis\scratch_supplement.py" package --dataset $data --start 510000 --end 520000 --shard-size 100 --output 'C:\prism-data\pulse-v2-10k'
```

The full run resumes completed shards in the same folder. Keep one writer for
that folder. For an overlap check against an available native baseline, add
`--base <native-frozen-7500>` or `--base <native-frozen-200k>` to `check`.
Repeat `--base` for each available native root. Do not claim full 200k
parameter disjointness without complete native provenance. The 200k package
alone is not native provenance. The generator and check never read raw assets,
presets or audio from the base.

An independent six-family product holdout can use 1,000 distinct patches per
family: 6,000 total and 18,000 plans. At 95% confidence, 1,000 independent
patches give about 3.1 percentage points at 50% for each family, and 6,000 give
about 1.3 points pooled. Count patches, not correlated plans, for these bounds.
Use a separate ID range and patch fingerprints disjoint from training and
development. Fix the holdout before model selection, and report each family
separately. This slice does not build that second pipeline.

`manifest.json` records the supplement identity and range. `supplement.json`
repeats that metadata for transfer. The native generator keeps the same dataset
version, feature contract, and energy gates. The package command selects explicit
shard ranges without renumbering IDs. Its transfer manifest keeps the existing
numeric transfer format and its sidecars preserve the native manifest and
supplement identity. The check and package command reject missing or mismatched
native supplement metadata. The check compares patch IDs and canonical parameter
fingerprints against supplied base folders. It excludes the wavetable from the
fingerprint so identical parameter combinations cannot hide behind a waveform
change. It does not read raw audio or change base files.
New supplement packages add `parameter-fingerprints.json`. Older supplement
packages without that sidecar cannot train. Use the native supplement or make
a new package for parameter comparison.

The optional `train` action combines a frozen baseline and a train-only
supplement in a temporary view. It uses the existing trainer, checkpoint,
resume and ONNX export. It accepts native or packaged inputs. It leaves the
baseline and supplement unchanged and refuses output inside either dataset.
The baseline keeps its own training and validation rows, including Pulse in
validation. The supplement adds only Pulse training rows. The action rejects
overlapping IDs or incompatible contracts. It reports waveform precision and
recall by split as JSON. The `evaluate` action reports the same metrics from
an existing checkpoint. Omit `--supplement` to evaluate a baseline alone.
Use `--max-steps` on both training commands to give the pilot arms equal
optimizer updates. Set the same seed and batch size and give each arm its own
empty output folder:

```powershell
python tools/prism/synthesis/scratch_model.py --dataset <frozen-7500> --output <baseline-output> --epochs 40 --batch-size 8 --seed 68 --device cuda --max-steps 80000
python tools/prism/synthesis/scratch_supplement.py train --dataset <frozen-7500> --supplement <pulse-package> --base <native-frozen-7500> --output <pulse-output> --epochs 40 --batch-size 8 --seed 68 --device cuda --max-steps 80000
```

Omit `--base` when the baseline is native. For a packaged baseline, repeat
`--base` for each native root that covers its shards. The example cap is a
total across epochs, not a cap per epoch. The trainer still evaluates after
each epoch and at the cap, then writes the checkpoint and exports ONNX.
The last `metrics.jsonl` record and `checkpoint.pt` report `optimizer_steps`.
`epoch_steps` and `train_examples` report the updates and rows in that epoch.
The training loss averages only those rows, including a short final batch.
The trainer rejects a cap that `--epochs` cannot reach before it creates the
output folder. It counts each shard's batches separately, including short batches.
The pilot cap does not support resume. Use a new output folder for a new run.
If the baseline is a transfer package, pass `--base <native-baseline>` for
each native root that covers its shards. The trainer checks the native
completion, document and label hashes against the transfer provenance.
For v2 cloud shards, it also checks the native feature hash and native probe
identity. It needs every packaged baseline patch and rejects parameter overlap.
The native roots can hold completion, documents and labels without feature
archives. A root can also hold shard subfolders, as in retained cloud data.
Resume requires a checkpoint from the same combined dataset binding. It does
not extend a baseline-only checkpoint.
Use `--stream` with a packaged v2 baseline to fetch only baseline FP16 shards
from Azure. The supplement stays local, native or packaged with local FP16.
The existing runner can download baseline metadata before training.
It uses `PRISM_STORAGE_ACCOUNT`, `AZURE_CLIENT_ID` and `PRISM_DATASET` for the
baseline prefix. The baseline feature archives need not be staged on C:.
Each run gets an exclusive temporary sibling cache folder, named
`.scratch-shards-<output>-<unique>`. The command removes it when it ends.
It leaves existing cache folders and files unchanged.
Use a separate output and run ID. The regular trainer and the live 200k
baseline keep their existing command and cloud prefix.

For a pilot, add `--family-mixed` to either training command. It mixes
the selected training rows across waveform families without changing their
multiset, shard batch sizes, update cap, split or validation order. The same
seed selects the same rows as the default shard order, then spreads each
family across those batches. It does not oversample or use validation rows.
`scratch_model.py` supports local and streamed mixed batches without resume.
The default and active 200k run stay unchanged. For local disk I/O, the
existing `--shard-cache` can hold more than the default two shards.
Use `--shard-cache 8` when a local run reads many distinct shards per batch.

For the [Phase 68 size comparison](../../../docs/design/phase-68-prism-match-quality.md#d-train-from-scratch-to-propose-different-instruments),
use the frozen #829 base plus Pulse v1 transfer and its matching schema files.
Run `scratch_model.py` twice with separate output folders. Give both runs
`--epochs 3 --batch-size 8 --seed 68 --family-mixed --max-steps 7500`.
Add `--large` to the second run. The default model averages all frequencies
in each time window. The larger model keeps 32 frequency groups per window
and learns a projection before the same prediction heads. This compares
27,080 and 4,988,632 parameters with the same inputs, labels and batch order.
The checkpoint records the architecture for `--export-only`.

Set `PRISM_PROBE` to the native probe that produced the transfer. Set
`PRISM_LAB_DIR` to a local run folder. Each model folder must contain its
checkpoint, ONNX file and export manifest.

```powershell
python tools\prism\synthesis\scratch_pilot.py --dataset <transfer> --small <small> --large <large> --output <new-folder> --bundled
```

`validation.json` gives the waveform order and confusion matrices. Rows
show the target and columns show the prediction. `replay.jsonl` compares
six fresh patches per waveform from seed 1040, starting at index 300000.
These patches stay separate from both product holdouts. The test skips
quiet or overloaded references before the models see them.

Each strategy gets four fitting renders. The first tries the predicted
patch and three variations. Each variation halves one envelope time:
attack, decay or release. The second tries the four highest-ranked
waveforms with the predicted controls. The test rejects overloads before
ranking. It saves each candidate and reopens the one with the lowest
spectral error. Playback must match exactly before the test plays new notes.
Each distance pair gives spectral convergence and mid/side log-mel error.
Check `replay_peak` for overloads on the new notes. If all four starts
overload, `winner` is null. Count that case as a missing result.

### Equal waveform, attack and noise draws

The [first size comparison](https://github.com/sabbour/solstice/issues/68#issuecomment-8265643022)
found that a much larger model lost accuracy on three waveform families.
The next experiment changes the sampling first. The small network stays
fixed. A second network shares a convolution across eight frequency groups
instead of learning a large projection. It has 104,264 parameters.

Use the same frozen transfer, seed, optimizer and 7,500 updates. Replace
`--family-mixed` with `--stratified` for both runs. Add `--compact` to the
second run. For the 87 streamed shards on the 56 GiB worker, use
`--shard-cache 96`. Give each run a separate output folder.

The sampler uses one attack value per training patch to find the lowest
quartile. That quartile defines fast attacks. The other patches form the
slow group. Each waveform and attack group has two subdivisions: Source 2
noise on or off. A clean patch here can still use a filter. Each group
uses all its clips before it repeats one. Queues carry over between epochs.
The sampler shortens the last few batches to finish each epoch with equal
counts in all 24 groups. The split and validation order stay fixed.

Compare `draw_sha256` in the final `metrics.jsonl` records. The hashes
must match. `draws` and `unique_patches` give cumulative exposure per group.
Use the last checkpoint from each run. Rank the models by mean recall
across the six waveforms. Then compare the saved winners on new notes.

```powershell
python tools\prism\synthesis\scratch_pilot.py --dataset <transfer> --small <stratified-small> --compact <stratified-compact> --previous-small <mixed-small> --bundled --output <new-folder>
```

For a bounded Pulse trial, pass `--cap-pulse --max-steps 2500` to
`scratch_model.py` with a verified combined transfer. The seed selects whole
Pulse patches so Pulse fills at most one-sixth of the training pool. All other
training rows and the frozen validation rows stay eligible. The checkpoint
keeps the full transfer binding, and `metrics.jsonl` records the rows each
family contributed to the actual optimizer updates.

For the matched v1 control, add `--pulse-v1-control` with the complete
1,200-patch v1 supplement and the same frozen baseline. This mode uses the
v2 shard layout to order the batches. It fills each Pulse slot with a v1
patch and the same note plan. It reads no v2 features and leaves the
non-Pulse slots unchanged.

Use a unique output folder for each corpus. The default count is 50,000 and the
maximum patch index is 199,999. Start with `--count 4 --verify` before a large run.
Set `--probe` to an existing native `solstice_prism_synth_probe.exe` when it is
outside the worktree. `--plans-only` writes proposals without a native document
or render. The default renders and validates each patch, saves its exact document
in compressed local labels, and records stereo features, note grids, and masks.
The native probe must include the render-seed change in this slice. The command
checks that the probe reports seed support before it renders. The probe opts in
to seeded Noise; production matching keeps its fixed native stream. It resumes only
shards with a completion record and matching file hashes. The record is written
last, under `completion/`. A partial shard can extend without losing its rows.
Keep disjoint ranges in the same shard in separate output folders.
The output folder must be empty for a new dataset. Existing datasets resume from
their manifest and completion records. Probe files and staging files use unique
names, so a run leaves unrelated files intact.
Each `000000.json.gz` shard holds three model rows per patch, aligned with
`000000.npz` features. Rows contain `patch`, `split`, `values`, `active`,
notes, velocity, seed, and `valid=100`. The archive has `valid` counts and a
`valid_frames` mask. `documents/000000.json.gz` holds the exact local documents.
The feature settings are fixed at 128 bands, a 960-sample hop, and a
2,048-sample window. The model contract stays fixed when environment settings differ.

Each patch gets three two-second plans at 48 kHz. Training uses MIDI pitches
48, 60, 72 and velocities 48, 80, 112. Validation reserves pitches 53, 65, 77
and velocities 64, 96, 104. Validation also uses two notes per plan, not the one
note in training. The pulse family stays out of training. Other patches get an
independent 10% validation draw before any render. All plans of a patch stay
together. The 128-band mid/side features use 200 frames, a 960-sample hop, and
a 2,048-sample window. The first 100 frame starts are valid; the rest are padding.
The native engine supports 1–5 unison voices. Their canonical raw values are
0, 0.25, 0.5, 0.75, and 1. Labels and masks come from the validated document.

The renderer rejects silent audio and patches with too little sustained energy.
Each plan must pass the peak and note-window RMS limits. If one plan fails, the
generator draws the whole patch again with the same patch ID and split. It records
the accepted draw attempt and stops after a bounded number of attempts.
The peak must exceed `1e-6`, and the RMS over the note intervals must reach `1e-4`.
The generator tries eight draws, including draw zero. It records rejected draws
and the accepted plan peaks and RMS values. It never normalizes the audio.
The `scratch-patch-v3` manifest records this energy policy. The generator and
model loader reject legacy datasets or rendered rows without valid measurements.
Use a new output folder for gated data; do not resume the peak-only v2 corpus.

The first slice varies five built-in wavetable choices and the synthetic eight-cycle
`scratch-morph` table, optional Noise in source 2, all 15 native filter types,
envelopes, LFO target with sine shape, unison, spread, and Chorus, Simple Delay,
and Room Reverb in fixed slots. Position varies from 0 to 1 only on `scratch-morph`,
with Morph fixed on. The single-cycle tables keep Position at 0 and mask it inactive.
Filter 1 Drive varies from 0 to 1 on LP12, LP24, HP12, HP24, Saturation, and
Wavefolder. Other filters keep Drive at 0 and mask it inactive.
It does not include Sampler or Granular assets. The two-second clips give one second of training
tail and 0.6 seconds of validation tail. They cannot expose a 32-second release.
Raw audio is not stored. Keep labels, documents, and features local.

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
variations of every preset use different phrases and form the validation set.
This gives every classifier class positive training and validation examples.
Shards do not overlap across machines; give each machine an exclusive range
and the same seed. The generator includes Equator 1 presets under the Equator2
factory root.
The script records the seed, source roots, and probe version in its manifest.
The native probe saves the upgraded document that it renders. Labels, active
masks, categorical values, and variation plans come from that document.
Factory files and generated audio stay outside Git.
MPE and Standard copies share one class ID. The generator scans the installed
factory files with the current native probe and writes skipped presets to
`skipped.json` and `skipped.jsonl`.

`--preset-index` writes an incomplete shard. A later full generation reloads
the existing rows and fills the missing presets. A full shard gets a
`.complete.json` marker only after it writes its labels and feature archive.
The generator ignores a missing or invalid marker and rebuilds the shard pair.
The manifest version stays explicit so old label formats need a new output
folder.

Use `--bands 128 --hop 960 --window 2048` to set the fine feature shape. The
hop is the number of 48 kHz samples in one frame. The default stores 200 frames
of 128 bands and a 40-frame pooled copy with 64 bands at a 4,800-sample hop.
The trainer reads these values from the manifest.

Use `--dense-fraction .85` to choose song-density phrases for 85% of variations.
Dense phrases have 21–56 notes in 3.5 seconds, up to nine voices, and velocities
from 40 to 127. Held notes start before the clip. The remaining phrases are sparse.

The generator varies source levels, coarse pitch, detune and unison, filter
types, filter envelope routes and times, LFO rate and depth, and chorus, delay
and reverb. Each field has a preset-specific active mask. Categorical heads
predict filter type and unison. The native probe updates an existing route
weight when an edit changes it.

Half of clips are selected by a stable hash by default. Set
`--separation-fraction 1` when the budget allows all clips. Their raw stereo
48 kHz float32 WAVs stay under `--raw-output` on the render machine. Run the
app's pinned HTDemucs 6s ONNX model there and pool each stem set to the same
feature shape. Upload only features and labels to training storage:

```bash
python -m pip install scipy onnxruntime
python tools/prism/synthesis/separate.py --input /data/factory-data --raw /data/raw --output /data/factory-separated --model /data/htdemucs_6s_fp16weights.onnx --device cpu
```

The separator mixes another rendered preset and synthetic drums at a target
level from -15 to +4 dB. Validation clips use validation clips for their beds.
Training clips use training clips for their beds.
The output stores Other and Other+Guitar+Piano. The trainer selects one with
`--stem-set other` or `--stem-set combined`. The default is Other.
The trainer replaces selected training clips with their separated copies and
keeps both copies for validation. The note input stays off because true notes
did not improve round-1 retrieval.

Train on Linux with PyTorch and export ONNX:

```bash
python -m pip install numpy torch onnx
python tools/prism/synthesis/train.py --dataset /data/factory-data --augmentation /data/factory-separated --output /data/prism-model --epochs 40
```

The output contains a checkpoint, metrics, `model.onnx`, and the class and asset
label map. The trainer uses CUDA when available. Set `--device cpu` to force CPU.
Metrics include per-field mean absolute error, categorical accuracy, held-out
phrase results, and separated validation results.
The main metric is top-1 accuracy on separated validation. The trainer also
reports separated top-4. It applies random gain from -15 to +15 dB.
The trainer loads only the selected feature array and caches up to 384 shards.
The default keeps all factory shards in memory, about 20 GB for round 2.
It shuffles clips across all shards so each batch sees many preset classes.
Set `--time-limit 200` to cap training at 200 minutes. The trainer finishes
the current epoch, then exports ONNX and labels before the limit.

The cloud pipeline and native matcher use the fine feature format. It has
128 bands, 200 frames, a 960-sample hop, and a 2,048-sample window. Generate a
local native parity fixture from an exported model:

```powershell
python tools/prism/synthesis/export_native_probe.py `
    --model <model-folder>/model.onnx `
    --labels <model-folder>/labels.json `
    --output <local-folder>/native-probe.json
```

Set `SOLSTICE_PRISM_MATCH_MODEL` to the model folder and
`SOLSTICE_PRISM_NATIVE_PROBE` to the JSON fixture. The PRISM match test then
loads the real ONNX model and compares native features and class logits with
Python.

Run a trained-model listening test on local references:

```powershell
python tools/prism/synthesis/listening.py --model <model-folder> --candidates <references> --output <listening-folder>
```

The script reads MuScriptor notes from the selected stem and uses the trained
model's top four available factory classes. It renders each original and
predicted edit, then refines the best copy. The distance adds an onset envelope,
an octave penalty, and a penalty for gain above 6 dB to the design distance.
Each folder holds the reference, level-matched result, predicted audio, the
saved presets, notes, and the model and refinement evidence. The script does not
build the probe. Set `--probe` to an existing factory probe. Set `--render-probe`
to an existing native render-only probe when the note probe uses another architecture.

## From scratch patch encoder

`scratch_model.py` trains an independent absolute-patch model. It does not load
factory presets, the editor document, or factory training labels.
The tracked `tools/prism/scratch-model.json` declares each stable output ID,
native range, choice and topology dependency. The trainer reads schema ranges
from `preset-schema/2.0.11.field-values.json`.
Model contract v2 adds initial wavetable position and filter drive.
It requires matching dataset output IDs and does not train on the older vocabulary.
Position is active only for the generated `scratch-morph` asset. Drive is
active for LP12, LP24, HP12, HP24, Saturation and Wavefolder.
Wavetable Morph stays On and is not a model output.

The dataset manifest names the 200-frame, 128-band stereo mid/side features,
960-sample hop and 2048-sample window at 48 kHz. Each shard has gzip or plain
JSON labels and an aligned NPZ with `features`, `patches`, `plans`, `valid`
frame counts and `valid_frames` masks. The loader requires native-validated rows.
It checks each patch, plan and frame mask against its label and rejects a
shuffled or mismatched shard. It first checks the generator completion record,
its render mode, seed, probe and all file hashes. It rejects incomplete shards.
A patch cannot cross splits.
Each row contains `values` and `active` maps keyed by the output IDs.
The aliases `output_values` and `output_active` also work. Inactive outputs
have no value. Topology outputs stay active even when they choose off.
Categorical labels must use the manifest string IDs, not native raw values.
For example, unison `"5"` decodes to native raw `1`.

Run the synthetic tests and train on compatible local sanitized data:

```powershell
python -m unittest discover -s tools/prism/synthesis -p test_scratch_model.py -v
python tools/prism/synthesis/scratch_model.py --dataset <local-dataset> --output <local-output> --epochs 1
python tools/prism/synthesis/scratch_model.py --dataset <local-dataset> --output <local-output> --epochs 2 --resume
python tools/prism/synthesis/scratch_model.py --output <local-output> --export-only
python tools/prism/synthesis/scratch_model.py --output <local-output> --export-only --export-output <empty-folder>
```

The trainer writes a checkpoint, metrics and ONNX with CPU parity checks.
Use an empty folder for each new run. Existing output artifacts stop a new run.
Resume checks the checkpoint, dataset binding and existing metrics and coverage.
If metrics stop behind the checkpoint, resume restores only the matching prefix.
It also recognizes verified exports from earlier checkpoints in the same run.
Export refuses unrelated files and existing unverified model or manifest files.
An interrupted export records its old and new file hashes before publication.
Resume restores the previous pair, or keeps a complete first export, without
overwriting unrelated files. It refuses recovery if a target changed outside the run.
Use `--export-output` to write to a separate empty folder.
The feature cache holds two shards. Each epoch shuffles shards and their rows
separately, then saves model, optimizer and shuffle state. Resume uses the same
manifest, completed shard list, file hashes and training settings.
The optional `--max-steps` cap stops across epochs and does not support resume.
The export manifest pins the model hash and the offset of each stable output ID.
The input `valid_frames` masks padding. Continuous outputs are normalized from
zero to one and decode to schema ranges. Categorical and topology logits decode
with the manifest choice order. Active logits and dependencies gate outputs.
`coverage.json` reports active examples and missing choices by split. The
generator fixes Chorus to slot 1, Simple Delay to slot 2 and Room Reverb to
slot 3. Other effect-slot categories are declared but not trained by that generator.
The export manifest includes this coverage when it exists.

The Solstice installer bundles the trained model and its pinned metadata. The
app loads the installed model offline on the CPU. It never downloads match
weights or uses the user model cache. Factory weights never go to Hugging Face.
Training uses sanitized features and numeric labels. The user approved temporary
synthetic scratch renders on Azure. Delete those WAVs after feature extraction.
User audio and assets, Factory audio and assets, proprietary audio and assets, private
label maps, and sealed listening data stay local. ACA input stays numeric only.

After training, export `model.onnx` and `manifest.json` with CPU parity. Create
the delivery files from that real export without changing the training output:

```powershell
python tools/prism/scratch_delivery.py pin --source <trained-output> --output <empty-folder>
python tools/prism/scratch_delivery.py verify --directory <empty-folder>
```

The delivery tool writes the copied manifest with LF before it hashes it. It
preserves the original export, including CRLF. It accepts the supported LF and
Windows CRLF source hashes and checks the actual ONNX tensor contract without
an extra package. Copy `scratch-model.onnx`, `scratch-match-manifest.json`, and
`scratch-match-model.json` from that folder into `tools/prism/`. Commit only
these three files, not the checkpoint, coverage, training data, or raw audio.
The package and installer include them when the pin exists. The C++ scratch
loader verifies the exact pins and metadata. The live controller still needs
absolute-patch decoding and selectable From scratch mode.
