---
name: solstice-dsp-parity
description: Use this for Solstice Model or Grain Delay parity. Run one filtered case and its first-echo, waveform, peak, and side checks before the 82-case regression.
---

# Solstice delay parity

Start with one delay case. A passing doctest means the runner completed. The artifact metrics determine parity.

Run this command from the Solstice checkout:

```powershell
$tree = (Resolve-Path '.worktrees\issue-237-delays').Path
$tool = "$env:USERPROFILE\.copilot\skills\solstice-dsp-parity\scripts\parity.py"
python -B $tool --worktree $tree --preset x64-release --filter 'Model Delay Ping Pong Enabled/1' --regression
```

For a repository copy, set `$tool` to `.github\skills\solstice-dsp-parity\scripts\parity.py`.

Use `--no-build --no-regression` for a focused run with an existing executable. The default build configures a missing preset and builds `solstice_tests_host_differential` alone. `--preset` selects a CMake preset, not an instrument sound. The fixture supplies the instrument preset.

The helper resolves the build in this worktree. It checks both doctest names before the first render. The filter must select one fixture from the 82-case manifest.

Read [the evidence contract](references\evidence.md) for thresholds, regression comparisons, and stage order.

## Result

Read the JSON object on stdout. Read the one-line result on stderr. Build tools also write to stderr. Exit `0` means the requested checks passed. Exit `1` means a measured mismatch. Exit `2` means evidence is incomplete.

Report the first failing stage, measured value, and limit. Keep a focused-only result separate from the full campaign result. Report `all82Pass` separately from regression success.

The default private output root is `~\SolsticeLocal\Parity`. `--output` changes this root. Each run creates a new directory. Keep its audio and logs outside Git and the skill.
