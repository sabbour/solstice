"""PRISM synthesis research kit.

Builds presets from parameters on the init MPE baseline, renders them with the
native engine through solstice_prism_synth_probe, and computes the candidate
objectives. It never reads a factory or user preset. Audio stays in the local
work folder given by PRISM_LAB_DIR.
"""
import json
import os
import subprocess
import threading
import queue
import numpy as np

RATE = 48000
LAB = os.environ.get("PRISM_LAB_DIR", r"C:\Users\asabbour\SolsticeLocal\prism-synthesis")
PROBE = os.environ.get(
    "PRISM_PROBE",
    os.path.join(os.path.dirname(__file__), "..", "..", "..", "build", "x64-release",
                 "tests", "app", "solstice_prism_synth_probe.exe"))

WAVES = ["sine", "triangle", "square", "pulse", "sawtooth"]
FILTERS = [("LP12", "0.0"), ("LP24", "1.0"), ("BP", "2.0"), ("HP12", "4.0")]
LFO_TARGETS = ["none", "pitch", "cutoff", "level"]

# Continuous parameters in raw schema units: (name, low, high).
CONT = [
    ("detune", 0.0, 1.0),      # Source 1 Wavetable Detune, used when unison > 1
    ("noise", 0.0, 1.0),       # Source 2 Noise level
    ("cutoff", 0.15, 1.0),     # Filter 1 Cutoff: 20 * 750^raw Hz
    ("resonance", 0.0, 0.8),
    ("attack", 0.0, 0.35),     # square law: 0.0001 + 31.9999 * raw^2 s
    ("decay", 0.05, 0.5),
    ("sustain", 0.0, 1.0),
    ("release", 0.0, 0.45),
    ("fenv", -1.0, 1.0),       # Envelope 2 -> Filter 1 Cutoff route weight
    ("fdecay", 0.05, 0.5),     # Envelope 2 Decay
    ("lforate", 0.01, 0.25),   # LFO 1 Frequency: 40 * raw Hz
    ("lfodepth", 0.0, 1.0),
    ("chorus", 0.0, 1.0),      # chorus mix
    ("delay", 0.0, 0.6),       # delay mix
    ("delaytime", 0.0, 1.0),
    ("reverb", 0.0, 0.6),      # reverb mix
    ("reverbsize", 0.0, 1.0),
]
CONT_NAMES = [c[0] for c in CONT]
# Discrete parameters and their choices.
DISC = {
    "wave": WAVES,
    "unison": [1, 2, 3, 5, 7],
    "octave": [-1, 0, 1],
    "filter": ["off"] + [f[0] for f in FILTERS],
    "lfo": LFO_TARGETS,
}

FX_FIELDS = {}  # filled from the probe's saved preset on first use


def default_theta():
    return {
        "wave": "sawtooth", "unison": 1, "octave": 0, "filter": "off", "lfo": "none",
        "detune": 0.1, "noise": 0.0, "cutoff": 0.6, "resonance": 0.1,
        "attack": 0.0, "decay": 0.3, "sustain": 1.0, "release": 0.05,
        "fenv": 0.0, "fdecay": 0.3, "lforate": 0.125, "lfodepth": 0.0,
        "chorus": 0.0, "delay": 0.0, "delaytime": 0.4, "reverb": 0.0, "reverbsize": 0.5,
    }


def blank_theta():
    return dict(default_theta(), wave="sine", decay=0.3064283728599548, sustain=0.95,
                release=0.009058605879545212, blank=True)


def fmt(value):
    text = "%.7f" % float(value)
    return "0.0" if float(text) == 0 else text


def ops_from(theta):
    """Returns probe edits that build theta on the init MPE baseline."""
    if theta.get("blank"):
        return []
    t = dict(default_theta())
    t.update(theta)
    ops = [
        ["wavetable", 1, t["wave"]],
        ["param", "Source 2 Enabled", "0.0"],
        ["param", "Source 1 Level", "0.6"],
        ["param", "Source 1 Wavetable Unison", fmt((t["unison"] - 1) / 9.0)],
        ["param", "Source 1 Wavetable Detune", fmt(t["detune"])],
        ["param", "Source 1 Wavetable Stereo Spread", fmt(0.5 if t["unison"] > 1 else 0.0)],
        ["param", "Source 1 Coarse", fmt(t["octave"] * 12 / 48.0)],
        ["param", "Amp Envelope Attack", fmt(t["attack"])],
        ["param", "Amp Envelope Decay", fmt(t["decay"])],
        ["param", "Amp Envelope Sustain", fmt(t["sustain"])],
        ["param", "Amp Envelope Release", fmt(t["release"])],
    ]
    if t["noise"] > 0.005:
        ops += [["source", 2, "Noise"], ["param", "Source 2 Enabled", "1.0"],
                ["param", "Source 2 Level", fmt(t["noise"] * 0.6)]]
    if t["filter"] != "off":
        raw = dict(FILTERS)[t["filter"]]
        ops += [["param", "Filter 1 Enabled", "1.0"], ["param", "Filter 1 Type", raw],
                ["param", "Filter 1 Cutoff", fmt(t["cutoff"])],
                ["param", "Filter 1 Resonance", fmt(t["resonance"])]]
        if abs(t["fenv"]) > 0.01:
            ops += [["param", "Envelope 2 Attack", "0.0"],
                    ["param", "Envelope 2 Decay", fmt(t["fdecay"])],
                    ["param", "Envelope 2 Sustain", "0.0"],
                    ["route", "Envelope 2:0", "Filter 1:0", fmt(t["fenv"])]]
    if t["lfo"] != "none" and t["lfodepth"] > 0.01:
        ops += [["param", "LFO 1 Frequency", fmt(t["lforate"])],
                ["param", "LFO 1 Wave Shape", "3.0"]]
        if t["lfo"] == "pitch":
            ops.append(["route", "LFO 1:0", "Source 1:2", fmt(0.6 * t["lfodepth"])])
        elif t["lfo"] == "cutoff":
            ops.append(["route", "LFO 1:0", "Filter 1:0", fmt(0.5 * t["lfodepth"])])
        else:
            ops.append(["route", "LFO 1:0", "Source 1:0", fmt(0.5 * t["lfodepth"])])
    slot = 1
    fx = (
        ("Chorus", t["chorus"], [("Chorus Dry / Wet", t["chorus"])]),
        ("SimpleDelay", t["delay"], [
            ("Simple Delay Left Wet", t["delay"]), ("Simple Delay Right Wet", t["delay"]),
            ("Delay Left Length", 0.05 + 0.45 * t["delaytime"]),
            ("Delay Right Length", 0.05 + 0.45 * t["delaytime"]),
            ("Simple Delay Left Feedback", 0.3), ("Simple Delay Right Feedback", 0.3)]),
        ("RoomReverb", t["reverb"], [("Room Reverb Dry / Wet", t["reverb"]),
                                     ("Room Reverb Size", t["reverbsize"])]),
    )
    for kind, mix, settings in fx:
        if mix > 0.01:
            ops.append(["effect", slot, kind])
            ops.append(["param", "Effect %d Enabled" % slot, "1.0"])
            for name, value in settings:
                ops.append(["param", "Effect %d %s" % (slot, name), fmt(value)])
            slot += 1
    return ops


class Renderer:
    """A pool of probe processes. render() is thread-safe."""

    def __init__(self, workers=8):
        os.makedirs(os.path.join(LAB, "scratch"), exist_ok=True)
        self.procs = queue.Queue()
        for index in range(workers):
            proc = subprocess.Popen([PROBE], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                    text=True, bufsize=1)
            self.procs.put((index, proc))
        self.count = 0
        self.lock = threading.Lock()

    def render(self, ops, notes, frames, save=None):
        index, proc = self.procs.get()
        try:
            out = os.path.join(LAB, "scratch", "r%d-%d.f32" % (os.getpid(), index))
            request = {"ops": ops, "notes": notes, "frames": int(frames), "out": out}
            if save:
                request["save"] = save
            proc.stdin.write(json.dumps(request) + "\n")
            proc.stdin.flush()
            reply = proc.stdout.readline().strip()
            if reply != "ok":
                raise RuntimeError(reply + " " + json.dumps(ops)[:400])
            audio = np.fromfile(out, dtype=np.float32).reshape(-1, 2).astype(np.float64)
        finally:
            self.procs.put((index, proc))
        with self.lock:
            self.count += 1
        return audio

    def render_many(self, jobs):
        """jobs: list of (ops, notes, frames). Returns audio in order."""
        results = [None] * len(jobs)
        errors = []
        work = queue.Queue()
        for item in enumerate(jobs):
            work.put(item)

        def run():
            while True:
                try:
                    i, (ops, notes, frames) = work.get_nowait()
                except queue.Empty:
                    return
                try:
                    results[i] = self.render(ops, notes, frames)
                except Exception as error:  # noqa: BLE001
                    errors.append(error)
                    results[i] = None

        threads = [threading.Thread(target=run) for _ in range(self.procs.qsize())]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
        if errors:
            raise errors[0]
        return results

    def close(self):
        while not self.procs.empty():
            _, proc = self.procs.get()
            proc.stdin.close()
            proc.wait()
            proc.stdout.close()


def render_theta(renderer, theta, notes, frames):
    return renderer.render(ops_from(theta), notes, frames)
