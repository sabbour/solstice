#!/usr/bin/env python3
"""Measure the Equator2 Global controls in the hosted VST3: portamento, its tempo sync, and FX MOD.

The script makes temporary copies of the repository init MPE preset, loads each copy in
solstice-vst3-probe, reads back the plugin state, and renders overlapping notes. It runs one probe
process at a time. The presets, states, and renders stay in the work folder, which must be a new
or empty folder outside the repository. The summary goes to summary.json in the same folder.

A case fails if the plugin did not keep a written value or route, if the glide timing is wrong,
or if an FX MOD level is silent or not finite. The voice cases run before any glide. They
prove that the member-channel notes share one voice in the mono modes and sound as two voices in
Poly. A glide fails when a voice case fails.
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
from effect_readback import ROOT, number, preset_tree, same  # noqa: E402

INIT = ROOT / "test-data/equator2-2.0.11/init-mpe.equatorpreset"
PROBE = ROOT / "build/x64-release/tools/vst3-probe/solstice-vst3-probe.exe"
RATE = 48000
# A render with a tempo has no silent first block, and the plugin drops MIDI in its first block.
LEAD = 4800
GLIDE_FROM, GLIDE_TO = 60, 72
PITCH_WINDOW = 2048
GLIDE_START = LEAD + 24000
# The VST3 restarts a glide when another held key goes up, so note 60 stays down until the
# measurement ends. 4.5 s holds the longest free glide, 10 x 0.7^3 = 3.43 s, including its curved onset.
GLIDE_SPAN = int(4.5 * RATE)
FIRST_OFF = GLIDE_START + GLIDE_SPAN
GLIDE_END = FIRST_OFF + 24000
GLIDE_FRAMES = GLIDE_END + 24000
# The last pitch window ends before note 60 goes up.
GLIDE_MEASURE_END = FIRST_OFF - PITCH_WINDOW
# Notes 60 and 72 are on MPE member channels 2 and 3, as a player sends them.
GLIDE_NOTES = [(LEAD, FIRST_OFF, GLIDE_FROM, 2, 100), (GLIDE_START, GLIDE_END, GLIDE_TO, 3, 100)]
# Both keys are down in this window. Note 72 has no partial at the note 60 frequency.
VOICE_WINDOW = (GLIDE_START + 24000, GLIDE_START + 120000)
MONO_MARGIN_DB, POLY_MARGIN_DB = 30.0, 20.0
# Three notes with different keys and velocities give a different Strike value for each mode:
# Most Recent 64, Lowest 20, Highest 110, Average near 65.
FX_NOTES = [(LEAD, 72000, 60, 2, 20), (LEAD + 12000, 72000, 72, 3, 110), (LEAD + 24000, 72000, 66, 4, 64)]
FX_FRAMES = 96000
FX_WINDOW = (LEAD + 36000, LEAD + 60000)
FX_ROUTE = ("Strike 1:0", "Effect 1:118", "0.5")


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
    """Returns the cases. Each case has its PARAM writes, routes, notes, tempo, length, and measure."""
    cases = {}
    for mode, label in (("0.0", "poly"), ("1.0", "retrigger"), ("2.0", "legato")):
        cases[f"voices-{label}"] = {
            "writes": {"Voice Mode": mode, "Portamento Duration": "0.0"},
            "notes": GLIDE_NOTES, "tempo": 0.0, "frames": GLIDE_FRAMES,
            "measure": "poly" if label == "poly" else "mono"}
    for mode, label in (("1.0", "retrigger"), ("2.0", "legato")):
        # 0.7 gives 3.43 s, the longest of these glides. It settles before note 60 goes up.
        for duration in ("0.0", "0.25", "0.5", "0.7"):
            cases[f"glide-{label}-{duration}"] = {
                "writes": {"Voice Mode": mode, "Portamento Duration": duration},
                "notes": GLIDE_NOTES, "tempo": 0.0, "frames": GLIDE_FRAMES, "measure": "glide"}
        for duration in ("0.0", "0.25", "0.5"):
            for tempo in (0.0, 60.0, 120.0):
                cases[f"sync-{label}-{duration}-{tempo:g}"] = {
                    "writes": {"Voice Mode": mode, "Portamento Duration": duration, "Portamento Sync": "1.0"},
                    "notes": GLIDE_NOTES, "tempo": tempo, "frames": GLIDE_FRAMES, "measure": "glide"}
    for mode in ("0.0", "1.0", "2.0", "3.0"):
        cases[f"fxmod-{mode}"] = {
            "writes": {"Effect 1 Enabled": "1.0", "Effect 1 Type": "16.0",
                       "Source 1 to FX 1 Mixer Gain": "1.0", "Effect Modulation Mode": mode},
            "connections": [FX_ROUTE],
            "notes": FX_NOTES, "tempo": 0.0, "frames": FX_FRAMES, "measure": "level"}
    return cases


def probe_arguments(probe, preset, state, render, case):
    arguments = [str(probe), "--load-preset", str(preset), "--dump-state", str(state),
                 "--pump-ms", "2000", "--render", str(render), "--render-frames", str(case["frames"])]
    if case["tempo"] > 0:
        arguments += ["--tempo", f"{case['tempo']:g}"]
    for offset, mode, tempo in case.get("transport", ()):
        arguments += ["--transport", str(offset), mode, "none" if tempo is None else f"{tempo:g}"]
    return arguments + note_arguments(case["notes"])


def readback_errors(case, root, children, expected_uuid):
    """Returns the reasons that the loaded state does not hold the case. An empty list accepts it."""
    if root.get("uuid") != expected_uuid:
        return ["The state does not hold the loaded preset."]
    errors = []
    params = {p.get("id"): p.get("value") for kind, p, _ in children if kind == "PARAM"}
    for field, value in case["writes"].items():
        if field not in params:
            errors.append(f"{field} is missing.")
        elif not same(params[field], number(value)):
            errors.append(f"{field} reads {params[field]}, expected {value}.")
    routes = [p for kind, _, records in children if kind == "MODMATRIX"
              for record, p, _ in records if record == "CONNECTION"]
    for source_id, dest, weight in case.get("connections", ()):
        found = [p for p in routes if p.get("source") == source_id and p.get("dest") == dest]
        if not found:
            errors.append(f"Route {source_id} to {dest} is missing.")
        elif not any(same(p.get("weight"), number(weight)) for p in found):
            errors.append(f"Route {source_id} to {dest} has weight {found[0].get('weight')}, expected {weight}.")
    return errors


def read_mono(path):
    import numpy

    with wave.open(str(path), "rb") as stream:
        channels = stream.getnchannels()
        data = numpy.frombuffer(stream.readframes(stream.getnframes()), dtype="<i2")
    return data.reshape(-1, channels).mean(axis=1) / 32767.0


def tone_db(samples, frequency):
    import numpy

    phase = 2.0 * math.pi * frequency * numpy.arange(len(samples)) / RATE
    window = numpy.hanning(len(samples))
    amplitude = abs(numpy.dot(samples * window, numpy.exp(-1j * phase))) * 2.0 / window.sum()
    return 20.0 * math.log10(amplitude + 1e-12)


def voice_check(samples, measure):
    """Checks that note 60 stops in a mono mode and keeps sounding in Poly while note 72 is down."""
    block = samples[VOICE_WINDOW[0]:VOICE_WINDOW[1]]
    origin = tone_db(block, 440.0 * 2.0 ** ((GLIDE_FROM - 69) / 12.0))
    target = tone_db(block, 440.0 * 2.0 ** ((GLIDE_TO - 69) / 12.0))
    gap = target - origin
    passed = gap >= MONO_MARGIN_DB if measure == "mono" else gap <= POLY_MARGIN_DB and origin > -60.0
    return {"originDb": origin, "targetDb": target, "pass": passed}


def pitch_track(samples, start, end, window=PITCH_WINDOW, hop=480, low=100.0, high=1200.0):
    """Returns (centre frame, MIDI note) pairs from the strongest spectral peak of each window.

    A peak with a strong partial at half its frequency gives way to that partial, so a sound with a
    weak fundamental does not read one octave high.
    """
    import numpy

    track = []
    size = 8 * window
    frequencies = numpy.fft.rfftfreq(size, 1.0 / RATE)
    band = numpy.flatnonzero((frequencies >= low) & (frequencies <= high))
    taper = numpy.hanning(window)
    for frame in range(start, min(end, len(samples) - window), hop):
        magnitude = numpy.abs(numpy.fft.rfft(samples[frame:frame + window] * taper, size))
        if magnitude[band].max() <= 1e-6:
            continue
        index = band[0] + int(numpy.argmax(magnitude[band]))
        half = int(round(index / 2))
        if frequencies[half] >= low and magnitude[half] >= 0.3 * magnitude[index]:
            index = half - 2 + int(numpy.argmax(magnitude[half - 2:half + 3]))
        a, b, c = (math.log(magnitude[i] + 1e-12) for i in (index - 1, index, index + 1))
        shift = 0.5 * (a - c) / (a - 2 * b + c) if a - 2 * b + c else 0.0
        frequency = (index + shift) * RATE / size
        track.append((frame + window // 2, 69.0 + 12.0 * math.log2(frequency / 440.0)))
    return track


def glide_metrics(track, start=GLIDE_START, origin=GLIDE_FROM, target=GLIDE_TO, tolerance=0.1):
    """Returns the time to reach the target note and the time to cross the halfway pitch."""
    after = [(frame, note) for frame, note in track if frame >= start]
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


def glide_errors(track, metrics, start=GLIDE_START, origin=GLIDE_FROM, tolerance=0.25):
    """Returns the reasons that a glide measurement is not usable. An empty list accepts it."""
    # A window that holds frames from after the start does not show the start pitch.
    before = [note for frame, note in track if frame + PITCH_WINDOW // 2 <= start]
    if not before or not any(frame >= start for frame, _ in track):
        return ["The glide render has no pitch. It is silent or not periodic."]
    errors = []
    if any(not math.isfinite(note) for _, note in track):
        errors.append("The glide pitch is not finite.")
    elif abs(before[-1] - origin) > tolerance:
        errors.append(f"The glide starts at note {before[-1]:.2f}, expected {origin}.")
    if metrics["halfSeconds"] is None:
        errors.append("The glide does not reach the halfway pitch.")
    if metrics["settleSeconds"] is None:
        errors.append("The glide does not settle on the target note in the render.")
    return errors


def check_ramp(case, track, record):
    """Fit the middle half of the octave so the curved onset does not count as ramp time."""
    import numpy

    duration = float(case["writes"]["Portamento Duration"])
    if duration == 0:
        if record["settleSeconds"] > PITCH_WINDOW / (2 * RATE):
            record["errors"].append("A zero-duration glide did not settle within half a pitch window.")
        return
    if case["writes"].get("Portamento Sync") == "1.0":
        beats = {0.25: 1 / 8, 0.5: 2 / 3}[duration]
        expected = beats * 60 / case.get("expectedTempo", case["tempo"] or 120)
    else:
        expected = 10 * duration ** 3
    record["expectedRampSeconds"] = expected
    middle = [((frame - GLIDE_START) / RATE, pitch - GLIDE_FROM)
              for frame, pitch in track if frame >= GLIDE_START and 63 <= pitch <= 69]
    if len(middle) < 3:
        record["errors"].append("Too few pitch points to measure the glide ramp.")
        return
    slope, intercept = numpy.polyfit(*zip(*middle), 1)
    if slope <= 0:
        record["errors"].append("The glide ramp does not rise.")
        return
    record["rampSeconds"] = (GLIDE_TO - GLIDE_FROM) / slope
    record["rampOffsetSeconds"] = -intercept / slope
    # One 10 ms pitch step covers the curved edges of the shortest (62.5 ms) glide.
    if abs(record["rampSeconds"] - expected) > 0.010:
        record["errors"].append(f"Glide ramp takes {record['rampSeconds']:.6f} s, expected {expected:.6f} s.")


def level_errors(rms, floor=1e-5):
    """Returns the reasons that an FX MOD level is not usable. An empty list accepts it."""
    if not math.isfinite(rms):
        return ["The FX MOD level is not finite."]
    if rms < floor:
        return ["The FX MOD render is silent."]
    return []


def selected_cases(cases, pattern):
    """Returns the selected cases. Glide cases bring the voice cases, which run first."""
    chosen = {name: case for name, case in cases.items() if not pattern or re.search(pattern, name)}
    if any(case["measure"] == "glide" for case in chosen.values()):
        voices = {name: case for name, case in cases.items() if case["measure"] in ("mono", "poly")}
        chosen = {**voices, **{name: case for name, case in chosen.items() if name not in voices}}
    return chosen


def preflight_errors(summary):
    """Returns an error for glide results when a voice case did not pass."""
    voices = [record for record in summary.values() if record.get("measure") in ("mono", "poly")]
    if not voices or any(record.get("errors") for record in voices):
        return ["The voice preflight did not pass, so this glide does not show mono portamento."]
    return []


def check_work(work, root=ROOT):
    """Returns the resolved work folder. It must be outside the repository and new or empty."""
    work = work.resolve()
    if work == root or root in work.parents:
        raise SystemExit("The work folder must be outside the repository.")
    if work.exists() and (not work.is_dir() or any(work.iterdir())):
        raise SystemExit("The work folder must be new or empty.")
    return work


def clock_sequence():
    """Use one Studio Player instance. A missing playhead follows the last valid tempo."""
    base = plan()["sync-legato-0.5-120"]
    expected = 120.0
    cases = {}
    for index, tempo in enumerate((0.0, 93.5, 0.0, 145.25, 0.0, 93.5)):
        expected = tempo or expected
        cases[f"clock-{index}"] = dict(base, tempo=tempo, expectedTempo=expected)
    return cases


def running_clock_sequence():
    """Repeat the same notes in one render. Keep the playhead attached even without a tempo."""
    stride = ((GLIDE_FRAMES + 511) // 512) * 512
    changes = [("stopped", None), ("stopped", 93.5), ("running", 93.5),
               ("running", 145.25), ("running", None), ("running", 93.5)]
    transport = [(i * stride, mode, tempo) for i, (mode, tempo) in enumerate(changes)]
    notes = [(offset + on, offset + off, *note)
             for offset, _, _ in transport for on, off, *note in GLIDE_NOTES]
    return {"running-clock": dict(plan()["sync-legato-0.5-120"], notes=notes, tempo=0,
                                  frames=stride * len(changes), transport=transport)}


def prepare_case(probe, work, name, case, source):
    preset, state, render = (work / f"{name}{suffix}" for suffix in (".equatorpreset", ".state", ".wav"))
    preset.write_bytes(make_variant(source, case["writes"], connections=case.get("connections", ())))
    return probe_arguments(probe, preset, state, render, case)


def measure_glide(samples, case, record):
    track = pitch_track(samples, GLIDE_START - 4800, GLIDE_MEASURE_END)
    record.update(glide_metrics(track))
    record["errors"] += glide_errors(track, record)
    if not record["errors"]:
        check_ramp(case, track, record)


def measure_transport(samples, case, record):
    record["steps"] = []
    expected = 120.0
    for offset, mode, tempo in case["transport"]:
        expected = tempo or expected
        step = dict(frame=offset, mode=mode, tempo=tempo, expectedTempo=expected, errors=[])
        measure_glide(samples[offset:offset + GLIDE_FRAMES], dict(case, expectedTempo=expected), step)
        record["steps"].append(step)
        record["errors"].extend(f"Frame {offset}: {error}" for error in step["errors"])


def measure_case(work, name, case, record):
    preset, state, render = (work / f"{name}{suffix}" for suffix in (".equatorpreset", ".state", ".wav"))
    root, children = preset_tree(state)
    expected = re.search(r'uuid="([0-9a-f]+)"', preset.read_text(encoding="utf-8")).group(1)
    record["errors"] = readback_errors(case, root, children, expected)
    if record["errors"]:
        return
    samples = read_mono(render)
    if "transport" in case:
        measure_transport(samples, case, record)
    elif case["measure"] == "glide":
        measure_glide(samples, case, record)
    elif case["measure"] == "level":
        block = samples[FX_WINDOW[0]:FX_WINDOW[1]]
        record["rms"] = float((block * block).mean() ** 0.5)
        record["errors"] += level_errors(record["rms"])
    else:
        record["voices"] = voice_check(samples, case["measure"])
        if not record["voices"]["pass"]:
            record["errors"].append(f"The render does not show the {case['measure']} voice behavior.")


def run_cases(probe, work, cases, source, run=True):
    command = [str(probe)]
    for name, case in cases.items():
        command.extend(prepare_case(probe, work, name, case, source)[1:])
    if run:
        with (work / f"{next(iter(cases))}.log").open("w") as log:
            subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, cwd=ROOT, timeout=600, check=True)
    for name, case in cases.items():
        record = {"writes": case["writes"], "tempo": case["tempo"], "measure": case["measure"], "command": command}
        if run:
            measure_case(work, name, case, record)
        yield name, record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True, help="New or empty local folder outside the repository.")
    parser.add_argument("--probe", type=Path, default=PROBE)
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument("--cases", default="", help="Regular expression that selects case names.")
    selection.add_argument("--clock-sequence", action="store_true", help="Remove and restore tempo in one instance.")
    selection.add_argument("--running-clock-sequence", action="store_true",
                           help="Start playback, change, remove and restore tempo without reloading.")
    parser.add_argument("--plan-only", action="store_true", help="Write the presets and commands, and do not run the probe.")
    arguments = parser.parse_args()
    work = check_work(arguments.work)
    work.mkdir(parents=True, exist_ok=True)
    source = INIT.read_bytes()

    summary = {}
    clock = arguments.clock_sequence or arguments.running_clock_sequence
    cases = selected_cases(plan(), "^voices-" if clock else arguments.cases)
    groups = [{name: case} for name, case in cases.items()]
    if arguments.clock_sequence:
        groups.append(clock_sequence())
    if arguments.running_clock_sequence:
        groups.append(running_clock_sequence())
    for group in groups:
        for name, record in run_cases(arguments.probe, work, group, source, not arguments.plan_only):
            summary[name] = record
            if record["measure"] == "glide" and not arguments.plan_only:
                record["errors"] += preflight_errors(summary)
            print(name, {key: value for key, value in record.items() if key != "command"})
    (work / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    failed = [name for name, record in summary.items() if record.get("errors")]
    if failed:
        print("failed", " ".join(failed))
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
