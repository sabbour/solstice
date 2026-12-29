"""PRISM synthesis research kit.

Builds presets from parameters on the init MPE baseline, renders them with the
native engine through solstice_prism_synth_probe, and computes the candidate
objectives. Factory presets are read only when explicitly requested. Audio stays in the local
work folder given by PRISM_LAB_DIR.
"""
import json
import os
import subprocess
import tempfile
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
FEATURE_VERSION = "stereo-logmel-128-v1"
FEATURE_FRAMES = 400
FEATURE_HOP = 480
FEATURE_WINDOW = 1200
FEATURE_BANDS = 128
MAX_FRAMES = 192000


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


def control_map():
    return {
        "continuous": [{"name": n, "low": lo, "high": hi, "blank": blank_theta()[n]}
                       for n, lo, hi in CONT],
        "switches": [{"name": n, "choices": choices, "blank": blank_theta()[n]}
                     for n, choices in DISC.items()],
    }


def active_controls(theta):
    active = set(CONT_NAMES)
    for name in ("noise", "chorus", "delay", "reverb"):
        if theta[name] == 0:
            active.discard(name)
    if theta["unison"] == 1:
        active.discard("detune")
    if theta["filter"] == "off":
        active.difference_update(("cutoff", "resonance", "fenv", "fdecay"))
    elif theta["fenv"] == 0:
        active.difference_update(("fenv", "fdecay"))
    if theta["lfo"] == "none":
        active.difference_update(("lforate", "lfodepth"))
    if theta["delay"] == 0:
        active.discard("delaytime")
    if theta["reverb"] == 0:
        active.discard("reverbsize")
    return sorted(active)


def encode_controls(theta):
    active = set(active_controls(theta))
    values = []
    for name, lo, hi in CONT:
        value = theta[name] if name in active else blank_theta()[name]
        values.append(2 * (value - lo) / (hi - lo) - 1)
    switches = []
    for name, choices in DISC.items():
        switches.extend(float(theta[name] == choice) for choice in choices)
    return np.asarray(values, dtype=np.float32), np.asarray(switches, dtype=np.float32)


def instrument(seed, index):
    rng = np.random.default_rng(np.random.SeedSequence([seed, index]))
    theta = blank_theta()
    theta.pop("blank")
    for name in ("wave", "unison", "filter"):
        theta[name] = DISC[name][rng.integers(len(DISC[name]))]
    theta["octave"] = 0

    def draw(name, minimum=None):
        lo, hi = next((lo, hi) for n, lo, hi in CONT if n == name)
        value = rng.uniform(lo if minimum is None else minimum, hi)
        while name == "fenv" and abs(value) <= .01:
            value = rng.uniform(lo, hi)
        return float(value)

    if theta["unison"] > 1:
        theta["detune"] = draw("detune")
    if rng.random() < .5:
        theta["noise"] = draw("noise", .02)
    if theta["filter"] != "off":
        theta["cutoff"] = draw("cutoff")
        theta["resonance"] = draw("resonance")
        if rng.random() < .5:
            theta["fenv"] = draw("fenv")
            theta["fdecay"] = draw("fdecay")
    for name in ("attack", "decay", "sustain", "release"):
        theta[name] = draw(name)
    destinations = ["pitch", "level"] + (["cutoff"] if theta["filter"] != "off" else [])
    if rng.random() < .5:
        theta["lfo"] = destinations[rng.integers(len(destinations))]
        theta["lforate"] = draw("lforate")
        theta["lfodepth"] = draw("lfodepth", .02)
    for name in ("chorus", "delay", "reverb"):
        if rng.random() < .5:
            theta[name] = draw(name, .02)
    if theta["delay"] > 0:
        theta["delaytime"] = draw("delaytime")
    if theta["reverb"] > 0:
        theta["reverbsize"] = draw("reverbsize")
    return theta


def phrase(seed, index, variant):
    rng = np.random.default_rng(np.random.SeedSequence([seed, index, variant]))
    base = int(rng.integers(36, 85))
    count = int(rng.integers(1, 7))
    starts = np.sort(rng.uniform(.02, 3.1, count))
    notes = []
    for i, start in enumerate(starts):
        if len(notes) >= count:
            break
        if i and start - starts[i - 1] < .08:
            start = starts[i - 1] + .08
        pitch = int(np.clip(base + rng.integers(-7, 8), 36, 84))
        end = min(start + float(rng.uniform(.15, 1.25)), 3.6)
        if i and start < notes[-1][2] and rng.random() < .4:
            pitch = min(84, max(36, notes[-1][0] + int(rng.choice([-7, -4, 3, 4, 7]))))
        notes.append([pitch, round(float(start), 6), round(float(end), 6)])
        if len(notes) < count - 1 and rng.random() < .25:
            chord = min(84, max(36, pitch + int(rng.choice([3, 4, 7]))))
            if chord != pitch:
                notes.append([chord, notes[-1][1], notes[-1][2]])
    return notes


def clip_frames(notes):
    end = max((n[2] for n in notes), default=0)
    return min(MAX_FRAMES, max(RATE, int(np.ceil((end + .4) * RATE / FEATURE_HOP) * FEATURE_HOP)))


def note_grid(notes):
    grid = np.zeros((FEATURE_FRAMES, 128), dtype=np.uint8)
    for pitch, start, end in notes:
        lo = max(0, int(np.ceil(start * RATE / FEATURE_HOP)))
        hi = min(FEATURE_FRAMES, int(np.ceil(end * RATE / FEATURE_HOP)))
        grid[lo:hi, int(pitch)] = 1
    return grid


def features(audio, notes):
    import objectives
    if audio.ndim != 2 or audio.shape[1] != 2 or not len(audio):
        raise ValueError("stereo audio required")
    if not np.isfinite(audio).all():
        raise ValueError("nonfinite audio")
    valid = min(len(audio), MAX_FRAMES)
    padded = np.zeros((MAX_FRAMES, 2), dtype=np.float64)
    padded[:valid] = audio[:valid]
    padded = np.pad(padded, ((600, 720), (0, 0)))
    idx = np.arange(FEATURE_WINDOW)[None, :] + FEATURE_HOP * np.arange(FEATURE_FRAMES)[:, None]
    window = np.hanning(FEATURE_WINDOW)
    bank = objectives.mel_bank(FEATURE_WINDOW, FEATURE_BANDS)
    bands = []
    for channel in range(2):
        spectrum = np.abs(np.fft.rfft(padded[idx, channel] * window, axis=1))
        bands.append(np.log(spectrum @ bank.T + 1e-5))
    return np.asarray(bands, dtype=np.float16), np.packbits(note_grid(notes), axis=1), valid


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

    def capabilities(self):
        index, proc = self.procs.get()
        try:
            proc.stdin.write(json.dumps({"capabilities": True}) + "\n")
            proc.stdin.flush()
            reply = proc.stdout.readline().strip()
            if not reply.startswith("ok "):
                return {}
            return json.loads(reply[3:])
        finally:
            self.procs.put((index, proc))

    def render(self, ops, notes, frames, save=None, preset=None, velocity=100, seed=None):
        index, proc = self.procs.get()
        out = None
        try:
            fd, out = tempfile.mkstemp(prefix=f"r{os.getpid()}-{index}-", suffix=".f32",
                                       dir=os.path.join(LAB, "scratch"))
            os.close(fd)
            request = {"ops": ops, "notes": notes, "frames": int(frames), "out": out,
                       "velocity": int(velocity)}
            if save:
                request["save"] = str(save)
            if preset:
                request["preset"] = str(preset)
            if seed is not None:
                request["seed"] = int(seed)
            proc.stdin.write(json.dumps(request) + "\n")
            proc.stdin.flush()
            reply = proc.stdout.readline().strip()
            if reply != "ok":
                raise RuntimeError(reply + " " + json.dumps(ops)[:400])
            audio = np.fromfile(out, dtype=np.float32).reshape(-1, 2).astype(np.float64)
        finally:
            if out is not None:
                try:
                    os.unlink(out)
                except FileNotFoundError:
                    pass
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


def render_preset(renderer, preset, notes, frames, velocity=100, ops=None, save=None):
    return renderer.render(ops or [], notes, frames, save=save, preset=preset, velocity=velocity)
