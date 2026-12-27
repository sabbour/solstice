"""Run the native preset audit. Keep the per-file results in the local build tree."""

import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import json
import math
import os
from pathlib import Path
import re
import subprocess


EFFECTS = ("Empty", "Bitcrusher", "Simple Distortion", "Equalizer", "Chorus", "Simple Delay",
           "Model Delay", "Grain Delay", "Room Reverb", "Big Reverb", "Filter", "Compressor",
           "Model Distortion", "Flanger", "Phaser", "Noise Gate", "Utility Gain")


def effect_name(value):
    try:
        number = float(value)
    except ValueError:
        return value
    return EFFECTS[int(number)] if number.is_integer() and 0 <= number < len(EFFECTS) else value


def family(field):
    # Remove the instance, not the parameter index after the colon.
    if re.fullmatch(r"Macro:[0-4]", field):
        return "Macro"
    return re.sub(r" \d+(?=:| |$)", "", field, count=1)


def evidence_error(row):
    if row.get("uneditedSaveExact") is not True:
        return "save:byte-change" if row.get("uneditedSaveExact") is False else "save:missing"
    if row.get("compiled") is not True:
        return "compile:missing"
    if row.get("renderFrames") != 96000:
        return "render:incomplete"
    if row.get("renderFinite") is not True:
        return "render:non-finite" if row.get("renderFinite") is False else "render:incomplete"
    metrics = [row.get(key) for key in ("renderRms", "peakLeft", "peakRight")]
    if not all(type(value) in (int, float) for value in metrics):
        return "render:incomplete"
    if not all(math.isfinite(value) for value in metrics):
        return "render:non-finite"
    rms, left, right = metrics
    if rms <= 0 or min(left, right) < 0 or max(left, right) <= 0:
        return "render:inaudible"
    if row.get("name") == "Big Trance Stack":
        if row.get("saveBytesIdentical") is not True:
            return "save:reopen"
        if min(left, right) <= 1 / 32768:
            return "render:inaudible"
    if row.get("name") == "Hybrid Bass" and max(left, right) <= 1 / 32768:
        return "render:inaudible"


def cause(d):
    error = d["error"]
    field = d.get("field", "")
    if error in ("route", "modulation-rule"):
        if field == "source":
            return "route source: " + family(d["source"])
        if field == "dest":
            return "route destination: " + family(d["destination"])
        if field in ("pair", "") and "route" in d:
            destination = d.get("destinationField", d["destination"])
            label = "live route" if error == "route" else "modulation setting"
            return f"{label}: {family(d['source'])} -> {family(destination)}"
        return "route field: " + family(field)
    if error == "envelope" or (error == "curve" and field.startswith("Amp Envelope ")):
        return f"envelope: {field}"
    if error == "curve":
        if field == "weight":
            return "route amount"
        if "route" in d:
            return "route curve: " + d["curve"]
        return "expression curve: " + d.get("curve", field)
    if error == "missing-asset":
        asset = d["assetId"]
        if not asset:
            return "missing asset: empty reference"
        if re.fullmatch("[a-fA-F0-9]{8}(-[a-fA-F0-9]{4}){3}-[a-fA-F0-9]{12}", asset):
            return "missing asset: sampler instrument"
        if float(d.get("value", 0)) == 0 and not re.fullmatch("[a-fA-F0-9]{32}", asset):
            return "missing asset: named wavetable"
        return "missing asset: " + asset
    if error == "effect-type":
        return "effect type: " + d["effectName"]
    if error == "effect-setting":
        return f"effect setting: {d['effectName']} / {family(field)}"
    if error in ("source-type", "effect-routing", "filter-routing"):
        return f"{error}: {float(d['value']):g}"
    return error


def counts(rows):
    totals = Counter(row["status"] for row in rows)
    return {"total": len(rows), **{k: totals[k] for k in ("pass", "fail", "unsupported")}}


def report(rows, expected_count=None, baseline=None, filtered=False):
    if not rows or (expected_count is not None and len(rows) != expected_count):
        raise ValueError(f"Expected {expected_count or 'at least one'} paths, got {len(rows)}")
    if len({row["path"].casefold() for row in rows}) != len(rows):
        raise ValueError("Duplicate preset path")
    groups = defaultdict(list)
    rows.sort(key=lambda row: row["path"])
    for row in rows:
        if "first" not in row and "error" not in row and (error := evidence_error(row)):
            row["error"] = error
        for key in ("first", "anchor"):
            if key in row:
                detail = row[key]
                if "effectType" in detail:
                    detail["effectName"] = effect_name(detail["effectType"])
                detail["cause"] = cause(detail) if "error" in detail else "no route diagnostic"
        if row.get("error") == "upgrade:unsupported-version":
            row["status"] = "unsupported"
        elif "first" in row or "error" in row:
            row["status"] = "fail"
            key = row["first"]["cause"] if "first" in row else row["error"]
            groups[key].append(row)
        else:
            row["status"] = "pass"
    summary = {"counts": counts(rows), "withoutTemplates": counts([r for r in rows if r["library"] != "Templates"])}
    if baseline is not None:
        previous = {row["path"]: row for row in baseline["presets"]}
        selected_paths = {row["path"] for row in rows}
        paths_match = selected_paths.issubset(previous) if filtered else set(previous) == selected_paths
        if len(previous) != len(baseline["presets"]) or not paths_match:
            raise ValueError("The installed paths differ from the baseline")
        for row in rows:
            old = previous[row["path"]]
            if old.get("sha256") and old["sha256"] != row.get("sha256"):
                raise ValueError(f"Preset bytes differ from the baseline: {row['path']}")
            row["previousStatus"] = old["status"]
        summary["transitions"] = dict(Counter(
            f"{row['previousStatus']} -> {row['status']}" for row in rows))
    for key in ("library", "format"):
        summary[key] = {name: counts([r for r in rows if r[key] == name])
                        for name in sorted({r[key] for r in rows})}
    summary["causes"] = [{"cause": name, "count": len(items), "examples": items[:3]}
                         for name, items in sorted(groups.items(), key=lambda item: (-len(item[1]), item[0]))]
    summary["presets"] = rows
    summary["filtered"] = filtered
    return summary


def example(row, key):
    detail = row.get(key, {})
    text = f"{row['format']} `{row['path']}`"
    if "route" in detail:
        text += f" route {detail['route']}: `{detail['source']}` to `{detail['destination']}`"
        if "destinationField" in detail:
            text += f" ({detail['destinationField']})"
    if "offset" in row:
        text += f" at byte {row['offset']}"
        if "field" in row:
            text += " " + row["field"]
    if "field" in detail and "route" not in detail:
        text += " " + detail["field"]
        if "value" in detail:
            text += " = " + detail["value"]
    if "assetId" in detail:
        text += f" asset `{detail['assetId']}`"
    if "effectName" in detail:
        text += f" / {detail['effectName']}"
    return text.replace("|", "\\|")


def markdown(data):
    lines = ["# Native preset compatibility", "",
             "Each path counts once. A pass requires exact unedited bytes, successful compilation, all active assets, "
             "and 96,000 finite stereo frames with positive peak and RMS.", "",
             "| Library or format | Files | Pass | Fail | Unsupported |", "|---|---:|---:|---:|---:|"]
    for name, totals in [("All", data["counts"]), ("Factory and Soundpacks", data["withoutTemplates"]),
                         *data["library"].items(), *data["format"].items()]:
        lines.append(f"| {name} | {totals['total']} | {totals['pass']} | {totals['fail']} | {totals['unsupported']} |")
    if "transitions" in data:
        lines += ["", "## Changes from the baseline", "", "| Result | Paths |", "|---|---:|"]
        lines.extend(f"| {result} | {count} |" for result, count in sorted(data["transitions"].items()))
    lines += ["", "## First failures", "", "| Cause | Files | Example |", "|---|---:|---|"]
    for group in data["causes"]:
        lines.append(f"| {group['cause']} | {group['count']} | {example(group['examples'][0], 'first')} |")
    lines += ["", "## Reported routes", "",
              "The Trombone Ensemble Brass regression uses format 2.0.9, route 32, "
              "`Note On Randomise 1:0` to `Source 3:2`. The counts use installed files.", ""]
    for row in data["presets"]:
        if "anchor" in row:
            lines.append(f"- {example(row, 'anchor')}: {row['anchor']['cause']}.")
    lines += ["", "## Flanger acceptance", ""]
    matches = [row for row in data["presets"] if row.get("name") == "Sychronized"]
    if not matches and data.get("filtered"):
        lines.append("The filtered audit did not select `Sychronized`.")
    elif not matches:
        lines.append("The installed library does not contain `Sychronized`.")
    for row in matches:
        exact = str(row.get("uneditedSaveExact", "not-applicable")).lower()
        lines.append(
            f"- `{row['path']}`: {row['status']}, "
            f"finite={str(row.get('renderFinite', False)).lower()}, "
            f"rms={row.get('renderRms', 0):.8g}, "
            f"uneditedSaveExact={exact}.")
    return "\n".join(lines) + "\n"


def audit_folder(build, filtered):
    return build / ("preset-audit-filtered" if filtered else "preset-audit")


def write_reports(folder, expected_count=None, baseline=None, filtered=False):
    with (folder / "presets.jsonl").open(encoding="utf-8") as records:
        data = report([json.loads(line) for line in records], expected_count, baseline, filtered)
    (folder / "report.json").write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    (folder / "report.md").write_text(markdown(data), encoding="utf-8")
    print(folder, data["counts"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preset", choices=("x64-release", "x64-debug"), default="x64-release")
    parser.add_argument("--render-name", help="audit one installed preset by exact name")
    parser.add_argument("--expect-count", type=int, help="require this many distinct installed paths")
    parser.add_argument("--baseline", type=Path, help="compare the same paths with a previous report.json")
    parser.add_argument("--jobs", type=int, default=1, help="split a full scan across native processes")
    arguments = parser.parse_args()
    build = Path(__file__).resolve().parents[1] / "build" / arguments.preset
    environment = dict(os.environ)
    environment.pop("SOLSTICE_PRESET_AUDIT_RENDER_NAME", None)
    if arguments.render_name:
        environment["SOLSTICE_PRESET_AUDIT_RENDER_NAME"] = arguments.render_name
    filtered = bool(arguments.render_name or environment.get("SOLSTICE_PRESET_AUDIT_FILTER"))
    folder = audit_folder(build, filtered)
    folder.mkdir(parents=True, exist_ok=True)
    if arguments.jobs < 1:
        parser.error("--jobs must be positive")
    if arguments.jobs > 1 and (arguments.render_name or environment.get("SOLSTICE_PRESET_AUDIT_FILTER")):
        parser.error("Use one job for a filtered audit")
    baseline = json.loads(arguments.baseline.read_text(encoding="utf-8")) if arguments.baseline else None

    def run(job):
        output = folder if arguments.jobs == 1 else folder / f"job-{job}"
        output.mkdir(exist_ok=True)
        env = dict(environment, SOLSTICE_PRESET_AUDIT_JOBS=str(arguments.jobs), SOLSTICE_PRESET_AUDIT_JOB=str(job))
        subprocess.run([build / "tests" / "editor" / "solstice_tests_preset_audit.exe"],
                       cwd=output, env=env, check=True)
        return output / "presets.jsonl"

    with ThreadPoolExecutor(max_workers=arguments.jobs) as pool:
        parts = list(pool.map(run, range(arguments.jobs)))
    if arguments.jobs > 1:
        with (folder / "presets.jsonl").open("wb") as records:
            for part in parts:
                records.write(part.read_bytes())
    write_reports(folder, arguments.expect_count, baseline, filtered)
