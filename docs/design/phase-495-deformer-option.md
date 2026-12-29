# Phase 495 design: DeFormer separator option

Issue: [#495](https://github.com/sabbour/solstice/issues/495). Spec: [PRISM.md](../specs/PRISM.md#choose-the-separator). Architecture: [PRISM design](prism.md#separate-clips-before-analysis). Visual contract: [mock gallery](../../.impeccable/mocks/README.md#prism-separator).

## What this phase delivers

After this phase, you can choose **HTDemucs** or **DeFormer** for each PRISM clip. HTDemucs stays the default and works as before. DeFormer downloads on first use, separates the clip on the CPU in a separate process, and shows its 12 stems, with **Keys** apart from the other instruments. The activity row and the job tray show the progress of the download and the separation. Each clip keeps its own model, and the stems of both models stay in the cache, so a change back to a model that already separated the clip costs nothing.

## Starting point

`separatePrismClip` in [PrismSeparation.cpp](../../src/app/PrismSeparation.cpp) does four things in one function. It prepares the clip with its context at 44.1 kHz, checks the clip cache, runs HTDemucs in ONNX Runtime, and publishes six WAV files and a completion marker. The cache folder of a clip includes the first 12 hex digits of the model hash, so stems of two models never share a folder. `PrismController` gets one `PrismSeparator` and one `PrismSeparationModelId`. The separation job record stores the model hash, and **Retry** refuses a record whose hash differs from the current model.

The [#495 CPU measurements](https://github.com/sabbour/solstice/issues/495) drive the runtime choices. DeFormer-S has no ONNX path. An ONNX export ran out of memory at 34–38 GiB because the exported attention keeps large score buffers. PyTorch completes one 4 s window in about 245 s on a 12-core Snapdragon X Elite, both native ARM64 and as x64 under emulation. The x64 wheel uses MKL and scales with threads, but the ARM64 wheel runs matrix products on one thread. The stock decoder needs 33 GiB, and one fusion slot at a time gives identical samples with a 17.4 GiB peak on x64. An embedded x64 runtime that the pinned downloads build gives the same stems as the benchmark within 5.4e-7.

Mizan runs its noncommercial MuScriptor model in the same way. It keeps the weights out of the installer, downloads them with a pinned revision, size, and hash, and runs inference in a worker process with a memory limit, a deadline, and kill on cancel. A crash in native PyTorch then cannot stop the app.

## Separate the shared pipeline from the model

Both models need the same clip preparation, cache check, rate restore, trim, and publication. Only the model step differs. `separatePrismClipWith` takes the model hash for the cache key, the stem IDs, a `prepare` function that makes the model ready, and an `infer` function that fills one stem buffer for each ID at 44.1 kHz from the prepared input. `separatePrismClip` becomes HTDemucs `prepare` and `infer` around it, with the same results and errors as before. The cache check still runs before `prepare`, so a complete entry needs no model, no download, and no process.

## Download DeFormer on first use

Solstice is a noncommercial project, so the CC BY-NC 4.0 terms of DeFormer permit its use. The code and the weights still stay out of Git and the installer, because the installer has no reason to carry 330 MB that most users do not select. [deformer-runtime.json](../../tools/prism/deformer-runtime.json) pins every file: the embeddable x64 Python 3.12.10, the PyTorch 2.9.1 CPU wheel and its pure dependencies, the DeFormer source files at commit `5adac7a7`, and `deformer_s.pt` at Hugging Face revision `5e8783ca`. Each entry has a URL, a size, and a SHA-256.

`ensurePrismDeFormerRuntime` downloads each file with `ensurePrismModel`, so it gets the same staging, size check, hash check, and atomic publication as HTDemucs and Basic Pitch. It then unpacks Python and the wheels with `juce::ZipFile` into a new folder below `deformer/<id>`, copies the source files, and writes a `._pth` file. The `._pth` file makes the embedded Python read only its own folders, so another Python installation cannot change the runtime. The unpack skips the PyTorch C++ headers and the package tests. Inference does not use them, and their paths are the deepest, so a long Windows user name could push them past the 260-character path limit. A smoke start with `import torch, numpy, deformer` must pass. The last step writes `active.json`, with the folder name on its first line and the manifest bytes after it. A runtime is ready when that marker matches the shipped manifest. A wheel URL change alone keeps the installed runtime available offline. A change to another field, including a wheel hash or size, installs a new runtime. The checkpoint stays in `models/`, where the worker reads it.

Each install gets a new folder, and the marker points to it, because Windows on ARM64 can keep an x64 file locked after it runs. In the first end-to-end run, the x64 translation cache held the files of the smoke start, and a rename of the staging folder failed. A new folder and a small marker never rename those files. An older folder goes away when nothing holds it.

The x64 runtime runs on x64 Windows and under emulation on ARM64 Windows. One pin set is simpler than two, and the measurements show no speed loss under emulation.

## Run DeFormer in a worker process

[deformer_worker.py](../../tools/prism/deformer_worker.py) ships beside the app in the `prism` folder. It is Solstice code under the MIT License. Solstice writes the prepared input as raw 32-bit float samples, starts `python.exe -I -B deformer_worker.py` through `win::runProcess`, and reads 12 stems in the same raw format. The worker writes its output to a temporary name and renames it, so a stopped worker never leaves a partial file. The worker runs the fusion layers one slot at a time. That gives the same samples as the stock model with half the memory.

`win::ProcessRequest` gets two options for this worker. `belowNormalPriority` starts the process at below-normal priority, so the live audio thread and the editor keep their time while the worker uses all logical CPUs except two. `memoryLimitBytes` adds a process memory limit to the job object that already kills the process tree on cancel. A limit of 24 GiB stops a runaway process before it fills the page file. Before it starts the worker, Solstice checks that at least 18 GiB of physical memory is available. Otherwise the separation fails with a message that suggests HTDemucs. The deadline is two hours.

DeFormer has a fixed 4 s window, and two windows double the time. PRISM clips are at most 4 s, but the context makes the input up to 5.5 s. Solstice sends the 4 s around the clip center and fills the rest of the input with silence, so each clip costs one window. The context then shrinks to what fits in the window. The trim step removes it in the same way for both models.

## Show all the stems of the model

The worker returns DeFormer's 12 stems, and PRISM keeps all of them. A fold into the six HTDemucs stems would put the keys back with strings and pads, and that removes the reason to choose DeFormer. The stem list therefore follows the model. `PrismSeparationResult::stems`, the stem choice, and the clip state hold a list of paths in model order instead of an array of six. The file name of each stem is its ID, so the cache needs no second index: `drums.wav` for both models, and `ac_guitar.wav` or `keys.wav` only for DeFormer. `prismStemDisplayName` gives the chip label from the ID. Without pitch evidence, the stem choice starts with `other.wav`, then `keys.wav`. The HTDemucs cache folders keep their exact names and markers, so existing stems stay valid.

The panel shows up to 12 stem chips in rows that wrap. The **SEPARATOR** row and the chips use the existing `SegmentedSelector` and `Chip` primitives.

## Show the progress of a long separation

A DeFormer clip takes minutes, and the first one also downloads 330 MB. A job without progress looks stopped. `PrismSeparator` gets a `PrismProgress` receiver with a fraction and a stage. The controller keeps the last value in a shared state under a mutex. Its drain timer shows the value in the activity row and in the tray row, so the worker never touches the panel.

The download reports the share of pinned bytes after each file. The worker reports the share of the model after each large block. The block weights come from the measured CPU time of each block: the two fusion layers and the 12 attention steps take almost all of it. The worker writes the fraction to a file with an atomic rename, and a failed write only skips one update. `win::runProcess` polls its cancellation between waits, so the same poll reads that file once each second. A second channel to the process is then not necessary.

## Keep the model with each clip

`PrismController` gets a second separator and model ID for DeFormer. An empty DeFormer separator hides the choice, so tests and builds without it keep their behavior. Each `ClipState` records its model, and the panel shows the model of the selected clip. A mark separates with that model. `SelectSeparator` on a marked clip starts a new separation of the clip with the other model. The separator returns the cached stems if that model already separated the clip.

The job record already stores the model hash. **Retry** now selects the separator whose model ID matches the record, so an interrupted DeFormer separation retries with DeFormer. A record whose hash matches neither model still shows no **Retry**.

## Build order

```text
A Shared pipeline ──> B DeFormer runtime and worker ──> C Per-clip choice and panel
```

### Slice A: Shared pipeline

Branch `feat/495-deformer-option`. `separatePrismClipWith` and the HTDemucs wrapper.

Tests: the existing separation smoke and controller tests pass with only the new function types. The Retry test still finds the exact HTDemucs folder and marker of a cached clip.

### Slice B: DeFormer runtime and worker

Same branch. The manifest, `ensurePrismDeFormerRuntime`, the worker, the process options, and `separatePrismClipWithDeFormer`.

Tests: the 4 s window choice, the stem names, and a fake process runner that returns 12 stems and a progress value. A second call returns the cache without a process.

### Slice C: Per-clip choice and panel

Same branch. The controller choice, the progress state, the **SEPARATOR** row, up to 12 stem chips, and the progress bars in `PrismPanel` and `PrismJobTray`, the mock, and the snapshots.

Tests: a fake DeFormer separator reports progress, and the panel and the tray show it. The panel then lists 12 stems. A change to HTDemucs runs the HTDemucs fake for the same clip. A new clip starts with the current model, and each clip keeps its own model.

## Not in this phase

- DeFormer-M and a GPU provider. The [#495 measurements](https://github.com/sabbour/solstice/issues/495) show no ONNX or DirectML path.
