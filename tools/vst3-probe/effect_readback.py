#!/usr/bin/env python3
"""Record the VST3 readback of every effect setting and the render checks of the effect mappings.

The script loads probe presets in solstice-vst3-probe and reads the plugin state after each load.
It writes test-data/equator2-2.0.11/evidence/vst3-effect-readback/readback.json.
"""

import argparse
import array
import hashlib
import json
import math
import re
import struct
import subprocess
import time
import uuid
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EVIDENCE = ROOT / "test-data/equator2-2.0.11/evidence"
DEFAULTS = EVIDENCE / "mpe-init-effect-defaults"
SOURCES = {
    "init": ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset",
    "01": DEFAULTS / "01-types-1-to-12.equatorpreset",
    "02": DEFAULTS / "02-types-13-to-16.equatorpreset",
}
# Slot number to effect type number in each defaults export.
SLOT_TYPES = {"01": {slot: slot for slot in range(1, 13)}, "02": {1: 13, 2: 14, 3: 15, 4: 16}}
TYPE_LABELS = [
    "Empty", "Bitcrusher", "Simple Dist", "EQ", "Chorus", "Simple Delay", "Model Delay",
    "Grain Delay", "Room Reverb", "Big Reverb", "Filter", "Compressor", "Model Dist",
    "Flanger", "Phaser", "Noise Gate", "Utility Gain",
]
# The first setting of each type in host order. The delay settings without a type prefix belong to Simple Delay.
TYPE_STARTS = [
    "Bitcrusher Drive", "Simple Distortion Drive", "EQ Frequency 1", "Chorus Depth",
    "Delay Left Length", "Model Delay Model", "Grain Delay Time", "Room Reverb Delay",
    "Big Reverb Room Size", "Filter Type", "Compressor Attack", "Model Distortion Drive",
    "Flanger Rate", "Phaser Pitch", "Noise Gate Attack", "Utility Gain",
]
SPOT_CHECKS = {
    "01": {
        "Effect 4 Chorus Depth": "0.25",
        "Effect 6 Model Delay LPF Frequency": "0.5",
        "Effect 11 Compressor Attack": "0.5",
        "Effect 11 Compressor Ratio": "0.5",
        "Effect 9 Big Reverb Damping Frequency": "0.5",
        "Effect 12 Model Distortion Low Cut": "0.5",
        "Effect 7 Grain Delay Time": "0.5",
        "Effect 11 Compressor Threshold": "0.5",
        "Effect 3 EQ Gain 1": "-0.5",
        "Effect 3 EQ Q 1": "0.5",
        "Effect 12 Model Distortion Kind": "5.0",
    },
    "02": {
        "Effect 4 Utility Gain": "0.25",
        "Effect 1 Flanger Rate": "0.5",
        "Effect 3 Noise Gate Attack": "0.5",
        "Effect 2 Phaser Stages": "3.0",
    },
}
UNKNOWN_IDS = {
    "01": [("Effect 9 Reverb2 Decay", "5.0"), ("Effect 9 Reverb2 Mix", "-3.0")],
    "02": [("Effect 2 Phaser Mix", "5.0")],
}
FUNDAMENTAL = 261.4
JUCE_BASE64 = {c: i for i, c in enumerate(".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+")}


def juce_base64(text):
    dot = text.index(".")
    size = int(text[:dot])
    data = bytearray()
    chars = text[dot + 1:]
    # JUCE packs 6 bits for each character in little-endian bit order.
    for index in range(0, len(chars), 4):
        value = 0
        for offset, char in enumerate(chars[index:index + 4]):
            value |= JUCE_BASE64[char] << (6 * offset)
        data += value.to_bytes(3, "little")
    return bytes(data[:size])


class TreeReader:
    """Reads a JUCE binary ValueTree."""

    def __init__(self, data, position=0, preserve_unknown=False):
        self.data = data
        self.position = position
        self.preserve_unknown = preserve_unknown

    def string(self):
        end = self.data.index(b"\0", self.position)
        text = self.data[self.position:end].decode("utf-8")
        self.position = end + 1
        return text

    def compressed_int(self):
        size = self.data[self.position]
        count = size & 0x7F
        value = int.from_bytes(self.data[self.position + 1:self.position + 1 + count], "little")
        self.position += 1 + count
        return -value if size & 0x80 else value

    def var(self):
        size = self.compressed_int()
        marker = self.data[self.position]
        body = self.data[self.position + 1:self.position + size]
        self.position += size
        if marker == 1:
            return struct.unpack("<i", body)[0]
        if marker == 4:
            return struct.unpack("<d", body)[0]
        if marker == 5:
            return body.rstrip(b"\0").decode("utf-8")
        if marker == 6:
            return struct.unpack("<q", body)[0]
        if marker in (0, 2, 3):
            return {0: None, 2: True, 3: False}[marker]
        if not self.preserve_unknown:
            return None
        return {"marker": marker, "hex": body.hex()}

    def tree(self):
        kind = self.string()
        properties = {}
        for _ in range(self.compressed_int()):
            name = self.string()
            properties[name] = self.var()
        children = [self.tree() for _ in range(self.compressed_int())]
        return kind, properties, children


def state_component(state_path):
    """Returns the JUCE component tree, preserving unknown value types."""
    raw = state_path.read_bytes()
    xml = raw[8:8 + struct.unpack("<I", raw[4:8])[0]].decode("utf-8")
    component = juce_base64(xml[xml.index("<IComponent>") + 12:xml.index("</IComponent>")])
    chunk_size = int.from_bytes(component[0xAC:0xB0], "big")
    return TreeReader(component[0xB0:0xB0 + chunk_size], preserve_unknown=True).tree()


def equator_core(component):
    """Returns the complete Equator2 core tree inside a JUCE component tree."""
    _, _, player = component
    graph = next((children for kind, _, children in player if kind == "PluginGraph"), None)
    if graph is None:
        raise ValueError("State has no PluginGraph.")
    node = next((properties for kind, properties, _ in graph if kind == "Equator2"), None)
    if node is None or "stateData" not in node:
        raise ValueError("State has no Equator2 stateData.")
    reader = TreeReader(juce_base64(node["stateData"]), 4, preserve_unknown=True)
    reader.string()
    core = reader.tree()
    if core[0] != "Eq2CoreState":
        raise ValueError("State has no Eq2CoreState.")
    return core


def equator_preset(component):
    """Returns the complete preset tree inside a JUCE component tree."""
    core = equator_core(component)
    preset = next((child for child in core[2] if child[0] == "EQUATOR_PRESET"), None)
    if preset is None:
        raise ValueError("State has no EQUATOR_PRESET.")
    return preset


def preset_tree(state_path):
    """Returns the root attributes and the child records of the preset in a VST3 state dump."""
    _, root, children = equator_preset(state_component(state_path))
    return root, children


def loaded_preset(state_path):
    """Returns the root attributes and the PARAM list of the preset in a VST3 state dump."""
    root, children = preset_tree(state_path)
    params = [(p["id"], p["value"]) for kind, p, _ in children if kind == "PARAM"]
    return root, params


def number(value):
    return float(value)


def float32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def same(read, expected):
    return read is not None and math.isclose(number(read), float32(expected), rel_tol=2e-6, abs_tol=1e-7)


def make_preset(source, writes=None, extra=()):
    text = SOURCES[source].read_bytes().decode("utf-8")
    # Each load gets a new UUID, so a readback cannot match the earlier load.
    text = re.sub(r'(<EQUATOR_PRESET [^>]*?uuid=")[0-9a-f]+', lambda m: m.group(1) + uuid.uuid4().hex, text, count=1)
    for field, value in (writes or {}).items():
        pattern = re.compile(r'(<PARAM id="' + re.escape(field) + r'" value=")[^"]*"')
        text, count = pattern.subn(lambda m: m.group(1) + value + '"', text)
        if count != 1:
            raise SystemExit(f"{source}: {field} has {count} PARAM records")
    for field, value in extra:
        end = text.index("\n", text.rindex("<PARAM ")) + 1
        text = text[:end] + f'  <PARAM id="{field}" value="{value}"/>\n' + text[end:]
    return text.encode("utf-8")


def run_case(probe, work, name, case, render):
    """Loads one case in its own probe process and returns the paths of its outputs."""
    preset = work / f"{name}.equatorpreset"
    preset.parent.mkdir(parents=True, exist_ok=True)
    preset.write_bytes(make_preset(case["source"], case.get("writes"), case.get("extra", ())))
    outputs = {"preset": preset, "state": work / f"{name}.state"}
    arguments = [str(probe), "--load-preset", str(preset), "--dump-state", str(outputs["state"])]
    if render:
        outputs["render"] = work / f"{name}.wav"
        # The pump lets the plugin apply the loaded settings before the render.
        arguments += ["--pump-ms", "2000", "--render", str(outputs["render"])]
    last = outputs.get("render", outputs["state"])
    log = work / f"{name}.log"
    # The probe can stop in a preset load and never return. After 10 minutes, the script starts the probe again.
    for _ in range(3):
        outputs["state"].unlink(missing_ok=True)
        last.unlink(missing_ok=True)
        with log.open("w") as stream:
            process = subprocess.Popen(arguments, stdout=stream, stderr=subprocess.STDOUT, cwd=ROOT)
            started = time.monotonic()
            while process.poll() is None and not last.exists() and time.monotonic() - started < 600:
                time.sleep(1)
            # The probe can stop in plugin teardown after its last step. Wait until the last file stops growing.
            sizes = []
            while process.poll() is None and last.exists() and len(sizes) < 120 and (len(sizes) < 3 or len(set(sizes[-3:])) > 1 or not sizes[-1]):
                sizes.append(last.stat().st_size)
                time.sleep(1)
            if process.poll() is None:
                process.kill()
                process.wait()
        if last.exists() and last.stat().st_size:
            break
    else:
        raise SystemExit(f"The probe failed. Read {log}.")
    root, _ = loaded_preset(outputs["state"])
    loaded = re.search(r'uuid="([0-9a-f]+)"', preset.read_text(encoding="utf-8")).group(1)
    if root["uuid"] != loaded:
        raise SystemExit(f"{name}: the state does not hold the loaded preset.")
    return outputs


def run_probe(probe, work, cases, render=False):
    """Loads each case in its own probe process, four at a time, and returns the paths of its outputs."""
    with ThreadPoolExecutor(max_workers=4) as pool:
        futures = {name: pool.submit(run_case, probe, work, name, case, render) for name, case in cases.items()}
        return {name: future.result() for name, future in futures.items()}


def slot_settings(params, slot):
    prefix = f"Effect {slot} "
    return [
        (field[len(prefix):], value)
        for field, value in params
        if field.startswith(prefix)
        and field[len(prefix):] not in ("Type", "Enabled")
        and not field[len(prefix):].startswith("Parameter ")
    ]


def fixture_settings(source, slot):
    text = SOURCES[source].read_text(encoding="utf-8")
    return [field for field, _ in slot_settings(re.findall(r'<PARAM id="([^"]+)" value="([^"]*)"/>', text), slot)]


def all_writes(definitions, source, value):
    writes, extra = {}, []
    present = set(re.findall(r'<PARAM id="([^"]+)"', SOURCES[source].read_text(encoding="utf-8")))
    for slot, effect_type in SLOT_TYPES[source].items():
        own = definitions[effect_type]
        for name in own + [n for n in fixture_settings(source, slot) if n not in own]:
            field = f"Effect {slot} {name}"
            if field in present:
                writes[field] = value
            elif (field, value) not in extra:
                extra.append((field, value))
    return writes, extra


def readback(probe, work):
    first = run_probe(probe, work / "definitions", {"init": {"source": "init"}})
    root, params = loaded_preset(first["init"]["state"])
    lists = [slot_settings(params, slot) for slot in range(1, 13)]
    if any(item != lists[0] for item in lists):
        raise SystemExit("The 12 slots have different setting lists.")
    names = [name for name, _ in lists[0]]
    starts = [names.index(name) for name in TYPE_STARTS] + [len(names)]
    definitions = {t + 1: names[starts[t]:starts[t + 1]] for t in range(16)}
    defaults = dict(lists[0])

    cases = {}
    for source in ("01", "02"):
        for label, value in (("min", "-1000.0"), ("max", "1000.0"), ("step", "0.4")):
            writes, extra = all_writes(definitions, source, value)
            cases[f"{label}{source}"] = {"source": source, "writes": writes, "extra": extra}
        cases[f"spot{source}"] = {"source": source, "writes": SPOT_CHECKS[source], "extra": UNKNOWN_IDS[source]}
    outputs = run_probe(probe, work / "readback", cases)
    reads = {name: dict(loaded_preset(paths["state"])[1]) for name, paths in outputs.items()}

    settings = []
    for source in ("01", "02"):
        for slot, effect_type in SLOT_TYPES[source].items():
            written = fixture_settings(source, slot)
            for name in definitions[effect_type]:
                field = f"Effect {slot} {name}"
                low = number(reads[f"min{source}"][field])
                high = number(reads[f"max{source}"][field])
                step = number(reads[f"step{source}"][field])
                settings.append({
                    "type": effect_type,
                    "typeLabel": TYPE_LABELS[effect_type],
                    "id": name,
                    "default": defaults[name],
                    "min": low,
                    "max": high,
                    "stepped": not same(step, 0.4),
                    "equator2Writes": name in written,
                })
            for name in written:
                if name not in definitions[effect_type]:
                    settings_owner = next(t for t, n in definitions.items() if name in n)
                    settings.append({"type": effect_type, "typeLabel": TYPE_LABELS[effect_type], "id": name,
                                     "sharedWithType": settings_owner, "equator2Writes": True})

    ends = {}
    for source in ("01", "02"):
        for label in ("min", "max"):
            writes, extra = all_writes(definitions, source, "0")
            for field in list(writes) + [f for f, _ in extra]:
                value = reads[f"{label}{source}"][field]
                if field in writes:
                    writes[field] = repr(number(value))
                else:
                    extra[[f for f, _ in extra].index(field)] = (field, repr(number(value)))
            ends[f"{label}{source}"] = {"source": source, "writes": writes, "extra": extra}
    end_reads = {name: dict(loaded_preset(paths["state"])[1]) for name, paths in run_probe(probe, work / "ends", ends).items()}
    end_checks = {"writes": 0, "failed": []}
    for name, case in ends.items():
        for field, value in list(case["writes"].items()) + list(case["extra"]):
            end_checks["writes"] += 1
            if not same(end_reads[name].get(field), number(value)):
                end_checks["failed"].append({"field": field, "written": value, "read": end_reads[name].get(field)})

    spot = []
    unknown = []
    for source in ("01", "02"):
        for field, value in SPOT_CHECKS[source].items():
            spot.append({"field": field, "written": value, "read": reads[f"spot{source}"][field], "pass": same(reads[f"spot{source}"][field], number(value))})
        for field, value in UNKNOWN_IDS[source]:
            unknown.append({"field": field, "written": value, "read": reads[f"spot{source}"].get(field), "inInitReadback": any(f == field for f, _ in params)})
    return root["version"], settings, end_checks, spot, unknown


def read_wave(path, start=0.3, end=0.95):
    with wave.open(str(path), "rb") as stream:
        rate = stream.getframerate()
        channels = stream.getnchannels()
        samples = array.array("h", stream.readframes(stream.getnframes()))
    mono = [sum(samples[i:i + channels]) / (channels * 32767.0) for i in range(0, len(samples), channels)]
    return mono[int(start * rate):int(end * rate)], rate, mono


def level_db(samples):
    return 10 * math.log10(sum(x * x for x in samples) / len(samples) + 1e-30)


def tone_db(samples, rate, frequency):
    count = len(samples)
    real = imaginary = weight = 0.0
    for index, sample in enumerate(samples):
        window = 0.5 - 0.5 * math.cos(2 * math.pi * index / (count - 1))
        phase = 2 * math.pi * frequency * index / rate
        real += sample * window * math.cos(phase)
        imaginary -= sample * window * math.sin(phase)
        weight += window
    return 20 * math.log10(2 * math.hypot(real, imaginary) / weight + 1e-30)


def peaking_db(frequency, centre, gain_db, q, rate=48000.0):
    """Gain of a second-order peaking filter (audio EQ cookbook form)."""
    a = 10 ** (gain_db / 40)
    w0 = 2 * math.pi * centre / rate
    alpha = math.sin(w0) / (2 * q)
    z = complex(math.cos(2 * math.pi * frequency / rate), -math.sin(2 * math.pi * frequency / rate))
    numerator = (1 + alpha * a) - 2 * math.cos(w0) * z + (1 - alpha * a) * z * z
    denominator = (1 + alpha / a) - 2 * math.cos(w0) * z + (1 - alpha / a) * z * z
    return 20 * math.log10(abs(numerator / denominator))


def only(source, keep):
    return {f"Effect {slot} Enabled": "0.0" for slot in SLOT_TYPES[source] if slot != keep}


def eq_frequency(frequency):
    return f"{math.log(frequency / 20) / math.log(15000 / 20):.6f}"


def renders(probe, work):
    results = []

    def add(kind, field, written, measured, expected, tolerance, passed=None):
        results.append({
            "kind": kind, "field": field, "written": written,
            "measured": round(measured, 3), "expected": round(expected, 3),
            "tolerance": tolerance, "pass": abs(measured - expected) <= tolerance if passed is None else passed,
        })

    def utility_db(v):
        return -100 + 136 * float(v) ** (1 / 2.254249)

    # A render after a load can use settings of the earlier load. Thus each render case gets its own probe process.
    # The processes run in parallel.
    jobs = {}
    gains = ("0.5", "0.0", "0.1", "0.25", "0.4", "0.6", "0.65")
    # Slot 1 also gets the Utility Gain type at 0.25, so the +36 dB of the value 1.0 does not clip.
    quiet = {"Effect 1 Enabled": "1.0", "Effect 1 Type": "16.0"}
    for v in gains:
        jobs[f"utility/gain-{v}"] = {"source": "02", "writes": {**only("02", 4), "Effect 4 Utility Gain": v}}
    for v in ("0.5", "1.0"):
        jobs[f"utility/chain-{v}"] = {"source": "02", "writes": {**only("02", 4), **quiet, "Effect 4 Utility Gain": v},
                                      "extra": [("Effect 1 Utility Gain", "0.25")]}

    # The ends 0 and 1 of EQ Frequency 1 put the band centre at 20 Hz and 15 kHz.
    # A boost of 24 dB can clip, so the Utility Gain type in slot 1 cuts 26.5 dB before the EQ in those cases.
    eq_sets = {
        "1": (eq_frequency(FUNDAMENTAL), [("-0.5", "0.2"), ("-0.25", "0.2"), ("0.25", "0.2"), ("0.5", "0.2"),
                                          ("-1.0", "0.2"), ("-0.5", "0.5"), ("-0.5", "0.0"), ("-0.5", "1.0")]),
        "1-boost": (eq_frequency(FUNDAMENTAL), [("1.0", "0.2")]),
        "2": (eq_frequency(FUNDAMENTAL * 2), [("-0.5", "0.2")]),
        "3": (eq_frequency(FUNDAMENTAL * 3), [("-0.5", "0.2")]),
        "low": ("0.0", [("1.0", "0.0")]),
        "high": ("1.0", [("-1.0", "0.0")]),
    }
    for name, (position, settings) in eq_sets.items():
        boost = any(float(gain) > 0.5 for gain, _ in settings)
        base = {**only("01", 3), **(quiet if boost else {}), "Effect 3 EQ Frequency 1": position}
        extra = [("Effect 1 Utility Gain", "0.25")] if boost else []
        for gain, q in [("0.0", "0.2")] + settings:
            jobs[f"eq-{name}/gain-{gain}-q-{q}"] = {
                "source": "01", "writes": {**base, "Effect 3 EQ Gain 1": gain, "Effect 3 EQ Q 1": q}, "extra": extra}

    # A threshold of 1.0 keeps the compressor out of the Out Gain cases.
    comp = {**only("01", 11), "Effect 11 Compressor Attack": "0.0"}
    out_gain = {**comp, "Effect 11 Compressor Ratio": "0.0", "Effect 11 Compressor Threshold": "1.0"}
    comp_cases = {
        "out-default": out_gain,
        "out-0.0": {**out_gain, "Effect 11 Compressor Out Gain": "0.0"},
        "out-0.428571": {**out_gain, "Effect 11 Compressor Out Gain": "0.428571"},
        **{f"threshold-{v}": {**comp, "Effect 11 Compressor Ratio": "1.0", "Effect 11 Compressor Threshold": v}
           for v in ("0.0", "0.333333", "0.5", "1.0")},
    }
    for name, writes in comp_cases.items():
        jobs[f"compressor/{name}"] = {"source": "01", "writes": writes}

    attacks = ("0.5", "0.0", "0.1", "0.2", "0.3")
    gate = {**only("02", 3), "Effect 3 Noise Gate Dry / Wet": "1.0", "Effect 3 Noise Gate Threshold": "0.0"}
    for v in attacks:
        jobs[f"gate/attack-{v}"] = {"source": "02", "writes": {**gate, "Effect 3 Noise Gate Attack": v}}

    out = {name: paths["render"] for name, paths in run_probe(probe, work, jobs, True).items()}

    reference = level_db(read_wave(out["utility/gain-0.5"])[0])
    for v in gains[1:]:
        measured = level_db(read_wave(out[f"utility/gain-{v}"])[0]) - reference
        if v == "0.0":
            # -100 dB is below the 16-bit floor of the render, so the check requires silence.
            add("Level change from 0.5 in dB, at most", "Effect 4 Utility Gain", v, max(measured, -200.0), utility_db(v), 0, measured <= -90)
        else:
            add("Level change from 0.5 in dB", "Effect 4 Utility Gain", v, measured, utility_db(v), 0.1)
    measured = level_db(read_wave(out["utility/chain-1.0"])[0]) - level_db(read_wave(out["utility/chain-0.5"])[0])
    add("Level change from 0.5 in dB, after slot 1 at 0.25", "Effect 4 Utility Gain", "1.0", measured, utility_db("1.0"), 0.1)

    for name, (position, settings) in eq_sets.items():
        centre = 20 * 750 ** float(position)
        flat, rate, _ = read_wave(out[f"eq-{name}/gain-0.0-q-0.2"])
        for gain, q in settings:
            samples, _, _ = read_wave(out[f"eq-{name}/gain-{gain}-q-{q}"])
            for partial in range(1, 7):
                frequency = FUNDAMENTAL * partial
                measured = tone_db(samples, rate, frequency) - tone_db(flat, rate, frequency)
                expected = peaking_db(frequency, centre, 24 * float(gain), 0.1 + 9.9 * float(q))
                add(f"Level change at {frequency:.1f} Hz in dB", "Effect 3 EQ Frequency 1, EQ Gain 1, EQ Q 1",
                    f"{position}, {gain}, {q}", measured, expected, 0.1)

    level = {name: level_db(read_wave(out[f"compressor/{name}"])[0]) for name in comp_cases}
    for v in ("0.0", "0.428571"):
        add("Level change from 0.285714 in dB", "Effect 11 Compressor Out Gain", v,
            level[f"out-{v}"] - level["out-default"], 70 * float(v) - 70 * 0.285714, 0.5)
    # At the ratio 1.0, the output level moves by 49/50 of a threshold change.
    for v in ("0.0", "0.5"):
        add("Level change from 0.333333 in dB, ratio 1.0", "Effect 11 Compressor Threshold", v,
            level[f"threshold-{v}"] - level["threshold-0.333333"], 60 * (float(v) - 0.333333) * 0.98, 0.5)
    # The input peak is below 0 dB, so the threshold 0 dB of the value 1.0 does not compress.
    add("Level change from ratio 0.0 in dB", "Effect 11 Compressor Threshold", "1.0",
        level["threshold-1.0"] - level["out-default"], 0.0, 0.1)

    steady, rate, _ = read_wave(out["gate/attack-0.5"], 0.7, 0.95)
    target = level_db(steady) - 1.0
    window = int(0.002 * rate)
    rise = {}
    for v in attacks:
        _, _, mono = read_wave(out[f"gate/attack-{v}"])
        for index in range(window, len(mono)):
            if level_db(mono[index - window:index]) > target:
                rise[v] = (index - window / 2) / rate
                break
    scale = rise["0.5"] / (0.0001 + 4.9999 * 0.5 ** 2)
    for v in attacks[1:]:
        add("Rise time to 1 dB below the held level in s", "Effect 3 Noise Gate Attack", v,
            rise[v], scale * (0.0001 + 4.9999 * float(v) ** 2), 0.003)
    return results


def file_record(path):
    return {"path": path.relative_to(ROOT).as_posix(), "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", type=Path, default=ROOT / "build/x64-release/tools/vst3-probe/solstice-vst3-probe.exe")
    parser.add_argument("--work", type=Path, default=ROOT / "build/effect-readback")
    parser.add_argument("--out", type=Path, default=EVIDENCE / "vst3-effect-readback/readback.json")
    arguments = parser.parse_args()

    try:
        dump = subprocess.run([str(arguments.probe), "--dump-params"], capture_output=True, text=True, cwd=ROOT, timeout=600)
        if dump.returncode != 0:
            raise SystemExit(f"The parameter dump failed with exit code {dump.returncode}.")
        output = dump.stdout
    except subprocess.TimeoutExpired as error:
        # The probe can stop in plugin teardown after it writes the full list.
        output = error.stdout.decode("utf-8") if isinstance(error.stdout, bytes) else error.stdout or ""
    names = [line.split("\t")[3] for line in output.splitlines() if line.count("\t") >= 3]
    if not names:
        raise SystemExit("The parameter dump gave no parameters.")
    version, settings, ends, spot, unknown = readback(arguments.probe, arguments.work)
    record = {
        "plugin": "ROLI Studio Player.vst3",
        "stateVersion": version,
        "sources": [file_record(path) for path in SOURCES.values()],
        "hostParameters": {
            "count": len(names),
            "effectSettings": sum(1 for name in names if name.startswith("Effect ")),
        },
        "settings": settings,
        "rangeEnds": ends,
        "spotChecks": spot,
        "unknownIds": unknown,
        "renders": renders(arguments.probe, arguments.work),
    }
    arguments.out.parent.mkdir(parents=True, exist_ok=True)
    arguments.out.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
    failed = [r for r in record["renders"] if not r["pass"]] + [s for s in spot if not s["pass"]] + ends["failed"]
    print(f"settings {len(settings)} spot {len(spot)} renders {len(record['renders'])} failed {len(failed)}")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
