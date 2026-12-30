"""Generate independent PRISM patch labels and fixed-pitch render plans."""
import argparse
import gzip
import hashlib
import json
import math
import os
from pathlib import Path
import re
import tempfile
from contextlib import contextmanager
from functools import lru_cache

import numpy as np

import factory_dataset as features
import lab
from scratch_energy import (DATASET_VERSION, ENERGY_POLICY, HOLDOUT_ACCEPTANCE, HOLDOUT_PILOT,
                            HOLDOUT_VERSION, validate_energy, validate_policy)


VERSION = DATASET_VERSION
ROOT = Path(__file__).resolve().parents[3]
SCHEMA = ROOT / "preset-schema" / "2.0.11.document.json"
FRAMES = 96000
FEATURE_BANDS, FEATURE_HOP, FEATURE_WINDOW = 128, 960, 2048
MIN_PEAK = ENERGY_POLICY["peak_exclusive"]
MIN_NOTE_RMS = ENERGY_POLICY["note_rms_min"]
MAX_DRAW_ATTEMPTS = ENERGY_POLICY["max_draw_attempts"]
PITCHES = {"train": (48, 60, 72), "validation": (53, 65, 77)}
VELOCITIES = {"train": (48, 80, 112), "validation": (64, 96, 104)}
HELD_OUT_FAMILIES = ("pulse",)
BASE_END = 500000
SUPPLEMENTS = {"pulse-v1": dict(family="pulse", split="train", start=500000, end=501200,
                               fingerprint_version=1),
               "pulse-v2": dict(family="pulse", split="train", start=510000, end=520000,
                                fingerprint_version=1, require_replay=True)}
WAVES = lab.WAVES + ["scratch-morph"]
HOLDOUT = dict(name=HOLDOUT_VERSION, split="evaluation", pilot=list(HOLDOUT_PILOT),
               acceptance=list(HOLDOUT_ACCEPTANCE), families=WAVES,
               seed_domain="waveform-holdout-v1:patch", render_seed_domain="waveform-holdout-v1:render",
               fingerprint="canonical requested operations; wavetable excluded",
               notes=[[[50, .12, 1.02]], [[62, .20, .50], [65, .78, 1.18]],
                      [[74, .10, .32], [71, .52, .75], [76, .94, 1.30]]])
HOLDOUT_NOTES = (((50, .12, 1.02),), ((62, .20, .50), (65, .78, 1.18)),
                 ((74, .10, .32), (71, .52, .75), (76, .94, 1.30)))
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


def holdout_bounds(index, holdout):
    if holdout is not None and (holdout != HOLDOUT_VERSION or not any(
            start <= index < end for start, end in (HOLDOUT["pilot"], HOLDOUT["acceptance"]))):
        raise ValueError("patch ID is outside the waveform holdout ranges")


def holdout_range(part=None, start=None, end=None):
    if part is None:
        if start is None:
            part = "pilot"
        else:
            part = next((key for key, (low, high) in (("pilot", HOLDOUT["pilot"]), ("acceptance", HOLDOUT["acceptance"]))
                         if low <= start < high), None)
    if part not in ("pilot", "acceptance"):
        raise ValueError("patch ID is outside the waveform holdout ranges")
    low, high = HOLDOUT[part]
    start, end = low if start is None else start, high if end is None else end
    if not low <= start < end <= high:
        raise ValueError("patch range must fit in one waveform holdout part")
    return part, start, end


def holdout_output_part(output, part):
    def within(start, end):
        if type(start) is not int or type(end) is not int or start >= end:
            raise ValueError("invalid existing waveform holdout range")
        if holdout_range(None, start, end)[0] != part:
            raise ValueError("waveform holdout parts require separate output folders")
    for path in sorted((output / "documents").glob("[0-9]*.json.gz")):
        for row in read_json(path):
            ident = row.get("patch")
            if type(ident) is not int:
                raise ValueError("invalid existing waveform holdout patch")
            within(ident, ident + 1)
    for path in sorted((output / "completion").glob("[0-9]*.json")):
        record = read_json(path)
        within(record.get("start"), record.get("end"))
    for path in sorted((output / "transactions").glob("[0-9]*.json")):
        record = read_json(path).get("completion", {})
        within(record.get("start"), record.get("end"))


def holdout_seed(seed, index, attempt, domain):
    return int(digest(f"{domain}:{seed}:{index}:{attempt}".encode())[:8], 16)


def patch(seed, index, attempt=0, supplement=None, holdout=None):
    holdout_bounds(index, holdout)
    if holdout and supplement:
        raise ValueError("holdout and supplement cannot be combined")
    draw_seed = seed if attempt == 0 else int(digest(f"{seed}:{index}:draw:{attempt}".encode())[:8], 16)
    if holdout:
        draw_seed = holdout_seed(seed, index, attempt, HOLDOUT["seed_domain"])
    theta = lab.instrument(draw_seed, index)
    rng = np.random.default_rng(np.random.SeedSequence([seed, index, attempt + 1]))
    if holdout:
        theta["wave"] = WAVES[index % len(WAVES)]
        rng = np.random.default_rng(np.random.SeedSequence([draw_seed, index, attempt + 1]))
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
    if not holdout and rng.random() < .2:
        theta["wave"] = "scratch-morph"
    if supplement:
        theta["wave"] = SUPPLEMENTS[supplement]["family"]
    if attempt and not holdout:
        held_out = not supplement and patch(seed, index)["wave"] == "pulse"
        if held_out:
            theta["wave"] = "pulse"
        elif not supplement and theta["wave"] == "pulse":
            theta["wave"] = str(rng.choice([wave for wave in WAVES if wave != "pulse"]))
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


def split(seed, index, theta, validation_fraction, supplement=None, holdout=None):
    if holdout:
        holdout_bounds(index, holdout)
        return HOLDOUT["split"]
    if supplement:
        return SUPPLEMENTS[supplement]["split"]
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
                               draw_attempt=row.get("draw_attempt", 0), draw_rejections=row.get("draw_rejections", []),
                               **{key: plan[key] for key in ("plan", "pitch", "velocity", "notes", "frames", "seed",
                                                              "release_tail_seconds")},
                               **{key: plan[key] for key in ("audio_peak", "audio_note_rms") if key in plan},
                               **{key: plan[key] for key in ("audio_sha256", "replay_sha256")
                                  if row["split"] == "evaluation" and key in plan}))
    return output


def plans(seed, index, group, holdout=None):
    rows = []
    for plan, (pitch, velocity) in enumerate(zip(PITCHES.get(group, ()), VELOCITIES.get(group, ()))):
        notes = [[pitch, .1, 1.0]] if group == "train" else [[pitch, .15, .65], [pitch, .9, 1.4]]
        seed_value = int(digest(f"{seed}:{index}:{plan}:render".encode())[:8], 16)
        rows.append(dict(plan=plan, pitch=pitch, velocity=velocity, notes=notes,
                         frames=FRAMES, seed=seed_value, release_tail_seconds=2 - notes[-1][2]))
    if holdout:
        holdout_bounds(index, holdout)
        if group != HOLDOUT["split"]:
            raise ValueError("waveform holdout plans require the evaluation split")
        rows = []
        for plan, notes in enumerate(HOLDOUT_NOTES):
            seed_value = holdout_seed(seed, index, plan, HOLDOUT["render_seed_domain"])
            rows.append(dict(plan=plan, pitch=notes[0][0], velocity=100, notes=[list(note) for note in notes],
                             frames=FRAMES, seed=seed_value, release_tail_seconds=2 - notes[-1][2]))
    return rows


def parameter_fingerprint(ops):
    parameters = []
    for op in ops:
        if op[0] == "wavetable":
            continue
        if op[0] == "param":
            parameters.append([op[0], op[1], float(op[2])])
        elif op[0] == "route":
            parameters.append([op[0], op[1], op[2], float(op[3])])
        else:
            parameters.append(op)
    return digest(json.dumps(sorted(parameters, key=lambda value: json.dumps(value)),
                             separators=(",", ":")).encode())


def validate_supplement_row(row, spec, rendered=False):
    if (row["split"] != spec["split"] or row["family"] != "wavetable:" + spec["family"] or
            row["theta"]["wave"] != spec["family"] or
            row.get("values", {}).get("Source 1 Wavetable Asset") != spec["family"]):
        raise ValueError("supplement patch is not train-only Pulse: " + str(row["patch"]))
    validate_ops(row["ops"], schema())
    if ([op for op in row["ops"] if op[0] == "wavetable"] != [["wavetable", 1, spec["family"]]] or
            spec["family"] not in lab.WAVES):
        raise ValueError("supplement has an unsupported built-in wavetable: " + str(row["patch"]))
    if row.get("parameter_fingerprint") != parameter_fingerprint(row["ops"]):
        raise ValueError("supplement parameter fingerprint differs: " + str(row["patch"]))
    if rendered and spec.get("require_replay") and (
            row.get("validated") is not True or any(plan.get("native_replay_verified") is not True
                                                   for plan in row["plans"])):
        raise ValueError("supplement patch requires native replay verification: " + str(row["patch"]))


def label(seed, index, fraction, attempt=0, supplement=None, holdout=None):
    holdout_bounds(index, holdout)
    if holdout and supplement:
        raise ValueError("holdout and supplement cannot be combined")
    if supplement:
        if supplement not in SUPPLEMENTS:
            raise ValueError("unknown scratch supplement: " + supplement)
        if not SUPPLEMENTS[supplement]["start"] <= index < SUPPLEMENTS[supplement]["end"]:
            raise ValueError("patch ID is outside the scratch supplement range")
    theta = patch(seed, index, attempt, supplement, holdout)
    group = split(seed, index, theta, fraction, supplement, holdout)
    row = dict(patch=index, split=group, family=f"wavetable:{theta['wave']}",
               theta=theta, ops=operations(theta), masks=masks(theta), plans=plans(seed, index, group, holdout),
               validated=False, draw_attempt=attempt, draw_rejections=[])
    if supplement or holdout:
        row["parameter_fingerprint"] = parameter_fingerprint(row["ops"])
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


def manifest(seed, fraction, supplement=None, holdout=None):
    result = dict(version=VERSION, seed=seed, schema_sha256=digest(SCHEMA.read_bytes()),
                schema_version="2.0.11", outputs=contract(),
                frames=FRAMES, rate=lab.RATE, **feature_contract(),
                energy_policy=ENERGY_POLICY,
                validation_fraction=fraction, held_out_families=list(HELD_OUT_FAMILIES),
                pitches=PITCHES, velocities=VELOCITIES, assets="built-in wavetables and noise",
                native_unison="1..5, raw (voices-1)/4",
                wavetable_position="scratch-morph only; 8 cycles; Morph fixed on",
                filter_drive="LP12, LP24, HP12, HP24, SATURATION, WAVEFOLDER")
    if supplement:
        if supplement not in SUPPLEMENTS:
            raise ValueError("unknown scratch supplement: " + supplement)
        result["supplement"] = supplement_manifest(supplement)
    if holdout:
        if holdout != HOLDOUT_VERSION or supplement:
            raise ValueError("invalid waveform holdout")
        result.update(version=HOLDOUT_VERSION, purpose="evaluation-only", split="evaluation",
                      holdout=dict(HOLDOUT), validation_fraction=0, held_out_families=[],
                      pitches={"evaluation": [50, 62, 74]}, velocities={"evaluation": [100]})
    return json.loads(json.dumps(result))


def supplement_manifest(supplement):
    if supplement not in SUPPLEMENTS:
        raise ValueError("unknown scratch supplement: " + supplement)
    return dict(SUPPLEMENTS[supplement], name=supplement, base_reserved=[0, BASE_END],
                fingerprint="canonical requested operations; wavetable excluded",
                held_out_base_families=list(HELD_OUT_FAMILIES))


def holdout_row(row, seed, index, holdout):
    holdout_bounds(index, holdout)
    if (row.get("patch") != index or row.get("split") != "evaluation" or
            row.get("family") != "wavetable:" + WAVES[index % len(WAVES)] or
            row.get("theta", {}).get("wave") != WAVES[index % len(WAVES)] or
            row.get("values", {}).get("Source 1 Wavetable Asset") != WAVES[index % len(WAVES)]):
        raise ValueError("invalid evaluation-only waveform holdout row: " + str(index))
    if row.get("parameter_fingerprint") != parameter_fingerprint(row.get("ops", [])):
        raise ValueError("waveform holdout parameter fingerprint differs: " + str(index))
    for plan, expected in zip(row.get("plans", []), plans(seed, index, "evaluation", holdout)):
        if any(plan.get(key) != expected[key] for key in expected):
            raise ValueError("waveform holdout plans differ: " + str(index))
    if len(row.get("plans", [])) != len(HOLDOUT_NOTES):
        raise ValueError("waveform holdout plans differ: " + str(index))


def native_roots(dataset):
    dataset = Path(dataset)
    if not dataset.is_dir():
        raise ValueError("missing native scratch baseline: " + str(dataset))
    paths = sorted(dataset.rglob("documents"))
    if (dataset / "documents").is_dir():
        paths = [dataset / "documents"]
    if not paths:
        raise ValueError("baseline has no native document shards: " + str(dataset))
    return [path.parent for path in paths if path.is_dir()]


def native_fingerprints(root):
    from scratch_transfer import validate_documents
    manifest_path = root / "manifest.json"
    if not manifest_path.is_file():
        manifest_path = root.parent / "manifest.json"
    if not manifest_path.is_file():
        raise ValueError("missing native baseline manifest: " + str(root))
    manifest = read_json(manifest_path)
    if not isinstance(manifest, dict) or manifest.get("version") not in (VERSION, HOLDOUT_VERSION):
        raise ValueError("invalid native baseline manifest: " + str(root))
    records = sorted((root / "completion").glob("[0-9]*.json"))
    if not records:
        raise ValueError("missing native baseline completion: " + str(root))
    documents = {path.name.split(".")[0] for path in (root / "documents").glob("[0-9]*.json.gz")}
    if documents != {path.stem for path in records}:
        raise ValueError("native baseline document and completion shards differ: " + str(root))
    result = {}
    for marker in records:
        prefix = marker.stem
        record = read_json(marker)
        if (not isinstance(record, dict) or record.get("mode") != "render" or
                record.get("version") != manifest["version"] or record.get("seed") != manifest.get("seed") or
                not isinstance(record.get("probe_sha256"), str) or not re.fullmatch("[0-9a-f]{64}", record["probe_sha256"]) or
                record.get("schema_sha256") != manifest.get("schema_sha256") or
                record.get("feature_contract") != {key: manifest.get(key) for key in
                    ("feature_frames", "feature_bands", "feature_hop", "feature_window", "feature_layout")}):
            raise ValueError("native baseline completion contract differs: " + prefix)
        relative = "documents/" + prefix + ".json.gz"
        path = root / relative
        if (not path.is_file() or not isinstance(record.get("files"), dict) or
                record["files"].get(relative) != file_digest(path)):
            raise ValueError("native baseline document hash differs: " + prefix)
        validate_documents(root, prefix, record)
        rows = read_json(path)
        if not all(isinstance(row.get("ops"), list) and row["ops"] for row in rows):
            raise ValueError("native baseline patch provenance differs: " + prefix)
        for row in rows:
            ident = row["patch"]
            fingerprint = parameter_fingerprint(row["ops"])
            if "parameter_fingerprint" in row and row["parameter_fingerprint"] != fingerprint:
                raise ValueError("native baseline parameter fingerprint differs: " + str(ident))
            if ident in result and result[ident] != fingerprint:
                raise ValueError("native baseline patch identities differ: " + str(ident))
            result[ident] = fingerprint
    return result


def validate_holdout_replay(rows):
    for row in rows:
        for plan in row["plans"]:
            replay = plan.get("replay_sha256")
            if (not isinstance(replay, str) or not re.fullmatch("[0-9a-f]{64}", replay) or
                    replay != plan.get("audio_sha256")):
                raise ValueError(f"native waveform holdout replay missing or differs for patch {row['patch']} plan {plan['plan']}")


def check_holdout(output, bases=(), part=None, start=None, end=None, native=True, exact=True):
    output = Path(output)
    part, start, end = holdout_range(part, start, end)
    manifest_path = output / "manifest.json"
    if not manifest_path.is_file():
        raise ValueError("missing waveform holdout manifest")
    metadata = read_json(manifest_path)
    if (metadata.get("version") != HOLDOUT_VERSION or metadata.get("holdout") != HOLDOUT or
            metadata.get("split") != "evaluation" or metadata.get("purpose") != "evaluation-only"):
        raise ValueError("invalid evaluation-only waveform holdout manifest")
    seen, fingerprints = {}, {}
    document_paths = sorted((output / "documents").glob("[0-9]*.json.gz"))
    if native:
        from scratch_transfer import validate_documents
        markers = sorted((output / "completion").glob("[0-9]*.json"))
        if {path.name.split(".")[0] for path in document_paths} != {path.stem for path in markers}:
            raise ValueError("native waveform holdout document and completion shards differ")
        if any(shard_record(path, HOLDOUT_VERSION).get("mode") != "render" for path in markers):
            raise ValueError("waveform holdout plans-only output has no native render completion")
        binding = output / "render-contract.json"
        if not binding.is_file():
            raise ValueError("missing native waveform holdout render contract")
        contract = read_json(binding)
        probe = contract.get("probe_sha256")
        if (not isinstance(probe, str) or not re.fullmatch("[0-9a-f]{64}", probe) or
                contract != dict(metadata, probe_sha256=probe)):
            raise ValueError("native waveform holdout render contract differs")
    for path in document_paths:
        rows = read_json(path)
        if native:
            prefix = path.name.split(".")[0]
            marker = shard_record(completion_path(output / prefix), HOLDOUT_VERSION)
            if marker is None or marker.get("mode") != "render":
                raise ValueError("missing native waveform holdout render completion: " + prefix)
            if (marker.get("start") not in range(*HOLDOUT[part]) or marker.get("end") not in range(HOLDOUT[part][0] + 1, HOLDOUT[part][1] + 1)):
                raise ValueError("native waveform holdout completion is outside the requested part: " + prefix)
            if marker.get("probe_sha256") != probe or not completed(
                    output, output / prefix, "render", marker["start"], marker["end"], metadata["seed"], probe, HOLDOUT_VERSION):
                raise ValueError("native waveform holdout render completion or digest differs: " + prefix)
            validate_documents(output, prefix, marker)
            validate_rendered_rows(rows, required=True)
            validate_holdout_replay(rows)
        for row in rows:
            ident = row.get("patch")
            if type(ident) is not int or ident in seen:
                raise ValueError("duplicate or invalid waveform holdout patch: " + str(ident))
            if not HOLDOUT[part][0] <= ident < HOLDOUT[part][1]:
                raise ValueError("waveform holdout patch is outside the requested part: " + str(ident))
            holdout_row(row, metadata["seed"], ident, HOLDOUT_VERSION)
            fingerprint = row["parameter_fingerprint"]
            if fingerprint in fingerprints:
                raise ValueError(f"duplicate waveform holdout parameters: {fingerprints[fingerprint]} and {ident}")
            seen[ident] = fingerprint
            fingerprints[fingerprint] = ident
    if not seen:
        raise ValueError("no waveform holdout patches")
    if exact and set(seen) != set(range(start, end)):
        raise ValueError(f"waveform holdout {part} patch IDs differ from requested range [{start},{end}): "
                         f"found {len(seen)}, missing {len(set(range(start, end)) - set(seen))}, "
                         f"unexpected {len(set(seen) - set(range(start, end)))}")
    baseline, baseline_ids, baseline_shards = {}, set(), set()
    for base in bases:
        for root in native_roots(base):
            for marker in (root / "completion").glob("[0-9]*.json"):
                baseline_shards.add((root, marker.stem))
            for ident, fingerprint in native_fingerprints(root).items():
                if ident in seen:
                    raise ValueError("waveform holdout and baseline patch IDs overlap: " + str(ident))
                if fingerprint in fingerprints:
                    raise ValueError(f"waveform holdout and baseline parameters overlap: {ident} and {fingerprints[fingerprint]}")
                baseline[ident] = fingerprint
                baseline_ids.add(ident)
    known = set(range(200000)) | set(range(500000, 501200))
    return dict(patches=len(seen), unique_parameters=len(fingerprints),
                baseline_patches=len(baseline), baseline_shards=len(baseline_shards),
                baseline_coverage_scope={"base": [0, 200000], "pulse-v1": [500000, 501200]},
                baseline_coverage_complete=known <= baseline_ids)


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


def shard_record(path, version=VERSION):
    if not path.exists():
        return None
    try:
        record = read_json(path)
    except (OSError, ValueError):
        raise ValueError(f"unrecognized dataset file: {path}") from None
    if not isinstance(record, dict) or not isinstance(record.get("files"), dict):
        raise ValueError(f"unrecognized dataset file: {path}")
    if record.get("version") != version:
        raise ValueError("legacy or incompatible scratch shard completion; use a new output folder")
    return record


def transaction_record(output, prefix, marker, version=VERSION):
    path = transaction_path(prefix)
    if not path.exists():
        return None
    try:
        if path.is_symlink():
            raise ValueError
        record = read_json(path)
        name = record["directory"]
        if (record.get("version") != version or record.get("shard") != prefix.name
                or not isinstance(name, str) or not re.fullmatch(re.escape(f".{prefix.name}-") + r"[A-Za-z0-9_-]+", name)
                or not isinstance(record.get("files"), dict) or not isinstance(record.get("before"), dict)
                or not isinstance(record.get("completion"), dict) or "marker" not in record):
            raise ValueError
        directory = path.parent / name
        if directory.is_symlink():
            raise ValueError
        allowed = {item.relative_to(output).as_posix() for item in shard_files(prefix, "render")}
        if not set(record["files"]) <= allowed or not {f"{prefix.name}.json", f"{prefix.name}.json.gz",
                                                        f"documents/{prefix.name}.json.gz"} <= set(record["files"]):
            raise ValueError
        for relative, value in record["files"].items():
            if not isinstance(value, str) or not re.fullmatch(r"[0-9a-f]{64}", value):
                raise ValueError
        if not set(record["before"]) <= set(record["files"]) or record["completion"].get("files") != record["files"]:
            raise ValueError
        if marker is None:
            if record["marker"] is not None:
                raise ValueError
        elif marker != record["completion"] and digest(completion_path(prefix).read_bytes()) != record["marker"]:
            raise ValueError
    except (KeyError, OSError, TypeError, ValueError):
        raise ValueError(f"unrecognized dataset transaction: {path}") from None
    return record, directory


def clear_transaction(prefix, transaction):
    if transaction:
        record, directory = transaction
        clear_staging(directory, record["files"])
        path = transaction_path(prefix)
        if path.exists() and not path.is_symlink():
            try:
                if read_json(path) == record:
                    path.unlink()
            except (OSError, ValueError):
                pass


def clear_staging(directory, files):
    parents = set()
    for relative, expected in files.items():
        path = directory / relative
        if not path.parent.is_symlink() and not path.is_symlink() and path.is_file() and file_digest(path) == expected:
            path.unlink()
        parents.add(path.parent)
    for parent in sorted(parents, key=lambda value: len(value.parts), reverse=True):
        if parent != directory and not parent.is_symlink() and parent.exists() and not any(parent.iterdir()):
            parent.rmdir()
    if not directory.is_symlink() and directory.exists() and not any(directory.iterdir()):
        directory.rmdir()


def check_shard_files(output, prefix, mode, version=VERSION):
    marker = shard_record(completion_path(prefix), version)
    transaction = transaction_record(output, prefix, marker, version)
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
        raise ValueError(f"unrecognized dataset file: {path}; use a new output folder")
    return marker, transaction


def completion(output, prefix, mode, begin, end, seed, probe=None, files=None, version=VERSION):
    paths = shard_files(prefix, mode)
    return dict(version=version, mode=mode, start=begin, end=end, seed=seed,
                schema_sha256=digest(SCHEMA.read_bytes()), feature_contract=feature_contract(),
                probe_sha256=probe, files=files if files is not None else
                {path.relative_to(output).as_posix(): file_digest(path) for path in paths})


def completed(output, prefix, mode, begin, end, seed, probe=None, version=VERSION, verify=False):
    path = completion_path(prefix)
    if not path.exists():
        return False
    try:
        record = read_json(path)
    except (OSError, ValueError):
        return False
    if not isinstance(record, dict):
        return False
    if record.get("version") != version or record.get("seed") != seed:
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
        expected = completion(output, prefix, record["mode"], begin, end, seed, probe, version=version)
    except OSError:
        return False
    if record != expected:
        return False
    if record["mode"] == "render":
        rows = read_json(output / "documents" / (prefix.name + ".json.gz"))
        validate_rendered_rows(rows, required=True)
        if version == HOLDOUT_VERSION and verify:
            try:
                validate_holdout_replay(rows)
            except ValueError:
                return False
    return True


def validate_rendered_rows(rows, required=False):
    for row in rows:
        if required and row.get("validated") is not True:
            raise ValueError(f"unvalidated rendered patch {row.get('patch', '?')}; use a new output folder")
        if row.get("validated") is True:
            for plan in row["plans"]:
                validate_energy(dict(plan, patch=row["patch"]))


def require_seed_capability(renderer):
    try:
        capabilities = renderer.capabilities()
    except (AttributeError, OSError, RuntimeError, ValueError):
        capabilities = {}
    if not isinstance(capabilities, dict) or capabilities.get("seed") is not True:
        raise ValueError("native probe does not report seed capability; rebuild solstice_prism_synth_probe")


def extend_rows(rows, begin, end, seed, fraction, supplement=None, holdout=None):
    if not rows:
        return begin, end, [label(seed, index, fraction, supplement=supplement, holdout=holdout)
                            for index in range(begin, end)]
    ids = [row["patch"] for row in rows]
    if len(ids) != len(set(ids)) or ids != list(range(ids[0], ids[-1] + 1)):
        raise ValueError("existing shard patch IDs are not contiguous and unique")
    if end < ids[0] or begin > ids[-1] + 1:
        raise ValueError("shard range differs; use a new output folder for disjoint ranges")
    begin, end = min(begin, ids[0]), max(end, ids[-1] + 1)
    known = {row["patch"]: row for row in rows}
    return begin, end, [known[index] if index in known else label(seed, index, fraction, supplement=supplement, holdout=holdout)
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


def stage_transaction(output, prefix, mode, rows, arrays, begin, end, seed, probe, marker, version=VERSION):
    if mode == "render":
        validate_rendered_rows(rows, required=True)
    root = transaction_path(prefix).parent
    if root.is_symlink():
        raise ValueError(f"unrecognized dataset transaction folder: {root}")
    root.mkdir(exist_ok=True)
    directory = Path(tempfile.mkdtemp(prefix=f".{prefix.name}-", dir=root))
    files = {}
    try:
        before = {}
        for path in shard_files(prefix, mode):
            staged = stage_path(output, directory, path)
            staged.parent.mkdir(parents=True, exist_ok=True)
            if path.exists():
                before[path.relative_to(output).as_posix()] = file_digest(path)
            if path.suffix == ".npz":
                with temporary_file(staged) as temporary:
                    with temporary.open("wb") as stream:
                        np.savez(stream, **arrays)
                    os.replace(temporary, staged)
            elif path.parent.name == "documents":
                write_json(staged, rows)
            else:
                write_json(staged, model_rows(rows))
            files[path.relative_to(output).as_posix()] = file_digest(staged)
        record = dict(version=version, shard=prefix.name, directory=directory.name,
                      marker=file_digest(completion_path(prefix)) if marker else None, before=before, files=files,
                      completion=completion(output, prefix, mode, begin, end, seed, probe, files, version))
        path = transaction_path(prefix)
        with temporary_file(path) as temporary:
            temporary.write_text(json.dumps(record, sort_keys=True))
            try:
                os.link(temporary, path)
            except FileExistsError:
                raise ValueError(f"unrecognized dataset transaction: {path}") from None
        return record, directory
    except BaseException:
        clear_staging(directory, files)
        raise


class UnusableAudio(ValueError):
    def __init__(self, row, plan, reason, peak, rms):
        self.plan = plan
        self.reason = reason
        self.peak = peak
        self.rms = rms
        super().__init__(f"{reason} native render for patch {row['patch']} plan {plan}: peak={peak:.9g}, note_rms={rms:.9g}")


def audio_energy(audio, notes):
    peak = float(np.max(np.abs(audio)))
    total, frames = 0.0, 0
    for _, start, end in notes:
        first, last = max(0, int(round(start * lab.RATE))), min(len(audio), int(round(end * lab.RATE)))
        if last > first:
            total += float(np.sum(np.square(audio[first:last], dtype=np.float64)))
            frames += (last - first) * audio.shape[1]
    if not frames:
        total, frames = float(np.sum(np.square(audio, dtype=np.float64))), audio.size
    return peak, math.sqrt(total / frames) if frames else 0.0


def render(renderer, row, output, verify):
    arrays = []
    probe = output / "probe"
    probe.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=f"{row['patch']:06d}-", dir=probe) as directory:
        saved = Path(directory) / f"{row['patch']:06d}.equatorpreset"
        for plan in row["plans"]:
            if row["split"] == "evaluation" and not verify:
                plan.pop("replay_sha256", None)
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
            peak, rms = audio_energy(audio, plan["notes"])
            if peak <= MIN_PEAK:
                raise UnusableAudio(row, plan["plan"], "silent", peak, rms)
            if rms < MIN_NOTE_RMS:
                raise UnusableAudio(row, plan["plan"], "quiet", peak, rms)
            if verify:
                replay = renderer.render([], plan["notes"], plan["frames"], preset=saved, **kwargs)
                if not np.array_equal(audio, replay):
                    raise ValueError(f"native replay differs for patch {row['patch']} plan {plan['plan']}")
                if row["split"] == "evaluation":
                    plan["replay_sha256"] = digest(replay.astype("<f4").tobytes())
                else:
                    plan["native_replay_verified"] = True
            plan["audio_sha256"] = digest(audio.astype("<f4").tobytes())
            plan["audio_peak"], plan["audio_note_rms"] = peak, rms
            valid = np.arange(features.feature_frames(FEATURE_HOP)) * FEATURE_HOP < plan["frames"]
            arrays.append((features.pooled(audio, FEATURE_BANDS, FEATURE_HOP, FEATURE_WINDOW),
                           features.note_grid(plan["notes"], FEATURE_HOP), valid))
    return arrays


def render_patch(renderer, row, output, verify, seed, fraction, max_attempts=MAX_DRAW_ATTEMPTS, supplement=None, holdout=None):
    if max_attempts < 1:
        raise ValueError("draw attempts must be positive")
    attempt = row.get("draw_attempt", 0)
    rejections = list(row.get("draw_rejections", []))
    while attempt < max_attempts:
        candidate = row if attempt == row.get("draw_attempt", 0) else label(
            seed, row["patch"], fraction, attempt, supplement, holdout)
        candidate["draw_rejections"] = list(rejections)
        try:
            arrays = render(renderer, candidate, output, verify)
            if supplement and candidate.get("parameter_fingerprint") != parameter_fingerprint(candidate["ops"]):
                raise ValueError("supplement parameter fingerprint changed")
            if holdout:
                holdout_row(candidate, seed, row["patch"], holdout)
            return candidate, arrays
        except UnusableAudio as error:
            rejections.append(dict(attempt=attempt, plan=error.plan, reason=error.reason,
                                   peak=error.peak, note_rms=error.rms))
            attempt += 1
    raise ValueError(f"patch {row['patch']} has no usable draw after {max_attempts} attempts: {rejections}")


def generate(args):
    output = Path(args.output).resolve()
    if output == ROOT or ROOT in output.parents:
        raise ValueError("output must be outside the repository")
    supplement = getattr(args, "supplement", None)
    holdout = getattr(args, "holdout", None)
    check = getattr(args, "check", False)
    bases = getattr(args, "base", ())
    if holdout and supplement:
        raise ValueError("holdout and supplement cannot be combined")
    if check and not holdout:
        raise ValueError("--check requires --holdout")
    if check:
        if args.plans_only or args.render or args.verify:
            raise ValueError("--check reads native proof; do not combine with --plans-only, --render or --verify")
        return check_holdout(output, bases, getattr(args, "part", None), args.start, args.start + args.count
                             if args.start is not None and args.count is not None else None)
    if holdout:
        if holdout != HOLDOUT_VERSION or not any(
                start <= args.start < args.start + args.count <= end
                for start, end in (HOLDOUT["pilot"], HOLDOUT["acceptance"])):
            raise ValueError("patch range must fit in one waveform holdout range")
        if args.validation_fraction != .1:
            raise ValueError("waveform holdout has a fixed evaluation split")
        part, _, _ = holdout_range(getattr(args, "part", None), args.start, args.start + args.count)
        holdout_output_part(output, part)
    if supplement:
        if supplement not in SUPPLEMENTS:
            raise ValueError("unknown scratch supplement: " + supplement)
        bounds = SUPPLEMENTS[supplement]
        if not bounds["start"] <= args.start < bounds["end"] or not 1 <= args.count <= bounds["end"] - args.start:
            raise ValueError(f"patch range must fit in {bounds['start']}..{bounds['end'] - 1}")
        if not args.plans_only and bounds.get("require_replay") and not args.verify:
            raise ValueError("--verify is required to render " + supplement)
    elif not holdout and (not 0 <= args.start < 200000 or not 1 <= args.count <= 200000 - args.start):
        raise ValueError("patch range must fit in 0..199999")
    if not 1 <= args.shard_size <= 1000 or getattr(args, "workers", 1) < 1:
        raise ValueError("shard size must be 1..1000 and workers must be positive")
    if not 0 <= args.validation_fraction <= 1 or not math.isfinite(args.validation_fraction):
        raise ValueError("validation fraction must be 0..1")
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
    metadata = manifest(args.seed, args.validation_fraction, supplement, holdout)
    if manifest_path.exists():
        existing = read_json(manifest_path)
        validate_policy(existing.get("energy_policy"))
        if existing != metadata:
            raise ValueError("dataset manifest changed; use a new output folder")
    sidecar = output / "supplement.json"
    if supplement and sidecar.exists() and read_json(sidecar) != supplement_manifest(supplement):
        raise ValueError("scratch supplement manifest changed; use a new output folder")
    if not supplement and sidecar.exists():
        raise ValueError("output belongs to a scratch supplement; use a new output folder")
    if (output / "holdout.json").exists() and read_json(output / "holdout.json") != HOLDOUT:
        raise ValueError("scratch holdout manifest changed; use a new output folder")
    if holdout and not (output / "holdout.json").exists():
        write_json(output / "holdout.json", HOLDOUT)
    if not holdout and (output / "holdout.json").exists():
        raise ValueError("output belongs to a waveform holdout; use a new output folder")
    if not manifest_path.exists():
        write_json(manifest_path, metadata)
    if supplement and not sidecar.exists():
        write_json(sidecar, supplement_manifest(supplement))
    renderer = None
    probe = None
    if not args.plans_only:
        lab.LAB = str(output)
        (output / "probe").mkdir(exist_ok=True)
        renderer = lab.Renderer(getattr(args, "workers", 1))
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
            patch_labels = output / "documents" / (prefix.name + ".json.gz")
            mode = "plans" if args.plans_only else "render"
            marker, transaction = check_shard_files(output, prefix, mode, metadata["version"])
            rows = []
            if patch_labels.exists():
                rows = read_json(patch_labels)
            validate_rendered_rows(rows, required=bool(marker and marker.get("mode") == "render"))
            begin, end, rows = extend_rows(rows, begin, end, args.seed, args.validation_fraction, supplement, holdout)
            if supplement:
                for row in rows:
                    validate_supplement_row(row, SUPPLEMENTS[supplement], bool(marker and marker.get("mode") == "render"))
            if holdout:
                for row in rows:
                    holdout_row(row, args.seed, row["patch"], holdout)
            if completed(output, prefix, mode, begin, end, args.seed, probe, metadata["version"],
                         verify=bool(holdout and args.verify)):
                continue
            if transaction:
                if (transaction[0]["completion"]["start"], transaction[0]["completion"]["end"]) != (begin, end):
                    raise ValueError("interrupted dataset transaction has a different shard range")
                publish_transaction(output, prefix, transaction)
                if not (holdout and args.verify):
                    continue
                marker = transaction[0]["completion"]
                transaction = None
                rows = read_json(patch_labels)
                begin, end, rows = extend_rows(rows, begin, end, args.seed, args.validation_fraction, supplement, holdout)
                if marker.get("mode") == "render" and completed(
                        output, prefix, mode, begin, end, args.seed, probe, metadata["version"], verify=True):
                    continue
            for row in rows:
                validate_ops(row["ops"], fields)
            if renderer is None:
                transaction = stage_transaction(output, prefix, mode, rows, None, begin, end, args.seed, probe, marker,
                                                metadata["version"])
                publish_transaction(output, prefix, transaction)
                continue
            rendered = [render_patch(renderer, row, output, args.verify, args.seed, args.validation_fraction,
                                     supplement=supplement, holdout=holdout)
                        for row in rows]
            rows = [item[0] for item in rendered]
            if supplement:
                for row in rows:
                    validate_supplement_row(row, SUPPLEMENTS[supplement], rendered=True)
            data = [item[1] for item in rendered]
            arrays = dict(features=np.stack([item[0] for row in data for item in row]),
                          grids=np.stack([item[1] for row in data for item in row]),
                          valid=np.asarray([sum(item[2]) for row in data for item in row], dtype=np.int32),
                          valid_frames=np.stack([item[2] for row in data for item in row]),
                          patches=np.asarray([row["patch"] for row in rows for _ in row["plans"]], dtype=np.int32),
                          plans=np.asarray([p["plan"] for row in rows for p in row["plans"]], dtype=np.uint8))
            transaction = stage_transaction(output, prefix, mode, rows, arrays, begin, end, args.seed, probe, marker,
                                            metadata["version"])
            publish_transaction(output, prefix, transaction)
    finally:
        if renderer:
            renderer.close()
    result = dict(output=str(output), patches=args.count, plans=args.count * 3,
                  rendered=not args.plans_only, verified=args.verify)
    if holdout:
        part, _, _ = holdout_range(getattr(args, "part", None), args.start, args.start + args.count)
        result.update(check_holdout(output, bases, part, native=False, exact=False))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--count", type=int)
    parser.add_argument("--start", type=int)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--validation-fraction", type=float, default=.1)
    parser.add_argument("--shard-size", type=int, default=100)
    parser.add_argument("--supplement", choices=SUPPLEMENTS)
    parser.add_argument("--holdout", choices=[HOLDOUT_VERSION])
    parser.add_argument("--part", choices=("pilot", "acceptance"))
    parser.add_argument("--base", type=Path, action="append", default=[])
    parser.add_argument("--check", action="store_true", help="check native holdout and available baseline provenance without rendering")
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--probe", type=Path)
    parser.add_argument("--plans-only", action="store_true")
    parser.add_argument("--render", action="store_true", help="render and validate (default)")
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.holdout and args.supplement or args.part and not args.holdout or args.base and not args.holdout:
        parser.error("holdout cannot combine with supplement; --part and --base require --holdout")
    if args.holdout:
        try:
            part, start, end = holdout_range(args.part, args.start,
                                             args.start + args.count if args.start is not None and args.count is not None else None)
        except ValueError:
            parser.error("patch range must fit in one waveform holdout part")
        args.part = part
        if args.check and args.start is None and args.count is not None:
            args.start = HOLDOUT[part][0]
        if not args.check:
            if args.start is None:
                args.start = start
            if args.count is None:
                args.count = end - args.start
    elif args.supplement:
        bounds = SUPPLEMENTS[args.supplement]
        if args.start is None:
            args.start = bounds["start"]
        if args.count is None:
            args.count = bounds["end"] - args.start
        if not bounds["start"] <= args.start < bounds["end"] or not 1 <= args.count <= bounds["end"] - args.start:
            parser.error(f"patch range must fit in {bounds['start']}..{bounds['end'] - 1}")
    else:
        if args.start is None:
            args.start = 0
        if args.count is None:
            args.count = 50000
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
