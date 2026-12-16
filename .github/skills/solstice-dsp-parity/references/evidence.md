# Evidence and gates

1. Select one manifest case with `SOLSTICE_DIFFERENTIAL_FILTER`. Run `run isolated Model and Grain Delay transfer campaign`.
2. Read the new `index.json` and its `evidence.jsonl`. Check the executable hash, evidence hash, reference version, selected case, input, latency, repeats, and render counts.
3. Check `residualRms`, `peakDb`, and `sideRmsDb` in that case. These metrics come from the aligned, unrounded artifact.
4. Run `Model Delay Ping Pong 1 matched wet side RMS`. Read its first-echo residual and both Wet-1 repeat measurements from stdout.
5. If a gate fails, stop before regression. Keep both focused results.
6. With regression enabled, rerun each previously passing Model case. Then rerun the 36 Grain cases against the baseline.
7. Clear the differential filter. Run the exact 82-case campaign. Count 46 Model and 36 Grain rows, 328 case WAVs, and two dry WAVs.

The matched-wet test always uses Ping Pong 1. Its first-echo window covers project frames `[25024,49024)`. The test subtracts Wet-0 before it measures this window. For a different filter, report the matched-wet result as a separate Ping Pong control.

| Input | Default limit |
|---|---|
| `--echo` | `3.0517578125e-5` for the first-echo RMS |
| `--waveform` | The campaign row supplies `residualTolerance`. The matched-wet deterministic probe uses `1/32768`. |
| `--peak-db` | `0.05` dB for the absolute peak difference |
| `--side-db` | `0.05` dB for full and matched-wet side differences |

Use threshold arguments to tighten the limits. The campaign waveform limit includes repeat variation from each engine plus `1/32768`. The helper checks the largest printed probe result across both repeats. Campaign success also requires a passing case status.

The default baseline is `delay-matrix.jsonl` beside `equator2-effect-fixtures.jsonl` in the worktree evidence directory. `--baseline` selects another full 82-case evidence file. Use a known baseline from before the DSP change.

Compare case IDs and preset hashes, not just totals. Protect every previously passing Model metric. Compare all Grain metric records, statuses, and both engines' trimmed sample hashes. Compare the focused result again in the full campaign. The family summary lists historical mismatches that remain.

`--timeout` sets the limit in seconds for each test. A timeout, missing measurement, blocked case, or ambiguous selection gives an incomplete result.
