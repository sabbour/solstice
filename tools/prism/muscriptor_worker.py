"""Download the pinned checkpoint and transcribe one local PRISM clip."""

from contextlib import redirect_stdout
import ctypes
from functools import partial
import hashlib
import json
import math
import os
from pathlib import Path
import sys
import time
import urllib.error
import urllib.request
from urllib.parse import urlsplit


MODELS = {
    "small": ("8c127f603b807520fa465c838e9bfee8a91ada4e", 411888600,
              "bbd482c786b895cf7d8f44185073d951adae2ebb8a66f82ca84cd1f84569549c",
              dict(dim=768, num_heads=12, num_layers=14, card=1393)),
    "medium": ("f32236969308476e01fd3aae67357de5feb05a2d", 1228144472,
               "ac80adbdf85d87231735fd948af7013441c0afced316c4e9067fd5d8a7fb97ec",
               dict(dim=1024, num_heads=16, num_layers=24, card=1395)),
    "large": ("8809fdfbed2affa7ade94a7059e746e3880720e7", 5465642136,
              "ac4eb6ea87dfc26b6ca6b954c6b967ab87ad4c7d08e078b25214f13ed051f397",
              dict(dim=1536, num_heads=24, num_layers=48, card=1395)),
}


def read_token():
    if sys.platform != "win32":
        data_home = Path(os.environ.get("XDG_DATA_HOME") or (Path.home() / ".local" / "share"))
        candidates = [
            data_home / "Solstice" / "prism" / "hf-token",
            Path.home() / ".cache" / "huggingface" / "token",
        ]
        for path in candidates:
            try:
                if path.is_file():
                    token = path.read_text(encoding="ascii").strip()
                    if token:
                        return token
            except OSError:
                pass
        return os.environ.get("HF_TOKEN", "").strip()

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


def verified(path, size, digest):
    if not path.is_file() or path.stat().st_size != size:
        return False
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest() == digest


def progress(message):
    print("PRISM", message, file=sys.stderr, flush=True)


def prepare(weights, offline, variant="large"):
    revision, size, digest, architecture = MODELS[variant]
    if weights.is_file():
        progress("verify")
    if not verified(weights, size, digest):
        if offline:
            raise SystemExit(3)
        token = read_token()
        if not token:
            raise SystemExit(2)
        weights.parent.mkdir(parents=True, exist_ok=True)
        partial = weights.with_suffix(".partial")
        offset = partial.stat().st_size if partial.is_file() else 0
        if offset >= size:
            offset = 0
        request = urllib.request.Request(
            f"https://huggingface.co/MuScriptor/muscriptor-{variant}/resolve/{revision}/model.safetensors")
        request.add_unredirected_header("Authorization", "Bearer " + token)
        if offset:
            request.add_header("Range", f"bytes={offset}-")
        opener = urllib.request.build_opener(OfficialRedirect())
        progress(f"downloading {offset} {size}")
        with opener.open(request, timeout=45) as response:
            if response.status == 206:
                if not response.headers.get("Content-Range", "").startswith(f"bytes {offset}-"):
                    partial.unlink(missing_ok=True)
                    raise SystemExit(3)
            else:
                offset = 0
            with partial.open("ab" if offset else "wb") as stream:
                progress(f"downloading {offset} {size}")
                last = time.monotonic()
                while block := response.read(256 * 1024):
                    offset += len(block)
                    if offset > size:
                        raise SystemExit(3)
                    stream.write(block)
                    now = time.monotonic()
                    if now - last >= 1.0 or offset == size:
                        progress(f"downloading {offset} {size}")
                        last = now
        progress("verify")
        if not verified(partial, size, digest):
            if offset == size:
                partial.unlink(missing_ok=True)
            raise SystemExit(3)
        partial.replace(weights)
    config = weights.with_name("config.json")
    contents = json.dumps(dict(model_type="muscriptor", variant=variant, **architecture)).encode()
    if not config.exists() or config.read_bytes() != contents:
        staged = config.with_suffix(".partial")
        staged.write_bytes(contents)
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


def load_model(weights):
    import sysconfig
    from muscriptor import transcription_model

    if sysconfig.get_platform() != "win-arm64":
        return transcription_model.TranscriptionModel.load_model(weights, device="cpu")
    # The ARM64 torch runtime can exit while slicing a mapped checkpoint.
    # MuScriptor imports load_file directly and does not expose its backend option.
    load_file = transcription_model.load_file
    try:
        transcription_model.load_file = partial(load_file, backend="pread")
        return transcription_model.TranscriptionModel.load_model(weights, device="cpu")
    finally:
        transcription_model.load_file = load_file


def transcribe(weights, stem):
    os.environ["HF_HUB_OFFLINE"] = "1"
    import numpy as np
    from scipy.io import wavfile
    from scipy.signal import resample_poly
    import torch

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
    model = load_model(weights)
    with torch.inference_mode():
        events = model.transcribe((signal, 16000), cfg_coef=1.0, no_eos_is_ok=False)
        return notes(events, len(samples) / rate)


def main(args):
    weights, stem = map(Path, args[:2])
    try:
        prepare(weights, args[2] == "offline", args[3] if len(args) > 3 else "large")
    except urllib.error.HTTPError as error:
        raise SystemExit(2 if error.code in (401, 403) else 3) from None
    except MemoryError:
        raise SystemExit(4) from None
    except Exception:
        raise SystemExit(3) from None
    # MuScriptor prints timing details. Reserve stdout for the native JSON reader.
    progress("infer")
    try:
        with redirect_stdout(sys.stderr):
            result = transcribe(weights, stem)
    except MemoryError:
        raise SystemExit(4) from None
    except (RuntimeError, OSError) as error:
        # PyTorch reports CPU allocation failures as RuntimeError.
        if getattr(error, "winerror", None) in (8, 14, 1455) or any(
                marker in str(error).lower() for marker in ("not enough memory", "out of memory", "bad allocation",
                                                           "can't allocate memory", "cannot allocate memory")):
            raise SystemExit(4) from None
        raise
    print(json.dumps(result, allow_nan=False))


if __name__ == "__main__":
    main(sys.argv[1:])
