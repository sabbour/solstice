---
name: vst3-dsp-trace
description: Use this to select any Equator2 differential effect fixture and trace its stereo DSP writer. It supports all 556 current Equator effect cases with the offline AMD64 runner, including on ARM64 Windows.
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

For Noise Gate, use the `run isolated Noise Gate transfer campaign` doctest.
The full campaign has 25 cases, eight control pairs, and three repeats.

For a repository copy, set `$tool` to `.github\skills\vst3-dsp-trace\scripts\trace.py`.

`plan` checks the fixture, exact doctest, AMD64 executables, repeat, and offsets. `proof` tests a separate CDB handler during doctest enumeration. Neither mode renders audio.

To inspect all current Equator effect fixtures, use the generic campaign:

```powershell
$tree = (Resolve-Path '.worktrees\issue-237-effects-parity').Path
$runner = Join-Path $tree 'build\x64-release\tests\host\solstice_tests_host_differential.exe'
$tool = "$env:USERPROFILE\.copilot\skills\vst3-dsp-trace\scripts\trace.py"
python -B $tool --runner $runner --worktree $tree `
  --case 'compare Equator2 and Solstice effects' --filter 'Chorus' --mode inventory
```

`inventory` returns each matching fixture ID, its family, and the total. Replace the filter with one exact fixture ID, then capture sample 449 in repeat 1:

```powershell
$selection = @('--runner', $runner, '--worktree', $tree,
               '--case', 'compare Equator2 and Solstice effects',
               '--filter', 'Chorus/slot-1/Effect 1 Chorus Depth/0.5',
               '--sample-position', '0x7000', '--repeat', '1',
               '--offset', '449', '--right-offset', '449')
python -B $tool @selection --mode writer --timeout 120
```

If the task permits a delay render with indexed WAV output, run:

```powershell
python -B $tool @selection --mode capture --timeout 120
```

`capture` checks the Equator2 2.5.2 binary before launch. It counts callbacks at the requested project position and checks the public stereo output pointers. It reads the returned host audio from the runner's aligned WAV. It does not trace private writer instructions, registers, stacks, or operands.

To capture the private stereo writer, run:

```powershell
python -B $tool @selection --mode writer --timeout 120
```

`writer` uses CDB scripts for module load, process entry, engine entry, the SIMD store, and the post-store sample. It stops after the selected left and right stores. The JSON result contains the instruction bytes, mnemonic, operands, general registers, SIMD registers, input vectors, output samples, call stack, and local log path. It does not write copied audio buffers to Git.

Use `--help` for inputs. The default Equator2 2.5.2 RVAs are `process=0x2b8e0`, `engine=0x6d58b0`, and `writer=0x87fb2`. Override them with `--process-rva`, `--engine-rva`, and `--writer-rva` after a static or live check. The default sample offset applies to both channels. `--right-offset` selects another right sample. The default output root is `~\SolsticeLocal\Blocks`. `--output` selects another private directory outside Git.

On success, stdout contains JSON and the process exits `0`. A capture writes `left.f32`, `right.f32`, and `selected.json` next to the new index. The `.f32` files contain one complete channel block each. Report the case, phase, repeat, frame, and directory. Keep the samples and debugger log local.

On missing evidence or a debugger error, the process exits `2`. Do not substitute an older render.

Read [the selection and debugger notes](references\capture.md) for frame alignment, CDB discovery, and the native x64 fallback.
