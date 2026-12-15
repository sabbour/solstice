---
name: vst3-dsp-trace
description: Use this for a Solstice VST3 DSP or output-block trace. Capture exact stereo writer instructions, registers, operands, and stacks with the offline AMD64 runner, including on ARM64 Windows.
---

# Trace one returned stereo block

Use the fresh offline runner. Do not attach to an editor, DAW, or running instrument.

```powershell
$tree = (Resolve-Path '.worktrees\issue-237-delays').Path
$runner = Join-Path $tree 'build\x64-release\tests\host\solstice_tests_host_differential.exe'
$tool = "$env:USERPROFILE\.copilot\skills\vst3-dsp-trace\scripts\trace.py"
$selection = @('--runner', $runner, '--case', 'run isolated Model and Grain Delay transfer campaign',
               '--filter', 'Model Delay Ping Pong Enabled/1', '--sample-position', '0x7000',
               '--repeat', '3', '--offset', '449', '--right-offset', '449')
python -B $tool @selection --mode plan
python -B $tool @selection --mode proof --timeout 35
```

For a repository copy, set `$tool` to `.github\skills\vst3-dsp-trace\scripts\trace.py`.

`plan` checks the fixture, exact doctest, AMD64 executables, repeat, and offsets. `proof` tests a separate CDB handler during doctest enumeration. Neither mode renders audio. If the task permits a new render, run:

```powershell
python -B $tool @selection --mode capture --timeout 120
```

`capture` checks the Equator2 2.5.2 binary before launch. It counts callbacks at the requested project position and checks the public stereo output pointers. It reads the returned host audio from the runner's aligned WAV. It does not trace private writer instructions, registers, stacks, or operands.

To capture the private stereo writer, run:

```powershell
python -B $tool @selection --mode writer --timeout 120
```

`writer` uses CDB scripts for module load, process entry, engine entry, the SIMD store, and the post-store sample. It stops after the selected left and right stores. The JSON result contains the instruction bytes, mnemonic, operands, general registers, SIMD registers, input vectors, output samples, call stack, and local log path. It does not write copied audio buffers to Git.

Use `--help` for inputs. The default sample offset applies to both channels. `--right-offset` selects another right sample. The default output root is `~\SolsticeLocal\Blocks`. `--output` selects another private directory outside Git.

On success, stdout contains JSON and the process exits `0`. A capture writes `left.f32`, `right.f32`, and `selected.json` next to the new index. The `.f32` files contain one complete channel block each. Report the case, phase, repeat, frame, and directory. Keep the samples and debugger log local.

On missing evidence or a debugger error, the process exits `2`. Do not substitute an older render.

Read [the selection and debugger notes](references\capture.md) for frame alignment, CDB discovery, and the native x64 fallback.
