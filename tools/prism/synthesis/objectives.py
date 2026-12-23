"""Candidate objectives for PRISM synthesis research.

Each loss takes reference and candidate audio as (frames, 2) float arrays at
48 kHz and the notes as (midi, start, end) triples. Lower is better.
"""
import numpy as np
from scipy import signal

RATE = 48000
_cache = {}


def _hann(n):
    key = ("hann", n)
    if key not in _cache:
        _cache[key] = 0.5 - 0.5 * np.cos(2 * np.pi * np.arange(n) / (n - 1))
    return _cache[key]


# --- The current PRISM objective (port of scorePrismAudio) -------------------

def current_loss(ref, cand):
    spectral = 0.0
    frames = ref.shape[0]
    for order in (9, 10, 11):
        size = 1 << order
        available = (frames + size - 1) // size
        measured = min(available, 4)
        total, count = 0.0, 0
        for w in range(measured):
            index = 0 if measured == 1 else w * (available - 1) // (measured - 1)
            start = index * size
            for ch in range(2):
                a = np.zeros(size)
                b = np.zeros(size)
                seg = ref[start:start + size, ch]
                a[:len(seg)] = seg
                seg = cand[start:start + size, ch]
                b[:len(seg)] = seg
                A = np.abs(np.fft.rfft(a * _hann(size)))
                B = np.abs(np.fft.rfft(b * _hann(size)))
                power = max((A * A).sum(), (B * B).sum(), 1e-20)
                total += np.sqrt(((A - B) ** 2).sum() / power)
                count += 1
        spectral += total / max(count, 1)
    spectral /= 3
    env = 0.0
    n = 0
    for start in range(0, frames, 512):
        x = ref[start:start + 512]
        y = cand[start:start + 512]
        rx = np.sqrt((x * x).mean())
        ry = np.sqrt((y * y).mean())
        env += abs(rx - ry) / max(rx, ry, 1e-8)
        n += 1
    return 0.75 * spectral + 0.25 * env / n


_gain = {}


def gain_align(ref, cand, limit_db=24.0):
    """Scales cand to the reference RMS, within +/- limit_db."""
    key = (id(ref), id(cand), float(cand[::997].sum()))
    if key in _gain:
        return _gain[key]
    if len(_gain) > 64:
        _gain.clear()
    _gain[key] = _gain_align(ref, cand, limit_db)
    return _gain[key]


def _gain_align(ref, cand, limit_db):
    rr = np.sqrt((ref ** 2).mean()) + 1e-12
    rc = np.sqrt((cand ** 2).mean()) + 1e-12
    gain = np.clip(rr / rc, 10 ** (-limit_db / 20), 10 ** (limit_db / 20))
    return cand * gain


_memo = {}


def memo(fn):
    """Caches results for live arrays by identity. Callers keep arrays alive."""
    def wrapped(x, *args, **kwargs):
        key = (fn.__name__, id(x), x.shape, float(x[::997].sum()), repr(args), repr(kwargs))
        if key not in _memo:
            if len(_memo) > 256:
                _memo.clear()
            _memo[key] = fn(x, *args, **kwargs)
        return _memo[key]
    return wrapped


# --- Shared STFT and mel helpers ----------------------------------------------

def stft(x, n, hop):
    frames = 1 + max(0, (len(x) - n)) // hop
    idx = np.arange(n)[None, :] + hop * np.arange(frames)[:, None]
    return np.abs(np.fft.rfft(x[idx] * _hann(n), axis=1))


def mel_bank(n, bands):
    key = ("mel", n, bands)
    if key in _cache:
        return _cache[key]
    def hz2mel(f):
        return 2595 * np.log10(1 + f / 700.0)
    def mel2hz(m):
        return 700 * (10 ** (m / 2595.0) - 1)
    edges = mel2hz(np.linspace(hz2mel(30), hz2mel(16000), bands + 2))
    freqs = np.fft.rfftfreq(n, 1 / RATE)
    bank = np.zeros((bands, len(freqs)))
    for b in range(bands):
        lo, mid, hi = edges[b], edges[b + 1], edges[b + 2]
        up = (freqs - lo) / max(mid - lo, 1e-9)
        down = (hi - freqs) / max(hi - mid, 1e-9)
        bank[b] = np.maximum(0, np.minimum(up, down))
    # Low bands of a short FFT can be empty, so each band keeps its nearest bin.
    for b in range(bands):
        if bank[b].sum() == 0:
            bank[b, np.argmin(abs(freqs - edges[b + 1]))] = 1.0
    _cache[key] = bank
    return bank


@memo
def mid_side(x):
    return 0.5 * (x[:, 0] + x[:, 1]), 0.5 * (x[:, 0] - x[:, 1])


@memo
def logmel(x, n, bands):
    return np.log(stft(x, n, n // 4) @ mel_bank(n, bands).T + 1e-5)


def mel_loss(ref, cand):
    """All-frame multi-resolution log-mel L1 on mid and side."""
    cand = gain_align(ref, cand)
    total = 0.0
    rm, rs = mid_side(ref)
    cm, cs = mid_side(cand)
    for n, bands in ((256, 32), (1024, 64), (4096, 96)):
        total += np.abs(logmel(rm, n, bands) - logmel(cm, n, bands)).mean()
        total += 0.5 * np.abs(logmel(rs, n, bands) - logmel(cs, n, bands)).mean()
    return total / 3


# --- Pitch-aligned harmonic amplitudes ----------------------------------------

@memo
def harmonic_track(x, notes, n=4096, hop=480, count=24):
    """Returns (frames, notes, harmonics) dB amplitudes and peak cents offsets."""
    mag = stft(x, n, hop)
    freqs = np.fft.rfftfreq(n, 1 / RATE)
    times = (np.arange(mag.shape[0]) * hop + n / 2) / RATE
    amps = np.full((mag.shape[0], len(notes), count), -120.0)
    cents = np.full((mag.shape[0], len(notes)), np.nan)
    floor = 20 * np.log10(mag.max() + 1e-12)
    for j, (midi, start, end) in enumerate(notes):
        f0 = 440.0 * 2 ** ((midi - 69) / 12.0)
        active = (times >= start + 0.03) & (times < end)
        if not active.any():
            continue
        for k in range(1, count + 1):
            f = k * f0
            if f > 18000:
                break
            lo = np.searchsorted(freqs, f * 2 ** (-0.6 / 12))
            hi = max(np.searchsorted(freqs, f * 2 ** (0.6 / 12)), lo + 1)
            seg = mag[active, lo:hi + 1]
            amps[active, j, k - 1] = 20 * np.log10(seg.max(axis=1) + 1e-12) - floor
            if k == 1:
                peak = lo + seg.argmax(axis=1)
                cents[active, j] = 1200 * np.log2(np.maximum(freqs[peak], 1) / f0)
    return np.maximum(amps, -80.0), cents, times


def harm_loss(ref, cand, notes):
    """Pitch-aligned harmonic amplitude error over time, in dB / 80."""
    cand = gain_align(ref, cand)
    rm, _ = mid_side(ref)
    cm, _ = mid_side(cand)
    ra, _, _ = harmonic_track(rm, notes)
    ca, _, _ = harmonic_track(cm, notes)
    mask = ra > -79.9
    mask |= ca > -79.9
    if not mask.any():
        return 0.0
    return float(np.abs(ra - ca)[mask].mean() / 80.0)


# --- Envelope and modulation features -----------------------------------------

def envelope_db(x, hop=240):
    frames = len(x) // hop
    e = (x[:frames * hop] ** 2).reshape(frames, hop).mean(axis=1)
    return 10 * np.log10(e + 1e-10)


def mod_spectrum(track, hop_seconds):
    track = track - np.convolve(track, np.ones(41) / 41, mode="same")
    spectrum = np.abs(np.fft.rfft(track * np.hanning(len(track))))
    freqs = np.fft.rfftfreq(len(track), hop_seconds)
    band = (freqs >= 0.5) & (freqs <= 20)
    return np.log(spectrum[band] + 1e-3)


@memo
def band_envelopes(x, n=1024, hop=240):
    mag = stft(x, n, hop) ** 2
    freqs = np.fft.rfftfreq(n, 1 / RATE)
    edges = [0, 300, 1200, 4000, 24000]
    return [10 * np.log10(mag[:, (freqs >= a) & (freqs < b)].sum(axis=1) + 1e-10)
            for a, b in zip(edges[:-1], edges[1:])]


def envmod_loss(ref, cand, notes):
    """Band envelopes in dB, amplitude and pitch modulation spectra, stereo width."""
    cand = gain_align(ref, cand)
    rm, rs = mid_side(ref)
    cm, cs = mid_side(cand)
    loss = 0.0
    top = max(envelope_db(rm).max(), envelope_db(cm).max())
    for a, b in zip(band_envelopes(rm), band_envelopes(cm)):
        a = np.maximum(a, top - 60)
        b = np.maximum(b, top - 60)
        loss += np.abs(a - b).mean() / 60.0 / 4
        loss += 0.25 * np.abs(mod_spectrum(a, 0.005) - mod_spectrum(b, 0.005)).mean() / 4
    _, rc, _ = harmonic_track(rm, notes)
    _, cc, _ = harmonic_track(cm, notes)
    pitch = 0.0
    for j in range(rc.shape[1]):
        ok = ~np.isnan(rc[:, j]) & ~np.isnan(cc[:, j])
        if ok.sum() > 16:
            pitch += np.abs(np.std(rc[ok, j]) - np.std(cc[ok, j])) / 50.0
    loss += pitch / max(rc.shape[1], 1)
    width_r = envelope_db(rs) - envelope_db(rm)
    width_c = envelope_db(cs) - envelope_db(cm)
    on = envelope_db(rm) > top - 40
    if on.any():
        loss += 0.5 * np.abs(np.maximum(width_r[on], -40) - np.maximum(width_c[on], -40)).mean() / 40
    return float(loss)


def combined_loss(ref, cand, notes):
    return mel_loss(ref, cand) / 2.0 + harm_loss(ref, cand, notes) + envmod_loss(ref, cand, notes)


def _onset(x):
    x = np.mean(x * x, axis=1)
    x = np.convolve(x, np.ones(480) / 480, mode="same")
    peak = x.max()
    if peak <= 1e-14:
        return 0
    return int(np.flatnonzero(x > peak * 0.03)[0])


def align(ref, cand, max_ms=30):
    """Fits one gain and onset offset per clip. Exposed edges stay silent."""
    if not np.isfinite(ref).all() or not np.isfinite(cand).all():
        raise ValueError("nonfinite audio")
    if len(ref) != len(cand) or len(ref) == 0:
        raise ValueError("different audio lengths")
    if np.max(np.abs(ref)) <= 1e-8:
        raise ValueError("silent reference")
    offset = int(np.clip(_onset(ref) - _onset(cand), -RATE * max_ms / 1000,
                         RATE * max_ms / 1000))
    aligned = np.zeros_like(cand)
    if offset > 0:
        aligned[offset:] = cand[:-offset]
    elif offset < 0:
        aligned[:offset] = cand[-offset:]
    else:
        aligned[:] = cand
    active = np.mean(ref * ref, axis=1) > np.max(np.mean(ref * ref, axis=1)) * 0.001
    if not active.any():
        active[:] = True
    rr = np.mean(ref[active] ** 2)
    rc = np.mean(aligned[active] ** 2)
    gain = np.sqrt(rr / max(rc, 1e-24))
    gain = np.clip(gain, 10 ** (-24 / 20), 10 ** (24 / 20))
    return aligned * gain, float(gain), offset / RATE


def _ratio(a, b):
    return float(np.sum(np.abs(a - b)) / max(np.sum(np.abs(a) + np.abs(b)), 1e-12))


@memo
def auditory(ref):
    x = ref.mean(axis=1)
    if np.max(np.abs(x)) <= 1e-8:
        return np.zeros((32, (len(x) + 479) // 480)), np.zeros(30)
    erb = 21.4 * np.log10(1 + 4.37 * np.array([50, 16000]) / 1000)
    centers = (10 ** (np.linspace(erb[0], erb[1], 32) / 21.4) - 1) * 1000 / 4.37
    bands = []
    for center in centers:
        bandwidth = 24.7 * (4.37 * center / 1000 + 1) * 1.019
        pole = np.exp((-np.pi * bandwidth + 2j * np.pi * center) / RATE)
        y = x.astype(complex)
        for _ in range(4):
            y = signal.lfilter([1], [1, -pole], y)
        y = y.real * abs(1 - pole * np.exp(-2j * np.pi * center / RATE)) ** 4
        frames = len(y) // 480
        power = (y[:frames * 480] ** 2).reshape(frames, 480).mean(axis=1)
        if len(y) % 480:
            power = np.append(power, (y[frames * 480:] ** 2).mean())
        bands.append(np.sqrt(power))
    ac = np.array([np.sum(x[lag:] * x[:-lag]) for lag in range(48, 1441, 48)])
    ac /= max(np.sum(x * x), 1e-12)
    return np.array(bands), ac


def auditory_distance(ref, cand):
    ra, rc = auditory(ref)
    ca, cc = auditory(cand)
    # Aperiodic broadband noise cannot explain a pitched reference.
    if np.max(np.abs(rc)) > 0.1 and np.max(np.abs(cc)) < 0.02:
        return 1.0
    return float(np.clip((_ratio(ra, ca) + _ratio(rc, cc)) / 2, 0, 1))


def fit_loss(reference, audio, notes):
    aligned, _, _ = align(reference, audio)
    return float(np.clip(combined_loss(reference, aligned, notes) / 4.5, 0, 1))


def evaluate(reference, audio, notes):
    """The page score, gain, offset and separate held-out distance."""
    aligned, gain, offset = align(reference, audio)
    distance = auditory_distance(reference, aligned)
    fit = float(np.clip(combined_loss(reference, aligned, notes) / 4.5, 0, 1))
    return {"loss": fit, "score": int(np.floor(100 * (1 - fit))),
            "gain": gain, "offset": offset, "distance": distance}


OBJECTIVES = {
    "current": lambda r, c, n: current_loss(r, c),
    "current_gain": lambda r, c, n: current_loss(r, gain_align(r, c)),
    "logmel": lambda r, c, n: mel_loss(r, c),
    "harmonic": harm_loss,
    "envmod": envmod_loss,
    "combined": combined_loss,
    "fit": fit_loss,
}
