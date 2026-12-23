"""Known-answer targets built from parameters, not presets."""
import numpy as np
import lab

# Three short phrases with gaps and a release tail inside 3.5 s.
PHRASES = [
    [[57, 0.10, 0.80], [60, 0.90, 1.60], [64, 1.70, 2.40], [57, 2.50, 2.90]],
    [[45, 0.05, 0.45], [45, 0.55, 0.95], [52, 1.05, 1.45], [48, 1.55, 2.60]],
    [[69, 0.10, 1.40], [72, 1.50, 2.80]],
]
FRAMES = 168000

TARGETS = {
    "pad": dict(wave="sawtooth", unison=5, detune=0.3, filter="LP24", cutoff=0.55,
                resonance=0.2, attack=0.2, decay=0.3, sustain=0.8, release=0.3,
                chorus=0.4, reverb=0.3, reverbsize=0.5),
    "pluck": dict(wave="square", filter="LP12", cutoff=0.35, resonance=0.3, fenv=0.6,
                  fdecay=0.2, attack=0.0, decay=0.25, sustain=0.0, release=0.1,
                  delay=0.3, delaytime=0.5),
    "lead": dict(wave="sawtooth", filter="LP24", cutoff=0.7, resonance=0.4, attack=0.03,
                 decay=0.3, sustain=1.0, release=0.15, lfo="pitch", lforate=0.14,
                 lfodepth=0.3),
    "bass": dict(wave="pulse", octave=-1, filter="LP24", cutoff=0.4, resonance=0.25,
                 fenv=0.4, fdecay=0.2, attack=0.0, decay=0.2, sustain=0.6, release=0.05),
    "organ": dict(wave="triangle", noise=0.1, attack=0.01, decay=0.3, sustain=1.0,
                  release=0.08, lfo="level", lforate=0.15, lfodepth=0.4, reverb=0.4,
                  reverbsize=0.7),
}
TARGET_PHRASE = {"pad": 2, "pluck": 1, "lead": 2, "bass": 1, "organ": 0}

# The parameters that change each target's sound, so a sweep can show evidence.
ACTIVE = {
    "pad": ["detune", "cutoff", "resonance", "attack", "sustain", "release", "chorus",
            "reverb", "reverbsize", "noise", "decay"],
    "pluck": ["cutoff", "resonance", "fenv", "fdecay", "decay", "release", "delay",
              "delaytime", "noise"],
    "lead": ["cutoff", "resonance", "attack", "release", "lforate", "lfodepth", "noise"],
    "bass": ["cutoff", "resonance", "fenv", "fdecay", "decay", "sustain", "release"],
    "organ": ["noise", "attack", "release", "lforate", "lfodepth", "reverb", "reverbsize"],
}


def notes_for(name):
    return PHRASES[TARGET_PHRASE[name]]


def random_theta(rng):
    theta = lab.default_theta()
    for name, lo, hi in lab.CONT:
        theta[name] = float(rng.uniform(lo, hi))
    for name, choices in lab.DISC.items():
        theta[name] = choices[rng.integers(len(choices))]
    if rng.random() < 0.6:
        theta["octave"] = 0
    if rng.random() < 0.5:
        theta["noise"] = 0.0
    if theta["filter"] == "off" or rng.random() < 0.4:
        theta["fenv"] = 0.0
    if rng.random() < 0.4:
        theta["lfo"] = "none"
    for effect in ("chorus", "delay", "reverb"):
        if rng.random() < 0.6:
            theta[effect] = 0.0
    return theta


def random_notes(rng):
    notes = []
    time = float(rng.uniform(0.02, 0.3))
    base = int(rng.integers(36, 80))
    while time < 2.8 and len(notes) < 6:
        length = float(rng.uniform(0.15, 1.4))
        end = min(time + length, 3.0)
        pitch = int(np.clip(base + rng.integers(-7, 8), 24, 96))
        notes.append([pitch, round(time, 4), round(end, 4)])
        if rng.random() < 0.2:
            notes.append([min(pitch + int(rng.choice([3, 4, 7])), 100), round(time, 4), round(end, 4)])
        time = end + float(rng.uniform(0.0, 0.5))
    return notes


def simulate_separation(clean, bleed, seed=0):
    """Approximates stem artifacts: bleed, a smeared soft mask, and lost highs."""
    rng = np.random.default_rng(seed)
    n, hop = 2048, 512
    out = np.zeros_like(clean)
    window = np.hanning(n)
    norm = np.zeros(len(clean))
    mix = clean + 0.1 * bleed
    frames = 1 + (len(clean) - n) // hop
    freqs = np.fft.rfftfreq(n, 1 / 48000)
    tilt = np.where(freqs > 11000, 10 ** (-12 / 20), 1.0)
    for ch in range(2):
        for f in range(frames):
            s = f * hop
            spec = np.fft.rfft(mix[s:s + n, ch] * window)
            mask = np.clip(rng.normal(0.85, 0.2, len(spec)), 0.2, 1.0)
            mask = np.convolve(mask, np.ones(5) / 5, mode="same")
            out[s:s + n, ch] += np.fft.irfft(spec * mask * tilt) * window
            if ch == 0:
                norm[s:s + n] += window ** 2
    return out / np.maximum(norm, 1e-3)[:, None]
