"""Run the trained PRISM matcher on local listening references; audio stays outside Git."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from functools import lru_cache

import numpy as np
from scipy.io import wavfile

import factory_dataset as data
import lab
import objectives as ob
import settings


TARGETS = ("C1-intro-swell-other", "C3-chorus-synth-deformer-keys",
           "C5-breakdown-no-drums-deformer-keys", "C6-outro-synth-deformer-keys",
           "BL2-verse-arp-other", "ETS2-verse-synth-other", "OP42-first-theme-other",
           "OP43-counter-theme-other", "VQ1-intro-chords-other", "VQ2-main-theme-other",
           "VQ4-late-build-other", "NC4-chorus-lead-other")


def read_audio(path):
    rate, audio = wavfile.read(path)
    if rate != lab.RATE:
        raise ValueError("reference rate must be 48000: " + str(path))
    if np.issubdtype(audio.dtype, np.integer):
        audio = audio.astype(np.float64) / max(abs(np.iinfo(audio.dtype).min), np.iinfo(audio.dtype).max)
    if audio.ndim == 1:
        audio = np.column_stack((audio, audio))
    return np.asarray(audio, dtype=np.float64)


def write_audio(path, audio):
    path = str(path)
    if np.max(np.abs(audio)) > .98:
        level = np.sqrt(np.mean(audio ** 2))
        if level > 0:
            lo, hi = 1e-6, np.max(np.abs(audio)) * 100
            for _ in range(50):
                knee = (lo + hi) / 2
                soft = np.tanh(audio / knee)
                if np.max(np.abs(soft)) / np.sqrt(np.mean(soft ** 2)) > .98 / level:
                    lo = knee
                else:
                    hi = knee
            audio = np.tanh(audio / hi)
            audio *= level / np.sqrt(np.mean(audio ** 2))
    wavfile.write(path, lab.RATE, np.asarray(audio * 32767, dtype="<i2"))


def publish_preset(path, source, target, mode):
    path, source = Path(path), Path(source)
    original = source.read_bytes()
    version = re.search(rb'<EQUATOR_PRESET\b[^>]*\bversion="([^"]+)"', original)
    if not version:
        raise ValueError("source preset version missing: " + str(source))
    saved = path.read_bytes()
    root = re.search(rb'<EQUATOR_PRESET\b[^>]*>', saved)
    if not root:
        raise ValueError("saved preset root missing: " + str(path))
    ident = hashlib.sha256(("prism-listening:" + target + ":" + mode).encode()).hexdigest()[:32].encode()
    header = re.sub(rb'\bversion="[^"]+"', b'version="' + version.group(1) + b'"', root.group())
    header = re.sub(rb'\buuid="[^"]+"', b'uuid="' + ident + b'"', header)
    path.write_bytes(saved[:root.start()] + header + saved[root.end():])


def match_level(reference, audio):
    ref = np.sqrt(np.mean(reference ** 2))
    candidate = np.sqrt(np.mean(audio ** 2))
    if ref <= 1e-10 or candidate <= 1e-10:
        return audio
    return audio * (ref / candidate)


def notes_from_native(probe, manifest, cache, target, path, frames):
    if not Path(manifest).exists():
        raise ValueError("Basic Pitch manifest not found: " + str(manifest))
    source = "listening-" + target
    folder = Path(cache) / "sources" / source
    folder.mkdir(parents=True, exist_ok=True)
    local = folder / "stem.wav"
    if not local.exists() or local.read_bytes() != Path(path).read_bytes():
        shutil.copyfile(path, local)
    request = dict(stem=str(local), stemId="stem", source=source, start=0, end=frames,
                   cache=str(cache), manifest=str(manifest))
    probe.stdin.write(json.dumps(request) + "\n")
    probe.stdin.flush()
    reply = probe.stdout.readline().strip()
    if not reply.startswith("ok "):
        raise ValueError("Basic Pitch: " + reply)
    notes = []
    for pitch, start, end in sorted(json.loads(reply[3:]), key=lambda n: (n[1], n[0])):
        if end - start < .08:
            continue
        if notes and notes[-1][0] == pitch and start <= notes[-1][2] + .02:
            notes[-1][2] = max(notes[-1][2], end)
        else:
            notes.append([int(pitch), round(start, 4), round(end, 4)])
    return sorted(notes, key=lambda n: n[1])


def candidate_notes(root, target):
    for path in Path(root).rglob("candidates.json"):
        content = json.loads(path.read_text(encoding="utf-8"))
        for row in content if isinstance(content, list) else content.get("candidates", []):
            if row.get("id") == target:
                return row.get("notes", [])
    return []


def reference_paths(root):
    return {path.stem: path for path in Path(root).rglob("*.wav")}


def library(paths, labels):
    hashes = {hashlib.sha256(path.read_bytes()).hexdigest(): path for path in paths}
    names = {}
    for path in paths:
        names.setdefault(path.stem.casefold(), []).append(path)
    out = {}
    for ident, row in labels["presets"].items():
        if row["sha256"] in hashes:
            out[int(ident)] = hashes[row["sha256"]]
        elif row["name"] and row["name"].casefold() in names:
            options = names[row["name"].casefold()]
            out[int(ident)] = options[0]
    return out


def asset_catalog(root):
    out = {}
    for kind, items in data.assets(root).items():
        out[kind] = {ident: name for ident, name in items}
    return out


def masks(fields, text="", controls=None):
    controls = data.BASE_FIELDS if controls is None else controls
    active = settings.active(fields, text)
    controls = [active.get(field, False) for field in controls]
    slots = []
    for slot in range(1, 7):
        kind = fields.get("Source %d Type" % slot)
        if float(fields.get("Source %d Enabled" % slot, "0")) > 0 and kind is not None and float(kind) in (0, 1):
            slots.append(slot)
    return controls, slots


def predict(session, feature, grid, presets):
    feature = np.asarray(feature, dtype=np.float32)[None]
    grid = np.unpackbits(grid, axis=1).astype(np.float32)[None]
    values = session.run(["class_logits"], {"features": feature, "notes": grid,
                         "proposed_class": np.asarray([0], dtype=np.int64)})[0][0]
    ranked = sorted((i for i in presets if i < len(values)), key=lambda i: -values[i])
    return [(i, float(values[i])) for i in ranked[:4]], (feature, grid)


def prediction(session, inputs, ident, fields, catalog, labels, text=""):
    outputs = session.run(None, dict(features=inputs[0], notes=inputs[1],
                                     proposed_class=np.asarray([ident], dtype=np.int64)))
    _, slot_logits, asset_logits, edits = outputs[:4]
    available, slots = masks(fields, text, controls=labels["controls"])
    slot_logits = slot_logits[0].copy()
    for slot in range(1, 7):
        if slot not in slots:
            slot_logits[slot] = -np.inf
    slot = int(np.argmax(slot_logits))
    asset = None
    if slot:
        kind = fields.get("Source %d Type" % slot)
        kind = "wavetable" if kind is not None and float(kind) == 0 else "sampler"
        choices = [(float(asset_logits[0, labels["assets"]["keep"]]), "keep", None, None)]
        for key, index in labels["assets"].items():
            if not key.startswith(kind + ":"):
                continue
            ident = key.split(":", 1)[1]
            if ident in catalog[kind]:
                choices.append((float(asset_logits[0, index]), kind, ident, catalog[kind][ident]))
        _, choice, ident, name = max(choices, key=lambda row: row[0])
        if choice != "keep":
            asset = [slot, choice, ident, name]
    choices = {}
    if len(outputs) > 4:
        active = settings.active(fields, text)
        for i, (field, options) in enumerate(settings.CATEGORICAL.items()):
            if field in labels.get("categorical", {}) and active.get(field, False):
                choice = int(np.argmax(outputs[4][0, i, :len(options)]))
                choices[field] = options[choice]
    return dict(slot=slot, asset=asset, controls=labels["controls"], choices=choices,
                edits={field: float(value) for field, value, active
                       in zip(labels["controls"], edits[0], available) if active})


def ops_for(fields, prediction, values=None, text=""):
    values = prediction["edits"] if values is None else values
    ops = []
    asset = prediction.get("asset")
    if asset:
        slot, kind, ident, name = asset
        if kind == "wavetable":
            ops.append(["wavetable", slot, ident])
        else:
            ops.append(["sampler", slot, ident, name])
    for field, delta in values.items():
        if field not in fields and field not in data.FIELDS:
            continue
        old = settings.value(field, fields, text)
        low, high = settings.bounds(field)
        new = float(np.clip(old + delta, low, high))
        if abs(new - old) > 1e-8:
            if field in data.BASE_FIELDS:
                ops.append(["param", field, "%.7f" % new])
            else:
                ops.extend(settings.native(field, new, fields, text))
    for field, value in prediction.get("choices", {}).items():
        old = settings.value(field, fields, "")
        old = 1 + round(old * 4) if field.endswith("Unison") else round(old)
        if old != value:
            ops.extend(settings.native(field, value, fields, text))
    return ops


def describe(fields, prediction, values=None):
    values = prediction["edits"] if values is None else values
    items = []
    asset = prediction.get("asset")
    if asset:
        slot, kind, ident, name = asset
        items.append("Source %d %s: %s (%s)" % (slot, kind, name, ident))
    for field in prediction.get("controls", data.BASE_FIELDS):
        if field not in fields and field not in data.FIELDS:
            items.append(field + ": unavailable")
        elif field not in values:
            items.append(field + ": unchanged")
        else:
            old = settings.value(field, fields, "")
            low, high = settings.bounds(field)
            new = float(np.clip(old + values[field], low, high))
            items.append("%s: %.7f -> %.7f (delta %.7f)" % (field, old, new, new - old))
    return items


def enrich_report(folder):
    folder = Path(folder)
    evidence = json.loads((folder / "evidence.json").read_text(encoding="utf-8"))
    report = (folder / "results.md").read_text(encoding="utf-8")
    if "\nReadable model predictions:\n" in report:
        return
    lines = ["Readable model predictions:"]
    for trial in evidence["trials"]:
        if trial["mode"] != "predicted":
            continue
        prediction = trial["prediction"]
        lines.append(trial["name"] + ": " + "; ".join(describe(data.params(trial["path"]), prediction)))
    chosen = next(row for row in evidence["trials"] if row["name"] == evidence["chosen"]
                  and row["mode"] == evidence.get("chosen_mode", row["mode"]))
    fields = data.params(chosen["path"])
    final = dict(chosen["prediction"], edits={})
    for op in evidence["final_ops"]:
        if op[0] == "param":
            final["edits"][op[1]] = float(op[2]) - float(fields.get(op[1], 0))
    final["asset"] = next((row["prediction"]["asset"] for row in evidence["trials"]
                           if row["name"] == evidence["chosen"] and row["mode"] == "predicted"), None)
    if not any(op[0] in ("wavetable", "sampler") for op in evidence["final_ops"]):
        final["asset"] = None
    lines.append("Readable final settings: " + "; ".join(describe(fields, final)))
    (folder / "results.md").write_text(report + "\n" + "\n".join(lines) + "\n", encoding="utf-8")


@lru_cache(maxsize=128)
def pitch_bands(n):
    return np.fft.rfftfreq(n, 1 / lab.RATE)


def pitch_energy(x, notes, ratio):
    n, hop = 4096, 480
    if len(x) < n:
        return []
    frames = 1 + (len(x) - n) // hop
    idx = np.arange(n)[None, :] + hop * np.arange(frames)[:, None]
    mag = np.abs(np.fft.rfft(x[idx] * np.hanning(n), axis=1))
    times = (np.arange(frames) * hop + n / 2) / lab.RATE
    freqs = pitch_bands(n)
    out = []
    for pitch, start, end in notes:
        if end - start < .15:
            continue
        active = (times >= start + .05) & (times <= end - .02)
        if not active.any():
            continue
        freq = 440 * 2 ** ((pitch - 69) / 12) * ratio
        band = (freqs >= freq * 2 ** (-.35 / 12)) & (freqs <= freq * 2 ** (.35 / 12))
        if not band.any():
            continue
        out.append(float(np.mean(mag[active][:, band].max(axis=1))))
    return out


def octave_penalty(ref, cand, notes):
    rm, cm = ref.mean(axis=1), cand.mean(axis=1)
    r = [pitch_energy(rm, notes, ratio) for ratio in (.5, 1, 2)]
    c = [pitch_energy(cm, notes, ratio) for ratio in (.5, 1, 2)]
    if not all(len(x) == len(r[1]) for x in r + c) or not r[1]:
        return 0.0
    r = np.maximum(r, 1e-8)
    c = np.maximum(c, 1e-8)
    value = 0.0
    for index in (0, 2):
        reference = np.log(r[1] / r[index])
        candidate = np.log(c[1] / c[index])
        reliable = reference > np.log(2)
        if reliable.any():
            value = max(value, float(np.mean(np.clip(reference[reliable] - candidate[reliable], 0, np.log(8))
                                             / np.log(8))))
    return value * .4


def envelope_distance(ref, cand, notes):
    def levels(audio):
        x = (audio * audio).mean(axis=1)
        hop = 240
        x = np.pad(x, (0, -len(x) % hop))
        return np.sqrt(x.reshape(-1, hop).mean(axis=1) + 1e-12)
    r, c = levels(ref), levels(cand)
    total, count = 0.0, 0
    for _, start, end in notes:
        if end - start < .15:
            continue
        a = max(0, int((start - .03) * lab.RATE / 240))
        b = min(len(r), int((start + min(.25, end - start)) * lab.RATE / 240))
        if b - a < 4:
            continue
        rr, cc = r[a:b], c[a:b]
        if max(rr) < max(r) * .03:
            continue
        rr = rr / max(rr.max(), 1e-12)
        cc = cc / max(cc.max(), 1e-12)
        total += float(np.mean(np.abs(rr - cc)))
        count += 1
    return total / max(count, 1)


def distance(ref, cand, notes):
    aligned, gain, offset = ob.align(ref, cand)
    fit = ob.fit_loss(ref, aligned, notes)
    envelope = envelope_distance(ref, aligned, notes)
    octave = octave_penalty(ref, aligned, notes)
    gain_db = abs(20 * np.log10(gain))
    level = .015 * max(0, gain_db - 6)
    return float(fit + .35 * envelope + octave + level), dict(fit=fit, envelope=envelope,
                octave=octave, level=level, gain=gain, gain_db=gain_db, offset=offset)


def refine(renderer, path, notes, reference, prediction, baseline):
    fields = data.params(path)
    text = Path(path).read_text(encoding="utf-8", errors="replace")
    active = masks(fields, text, controls=prediction.get("controls", data.BASE_FIELDS))[0]
    current = dict(prediction["edits"])
    best = baseline
    operations = []
    tail = len(reference) / lab.RATE - max(note[2] for note in notes)
    for step in (.1, .05, .02):
        for field, available in zip(prediction.get("controls", data.BASE_FIELDS), active):
            if not available or field not in fields or (field == "Amp Envelope Release" and tail < .1):
                continue
            if field in current:
                old = float(fields[field]) + current[field]
            else:
                old = float(fields[field])
            trials = []
            jobs = []
            for direction in (1, -1):
                new = float(np.clip(old + direction * step, 0, 1))
                if abs(new - old) < 1e-8:
                    continue
                values = dict(current)
                values[field] = new - float(fields[field])
                jobs.append(values)
            def trial(values):
                try:
                    audio = renderer.render(ops_for(fields, prediction, values, text), notes, len(reference), preset=path)
                    if np.max(np.abs(audio)) <= 1e-5:
                        return None
                    loss, parts = distance(reference, audio, notes)
                    return loss, values, parts, audio
                except (RuntimeError, ValueError):
                    return None
            with ThreadPoolExecutor(max_workers=max(1, min(2, len(jobs)))) as pool:
                trials = [row for row in pool.map(trial, jobs) if row is not None]
            if trials:
                loss, values, parts, audio = min(trials, key=lambda trial: trial[0])
                if loss < best["loss"] - 1e-8:
                    current = values
                    best = dict(loss=loss, parts=parts, values=dict(values), audio=audio)
                    operations.append(dict(field=field, step=step, loss=loss))
    return current, best, operations


def run(args):
    import onnxruntime as ort
    root, output = Path(args.candidates), Path(args.output)
    output.mkdir(parents=True, exist_ok=True)
    labels = json.loads(Path(args.model).joinpath("labels.json").read_text())
    if "feature_bands" in labels:
        data.configure(labels["feature_bands"], labels["feature_hop"], labels["feature_window"])
    else:
        data.configure(data.POOLED_BANDS, data.POOLED_HOP, data.POOLED_WINDOW)
    options = ort.SessionOptions()
    options.intra_op_num_threads = 2
    options.inter_op_num_threads = 1
    session = ort.InferenceSession(str(Path(args.model) / "model.onnx"), options,
                                   providers=["CPUExecutionProvider"])
    presets = library(data.preset_paths(args.preset_root), labels)
    catalog = asset_catalog(args.asset_root)
    paths = reference_paths(root)
    renderer = lab.Renderer(workers=args.workers)
    native = subprocess.Popen([args.probe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
    try:
        for target in args.targets or TARGETS:
            if target not in paths:
                raise ValueError("missing target " + target)
            folder = output / target
            folder.mkdir(exist_ok=True)
            if args.skip_existing and (folder / "evidence.json").exists() and (folder / "4-match.equatorpreset").exists():
                enrich_report(folder)
                print(target, "cached", flush=True)
                continue
            ref = read_audio(paths[target])
            shutil.copyfile(paths[target], folder / "1-reference.wav")
            cached = folder / "notes.json"
            if cached.exists():
                notes = json.loads(cached.read_text())
            else:
                try:
                    notes = notes_from_native(native, args.manifest, args.cache, target, paths[target], len(ref))
                except ValueError as error:
                    notes = candidate_notes(root, target.removesuffix("-other").removesuffix("-deformer-keys"))
                    if not notes:
                        raise error
            if not notes:
                raise ValueError("no Basic Pitch notes for " + target)
            cached.write_text(json.dumps(notes, indent=2))
            feature = data.pooled(ref)
            grid = data.note_grid(notes)
            top, inputs = predict(session, feature, grid, presets)
            candidates = []
            jobs = []
            for ident, class_score in top:
                path = presets[ident]
                fields = data.params(path)
                text = path.read_text(encoding="utf-8", errors="replace")
                predicted = prediction(session, inputs, ident, fields, catalog, labels, text)
                for mode in ("original", "predicted"):
                    ops = [] if mode == "original" else ops_for(fields, predicted, text=text)
                    jobs.append((path, ident, class_score, predicted, mode, ops))
            def trial(job):
                path, ident, class_score, predicted, mode, ops = job
                try:
                    audio = renderer.render(ops, notes, len(ref), preset=path)
                    if np.max(np.abs(audio)) <= 1e-5:
                        return None
                    loss, parts = distance(ref, audio, notes)
                    return dict(ident=ident, name=path.stem, path=str(path), class_score=class_score,
                                prediction=predicted, mode=mode, loss=loss, parts=parts, audio=audio)
                except (RuntimeError, ValueError) as error:
                    print(target, ident, mode, str(error), flush=True)
                    return None
            with ThreadPoolExecutor(max_workers=args.workers) as pool:
                candidates = [row for row in pool.map(trial, jobs) if row is not None]
            if not candidates:
                raise ValueError("no playable model candidates: " + target)
            candidates.sort(key=lambda row: row["loss"])
            chosen = candidates[0]
            initial = chosen["prediction"] if chosen["mode"] == "predicted" else dict(slot=0, asset=None, edits={})
            if args.refine:
                values, refined, moves = refine(renderer, chosen["path"], notes, ref, initial, chosen)
            else:
                values, refined, moves = initial["edits"], chosen, []
            final = refined.get("audio", chosen["audio"])
            aligned, gain, offset = ob.align(ref, final)
            before = next((row for row in candidates if row["ident"] == chosen["ident"] and row["mode"] == "predicted"),
                          next((row for row in candidates if row["mode"] == "predicted"), chosen))
            before_aligned, _, _ = ob.align(ref, before["audio"])
            write_audio(folder / "2-match.wav", match_level(ref, aligned))
            write_audio(folder / "3-predicted-before-refine.wav", match_level(ref, before_aligned))
            chosen_fields = data.params(chosen["path"])
            if chosen["mode"] == "original" and not moves:
                values = {}
            final_prediction = dict(initial, edits=values)
            chosen_text = Path(chosen["path"]).read_text(encoding="utf-8", errors="replace")
            final_ops = ops_for(chosen_fields, final_prediction, text=chosen_text)
            if chosen["mode"] == "original" and not moves:
                final_ops = []
            save = folder / "4-match.equatorpreset"
            replay = renderer.render(final_ops, notes, len(ref), save=str(save), preset=chosen["path"])
            if not np.allclose(replay, final, atol=1e-6):
                raise ValueError("saved preset replay differs: " + target)
            publish_preset(save, chosen["path"], target, "match")
            if before["mode"] == "predicted":
                before_path = Path(before["path"])
                before_ops = ops_for(data.params(before_path), before["prediction"],
                                     text=before_path.read_text(encoding="utf-8", errors="replace"))
            else:
                before_ops = []
            before_path = folder / "5-predicted.equatorpreset"
            renderer.render(before_ops, notes, len(ref), save=str(before_path), preset=before["path"])
            publish_preset(before_path, before["path"], target, "predicted")
            lines = [target, "Reference: " + str(paths[target]), "Basic Pitch notes: " + json.dumps(notes),
                     "Model: " + str(args.model), "Distance: fit + 0.35 onset envelope + 0.4 octave + 0.015 per dB above 6.",
                     "Chosen: " + chosen["name"] + " (" + chosen["mode"] + ")",
                     "Chosen loss: %.6f; predicted-before-refine loss: %.6f" % (refined["loss"], before["loss"]),
                     "Chosen gain: %.6f (%.3f dB); onset: %.6f s" % (gain, 20*np.log10(gain), offset),
                     "Chosen parts: " + json.dumps(refined["parts"]), "Refinement moves: " + json.dumps(moves),
                     "Changed settings: " + json.dumps(final_ops), "Saved preset: 4-match.equatorpreset",
                     "Predicted before refinement: " + before["name"] + " (5-predicted.equatorpreset)",
                     "Predicted changes: " + json.dumps(before_ops), "Model top 4 and native original/predicted trials:"]
            for row in candidates:
                lines.append("%s | %s | class %.5f | loss %.6f | %s | %s" %
                             (row["name"], row["mode"], row["class_score"], row["loss"], json.dumps(row["parts"]),
                              json.dumps(ops_for(data.params(row["path"]), row["prediction"],
                                                 text=Path(row["path"]).read_text(encoding="utf-8", errors="replace"))
                                        if row["mode"] == "predicted" else [])))
            (folder / "results.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
            serial = [{key: value for key, value in row.items() if key != "audio"} for row in candidates]
            (folder / "evidence.json").write_text(json.dumps(dict(target=target, notes=notes, trials=serial,
                chosen=chosen["name"], chosen_mode=chosen["mode"], final_loss=refined["loss"],
                final_parts=refined["parts"], moves=moves,
                final_ops=final_ops), indent=2), encoding="utf-8")
            enrich_report(folder)
            print(target, chosen["name"], round(refined["loss"], 4), round(before["loss"], 4), flush=True)
    finally:
        renderer.close()
        native.stdin.close()
        native.wait()
        native.stdout.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--candidates", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--preset-root", type=Path, default=Path(r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library\Presets"))
    parser.add_argument("--asset-root", type=Path, default=Path(r"C:\Users\Public\Documents\ROLI\Equator2\Factory Library"))
    parser.add_argument("--probe", default=os.environ.get("PRISM_PROBE", lab.PROBE))
    parser.add_argument("--render-probe", help="Optional render-only probe for native rendering")
    parser.add_argument("--manifest", type=Path, default=Path(__file__).resolve().parents[1] / "note-model.json")
    parser.add_argument("--cache", type=Path, default=Path(r"C:\Users\asabbour\SolsticeLocal\prism-synthesis\scratch\ic\pcache"))
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--targets", nargs="+")
    parser.add_argument("--no-refine", dest="refine", action="store_false")
    parser.add_argument("--skip-existing", action="store_true")
    args = parser.parse_args()
    lab.PROBE = args.render_probe or args.probe
    run(args)


if __name__ == "__main__":
    main()
