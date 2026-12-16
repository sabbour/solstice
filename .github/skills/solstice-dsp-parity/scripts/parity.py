"""Run the Solstice delay proof. Stdout is one JSON object. Stderr is for people."""

import argparse
from collections import Counter
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import uuid


CAMPAIGN = "run isolated Model and Grain Delay transfer campaign"
PROBE = "Model Delay Ping Pong 1 matched wet side RMS"
PING = "Model Delay/slot-1/Effect 1 Model Delay Ping Pong Enabled/1"
TARGET = "solstice_tests_host_differential"
FLOOR = 1 / 32768
PASS = {"metric-pass", "audible-pass", "silence-pass"}
FAMILIES = {"Model Delay": 46, "Grain Delay": 36}
FIXTURES = Path("test-data", "equator2-2.0.11", "evidence", "equator2-differential-effects")


def require(value, message):
    if not value:
        raise ValueError(message)


def rows(path):
    result = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if line.strip():
            row = json.loads(line)
            key = row["case"]
            require(key and key not in result, f"Duplicate or empty case in {path.name}: {key}")
            result[key] = row
    require(result, f"Empty evidence: {path}")
    return result


def number(value):
    require(type(value) in (float, int) and math.isfinite(value) and value >= 0,
            f"Expected a finite nonnegative measurement, got {value!r}")
    return value


def metrics(row):
    result = {m["name"]: m for m in row["metrics"]}
    require(len(result) == len(row["metrics"]), f"Duplicate metric: {row['case']}")
    for m in result.values():
        require(type(m["matches"]) is bool, "Missing metric result")
        number(m["difference"])
        number(m["tolerance"])
    return result


def focused(row, limits):
    m = metrics(row)
    require(row["sameInputConstruction"] is True and row["inputReadbackMatches"] is True
            and row["targetLatencyFrames"] == row["dryInputLatencyFrames"],
            "The focused engines did not use the same input and latency.")
    result = {}
    for key, name, cap in (("waveform", "residualRms", limits.waveform),
                            ("peakDb", "peakDb", limits.peak_db),
                            ("sideDb", "sideRmsDb", limits.side_db)):
        limit = min(m[name]["tolerance"], cap) if cap is not None else m[name]["tolerance"]
        actual = number(m[name]["difference"])
        result[key] = dict(value=actual, limit=limit, passed=actual <= limit)
    require(row["residualRms"] == m["residualRms"]["difference"]
            and row["residualTolerance"] == m["residualRms"]["tolerance"],
            "Conflicting waveform evidence")
    return result


def matched_wet(text, limits, waveform):
    def values(label, end="", field=-1, count=2):
        hits = re.findall("^" + re.escape(label) + r":\s*([^\r\n]+)" + "$", text, re.M)
        require(len(hits) == count, f"Expected {count} lines for {label}, got {len(hits)}")
        return max(number(float(line.removesuffix(end).split("/")[field].strip())) for line in hits)

    measured = (
        ("firstEcho", values("Stage 2 first left/right echo residual", count=1), limits.echo),
        ("waveform", values("Wet1 full waveform residual RMS"), waveform),
        ("peakDb", values("Wet1 full peakDb host/native/delta"), limits.peak_db),
        ("sideDb", values("Wet1 full sideRmsDb host/native/delta"), limits.side_db),
        ("wetSideDb", values("Model Delay Ping Pong matched wet side RMS", " dB", count=1), limits.side_db),
    )
    return {key: dict(value=value, limit=cap, passed=value <= cap) for key, value, cap in measured}


def protected(base, new):
    """Keep passing Model checks and the exact Grain results from the baseline."""
    problems = []
    for key, now in new.items():
        old = base[key]
        a, b = metrics(old), metrics(now)
        if a.keys() != b.keys() or now["presetSha256"] != old["presetSha256"]:
            problems.append(f"{key}: metric set or preset changed")
            continue
        if old["status"] in PASS and now["status"] not in PASS:
            problems.append(f"{key}: lost {old['status']}")
        if old["family"] == "Grain Delay":
            def signal(r):
                return [(p["run"], p["equator2TrimmedSha256"], p["solsticeTrimmedSha256"])
                        for p in r["audioFiles"]["runs"]]
            if (a != b or old["status"] != now["status"] or signal(old) != signal(now)
                    or old["dryInputAudioSha256"] != now["dryInputAudioSha256"]):
                problems.append(f"{key}: Grain metrics, status, or samples changed")
        else:
            lost = [name for name in a if a[name]["matches"] and not b[name]["matches"]]
            if lost:
                problems.append(f"{key}: lost " + ", ".join(sorted(lost)))
    return problems


def build(work, preset):
    cache = work / "build" / preset / "CMakeCache.txt"
    if not cache.is_file():
        subprocess.run(["powershell.exe", "-NoProfile", "-File", str(work / "tools" / "dev.ps1"),
                        "configure", "-Preset", preset], cwd=work, stdout=sys.stderr, check=True)
    finder = Path(os.environ["ProgramFiles(x86)"], "Microsoft Visual Studio", "Installer", "vswhere.exe")
    vs = subprocess.check_output([finder, "-latest", "-products", "*", "-requires",
                                  "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                                  "-property", "installationPath"], text=True).strip()
    require(vs, "Install the Visual Studio x64 C++ tools.")
    arch = os.environ.get("PROCESSOR_ARCHITEW6432", os.environ.get("PROCESSOR_ARCHITECTURE", ""))
    setup = Path(vs, "VC", "Auxiliary", "Build",
                 "vcvarsarm64_amd64.bat" if arch.upper() == "ARM64" else "vcvars64.bat")
    cmake = Path(vs, "Common7", "IDE", "CommonExtensions", "Microsoft", "CMake", "CMake", "bin", "cmake.exe")
    require(setup.is_file() and cmake.is_file(), "Missing Visual Studio CMake or compiler environment")
    command = f'call "{setup}" >nul && "{cmake}" --build --preset "{preset}" --target {TARGET}'
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join(map(str, (finder.parent, cmake.parent, cmake.parents[2] / "Ninja", env["PATH"])))
    subprocess.run(f'"{os.environ["COMSPEC"]}" /d /c {command}', cwd=work, env=env, stdout=sys.stderr, check=True)


def find_exe(work, preset):
    build_dir = work / "build" / preset
    candidates = sorted(build_dir.rglob(TARGET + ".exe"))
    require(len(candidates) == 1, f"Expected one {TARGET}.exe under {build_dir}, found {len(candidates)}")
    return candidates[0]


def run(exe, work, case, case_filter, output, timeout, list_only=False):
    env = {k: v for k, v in os.environ.items() if not k.startswith("SOLSTICE_DIFFERENTIAL_")}
    env.update(SOLSTICE_REAL_HOST="1", SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT=str(output))
    if case_filter:
        env["SOLSTICE_DIFFERENTIAL_FILTER"] = case_filter
    args = [exe, "--no-colors", "--test-case=" + case]
    if list_only:
        args.append("--list-test-cases")
    p = subprocess.run(args, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, errors="replace", timeout=timeout)
    if list_only:
        require(p.returncode == 0 and p.stdout.splitlines().count(case) == 1
                and re.search(r"passing the current filters:\s*1\s*$", p.stdout),
                f"The runner did not list exactly one doctest named {case}")
    else:
        (output / "runner.log").write_text(p.stdout, encoding="utf-8")
    return p


def artifacts(stage, expected, exe_hash):
    indexes = list(stage.glob("*/index.json"))
    require(len(indexes) == 1, f"Expected one fresh index under {stage}")
    path = indexes[0]
    index = json.loads(path.read_bytes())
    require(index["campaign"] == "model-grain-delay-isolated" and index["schemaVersion"] == 2,
            "Wrong campaign or artifact schema")
    require(index["referenceEngine"] == "Equator2.vst3 2.5.2"
            and index["executable"]["sha256"].lower() == exe_hash, "Wrong reference or runner identity")
    n = len(expected)
    require(all(index[k] == n for k in ("selectedCases", "renderedCases", "reportRows"))
            and index["pairedCaseWavCount"] == n * 4 and index["dryInputWavCount"] == 2,
            "Incomplete selection, render, or WAV count")
    path_jsonl = path.with_name("evidence.jsonl")
    require(index["evidence"] == path_jsonl.name and index["evidenceSha256"].lower()
            == hashlib.sha256(path_jsonl.read_bytes()).hexdigest(), "Evidence hash mismatch")
    data = rows(path_jsonl)
    require(set(data) == set(expected) == {r["case"] for r in index["cases"]},
            "The rendered cases differ from the selection")
    for key, row in data.items():
        require(row["status"] in PASS | {"mismatch"} and row["family"] in FAMILIES
                and row["inputReadbackMatches"] is True and row["sameInputConstruction"] is True
                and row["targetLatencyFrames"] == row["dryInputLatencyFrames"]
                and [r["run"] for r in row["audioFiles"]["runs"]] == [1, 2],
                f"Missing or blocked evidence: {key}")
    return data, str(path)


def execute(a, report):
    work = a.worktree.resolve(strict=True)
    for cap, upper in ((a.echo, FLOOR), (a.peak_db, .05), (a.side_db, .05)):
        require(number(cap) <= upper, f"Threshold exceeds the required limit {upper}")
    if a.waveform is not None:
        number(a.waveform)
    root = a.output.resolve()
    existing = next(p for p in (root, *root.parents) if p.is_dir())
    inside = subprocess.run(["git", "-C", existing, "rev-parse", "--is-inside-work-tree"],
                            capture_output=True, text=True)
    require(inside.stdout.strip() != "true" and not root.is_relative_to(Path(__file__).resolve().parents[1])
            and not root.is_relative_to(Path.home() / ".copilot" / "skills"),
            "Choose a private output root outside Git and the skill.")
    matrix = work / FIXTURES
    fixtures = {k: v for k, v in rows(matrix / "equator2-effect-fixtures.jsonl").items()
                if v["family"] in FAMILIES}
    require(Counter(r["family"] for r in fixtures.values()) == FAMILIES, "Expected 46 Model and 36 Grain fixtures")
    q = a.filter.strip().casefold()
    selected = [k for k in fixtures if q and q in k.casefold()]
    require(len(selected) == 1, f"Filter selected {len(selected)} cases; use one exact delay fixture ID.")
    key = selected[0]
    report["case"] = key
    base = rows(a.baseline or matrix / "delay-matrix.jsonl") if a.regression else {}
    if a.regression:
        require(base.keys() == fixtures.keys(), "Baseline case IDs differ from the 82 fixtures")
        require(any(r["status"] in PASS for r in base.values() if r["family"] == "Model Delay"),
                "The baseline has no passing Model case")
    if not a.no_build:
        build(work, a.preset)
    exe = find_exe(work, a.preset)
    exe_hash = hashlib.sha256(exe.read_bytes()).hexdigest()
    report.update(runner=str(exe), runnerSha256=exe_hash, build="skipped" if a.no_build else "small-target")
    for case in (CAMPAIGN, PROBE):
        run(exe, work, case, a.filter, root, min(30, a.timeout), True)
    folder = root / ("delay-" + uuid.uuid4().hex)
    folder.mkdir(parents=True)
    report["directory"] = str(folder)

    def stage(name, selector, expected):
        report["stage"] = name
        out = folder / name
        out.mkdir()
        p = run(exe, work, CAMPAIGN, selector, out, a.timeout)
        require(p.returncode == 0, f"Campaign exited {p.returncode}; see {out / 'runner.log'}")
        data, path = artifacts(out, expected, exe_hash)
        report.setdefault("indexes", {})[name] = path
        return data

    data = stage("focus", a.filter, [key])
    gates = focused(data[key], a)
    report["focus"] = {"status": data[key]["status"], "gates": gates,
                       "firstFailure": data[key].get("firstFailure")}
    # This doctest fixes its own input. Its first echo is not evidence for another fixture.
    report["stage"] = "matched-wet"
    out = folder / "matched-wet"
    out.mkdir()
    probe = run(exe, work, PROBE, None, out, a.timeout)
    require(re.search(r"test cases:\s*1\s*\|\s*[01] passed\s*\|\s*[01] failed", probe.stdout),
            f"The matched-wet doctest did not finish. See {out / 'runner.log'}")
    wave_cap = min(FLOOR, a.waveform) if a.waveform is not None else FLOOR
    probe_gates = matched_wet(probe.stdout, a, wave_cap)
    report["matchedWet"] = {"case": PING, "gates": probe_gates, "exit": probe.returncode}
    missed = [f"{area}.{k}" for area, group in (("focus", gates), ("matchedWet", probe_gates))
              for k, v in group.items() if not v["passed"]]
    if missed or probe.returncode or data[key]["status"] not in PASS:
        report["reason"] = "Focused parity failed"
        report["failedGates"] = missed
        return 1
    if not a.regression:
        report["stage"] = "focused-only"
        return 0

    prior = {k: v for k, v in base.items() if v["family"] == "Model Delay" and v["status"] in PASS}
    for i, k in enumerate(prior, 1):
        candidate = data if k == key else stage(f"prior-model-{i}", k, [k])
        problems = protected(base, candidate)
        if problems:
            report.update(reason="Prior Model check changed", regressions=problems)
            return 1
    grain = [k for k, v in fixtures.items() if v["family"] == "Grain Delay"]
    problems = protected(base, stage("prior-grain", "Grain Delay", grain))
    if problems:
        report.update(reason="Prior Grain check changed", regressions=problems)
        return 1
    full = stage("full-82", None, fixtures)
    problems = protected(base, full)
    report["families"] = {f: dict(Counter(r["status"] for r in full.values() if r["family"] == f))
                          for f in FAMILIES}
    report["all82Pass"] = all(r["status"] in PASS for r in full.values())
    if problems or full[key]["status"] not in PASS or not all(v["passed"] for v in focused(full[key], a).values()):
        report.update(reason="Full campaign lost a protected check or the focused result", regressions=problems)
        return 1
    report["stage"] = "regression-complete"
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--worktree", type=Path, required=True)
    p.add_argument("--preset", choices=["x64-release", "x64-debug"], default="x64-release")
    p.add_argument("--filter", default=PING)
    p.add_argument("--echo", type=float, default=FLOOR)
    p.add_argument("--waveform", type=float, help="Additional ceiling on the artifact residual tolerance")
    p.add_argument("--peak-db", type=float, default=.05)
    p.add_argument("--side-db", type=float, default=.05)
    p.add_argument("--no-build", action="store_true")
    p.add_argument("--regression", action=argparse.BooleanOptionalAction, default=True)
    p.add_argument("--baseline", type=Path, help="Previous full 82-case evidence JSONL")
    p.add_argument("--output", type=Path, default=Path.home() / "SolsticeLocal" / "Parity")
    p.add_argument("--timeout", type=int, default=1800, help="Seconds per doctest")
    a = p.parse_args()
    a.filter = a.filter.strip()
    report = {"scope": "regression" if a.regression else "focused", "stage": "preflight"}
    try:
        require(a.timeout > 0, "Timeout must be positive")
        code = execute(a, report)
    except (OSError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as e:
        code = 2
        report["reason"] = str(e)
    report["outcome"] = ("pass", "mismatch", "incomplete")[code]
    print(json.dumps(report, separators=(",", ":"), allow_nan=False))
    detail = report.get("reason") or report.get("case", "")
    if report.get("failedGates"):
        detail += ": " + ", ".join(report["failedGates"])
    if "all82Pass" in report:
        detail += f" | all 82 pass: {report['all82Pass']}"
    print(f"{report['outcome'].upper()} {report['stage']}: {detail}", file=sys.stderr)
    return code


if __name__ == "__main__":
    sys.exit(main())
