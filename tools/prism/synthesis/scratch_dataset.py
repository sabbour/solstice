"""Generate independent PRISM patch labels and fixed-pitch render plans."""
import argparse
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import tempfile
import zipfile
from contextlib import contextmanager
from functools import lru_cache

import numpy as np

import factory_dataset as features
import lab


VERSION = "scratch-patch-v2"
ROOT = Path(__file__).resolve().parents[3]
SCHEMA = ROOT / "preset-schema" / "2.0.11.document.json"
FRAMES = 96000
FEATURE_BANDS, FEATURE_HOP, FEATURE_WINDOW = 128, 960, 2048
PITCHES = {"train": (48, 60, 72), "validation": (53, 65, 77)}
VELOCITIES = {"train": (48, 80, 112), "validation": (64, 96, 104)}
HELD_OUT_FAMILIES = ("pulse",)
WAVES = lab.WAVES + ["scratch-morph"]
DRIVE_FILTERS = {"LP12", "LP24", "HP12", "HP24", "SATURATION", "WAVEFOLDER"}
EFFECTS = {"Chorus": 1, "SimpleDelay": 2, "RoomReverb": 3}
EFFECT_FIELDS = {
    "Chorus Dry / Wet", "Simple Delay Left Wet", "Simple Delay Right Wet",
    "Delay Left Length", "Delay Right Length", "Simple Delay Left Feedback",
    "Simple Delay Right Feedback", "Room Reverb Dry / Wet", "Room Reverb Size",
}
FIELD_IDS = {
    "detune": "Source 1 Wavetable Detune", "noise": "Source 2 Level",
    "position": "Source 1 Wavetable Position", "drive": "Filter 1 Drive",
    "cutoff": "Filter 1 Cutoff", "resonance": "Filter 1 Resonance",
    "attack": "Amp Envelope Attack", "decay": "Amp Envelope Decay",
    "sustain": "Amp Envelope Sustain", "release": "Amp Envelope Release",
    "fenv": "Envelope 2:0->Filter 1:0", "fdecay": "Envelope 2 Decay",
    "lforate": "LFO 1 Frequency", "lfodepth": "LFO 1:0",
    "chorus": "Effect 1 Chorus Dry / Wet", "delay": "Effect 2 Simple Delay Left Wet",
    "delaytime": "Effect 2 Delay Left Length", "reverb": "Effect 3 Room Reverb Dry / Wet",
    "reverbsize": "Effect 3 Room Reverb Size", "spread": "Source 1 Wavetable Stereo Spread",
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


@lru_cache(maxsize=1)
def schema():
    value = json.loads(SCHEMA.read_text())
    return {field["id"]: field for field in value["fields"]}


def validate_ops(ops, fields):
    def field(name, value):
        if name in fields:
            entry = fields[name]
            if entry["range"]:
                lo, hi = entry["range"]["rawMin"], entry["range"]["rawMax"]
                if not lo <= float(value) <= hi:
                    raise ValueError(f"{name} outside {lo}..{hi}: {value}")
            if entry["enum"] and float(value) not in {float(x["raw"]) for x in entry["enum"]}:
                raise ValueError(f"{name} has unsupported choice: {value}")
        else:
            match = re.fullmatch(r"Effect ([1-9]|1[0-2]) (.+)", name)
            if not match or match[2] not in EFFECT_FIELDS or not 0 <= float(value) <= 1:
                raise ValueError(f"unsupported field: {name}")
    for op in ops:
        if op[0] == "param":
            field(op[1], op[2])
        elif op[0] == "wavetable":
            if op[1] != 1 or op[2] not in WAVES:
                raise ValueError(f"unsupported built-in wavetable: {op}")
        elif op[0] == "source":
            if op[1:] != [2, "Noise"]:
                raise ValueError(f"unsupported source: {op}")
        elif op[0] == "effect":
            if op[1] != EFFECTS.get(op[2]):
                raise ValueError(f"unsupported effect slot: {op}")
        elif op[0] == "route":
            if (op[1], op[2]) not in {
                ("Envelope 2:0", "Filter 1:0"), ("LFO 1:0", "Source 1:2"),
                ("LFO 1:0", "Filter 1:0"), ("LFO 1:0", "Source 1:0"),
            } or not -2 <= float(op[3]) <= 2:
                raise ValueError(f"unsupported route: {op}")
        else:
            raise ValueError(f"unsupported operation: {op}")


def patch(seed, index):
    theta = lab.instrument(seed, index)
    rng = np.random.default_rng(np.random.SeedSequence([seed, index, 1]))
    theta["unison"] = int(rng.integers(1, 6))
    if theta["unison"] == 1:
        theta["detune"] = 0.0
    elif theta["detune"] == 0.0:
        theta["detune"] = float(rng.uniform(0, 1))
    theta["spread"] = float(rng.uniform(0, 1)) if theta["unison"] > 1 else 0.0
    theta["octave"] = int(rng.choice(lab.DISC["octave"]))
    choices = ["off"] + [value["label"] for value in schema()["Filter 1 Type"]["enum"]]
    theta["filter"] = str(rng.choice(choices))
    if theta["filter"] == "off":
        theta["fenv"] = 0.0
        if theta["lfo"] == "cutoff":
            theta["lfo"] = "none"
    elif theta["lfo"] == "none" and rng.random() < .25:
        theta["lfo"] = "cutoff"
        theta["lforate"] = float(rng.uniform(.01, .25))
        theta["lfodepth"] = float(rng.uniform(.02, 1))
    elif theta["fenv"] != 0:
        theta["fdecay"] = float(rng.uniform(.05, .5))
    if theta["lfo"] != "none" and theta["lfodepth"] == 0:
        theta["lfodepth"] = float(rng.uniform(.02, 1))
    if theta["lfo"] == "none":
        theta["lfodepth"] = 0.0
    theta["lfo_shape"] = 3
    if rng.random() < .2:
        theta["wave"] = "scratch-morph"
    theta["position"] = float(rng.uniform(0, 1)) if theta["wave"] == "scratch-morph" else 0.0
    theta["drive"] = float(rng.uniform(0, 1)) if theta["filter"] in DRIVE_FILTERS else 0.0
    return theta


def operations(theta):
    safe = dict(theta)
    types = {x["label"]: x["raw"] for x in schema()["Filter 1 Type"]["enum"]}
    if theta["filter"] not in ("off", "LP12", "LP24", "BP", "HP12"):
        safe["filter"] = "LP12"
    ops = lab.ops_from(safe)
    ops.insert(1, ["param", "Source 1 Wavetable Position", lab.fmt(theta.get("position", 0))])
    ops.insert(2, ["param", "Source 1 Wavetable Morph", "1.0"])
    slots = {}
    for op in ops:
        if op[0] == "effect":
            slots[op[1]] = EFFECTS[op[2]]
            op[1] = slots[op[1]]
        elif op[0] == "param" and op[1].startswith("Effect "):
            _, slot, *name = op[1].split()
            if int(slot) in slots:
                op[1] = f"Effect {slots[int(slot)]} {' '.join(name)}"
        if op[0] == "param" and op[1] == "Filter 1 Type":
            op[2] = types[theta["filter"]]
        if op[0] == "param" and op[1] == "LFO 1 Wave Shape":
            op[2] = str(theta["lfo_shape"])
        if op[0] == "param" and op[1] == "Source 1 Wavetable Stereo Spread":
            op[2] = lab.fmt(theta["spread"])
        if op[0] == "param" and op[1] == "Source 1 Wavetable Unison":
            op[2] = lab.fmt((theta["unison"] - 1) / 4)
    ops.append(["param", "Filter 1 Drive", lab.fmt(theta.get("drive", 0))])
    return ops


def split(seed, index, theta, validation_fraction):
    if theta["wave"] in HELD_OUT_FAMILIES:
        return "validation"
    value = int(digest(f"{seed}:{index}:split".encode())[:8], 16) / 2**32
    return "validation" if value < validation_fraction else "train"


def masks(theta):
    active = set(lab.active_controls(theta))
    if theta["unison"] > 1:
        active.add("spread")
    if theta["lfo"] != "none" and theta["lfodepth"] > 0:
        active.add("lfo_shape")
    if theta["wave"] == "scratch-morph":
        active.add("position")
    if theta["filter"] in DRIVE_FILTERS:
        active.add("drive")
    fields = {field: name in active for name, field in FIELD_IDS.items()}
    if theta["lfo"] != "none":
        target = {"pitch": "Source 1:2", "cutoff": "Filter 1:0", "level": "Source 1:0"}[theta["lfo"]]
        fields["LFO 1:0"] = False
        fields[f"LFO 1:0->{target}"] = True
    return {
        "controls": {name: name in active for name in lab.CONT_NAMES + ["spread", "lfo_shape", "position", "drive"]},
        "fields": fields,
        "sources": {str(slot): slot == 1 or slot == 2 and theta["noise"] > 0 for slot in range(1, 7)},
        "filters": {str(slot): slot == 1 and theta["filter"] != "off" for slot in range(1, 3)},
        "lfos": {str(slot): slot == 1 and theta["lfo"] != "none" for slot in range(1, 6)},
        "effects": {str(slot): theta.get({1: "chorus", 2: "delay", 3: "reverb"}.get(slot), 0) > 0
                    for slot in range(1, 13)},
        "routes": {"Envelope 2:0->Filter 1:0": theta["filter"] != "off" and theta["fenv"] != 0,
                   **{f"LFO 1:0->{target}": theta["lfo"] == name for name, target in
                      (("pitch", "Source 1:2"), ("cutoff", "Filter 1:0"), ("level", "Source 1:0"))}},
    }


def contract():
    def continuous(name, low=0, high=1):
        return dict(id=name, kind="continuous", min=low, max=high)
    def categorical(name, choices):
        return dict(id=name, kind="categorical", choices=choices)
    def topology(name, choices):
        return dict(id=name, kind="topology", choices=choices)
    outputs = [categorical("Source 1 Wavetable Asset", WAVES),
               categorical("Source 1 Type", ["0", "2"]), topology("Source 1 Enabled", ["0", "1"]),
               categorical("Source 2 Type", ["0", "2"]), topology("Source 2 Enabled", ["0", "1"]),
               categorical("Source 1 Wavetable Unison", [
                   {"id": str(n), "value": (n-1)/4} for n in range(1, 6)]),
               continuous("Source 1 Coarse", -1, 1), continuous("Source 1 Level"),
               topology("Filter 1 Enabled", ["0", "1"]),
               categorical("Filter 1 Type", [str(int(float(x["raw"]))) for x in schema()["Filter 1 Type"]["enum"]])]
    for name, field in FIELD_IDS.items():
        if name in ("noise", "spread", "detune", "cutoff", "resonance", "attack", "decay",
                    "sustain", "release", "fdecay", "lforate", "chorus", "delay", "delaytime",
                    "reverb", "reverbsize", "position", "drive"):
            if not field.startswith("Effect "):
                outputs.append(continuous(field))
    for route in ("Envelope 2:0->Filter 1:0", "LFO 1:0->Source 1:2",
                  "LFO 1:0->Filter 1:0", "LFO 1:0->Source 1:0"):
        outputs.extend([topology("route:enabled:" + route, ["0", "1"]), continuous(route, -2, 2)])
    for slot in range(1, 4):
        outputs.extend([topology(f"Effect {slot} Enabled", ["0", "1"]),
                        categorical(f"Effect {slot} Type", ["0", "4", "5", "8"])])
        for field in ("Chorus Dry / Wet", "Simple Delay Left Wet", "Simple Delay Right Wet",
                      "Delay Left Length", "Delay Right Length", "Room Reverb Dry / Wet", "Room Reverb Size"):
            outputs.append(continuous(f"Effect {slot} {field}"))
    return outputs


def model_values(row):
    theta = row["theta"]
    fields = {}
    for op in row["ops"]:
        if op[0] == "param":
            fields[op[1]] = float(op[2])
    fields.update({name: float(value) for name, value in row.get("native_fields", {}).items()})
    values = {"Source 1 Wavetable Asset": theta["wave"], "Source 1 Type": "0", "Source 1 Enabled": "1",
              "Source 2 Type": "2" if theta["noise"] > 0 else "0",
              "Source 1 Wavetable Unison": str(theta["unison"]),
              "Source 1 Level": fields.get("Source 1 Level", .6),
              "Source 1 Coarse": theta["octave"] * .25, "Source 2 Enabled": "1" if theta["noise"] > 0 else "0",
              "Filter 1 Enabled": "1" if theta["filter"] != "off" else "0",
              "Filter 1 Type": next((str(int(float(x["raw"]))) for x in schema()["Filter 1 Type"]["enum"]
                                     if x["label"] == theta["filter"]), None),
              "Envelope 2:0->Filter 1:0": theta["fenv"],
              "LFO 1:0->Source 1:2": theta["lfodepth"] * .6 if theta["lfo"] == "pitch" else 0,
              "LFO 1:0->Filter 1:0": theta["lfodepth"] * .5 if theta["lfo"] == "cutoff" else 0,
              "LFO 1:0->Source 1:0": theta["lfodepth"] * .5 if theta["lfo"] == "level" else 0,
              "Effect 1 Type": "4" if theta["chorus"] > 0 else "0", "Effect 1 Enabled": "1" if theta["chorus"] > 0 else "0",
              "Effect 2 Type": "5" if theta["delay"] > 0 else "0", "Effect 2 Enabled": "1" if theta["delay"] > 0 else "0",
              "Effect 3 Type": "8" if theta["reverb"] > 0 else "0", "Effect 3 Enabled": "1" if theta["reverb"] > 0 else "0"}
    if theta["noise"] > 0:
        values["Source 2 Level"] = theta["noise"] * .6
    if theta["delay"] > 0:
        values["Effect 2 Simple Delay Right Wet"] = fields.get("Effect 2 Simple Delay Right Wet", theta["delay"])
        values["Effect 2 Delay Right Length"] = fields.get("Effect 2 Delay Right Length", .05 + .45 * theta["delaytime"])
    for name, field in FIELD_IDS.items():
        if field in fields and field != "Source 1 Wavetable Unison":
            values[field] = fields[field]
    for name, field in (("chorus", "Effect 1 Chorus Dry / Wet"),
                        ("delay", "Effect 2 Simple Delay Left Wet"),
                        ("reverb", "Effect 3 Room Reverb Dry / Wet")):
        if theta[name] > 0:
            values[field] = fields.get(field, theta[name])
    active = {item["id"]: False for item in contract()}
    for name in ("Source 1 Wavetable Asset", "Source 1 Type", "Source 1 Enabled", "Source 1 Level",
                 "Source 1 Wavetable Unison", "Source 1 Coarse", "Source 2 Enabled",
                 "Filter 1 Enabled", "Effect 1 Enabled", "Effect 2 Enabled", "Effect 3 Enabled"):
        active[name] = True
    active.update({field: enabled for field, enabled in active_fields(row).items() if field in active})
    active["Source 2 Type"] = theta["noise"] > 0
    active["Filter 1 Type"] = theta["filter"] != "off"
    for slot, name in ((1, "chorus"), (2, "delay"), (3, "reverb")):
        active[f"Effect {slot} Type"] = theta[name] > 0
    active["Effect 2 Simple Delay Right Wet"] = theta["delay"] > 0
    active["Effect 2 Delay Right Length"] = theta["delay"] > 0
    for route in ("Envelope 2:0->Filter 1:0", "LFO 1:0->Source 1:2",
                  "LFO 1:0->Filter 1:0", "LFO 1:0->Source 1:0"):
        enabled = active_fields(row).get(route, False)
        active["route:enabled:" + route] = True
        values["route:enabled:" + route] = "1" if enabled else "0"
    return {key: value for key, value in values.items() if active.get(key) and value is not None}, active


def active_fields(row):
    masks = row["masks"] if "masks" in row else row["active"]
    return masks["fields"] | masks["routes"]


def model_rows(rows):
    output = []
    for row in rows:
        values, active = model_values(row)
        for plan in row["plans"]:
            output.append(dict(id=f"{row['patch']:06d}-{plan['plan']}", patch_id=row["patch"],
                               patch=row["patch"], split=row["split"], family=row["family"], values=values, active=active,
                               output_values=values, output_active=active, theta=row["theta"],
                               validated=row.get("validated", False), valid=(FRAMES + FEATURE_HOP - 1) // FEATURE_HOP,
                               **{key: plan[key] for key in ("plan", "pitch", "velocity", "notes", "frames", "seed",
                                                              "release_tail_seconds")}))
    return output


def plans(seed, index, group):
    rows = []
    for plan, (pitch, velocity) in enumerate(zip(PITCHES[group], VELOCITIES[group])):
        notes = [[pitch, .1, 1.0]] if group == "train" else [[pitch, .15, .65], [pitch, .9, 1.4]]
        seed_value = int(digest(f"{seed}:{index}:{plan}:render".encode())[:8], 16)
        rows.append(dict(plan=plan, pitch=pitch, velocity=velocity, notes=notes,
                         frames=FRAMES, seed=seed_value, release_tail_seconds=2 - notes[-1][2]))
    return rows


def label(seed, index, fraction):
    theta = patch(seed, index)
    group = split(seed, index, theta, fraction)
    row = dict(patch=index, split=group, family=f"wavetable:{theta['wave']}",
               theta=theta, ops=operations(theta), masks=masks(theta), plans=plans(seed, index, group),
               validated=False)
    row["values"], row["active"] = model_values(row)
    return row


def document_label(document):
    fields = dict(features.PARAM.findall(document))
    routes = {}
    for source, dest, weight in re.findall(r'<CONNECTION\s+source="([^"]+)"\s+dest="([^"]+)"\s+weight="([^"]+)"', document):
        routes[(source, dest)] = float(weight)
    def value(name, default=0.0):
        return float(fields.get(name, default))
    def effect(slot, kind, suffix):
        return value(f"Effect {slot} {suffix}") if value(f"Effect {slot} Enabled") and value(f"Effect {slot} Type") == kind else 0.0
    types = {float(item["raw"]): item["label"] for item in schema()["Filter 1 Type"]["enum"]}
    wave = re.search(r'<SLOT0 id="([^"]+)"', document)
    if not wave or wave[1] not in WAVES:
        raise ValueError("validated document has no supported built-in wavetable")
    theta = lab.default_theta()
    theta["lfo_shape"] = 3
    theta["wave"] = wave[1]
    theta["unison"] = 1 + int(round(value("Source 1 Wavetable Unison") * 4))
    theta["spread"] = value("Source 1 Wavetable Stereo Spread") if theta["unison"] > 1 else 0.0
    theta["detune"] = value("Source 1 Wavetable Detune") if theta["unison"] > 1 else 0.0
    theta["octave"] = int(round(value("Source 1 Coarse") * 4))
    theta["filter"] = types[value("Filter 1 Type")] if value("Filter 1 Enabled") else "off"
    theta["position"] = value("Source 1 Wavetable Position") if theta["wave"] == "scratch-morph" else 0.0
    theta["drive"] = value("Filter 1 Drive") if theta["filter"] in DRIVE_FILTERS else 0.0
    theta["noise"] = value("Source 2 Level") / .6 if value("Source 2 Enabled") and value("Source 2 Type") == 2 else 0.0
    for name, field in FIELD_IDS.items():
        if name in ("cutoff", "resonance", "attack", "decay", "sustain", "release"):
            theta[name] = value(field)
    theta["fenv"] = routes.get(("Envelope 2:0", "Filter 1:0"), 0.0) if theta["filter"] != "off" else 0.0
    if theta["fenv"]:
        theta["fdecay"] = value("Envelope 2 Decay")
    target = next(((name, weight) for name, target in (("pitch", "Source 1:2"), ("cutoff", "Filter 1:0"), ("level", "Source 1:0"))
                   if (weight := routes.get(("LFO 1:0", target), 0.0))), ("none", 0.0))
    theta["lfo"], weight = target
    if theta["lfo"] != "none":
        theta["lforate"] = value("LFO 1 Frequency")
        theta["lfodepth"] = weight / (.6 if theta["lfo"] == "pitch" else .5)
        theta["lfo_shape"] = int(value("LFO 1 Wave Shape"))
    theta["chorus"] = effect(1, 4, "Chorus Dry / Wet")
    theta["delay"] = effect(2, 5, "Simple Delay Left Wet")
    if theta["delay"]:
        theta["delaytime"] = (value("Effect 2 Delay Left Length") - .05) / .45
    theta["reverb"] = effect(3, 8, "Room Reverb Dry / Wet")
    if theta["reverb"]:
        theta["reverbsize"] = value("Effect 3 Room Reverb Size")
    names = list(FIELD_IDS.values()) + [
        "Source 1 Wavetable Unison", "Source 1 Level", "Source 2 Enabled", "Source 2 Type",
        "Filter 1 Enabled", "Filter 1 Type", "LFO 1 Wave Shape",
        "Effect 1 Type", "Effect 1 Enabled", "Effect 2 Type", "Effect 2 Enabled",
        "Effect 3 Type", "Effect 3 Enabled", "Effect 2 Simple Delay Right Wet", "Effect 2 Delay Right Length"]
    return theta, {name: fields[name] for name in names if name in fields}


def manifest(seed, fraction):
    return json.loads(json.dumps(dict(version=VERSION, seed=seed, schema_sha256=digest(SCHEMA.read_bytes()),
                schema_version="2.0.11", outputs=contract(),
                frames=FRAMES, rate=lab.RATE, **feature_contract(),
                validation_fraction=fraction, held_out_families=list(HELD_OUT_FAMILIES),
                pitches=PITCHES, velocities=VELOCITIES, assets="built-in wavetables and noise",
                native_unison="1..5, raw (voices-1)/4",
                wavetable_position="scratch-morph only; 8 cycles; Morph fixed on",
                filter_drive="LP12, LP24, HP12, HP24, SATURATION, WAVEFOLDER")))


def feature_contract():
    return dict(feature_frames=features.feature_frames(FEATURE_HOP), feature_bands=FEATURE_BANDS,
                feature_hop=FEATURE_HOP, feature_window=FEATURE_WINDOW,
                feature_layout="frames,mid-side,bands")


@contextmanager
def temporary_file(path):
    fd, name = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=path.parent)
    os.close(fd)
    temporary = Path(name)
    try:
        yield temporary
    finally:
        temporary.unlink(missing_ok=True)


def write_json(path, value):
    with temporary_file(path) as temporary:
        if path.name.endswith(".gz"):
            with gzip.open(temporary, "wt", encoding="utf-8") as stream:
                json.dump(value, stream, separators=(",", ":"))
        else:
            temporary.write_text(json.dumps(value, sort_keys=True))
        os.replace(temporary, path)


def read_json(path):
    if path.name.endswith(".gz"):
        with gzip.open(path, "rt", encoding="utf-8") as stream:
            return json.load(stream)
    return json.loads(path.read_text())


def shard(output, index, size):
    return output / f"{index // size:06d}"


def suffix(prefix, ending):
    return prefix.with_name(prefix.name + ending)


def file_digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def shard_files(prefix, mode):
    paths = [suffix(prefix, ".json.gz"), suffix(prefix, ".json"),
             prefix.parent / "documents" / (prefix.name + ".json.gz")]
    if mode == "render":
        paths.append(suffix(prefix, ".npz"))
    return paths


def completion_path(prefix):
    return prefix.parent / "completion" / (prefix.name + ".json")


def transaction_path(prefix):
    return prefix.parent / "transactions" / (prefix.name + ".json")


def shard_record(path):
    if not path.exists():
        return None
    try:
        record = read_json(path)
    except (OSError, ValueError):
        raise ValueError(f"unrecognized dataset file: {path}") from None
    if not isinstance(record, dict) or record.get("version") != VERSION or not isinstance(record.get("files"), dict):
        raise ValueError(f"unrecognized dataset file: {path}")
    return record


def transaction_record(output, prefix, marker):
    path = transaction_path(prefix)
    if not path.exists():
        return None
    try:
        record = read_json(path)
        name = record["directory"]
        if (record.get("version") != VERSION or not isinstance(name, str) or not re.fullmatch(r"\.[0-9]{6}-[A-Za-z0-9_-]+", name)
                or not isinstance(record.get("files"), dict) or not isinstance(record.get("before"), dict)
                or not isinstance(record.get("completion"), dict)):
            raise ValueError
        directory = path.parent / name
        for relative, value in record["files"].items():
            if not isinstance(relative, str) or not re.fullmatch(r"(documents/)?[0-9]{6}\.(json|json\.gz|npz)", relative):
                raise ValueError
            if not isinstance(value, str) or not re.fullmatch(r"[0-9a-f]{64}", value):
                raise ValueError
        if not set(record["before"]) <= set(record["files"]):
            raise ValueError
        if marker != record["completion"] and digest(completion_path(prefix).read_bytes()) != record.get("marker"):
            raise ValueError
    except (KeyError, OSError, TypeError, ValueError):
        raise ValueError(f"unrecognized dataset transaction: {path}") from None
    return record, directory


def clear_transaction(prefix, transaction):
    if transaction:
        _, directory = transaction
        if directory.exists():
            shutil.rmtree(directory)
        transaction_path(prefix).unlink(missing_ok=True)


def owned_rows(rows):
    return isinstance(rows, list) and bool(rows) and all(
        isinstance(row, dict) and isinstance(row.get("patch"), int) and isinstance(row.get("theta"), dict)
        and isinstance(row.get("ops"), list) and isinstance(row.get("plans"), list)
        and isinstance(row.get("masks"), dict) and isinstance(row.get("split"), str) for row in rows)


def owned_models(rows):
    return isinstance(rows, list) and bool(rows) and all(
        isinstance(row, dict) and isinstance(row.get("patch"), int) and isinstance(row.get("values"), dict)
        and isinstance(row.get("active"), dict) and isinstance(row.get("plan"), int) for row in rows)


def check_shard_files(output, prefix, mode):
    marker = shard_record(completion_path(prefix))
    transaction = transaction_record(output, prefix, marker) if marker else None
    if not marker and transaction_path(prefix).exists():
        raise ValueError(f"unrecognized dataset transaction: {transaction_path(prefix)}")
    if marker and transaction and marker == transaction[0]["completion"]:
        clear_transaction(prefix, transaction)
        transaction = None
    for path in shard_files(prefix, mode):
        relative = path.relative_to(output).as_posix()
        if marker and relative in marker["files"]:
            expected = marker["files"][relative]
            if not path.is_file() or file_digest(path) != expected:
                if not transaction or not path.is_file() or file_digest(path) != transaction[0]["files"].get(relative):
                    raise ValueError(f"recorded dataset file changed: {path}; use a new output folder")
            continue
        if not path.exists():
            continue
        if transaction and relative in transaction[0]["files"]:
            if file_digest(path) not in (transaction[0]["before"].get(relative), transaction[0]["files"][relative]):
                raise ValueError(f"recorded dataset file changed: {path}; use a new output folder")
            continue
        try:
            if path.suffix == ".npz":
                with np.load(path, allow_pickle=False) as archive:
                    valid = {"features", "grids", "valid", "valid_frames", "patches", "plans"} <= set(archive.files)
            else:
                rows = read_json(path)
                valid = owned_rows(rows) if path.parent.name == "documents" else owned_models(rows)
        except (OSError, ValueError, EOFError, zipfile.BadZipFile):
            valid = False
        if not valid:
            raise ValueError(f"unrecognized dataset file: {path}; use a new output folder")
    return marker, transaction


def completion(output, prefix, mode, begin, end, seed, probe=None, files=None):
    paths = shard_files(prefix, mode)
    return dict(version=VERSION, mode=mode, start=begin, end=end, seed=seed,
                schema_sha256=digest(SCHEMA.read_bytes()), feature_contract=feature_contract(),
                probe_sha256=probe, files=files if files is not None else
                {path.relative_to(output).as_posix(): file_digest(path) for path in paths})


def completed(output, prefix, mode, begin, end, seed, probe=None):
    path = completion_path(prefix)
    if not path.exists():
        return False
    try:
        record = read_json(path)
    except (OSError, ValueError):
        return False
    if not isinstance(record, dict):
        return False
    if record.get("version") != VERSION or record.get("seed") != seed:
        return False
    if record.get("mode") != mode and not (mode == "plans" and record.get("mode") == "render"):
        return False
    if record.get("start") != begin or record.get("end") != end:
        return False
    if record.get("schema_sha256") != digest(SCHEMA.read_bytes()) or record.get("feature_contract") != feature_contract():
        return False
    if mode == "plans" and record["mode"] == "render":
        probe = record.get("probe_sha256")
    if record["mode"] == "render" and record.get("probe_sha256") != probe:
        return False
    try:
        expected = completion(output, prefix, record["mode"], begin, end, seed, probe)
    except OSError:
        return False
    return record == expected


def require_seed_capability(renderer):
    try:
        capabilities = renderer.capabilities()
    except (AttributeError, OSError, RuntimeError, ValueError):
        capabilities = {}
    if not isinstance(capabilities, dict) or capabilities.get("seed") is not True:
        raise ValueError("native probe does not report seed capability; rebuild solstice_prism_synth_probe")


def extend_rows(rows, begin, end, seed, fraction):
    if not rows:
        return begin, end, [label(seed, index, fraction) for index in range(begin, end)]
    ids = [row["patch"] for row in rows]
    if len(ids) != len(set(ids)) or ids != list(range(ids[0], ids[-1] + 1)):
        raise ValueError("existing shard patch IDs are not contiguous and unique")
    if end < ids[0] or begin > ids[-1] + 1:
        raise ValueError("shard range differs; use a new output folder for disjoint ranges")
    begin, end = min(begin, ids[0]), max(end, ids[-1] + 1)
    known = {row["patch"]: row for row in rows}
    return begin, end, [known[index] if index in known else label(seed, index, fraction)
                        for index in range(begin, end)]


def stage_path(output, directory, path):
    return directory / path.relative_to(output)


def publish_transaction(output, prefix, transaction):
    record, directory = transaction
    for relative, expected in record["files"].items():
        path = output / relative
        staged = directory / relative
        current = file_digest(path) if path.is_file() else None
        if current == expected:
            continue
        if current is not None and current != record["before"].get(relative):
            raise ValueError(f"recorded dataset file changed: {path}; use a new output folder")
        if not staged.is_file() or file_digest(staged) != expected:
            raise ValueError(f"missing or changed dataset staging file: {staged}")
    for relative in record["files"]:
        path = output / relative
        if not path.is_file() or file_digest(path) != record["files"][relative]:
            os.replace(directory / relative, path)
    write_json(completion_path(prefix), record["completion"])
    clear_transaction(prefix, transaction)


def stage_transaction(output, prefix, mode, rows, arrays, begin, end, seed, probe, marker):
    root = transaction_path(prefix).parent
    root.mkdir(exist_ok=True)
    directory = Path(tempfile.mkdtemp(prefix=f".{prefix.name}-", dir=root))
    try:
        files = {}
        before = {}
        for path in shard_files(prefix, mode):
            staged = stage_path(output, directory, path)
            staged.parent.mkdir(parents=True, exist_ok=True)
            if path.exists():
                before[path.relative_to(output).as_posix()] = file_digest(path)
            if path.suffix == ".npz":
                with staged.open("wb") as stream:
                    np.savez(stream, **arrays)
            elif path.parent.name == "documents":
                write_json(staged, rows)
            else:
                write_json(staged, model_rows(rows))
            files[path.relative_to(output).as_posix()] = file_digest(staged)
        record = dict(version=VERSION, directory=directory.name,
                      marker=file_digest(completion_path(prefix)), before=before, files=files,
                      completion=completion(output, prefix, mode, begin, end, seed, probe, files))
        write_json(transaction_path(prefix), record)
        return record, directory
    except BaseException:
        shutil.rmtree(directory)
        raise


def render(renderer, row, output, verify):
    arrays = []
    probe = output / "probe"
    probe.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f"{row['patch']:06d}-", dir=probe) as directory:
        saved = Path(directory) / f"{row['patch']:06d}.equatorpreset"
        for plan in row["plans"]:
            kwargs = dict(velocity=plan["velocity"], seed=plan["seed"])
            if plan["plan"] == 0:
                audio = renderer.render(row["ops"], plan["notes"], plan["frames"], save=saved, **kwargs)
                if not saved.is_file():
                    raise ValueError("probe did not save the validated document")
                row["document"] = saved.read_text(encoding="utf-8")
                row["document_sha256"] = digest(saved.read_bytes())
                theta, native_fields = document_label(row["document"])
                if theta["wave"] != row["theta"]["wave"] or theta["unison"] != row["theta"]["unison"]:
                    raise ValueError("validated document differs from patch topology")
                row["theta"], row["masks"] = theta, masks(theta)
                row["native_fields"], row["validated"] = native_fields, True
                row["values"], row["active"] = model_values(row)
            else:
                audio = renderer.render([], plan["notes"], plan["frames"], preset=saved, **kwargs)
            if audio.shape != (FRAMES, 2) or not np.isfinite(audio).all():
                raise ValueError(f"invalid native render for patch {row['patch']} plan {plan['plan']}")
            if not np.any(np.abs(audio) > 1e-6):
                raise ValueError(f"silent native render for patch {row['patch']} plan {plan['plan']}")
            if verify:
                replay = renderer.render([], plan["notes"], plan["frames"], preset=saved, **kwargs)
                if not np.array_equal(audio, replay):
                    raise ValueError(f"native replay differs for patch {row['patch']} plan {plan['plan']}")
            plan["audio_sha256"] = digest(audio.astype("<f4").tobytes())
            valid = np.arange(features.feature_frames(FEATURE_HOP)) * FEATURE_HOP < plan["frames"]
            arrays.append((features.pooled(audio, FEATURE_BANDS, FEATURE_HOP, FEATURE_WINDOW),
                           features.note_grid(plan["notes"], FEATURE_HOP), valid))
    return arrays


def generate(args):
    output = Path(args.output).resolve()
    if output == ROOT or ROOT in output.parents:
        raise ValueError("output must be outside the repository")
    manifest_path = output / "manifest.json"
    if output.exists() and not manifest_path.exists() and any(output.iterdir()):
        raise ValueError(f"output folder is populated without a dataset manifest: {output}; use a new output folder")
    output.mkdir(parents=True, exist_ok=True)
    (output / "documents").mkdir(exist_ok=True)
    (output / "completion").mkdir(exist_ok=True)
    if not args.plans_only and not Path(lab.PROBE).is_file():
        raise ValueError(f"native probe not found: {lab.PROBE}; use --probe or --plans-only")
    if args.plans_only and args.verify:
        raise ValueError("--verify needs native rendering")
    if args.plans_only and args.render:
        raise ValueError("--plans-only and --render cannot be used together")
    fields = schema()
    metadata = manifest(args.seed, args.validation_fraction)
    if manifest_path.exists() and read_json(manifest_path) != metadata:
        raise ValueError("dataset manifest changed; use a new output folder")
    if not manifest_path.exists():
        write_json(manifest_path, metadata)
    renderer = None
    probe = None
    if not args.plans_only:
        lab.LAB = str(output)
        (output / "probe").mkdir(exist_ok=True)
        renderer = lab.Renderer(args.workers)
        probe = file_digest(Path(lab.PROBE))
    try:
        if renderer:
            require_seed_capability(renderer)
            metadata["probe_sha256"] = probe
            binding = output / "render-contract.json"
            if binding.exists() and read_json(binding) != metadata:
                raise ValueError("render contract changed; use a new output folder")
            if not binding.exists():
                write_json(binding, metadata)
        for index in range(args.start // args.shard_size,
                           (args.start + args.count - 1) // args.shard_size + 1):
            first = index * args.shard_size
            end = min(first + args.shard_size, args.start + args.count)
            begin = max(first, args.start)
            prefix = shard(output, first, args.shard_size)
            labels = suffix(prefix, ".json.gz")
            patch_labels = output / "documents" / (prefix.name + ".json.gz")
            archive = suffix(prefix, ".npz")
            mode = "plans" if args.plans_only else "render"
            marker, transaction = check_shard_files(output, prefix, mode)
            rows = []
            if patch_labels.exists():
                rows = read_json(patch_labels)
            begin, end, rows = extend_rows(rows, begin, end, args.seed, args.validation_fraction)
            if completed(output, prefix, mode, begin, end, args.seed, probe):
                continue
            if transaction:
                if (transaction[0]["completion"]["start"], transaction[0]["completion"]["end"]) != (begin, end):
                    raise ValueError("interrupted dataset transaction has a different shard range")
                publish_transaction(output, prefix, transaction)
                continue
            for row in rows:
                validate_ops(row["ops"], fields)
            if renderer is None:
                if marker:
                    transaction = stage_transaction(output, prefix, mode, rows, None, begin, end, args.seed, probe, marker)
                    publish_transaction(output, prefix, transaction)
                    continue
                write_json(patch_labels, rows)
                write_json(labels, model_rows(rows))
                write_json(suffix(prefix, ".json"), model_rows(rows))
                write_json(completion_path(prefix), completion(output, prefix, mode, begin, end, args.seed))
                continue
            data = [render(renderer, row, output, args.verify) for row in rows]
            arrays = dict(features=np.stack([item[0] for row in data for item in row]),
                          grids=np.stack([item[1] for row in data for item in row]),
                          valid=np.asarray([sum(item[2]) for row in data for item in row], dtype=np.int32),
                          valid_frames=np.stack([item[2] for row in data for item in row]),
                          patches=np.asarray([row["patch"] for row in rows for _ in row["plans"]], dtype=np.int32),
                          plans=np.asarray([p["plan"] for row in rows for p in row["plans"]], dtype=np.uint8))
            if marker:
                transaction = stage_transaction(output, prefix, mode, rows, arrays, begin, end, args.seed, probe, marker)
                publish_transaction(output, prefix, transaction)
                continue
            with temporary_file(archive) as temporary:
                with temporary.open("wb") as stream:
                    np.savez(stream, **arrays)
                os.replace(temporary, archive)
            write_json(patch_labels, rows)
            write_json(labels, model_rows(rows))
            write_json(suffix(prefix, ".json"), model_rows(rows))
            write_json(completion_path(prefix), completion(output, prefix, mode, begin, end, args.seed, probe))
    finally:
        if renderer:
            renderer.close()
    return dict(output=str(output), patches=args.count, plans=args.count * 3,
                rendered=not args.plans_only, verified=args.verify)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--count", type=int, default=50000)
    parser.add_argument("--start", type=int, default=0)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--validation-fraction", type=float, default=.1)
    parser.add_argument("--shard-size", type=int, default=100)
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--probe", type=Path)
    parser.add_argument("--plans-only", action="store_true")
    parser.add_argument("--render", action="store_true", help="render and validate (default)")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if not 0 <= args.start < 200000 or not 1 <= args.count <= 200000 - args.start:
        parser.error("patch range must fit in 0..199999")
    if not 1 <= args.shard_size <= 1000 or args.workers < 1:
        parser.error("shard size must be 1..1000 and workers must be positive")
    if not 0 <= args.validation_fraction <= 1 or not math.isfinite(args.validation_fraction):
        parser.error("validation fraction must be 0..1")
    if args.probe:
        lab.PROBE = str(args.probe.resolve())
    print(json.dumps(generate(args)))


if __name__ == "__main__":
    main()
