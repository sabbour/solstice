#!/usr/bin/env python3
"""Measure the Equator2 Global controls in the hosted VST3: portamento, its tempo sync, and FX MOD.

The script makes temporary copies of the repository init MPE preset, loads each copy in
solstice-vst3-probe, reads back the plugin state, and renders overlapping notes. It runs one probe
process at a time. The presets, states, and renders stay in the work folder, which must be outside
the repository. The summary goes to summary.json in the same folder.
"""

import argparse
import json
import math
import re
import subprocess
import sys
import uuid
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from effect_readback import ROOT, loaded_preset  # noqa: E402

INIT = ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset"
PROBE = ROOT / "build/x64-release/tools/vst3-probe/solstice-vst3-probe.exe"
RATE = 48000
GLIDE_FROM, GLIDE_TO, GLIDE_START, GLIDE_END = 60, 72, 24000, 216000
# Three notes with different keys and velocities give a different Strike value for each mode:
# Most Recent 64, Lowest 20, Highest 110, Average near 65.
FX_NOTES = [(0, 72000, 60, 2, 20), (12000, 72000, 72, 3, 110), (24000, 72000, 66, 4, 64)]
FX_WINDOW = (36000, 60000)


def make_variant(source, writes=None, extra=(), connections=()):
    """Returns a copy of the preset bytes with a new UUID, changed PARAM values, and added records."""
    text = source.decode("utf-8")
    newline = "\r\n" if "\r\n" in text else "\n"
    # Each load gets a new UUID, so a readback cannot match the earlier load.
    text, count = re.subn(r'(<EQUATOR_PRESET [^>]*?uuid=")[0-9a-f]+', lambda m: m.group(1) + uuid.uuid4().hex, text, count=1)
    if count != 1:
        raise ValueError("The preset has no root UUID.")
    for field, value in (writes or {}).items():
        pattern = re.compile(r'(<PARAM id="' + re.escape(field) + r'" value=")[^"]*"')
        text, count = pattern.subn(lambda m: m.group(1) + value + '"', text)
        if count != 1:
            raise ValueError(f"{field} has {count} PARAM records.")
    for field, value in extra:
        end = text.index(newline, text.rindex("<PARAM ")) + len(newline)
        text = text[:end] + f'  <PARAM id="{field}" value="{value}"/>{newline}' + text[end:]
    for source_id, dest, weight in connections:
        end = text.index("  </MODMATRIX>")
        record = newline.join([
            f'    <CONNECTION source="{source_id}" dest="{dest}" weight="{weight}">',
            "      <CURVE_STATE>",
            '        <NODE x="0.0" y="0.0" coef="0.0"/>',
            '        <NODE x="1.0" y="1.0" coef="0.0"/>',
            "      </CURVE_STATE>",
            "    </CONNECTION>",
        ]) + newline
        text = text[:end] + record + text[end:]
    return text.encode("utf-8")


def note_arguments(notes):
    return [part for note in notes for part in ("--note", ":".join(str(value) for value in note))]


def plan():
    """Returns the cases. Each case has its PARAM writes, records, notes, tempo, and length."""
    glide = [(0, 120000, GLIDE_FROM, 2, 100), (GLIDE_START, GLIDE_END, GLIDE_TO, 3, 100)]
    cases = {}
    for mode, label in (("1.0", "retrigger"), ("2.0", "legato")):
        # 0.7 gives 3.43 s, the longest glide that ends in the held note.
        for duration in ("0.0", "0.25", "0.5", "0.7"):
            cases[f"glide-{label}-{duration}"] = {
                "writes": {"Voice Mode": mode, "Portamento Duration": duration},
                "notes": glide, "tempo": 0.0, "frames": GLIDE_END, "measure": "glide"}
        for duration in ("0.0", "0.25", "0.5"):
            for tempo in (0.0, 60.0, 120.0):
                cases[f"sync-{label}-{duration}-{tempo:g}"] = {
                    "writes": {"Voice Mode": mode, "Portamento Duration": duration, "Portamento Sync": "1.0"},
                    "notes": glide, "tempo": tempo, "frames": GLIDE_END, "measure": "glide"}
    for mode in ("0.0", "1.0", "2.0", "3.0"):
        cases[f"fxmod-{mode}"] = {
            "writes": {"Effect 1 Enabled": "1.0", "Effect 1 Type": "16.0",
                       "Source 1 to FX 1 Mixer Gain": "1.0", "Effect Modulation Mode": mode},
            "connections": [("Strike 1:0", "Effect 1:118", "0.5")],
            "notes": FX_NOTES, "tempo": 0.0, "frames": 72000, "measure": "level"}
    return cases


def probe_arguments(probe, preset, state, render, case):
    arguments = [str(probe), "--load-preset", str(preset), "--dump-state", str(state),
                 "--pump-ms", "2000", "--render", str(render), "--render-frames", str(case["frames"])]
    if case["tempo"] > 0:
        arguments += ["--tempo", f"{case['tempo']:g}"]
    return arguments + note_arguments(case["notes"])


def read_mono(path):
    import numpy

    with wave.open(str(path), "rb") as stream:
        channels = stream.getnchannels()
        data = numpy.frombuffer(stream.readframes(stream.getnframes()), dtype="<i2")
    return data.reshape(-1, channels).mean(axis=1) / 32767.0


def pitch_track(samples, start, end, window=2048, hop=480, low=40.0, high=1500.0):
    """Returns (frame, MIDI note) pairs from the autocorrelation peak of each window."""
    import numpy

    track = []
    shortest, longest = int(RATE / high), int(RATE / low)
    for frame in range(start, min(end, len(samples) - window), hop):
        block = samples[frame:frame + window] - samples[frame:frame + window].mean()
        spectrum = numpy.fft.rfft(block, 2 * window)
        correlation = numpy.fft.irfft(spectrum * numpy.conj(spectrum))[:window]
        if correlation[0] <= 1e-9:
            continue
        lags = correlation[shortest:longest]
        # The first lag within 90 percent of the best peak avoids a period that is twice too long.
        best = lags.max()
        lag = shortest + int(numpy.argmax(lags >= 0.9 * best))
        if 0 < lag - 1 and lag + 1 < len(correlation):
            a, b, c = correlation[lag - 1], correlation[lag], correlation[lag + 1]
            shift = 0.5 * (a - c) / (a - 2 * b + c) if a - 2 * b + c else 0.0
        else:
            shift = 0.0
        frequency = RATE / (lag + shift)
        track.append((frame + window // 2, 69.0 + 12.0 * math.log2(frequency / 440.0)))
    return track


def glide_metrics(track, start=GLIDE_START, origin=GLIDE_FROM, target=GLIDE_TO, tolerance=0.1):
    """Returns the time to reach the target note and the time to cross the halfway pitch."""
    after = [(frame, note) for frame, note in track if frame >= start]
    if not after:
        return {"settleSeconds": None, "halfSeconds": None}
    settle = None
    for frame, note in reversed(after):
        if abs(note - target) > tolerance:
            break
        settle = frame
    halfway = (origin + target) / 2.0
    half = next((frame for frame, note in after if note >= halfway), None)
    return {
        "settleSeconds": None if settle is None else (settle - start) / RATE,
        "halfSeconds": None if half is None else (half - start) / RATE,
    }


def check_work(work):
    work = work.resolve()
    if work == ROOT or ROOT in work.parents:
        raise SystemExit("The work folder must be outside the repository.")
    return work


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True, help="Local run folder outside the repository.")
    parser.add_argument("--probe", type=Path, default=PROBE)
    parser.add_argument("--cases", default="", help="Regular expression that selects case names.")
    parser.add_argument("--plan-only", action="store_true", help="Write the presets and commands, and do not run the probe.")
    arguments = parser.parse_args()
    work = check_work(arguments.work)
    work.mkdir(parents=True, exist_ok=True)
    source = INIT.read_bytes()

    summary = {}
    for name, case in plan().items():
        if arguments.cases and not re.search(arguments.cases, name):
            continue
        preset, state, render = (work / f"{name}{suffix}" for suffix in (".equatorpreset", ".state", ".wav"))
        preset.write_bytes(make_variant(source, case["writes"], connections=case.get("connections", ())))
        command = probe_arguments(arguments.probe, preset, state, render, case)
        record = {"writes": case["writes"], "tempo": case["tempo"], "command": command}
        if not arguments.plan_only:
            with (work / f"{name}.log").open("w") as log:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, cwd=ROOT, timeout=600, check=True)
            root, params = loaded_preset(state)
            if root["uuid"] not in preset.read_text(encoding="utf-8"):
                raise SystemExit(f"{name}: the state does not hold the loaded preset.")
            read = dict(params)
            record["readback"] = {field: read.get(field) for field in case["writes"]}
            samples = read_mono(render)
            if case["measure"] == "glide":
                record.update(glide_metrics(pitch_track(samples, GLIDE_START - 4800, GLIDE_END)))
            else:
                block = samples[FX_WINDOW[0]:FX_WINDOW[1]]
                record["rms"] = float((block * block).mean() ** 0.5)
        summary[name] = record
        print(name, {key: value for key, value in record.items() if key != "command"})
    (work / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
