#!/usr/bin/env python3
"""Compare a controlled Note Configuration before/after pair in Studio Player VST3.

Supply a disposable, reference-exported --after preset and the selector and choices
that produced it. The default --before is the asset-free init MPE fixture. The probe
copies both inputs, gives each copy a fresh UUID, and compares file and state changes.
Use --before-state and --after-state for controlled Studio Player VST3 state dumps.
The probe reopens both states in fresh probe processes. It does not infer field names.
Run in a disposable Windows profile with a Studio Player VST3 executable:

python tools/vst3-probe/note_configuration_probe.py --probe PATH --output NEW_DIR
    --selector SELECTOR --before-choice BEFORE --after-choice AFTER --after PATH

NEW_DIR must be new, outside the repository and all Git worktrees. The after input
must be a disposable copy, not a personal preset. The reference UI supplies the inputs.
"""

import argparse
import difflib
import hashlib
import json
import os
import re
import subprocess
import uuid
from pathlib import Path

from effect_readback import ROOT, SOURCES, equator_core, equator_preset, state_component


UUID = re.compile(rb'(<EQUATOR_PRESET\b[^>]*?\buuid=")([0-9a-f]{32})(")')


def new_output(path):
    candidates = (Path(os.path.abspath(path)), path.resolve())
    if any((parent / ".git").exists()
           for candidate in candidates for parent in (candidate, *candidate.parents)):
        raise ValueError("Output must be a new directory outside the repository and Git worktrees.")
    if path.exists() or path.is_symlink():
        raise FileExistsError(f"Output already exists: {path}")
    path = candidates[1]
    path.mkdir()
    return path


def copied_preset(path):
    data = path.read_bytes()
    match = UUID.search(data)
    if not re.search(rb'<EQUATOR_PRESET\b[^>]*?\bversion="2\.0\.11"', data) or not match or len(UUID.findall(data)) != 1:
        raise ValueError(f"{path}: expected one format 2.0.11 preset UUID.")
    identity = uuid.uuid4().hex
    copied = UUID.sub(lambda item: item.group(1) + identity.encode() + item.group(3), data, count=1)
    return copied, identity


def preset_diff(before, after):
    def lines(data):
        data = UUID.sub(lambda item: item.group(1) + b"<uuid>" + item.group(3), data, count=1)
        return data.decode("utf-8").splitlines(keepends=True)

    return "".join(difflib.unified_diff(lines(before), lines(after), "before", "after", n=2))


def tree_paths(tree):
    result = {}

    def walk(node, path):
        kind, properties, children = node
        result[path] = kind
        for key, value in properties.items():
            if key == "stateData" and kind == "Equator2":
                value = {"decoded": "Eq2CoreState"}
            result[f"{path}/@{key}"] = value
        counts = {}
        for child in children:
            name, props, _ = child
            identity = f"[id={props['id']}]" if name == "PARAM" and "id" in props else ""
            key = name + identity
            counts[key] = counts.get(key, 0) + 1
            key += f"#{counts[key]}" if counts[key] > 1 else ""
            walk(child, f"{path}/{key}")

    walk(tree, "/" + tree[0])
    return result


def value_changes(before, after, ignore_uuid=False):
    changes = []
    for path in sorted(before.keys() | after.keys()):
        if ignore_uuid and path.endswith("/EQUATOR_PRESET/@uuid"):
            continue
        if path not in before or path not in after or before[path] != after[path]:
            changes.append({"path": path, "before": before.get(path), "after": after.get(path)})
    return changes


def state_snapshot(path, expected_uuid):
    component = state_component(path)
    preset = equator_preset(component)
    _, root, _ = preset
    if root.get("uuid") != expected_uuid:
        raise ValueError(f"{path}: preset UUID does not match the input.")
    return tree_paths(preset), tree_paths(component), tree_paths(equator_core(component))


def command(probe, work, label, arguments):
    log = work / f"{label}.log"
    with log.open("w", encoding="utf-8") as stream:
        subprocess.run([str(probe), *arguments], cwd=ROOT, stdout=stream,
                       stderr=subprocess.STDOUT, check=True, timeout=600)


def run_probe(probe, work, before, after, selector, before_choice, after_choice,
              before_state=None, after_state=None):
    data = {}
    states = {}
    observed = {}
    state_inputs = {}
    for label, source, observed_state in (("before", before, before_state), ("after", after, after_state)):
        preset = work / f"{label}.equatorpreset"
        state = work / f"{label}.state"
        reopened = work / f"{label}.reopened.state"
        data[label] = None
        if source is not None:
            contents, identity = copied_preset(source)
            preset.write_bytes(contents)
            data[label] = {"bytes": contents, "sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
                           "uuid": identity}
            command(probe, work, label, ["--load-preset", str(preset), "--dump-state", str(state)])
            states[label] = state_snapshot(state, identity)
        if observed_state is not None:
            input_state = work / f"{label}.input.state"
            state_bytes = observed_state.read_bytes()
            input_state.write_bytes(state_bytes)
            _, root, _ = equator_preset(state_component(input_state))
            identity = root.get("uuid")
            if not isinstance(identity, str) or not identity:
                raise ValueError(f"{observed_state}: state preset has no UUID.")
            state_inputs[label] = {"sha256": hashlib.sha256(state_bytes).hexdigest(), "uuid": identity}
            state = work / f"{label}.observed.state"
            command(probe, work, label + "-observed",
                    ["--set-state-file", str(input_state), "--dump-state", str(state)])
            observed[label] = state_snapshot(state, identity)
        if observed_state is None and source is None:
            raise ValueError(f"{label}: supply a preset or state.")
        selected = observed.get(label, states.get(label))
        command(probe, work, label + "-reopen",
                ["--set-state-file", str(state), "--dump-state", str(reopened)])
        reopened_state = state_snapshot(reopened, identity)
        states[label + "-reopen"] = reopened_state
        states[label + "-selected"] = selected

    def compare(left, right, index, ignore_uuid=True):
        return value_changes(left[index], right[index], ignore_uuid=ignore_uuid)

    report = {
        "selector": selector, "beforeChoice": before_choice, "afterChoice": after_choice,
        "inputs": {key: ({name: value for name, value in item.items() if name != "bytes"} if item else None)
                   for key, item in data.items()},
        "stateInputs": state_inputs,
        "presetFileDiff": (preset_diff(data["before"]["bytes"], data["after"]["bytes"])
                           if data["before"] and data["after"] else None),
        "presetStateDiff": compare(states["before-selected"], states["after-selected"], 0),
        "componentStateDiff": compare(states["before-selected"], states["after-selected"], 1),
        "coreStateDiff": compare(states["before-selected"], states["after-selected"], 2),
        "observedVsLoaded": {
            label: {"preset": compare(states[label], observed[label], 0),
                    "component": compare(states[label], observed[label], 1),
                    "core": compare(states[label], observed[label], 2)}
            for label in ("before", "after") if label in observed and label in states
        },
        "reopen": {
            label: {"preset": compare(states[label + "-selected"], states[label + "-reopen"], 0, False),
                    "component": compare(states[label + "-selected"], states[label + "-reopen"], 1, False),
                    "core": compare(states[label + "-selected"], states[label + "-reopen"], 2, False)}
            for label in ("before", "after")
        },
    }
    (work / "readback.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--before", type=Path, default=SOURCES["init"])
    parser.add_argument("--after", type=Path)
    parser.add_argument("--before-state", type=Path)
    parser.add_argument("--after-state", type=Path)
    parser.add_argument("--selector", required=True)
    parser.add_argument("--before-choice", required=True)
    parser.add_argument("--after-choice", required=True)
    args = parser.parse_args()
    if not all(value.strip() for value in (args.selector, args.before_choice, args.after_choice)):
        parser.error("Selector and choices must not be empty.")
    if args.before_choice == args.after_choice:
        parser.error("Before and after choices must differ.")
    if args.after is None and args.after_state is None:
        parser.error("Supply --after or --after-state.")
    probe = args.probe.resolve(strict=True)
    if not probe.is_file():
        parser.error("The probe must be a file.")
    try:
        def resolved(path):
            return path.resolve(strict=True) if path is not None else None

        before, after = resolved(args.before), resolved(args.after)
        before_state, after_state = resolved(args.before_state), resolved(args.after_state)
        output = new_output(args.output)
        report = run_probe(probe, output, before, after,
                           args.selector, args.before_choice, args.after_choice,
                           before_state, after_state)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
