"""Download the pinned checkpoint and transcribe one local PRISM clip."""

from contextlib import redirect_stdout
import ctypes
import hashlib
import json
import math
import os
from pathlib import Path
import sys
import urllib.error
import urllib.request
from urllib.parse import urlsplit


REVISION = "8c127f603b807520fa465c838e9bfee8a91ada4e"
CHECKPOINT = f"https://huggingface.co/MuScriptor/muscriptor-small/resolve/{REVISION}/model.safetensors"
SHA256 = "bbd482c786b895cf7d8f44185073d951adae2ebb8a66f82ca84cd1f84569549c"
SIZE = 411888600
CONFIG = dict(model_type="muscriptor", variant="small", dim=768, num_heads=12, num_layers=14, card=1393)


def read_token():
    # The credential never crosses a process boundary in arguments or the environment.
    class Credential(ctypes.Structure):
        _fields_ = [("flags", ctypes.c_ulong), ("type", ctypes.c_ulong),
                    ("target", ctypes.c_void_p), ("comment", ctypes.c_void_p),
                    ("written", ctypes.c_ulong * 2), ("size", ctypes.c_ulong),
                    ("blob", ctypes.c_void_p)]

    store = ctypes.windll.advapi32
    record = ctypes.POINTER(Credential)()
    if not store.CredReadW("Solstice.PRISM.HuggingFace", 1, 0, ctypes.byref(record)):
        return ""
    try:
        return ctypes.string_at(record.contents.blob, record.contents.size).decode("ascii")
    finally:
        store.CredFree(record)


class OfficialRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        target = urlsplit(newurl)
        host = target.hostname or ""
        if target.scheme != "https" or not (host == "huggingface.co" or host.endswith((".huggingface.co", ".hf.co"))):
            raise ValueError("Unexpected download destination")
        # urllib omits headers set with add_unredirected_header on the next request.
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def verified(path):
    if not path.is_file() or path.stat().st_size != SIZE:
        return False
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest() == SHA256


def prepare(weights, offline):
    if not verified(weights):
        if offline:
            raise SystemExit(3)
        token = read_token()
        if not token:
            raise SystemExit(2)
        weights.parent.mkdir(parents=True, exist_ok=True)
        partial = weights.with_suffix(".partial")
        offset = partial.stat().st_size if partial.is_file() else 0
        if offset >= SIZE:
            offset = 0
        request = urllib.request.Request(CHECKPOINT)
        request.add_unredirected_header("Authorization", "Bearer " + token)
        if offset:
            request.add_header("Range", f"bytes={offset}-")
        opener = urllib.request.build_opener(OfficialRedirect())
        with opener.open(request, timeout=45) as response:
            if response.status == 206:
                if not response.headers.get("Content-Range", "").startswith(f"bytes {offset}-"):
                    partial.unlink(missing_ok=True)
                    raise SystemExit(3)
            else:
                offset = 0
            with partial.open("ab" if offset else "wb") as stream:
                while block := response.read(256 * 1024):
                    offset += len(block)
                    if offset > SIZE:
                        raise SystemExit(3)
                    stream.write(block)
        if not verified(partial):
            if offset == SIZE:
                partial.unlink(missing_ok=True)
            raise SystemExit(3)
        partial.replace(weights)
    config = weights.with_name("config.json")
    if not config.exists() or config.read_bytes() != json.dumps(CONFIG).encode():
        staged = config.with_suffix(".partial")
        staged.write_text(json.dumps(CONFIG), encoding="ascii")
        staged.replace(config)


def notes(events, duration):
    starts = {}
    result = set()
    for event in events:
        if hasattr(event, "start_time"):
            starts[event.index] = event
        elif hasattr(event, "start_event_index"):
            start = starts.pop(event.start_event_index)
            if start.instrument == "drums":
                continue
            onset, end = float(start.start_time), float(event.end_time)
            pitch = int(start.pitch)
            if not (0 <= pitch <= 127 and math.isfinite(end) and 0 <= onset <= end):
                raise ValueError("Invalid event")
            if onset < min(end, duration):
                result.add((onset, min(end, duration), pitch))
    if starts:
        raise ValueError("Incomplete events")
    return sorted(result)


def transcribe(weights, stem):
    os.environ["HF_HUB_OFFLINE"] = "1"
    import numpy as np
    from scipy.io import wavfile
    from scipy.signal import resample_poly
    import torch
    from muscriptor import TranscriptionModel

    rate, samples = wavfile.read(stem)
    if samples.dtype == np.uint8:
        samples = (samples.astype(np.float32) - 128) / 128
    elif np.issubdtype(samples.dtype, np.integer):
        samples = samples.astype(np.float32) / (np.iinfo(samples.dtype).max + 1)
    if samples.ndim == 2:
        samples = samples.mean(axis=1)
    if not np.isfinite(samples).all():
        raise ValueError("Invalid audio")
    divisor = math.gcd(16000, rate)
    mono = resample_poly(samples, 16000 // divisor, rate // divisor)
    signal = torch.from_numpy(np.ascontiguousarray(mono, dtype=np.float32)).unsqueeze(0)
    torch.set_num_threads(min(6, os.cpu_count() or 1))
    model = TranscriptionModel.load_model(weights, device="cpu")
    with torch.inference_mode():
        events = model.transcribe((signal, 16000), cfg_coef=1.0, no_eos_is_ok=False)
        return notes(events, len(samples) / rate)


if __name__ == "__main__":
    weights, stem = map(Path, sys.argv[1:3])
    try:
        prepare(weights, sys.argv[3] == "offline")
    except urllib.error.HTTPError as error:
        raise SystemExit(2 if error.code in (401, 403) else 3) from None
    except Exception:
        raise SystemExit(3) from None
    # MuScriptor prints timing details. Reserve stdout for the native JSON reader.
    with redirect_stdout(sys.stderr):
        result = transcribe(weights, stem)
    print(json.dumps(result, allow_nan=False))
