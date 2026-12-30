#!/usr/bin/env python3
"""Probe VST3 state for the four effect routing choices, not Equator2 selector saves.

Each choice updates summary.json. A failed load or restore records the error and
log name. The probe checks the remaining choices and exits with a failure.
"""

import argparse
import json
import re
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from effect_readback import ROOT, preset_tree, same  # noqa: E402
from global_controls import INIT, PROBE, check_work, make_variant  # noqa: E402

FIELD = "Effect Routing Type"
CHOICES = ("Mixed", "Parallel", "Mixed with Feedback", "Parallel with Feedback")
UNRELATED = ("Effect Routing Feedback", "Effects Bypass", "Filter Routing Type",
             "Source 1 Enabled", "Source 1 Level", "Effect 1 Enabled", "Effect 1 Type")


def fixture_params(source):
    """Returns the fixture PARAM records in file order."""
    return re.findall(r'<PARAM id="([^"]+)" value="([^"]*)"/>', source.decode("utf-8"))


def uuid_of(source):
    """Returns the UUID written into a preset copy."""
    match = re.search(r'<EQUATOR_PRESET [^>]*?uuid="([0-9a-f]+)"', source.decode("utf-8"))
    if not match:
        raise ValueError("The preset has no root UUID.")
    return match.group(1)


def case_preset(source, choice):
    """Returns a copy of init MPE with one routing choice and a distinct UUID."""
    if choice not in range(len(CHOICES)):
        raise ValueError(f"Unsupported routing choice: {choice}.")
    return make_variant(source, {FIELD: f"{choice}.0"})


def commands(probe, baseline, preset, initial, restored):
    """Returns the preset-load and fresh-process raw-state-restore commands."""
    return (
        [str(probe), "--load-preset", str(preset), "--dump-state", str(initial)],
        [str(probe), "--load-preset", str(baseline), "--set-state-file", str(initial),
         "--dump-state", str(restored)],
    )


def params(children):
    """Returns one value per PARAM ID and rejects duplicate IDs."""
    values = {}
    for kind, properties, _ in children:
        if kind == "PARAM":
            field = properties["id"]
            if field in values:
                raise ValueError(f"Duplicate PARAM: {field}.")
            values[field] = properties["value"]
    return values


def expected_value(actual, expected):
    """Compares host numeric values with the fixture's float32 precision."""
    if actual is None:
        return False
    try:
        return same(actual, float(expected))
    except (ValueError, TypeError):
        return actual == expected


def state_errors(state, choice, expected_uuid, fixture):
    """Checks identity, routing, and unrelated fixture values in one state."""
    root, children = state
    if root.get("uuid") != expected_uuid:
        return [f"The state UUID is {root.get('uuid')!r}, expected {expected_uuid}."]
    try:
        values = params(children)
    except (KeyError, ValueError) as error:
        return [str(error)]
    errors = []
    for field, expected in [(FIELD, choice)] + [(field, fixture[field]) for field in UNRELATED]:
        if field not in values:
            errors.append(f"{field} is missing.")
        elif not expected_value(values[field], expected):
            errors.append(f"{field} reads {values[field]!r}, expected {expected}.")
    return errors


def unrelated_children(children):
    """Returns all preset data except the routing field, in its original order."""
    return [(kind, properties, records) for kind, properties, records in children
            if kind != "PARAM" or properties.get("id") != FIELD]


def roundtrip_errors(initial, restored):
    """Checks the UUID and all unrelated state data across the restore."""
    errors = []
    initial_root, initial_children = initial
    restored_root, restored_children = restored
    if initial_root != restored_root:
        errors.append("The restored root attributes changed.")
    if unrelated_children(initial_children) != unrelated_children(restored_children):
        errors.append("The restored state changed unrelated preset data.")
    return errors


def invoke(command, output, log):
    """Waits for a probe to exit, as in the proven hosted Global controls."""
    with log.open("w") as stream:
        subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, cwd=ROOT,
                       timeout=600, check=True)
    if not output.exists() or not output.stat().st_size:
        raise RuntimeError(f"The probe produced no state. Read {log}.")


def run_case(probe, work, choice, source, execute=True):
    """Writes a copy and checks its raw VST3 state in a fresh restore process."""
    preset = work / f"{choice}.equatorpreset"
    initial = work / f"{choice}-initial.state"
    restored = work / f"{choice}-restored.state"
    baseline = work / "baseline.equatorpreset"
    variant = case_preset(source, choice)
    preset.write_bytes(variant)
    baseline.write_bytes(source)
    commands_for_case = commands(probe, baseline, preset, initial, restored)
    record = {"label": CHOICES[choice], "raw": choice, "uuid": uuid_of(variant),
              "commands": commands_for_case}
    if not execute:
        return record
    fixture = dict(fixture_params(source))
    record["errors"] = []
    record["unrelatedReadback"] = {field: [] for field in UNRELATED}
    trees = []
    for index, command in enumerate(commands_for_case):
        stage, output = (("initial", initial), ("restored", restored))[index]
        log = work / f"{choice}-{index}.log"
        try:
            invoke(command, output, log)
            tree = preset_tree(output)
            values = params(tree[1])
        except (subprocess.SubprocessError, OSError, RuntimeError, ValueError, LookupError, struct.error) as error:
            record["errors"].append(f"{stage} state: {error} See {log.name}.")
            return record
        trees.append(tree)
        record[f"{stage}Readback"] = values.get(FIELD)
        for field in UNRELATED:
            record["unrelatedReadback"][field].append(values.get(field))
        record["errors"].extend(state_errors(tree, choice, record["uuid"], fixture))
    record["errors"].extend(roundtrip_errors(*trees))
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True, help="New or empty folder outside the repository.")
    parser.add_argument("--probe", type=Path, default=PROBE)
    parser.add_argument("--choices", type=int, nargs="+", choices=range(len(CHOICES)), default=list(range(len(CHOICES))))
    parser.add_argument("--plan-only", action="store_true", help="Write copies and commands without running the probe.")
    arguments = parser.parse_args()
    work = check_work(arguments.work)
    work.mkdir(parents=True, exist_ok=True)
    source = INIT.read_bytes()
    summary = {}
    for choice in dict.fromkeys(arguments.choices):
        summary[str(choice)] = run_case(arguments.probe, work, choice, source, not arguments.plan_only)
        print(choice, summary[str(choice)]["label"], summary[str(choice)].get("errors", "planned"))
        (work / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return int(any(record.get("errors") for record in summary.values()))


if __name__ == "__main__":
    raise SystemExit(main())
