"""Run the native preset audit. Keep the per-file results in the local build tree."""

import argparse
from collections import Counter, defaultdict
import json
import math
import os
from pathlib import Path
import re
import subprocess

from schema.survey_structures import elements, form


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


def parser_detail(row):
    # The native parser gives the rejection code. Locate the token without copying it.
    code = row["error"].partition(":")[2]
    if code not in ("invalid-number", "invalid-param", "duplicate-param"):
        return
    route = 0
    parameters = set()
    try:
        for parents, name, attrs, _ in elements(Path(row["path"]).read_text(encoding="utf-8-sig")):
            if name == "PARAM":
                missing = "id" not in attrs or "value" not in attrs
                if code == "invalid-param" and missing:
                    return {"field": attrs.get("id", "PARAM"), "token": "missing value" if "id" in attrs else "missing id"}
                if code == "duplicate-param" and not missing:
                    if attrs["id"] in parameters:
                        return {"field": attrs["id"], "token": "duplicate id"}
                    parameters.add(attrs["id"])
                fields = {"value": attrs.get("id", "PARAM")}
            elif name == "CONNECTION" and "MODMATRIX" in parents:
                route += 1
                connection = {"route": route, "source": attrs.get("source"), "destination": attrs.get("dest")}
                fields = {"weight": "weight"}
            elif name == "NODE":
                fields = {key: key for key in ("x", "y", "coef")}
            else:
                continue
            if code != "invalid-number":
                continue
            for key, field in fields.items():
                if key in attrs and not re.fullmatch(r"-?[0-9]+(?:\.[0-9]+)?", attrs[key]):
                    result = {"field": field, "token": form(attrs[key])}
                    if "MODMATRIX" in parents and route:
                        result.update(connection)
                    return result
    except (ValueError, OSError):
        return


def cause(d):
    error = d["error"]
    field = d.get("field", "")
    if "token" in d:
        return f"parser {error.split(':')[-1]}: {d['token']}"
    if error == "route":
        if field == "source":
            return "route source: " + family(d["source"])
        if field == "dest":
            return "route destination: " + family(d["destination"])
        if field == "pair":
            return f"live route: {family(d['source'])} -> {family(d['destinationField'])}"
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


def report(rows):
    groups = defaultdict(list)
    rows.sort(key=lambda row: row["path"])
    for row in rows:
        if row.get("name") == "Big Trance Stack":
            render = row.get("nativeRender")
            valid_render = (
                isinstance(render, dict)
                and render.get("finite") is True
                and isinstance(render.get("peakLeft"), (int, float))
                and isinstance(render.get("peakRight"), (int, float))
                and math.isfinite(render["peakLeft"])
                and math.isfinite(render["peakRight"])
                and render["peakLeft"] > 1 / 32768
                and render["peakRight"] > 1 / 32768
            )
            if row.get("saveBytesIdentical") is not True or not valid_render:
                row["error"] = "installed-check:incomplete"
        if "error" in row and (detail := parser_detail(row)):
            row["first"] = {"error": row["error"], **detail}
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
    for key in ("library", "format"):
        summary[key] = {name: counts([r for r in rows if r[key] == name])
                        for name in sorted({r[key] for r in rows})}
    summary["causes"] = [{"cause": name, "count": len(items), "examples": items[:3]}
                         for name, items in sorted(groups.items(), key=lambda item: (-len(item[1]), item[0]))]
    summary["presets"] = rows
    return summary


def example(row, key):
    detail = row.get(key, {})
    text = f"{row['format']} `{row['path']}`"
    if "route" in detail:
        text += f" route {detail['route']}: `{detail['source']}` to `{detail['destination']}`"
        if "destinationField" in detail:
            text += f" ({detail['destinationField']})"
    if "field" in detail and ("route" not in detail or "token" in detail):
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
             "Each file contributes one result. Pass means the compiler, unedited save, and asset resolution "
             "passed. The Flanger row also records native render evidence.", "",
             "| Library or format | Files | Pass | Fail | Unsupported |", "|---|---:|---:|---:|---:|"]
    for name, totals in [("All", data["counts"]), ("Factory and Soundpacks", data["withoutTemplates"]),
                         *data["library"].items(), *data["format"].items()]:
        lines.append(f"| {name} | {totals['total']} | {totals['pass']} | {totals['fail']} | {totals['unsupported']} |")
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
    if not matches:
        lines.append("The installed library does not contain `Sychronized`.")
    for row in matches:
        exact = str(row.get("uneditedSaveExact", "not-applicable")).lower()
        lines.append(
            f"- `{row['path']}`: {row['status']}, "
            f"finite={str(row.get('renderFinite', False)).lower()}, "
            f"rms={row.get('renderRms', 0):.8g}, "
            f"uneditedSaveExact={exact}.")
    return "\n".join(lines) + "\n"


def write_reports(folder):
    with (folder / "presets.jsonl").open(encoding="utf-8") as records:
        data = report([json.loads(line) for line in records])
    (folder / "report.json").write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    (folder / "report.md").write_text(markdown(data), encoding="utf-8")
    print(folder, data["counts"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preset", choices=("x64-release", "x64-debug"), default="x64-release")
    parser.add_argument("--render-name", help="audit one installed preset by exact name")
    arguments = parser.parse_args()
    build = Path(__file__).resolve().parents[1] / "build" / arguments.preset
    folder = build / "preset-audit"
    folder.mkdir(parents=True, exist_ok=True)
    environment = dict(os.environ)
    environment.pop("SOLSTICE_PRESET_AUDIT_RENDER_NAME", None)
    if arguments.render_name:
        environment["SOLSTICE_PRESET_AUDIT_RENDER_NAME"] = arguments.render_name
    subprocess.run(
        [build / "tests" / "editor" / "solstice_tests_preset_audit.exe"],
        cwd=folder, env=environment, check=True)
    write_reports(folder)
