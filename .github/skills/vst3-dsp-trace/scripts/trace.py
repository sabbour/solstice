"""Trace one Solstice stereo output block from a fresh offline runner."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import uuid


MODEL = "run isolated Model and Grain Delay transfer campaign"
SIMPLE = "run isolated Simple Delay transfer campaign"
NOISE_GATE = "run isolated Noise Gate transfer campaign"
EFFECTS = "compare Equator2 and Solstice effects"
CASES = {
    MODEL: "model-grain-delay-isolated",
    SIMPLE: "simple-delay-isolated",
    NOISE_GATE: "noise-gate-isolated",
    EFFECTS: "equator2-differential-effects",
}
PING = "Model Delay/slot-1/Effect 1 Model Delay Ping Pong Enabled/1"
REFERENCE_252 = "ce44f48d4a9fde9272e8af87702786659a3354f55af9bb3f4f6df3dad1233280"
PROCESS_RVA = 0x2B8E0
ENGINE_RVA = 0x6D58B0
WRITER_RVA = 0x87FB2


def check(ok, text):
    if not ok:
        raise ValueError(text)


def amd64(path):
    with path.open("rb") as f:
        if f.read(2) != b"MZ":
            return False
        f.seek(60)
        f.seek(struct.unpack("<I", f.read(4))[0])
        return f.read(6) == b"PE\0\0\x64\x86"


def debugger(given):
    if given:
        candidates = [given]
    else:
        kit = Path(os.environ["ProgramFiles(x86)"], "Windows Kits", "10", "Debuggers", "x64", "cdb.exe")
        candidates = [kit]
        found = shutil.which("cdb.exe")
        if found:
            candidates.append(Path(found))
        ps = subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                             "(Get-AppxPackage Microsoft.WinDbg).InstallLocation"],
                            capture_output=True, text=True, timeout=20)
        candidates.extend(Path(s.strip(), "amd64", "cdb.exe") for s in ps.stdout.splitlines() if s.strip())
    for path in candidates:
        if path.is_file() and amd64(path):
            return path.resolve()
    raise ValueError("No AMD64 CDB. Pass --cdb with the WinDbg amd64\\cdb.exe path.")


def output_root(path):
    root = path.resolve()
    parent = next(p for p in (root, *root.parents) if p.is_dir())
    cmd = subprocess.run(["git", "-C", parent, "rev-parse", "--is-inside-work-tree"],
                         capture_output=True, text=True)
    check(cmd.stdout.strip() != "true" and not root.is_relative_to(Path(__file__).resolve().parents[1])
          and not root.is_relative_to(Path.home() / ".copilot" / "skills"),
          "Choose a local output root outside Git and the skill.")
    return root


def source_number(path, name):
    match = re.search(r"\b" + name + r"\s*=\s*(\d+)\b", path.read_text(encoding="utf-8"))
    check(match, f"Missing numeric {name} in {path}")
    return int(match[1])


def reference_binary(proof):
    match = re.search(r'referencePath\s*=\s*LR"\(([^)]+)\)"', proof.read_text(encoding="utf-8"))
    check(match, "The runner does not declare its reference path")
    path = Path(match[1])
    if path.is_dir():
        path = path / "Contents" / "x86_64-win" / path.name
    check(path.name.lower() == "equator2.vst3" and amd64(path)
          and hashlib.sha256(path.read_bytes()).hexdigest() == REFERENCE_252,
          "The installed reference is not the supported Equator2 2.5.2 AMD64 build")


def callback_handlers(position, repeat, block, proof=False, process_rva=PROCESS_RVA):
    # Inspect the public VST3 arguments. No plugin state or instruction data enters the result.
    handlers = {
        "module.cmd": ['.echo SOLSTICE_EQUATOR_LOAD', 'sxd ld', 'r @$t0 = 0',
                       f'bp0 Equator2+0x{process_rva:x} "$$><position.cmd"', 'g'],
        "position.cmd": [
            '.if (@rdx != 0) { .if (poi(@rdx+0x48) != 0) { '
            f'.if (poi(poi(@rdx+0x48)+0x10) == {position:#x}) {{ '
            'r @$t0 = @$t0+1; .printf "SOLSTICE_BLOCK %u\\n", @$t0; '
            f'.if (@$t0 == {repeat:#x}) {{ $$><stereo.cmd }} }} }} }}', 'g'],
        "stereo.cmd": [
            f'.if ((dwo(@rdx+4) == 0) & (dwo(@rdx+8) == {block:#x}) & (dwo(@rdx+0x10) > 0)) {{ '
            'r @$t1 = poi(@rdx+0x20); .if (@$t1 != 0) { .if (dwo(@$t1) == 2) { '
            'r @$t2 = poi(@$t1+0x10); .if (@$t2 != 0) { '
            '.if ((poi(@$t2) != 0) & (poi(@$t2+8) != 0) & (poi(@$t2) != poi(@$t2+8))) { '
            '.echo SOLSTICE_STEREO32 } } } } }'],
    }
    if proof:
        # Exercise the same CDB branches with scalar literals during doctest enumeration.
        fields = {"poi(poi(@rdx+0x48)+0x10)": hex(position), "poi(@rdx+0x48)": "1",
                  "dwo(@rdx+4)": "0", "dwo(@rdx+8)": hex(block), "dwo(@rdx+0x10)": "1",
                  "poi(@rdx+0x20)": "1", "dwo(@$t1)": "2", "poi(@$t1+0x10)": "1",
                  "poi(@$t2+8)": "2", "poi(@$t2)": "1", "@rdx": "1"}
        for name in ("position.cmd", "stereo.cmd"):
            for expr, value in fields.items():
                handlers[name] = [line.replace(expr, value) for line in handlers[name]]
    return handlers


def writer_handlers(position, repeat, left_offset, right_offset, process_rva,
                    engine_rva, writer_rva, block=None, callback_index=None,
                    lanes=4):
    left_aligned = left_offset // lanes * lanes * 4
    right_aligned = right_offset // lanes * lanes * 4
    if callback_index is None:
        target = [
            f'.if (qwo(poi(@rdx+0x48)+0x10)!={position:#x}) {{gc}}',
            "r @$t0=@$t0+1",
            '.printf "SOLSTICE_BLOCK %u\\n", @$t0',
            f".if (@$t0<{repeat:#x}) {{gc}}",
        ]
    else:
        target = [
            f".if (dwo(@rdx+8)!={block:#x}) {{gc}}",
            "r @$t8=@$t8+1",
            f'.printf "SOLSTICE_CALLBACK %u\\n", @$t8',
            f".if (@$t8!={callback_index:#x}) {{gc}}",
        ]
    return {
        "module.cmd": [
            ".echo SOLSTICE_EQUATOR_LOAD",
            "sxd ld",
            f"bp0 Equator2+0x{process_rva:x} \"$$><position.cmd\"",
            "g",
        ],
        "position.cmd": [
            *target,
            f'bp /1 Equator2+0x{engine_rva:x} "$$><engine.cmd"',
            "bc 0",
            "g",
        ],
        "engine.cmd": [
            f"r @$t2=poi(poi(@rdx+0x10))+0x{left_aligned:x}",
            f"r @$t3=poi(poi(@rdx+0x10)+8)+0x{right_aligned:x}",
            '.printf "SOLSTICE_ENGINE L %p R %p\\n", @$t2, @$t3',
            f'bp Equator2+0x{writer_rva:x} "$$><writer.cmd"',
            "g",
        ],
        "writer.cmd": [
            "r @$t5=2",
            ".if (@rcx==@$t2) {r @$t5=1}",
            ".if (@rcx!=@$t2) {.if (@rcx!=@$t3) {gc}}",
            '.printf "SOLSTICE_DSP_WRITER %u RIP %p RCX %p RDX %p R8 %p L %p R %p\\n", '
            "@$t5, @rip, @rcx, @rdx, @r8, @$t2, @$t3",
            "ub @rip L12",
            "u @rip L4",
            "r",
            "rX",
            "k L20",
            ".echo SOLSTICE_SOURCE_RDX",
            "df @rdx-0x10 L4",
            ".echo SOLSTICE_SOURCE_R8",
            "df @r8-0x10 L4",
            f'bp /1 Equator2+0x{writer_rva + 3:x} "$$><after.cmd"',
            "g",
        ],
        "after.cmd": [
            '.if (@$t5==1) {.echo SOLSTICE_SAMPLE_AFTER_LEFT; '
            f"df @$t2+0x{(left_offset % lanes) * 4:x} L1}}",
            '.if (@$t5==2) {.echo SOLSTICE_SAMPLE_AFTER_RIGHT; '
            f"df @$t3+0x{(right_offset % lanes) * 4:x} L1; q}}",
            "g",
        ],
    }


def parse_floats(text, marker, count=4):
    lines = text.split(marker, 1)[1].splitlines()
    values = []
    for line in lines[1:]:
        stripped = line.strip()
        if not stripped:
            if values:
                break
            continue
        if re.match(r"^[0-9a-f`]+\s", stripped):
            values.extend(float(value) for value in stripped.split()[1:]
                          if math.isfinite(float(value)))
            if len(values) >= count:
                return values[:count]
            continue
        if values:
            break
    raise ValueError(f"Missing float vector after {marker}")


def parse_writer(log, writer_rva):
    text = log.read_text(encoding="utf-8", errors="replace")
    starts = list(re.finditer(
        r"^SOLSTICE_DSP_WRITER (?P<channel>[12]) RIP (?P<rip>[0-9a-f`]+) "
        r"RCX (?P<rcx>[0-9a-f`]+) RDX (?P<rdx>[0-9a-f`]+) R8 (?P<r8>[0-9a-f`]+) "
        r"L (?P<left>[0-9a-f`]+) R (?P<right>[0-9a-f`]+)$", text, re.M))
    check(len(starts) == 2, f"Expected left and right DSP writer hits, got {len(starts)}")
    result = []
    for i, marker in enumerate(starts):
        end = starts[i + 1].start() if i + 1 < len(starts) else len(text)
        section = text[marker.end():end]
        xmm0 = re.search(r"^xmm0=(.*)$", section, re.M)
        xmm1 = re.search(r"^xmm1=(.*)$", section, re.M)
        stack = re.findall(r"^\s*(?:AMD64|ARM64EC)\s+[0-9a-f`]+\s+[0-9a-f`]+\s+(.+)$",
                           section, re.M)
        registers = {}
        for name in ("rax", "rbx", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "rip", "rsp", "rbp"):
            found = re.search(rf"(?m)\b{re.escape(name)}=([0-9a-f]+)", section)
            if found:
                registers[name] = "0x" + found[1]
        rdx_source = parse_floats(section, "SOLSTICE_SOURCE_RDX")
        r8_source = parse_floats(section, "SOLSTICE_SOURCE_R8")
        channel = "left" if marker["channel"] == "1" else "right"
        after_marker = "SOLSTICE_SAMPLE_AFTER_" + channel.upper()
        after = parse_floats(text[marker.end():], after_marker, 1)[0]
        check(xmm0 and xmm1, f"Missing SIMD registers for the {channel} writer")
        disassembly = re.search(
            rf"(?m)^Equator2\+0x{writer_rva:x}:\n"
            r"^[0-9a-f`]+\s+([0-9a-f]+)\s+([a-z0-9]+)\s+(.+)$", section)
        check(disassembly, f"Missing instruction disassembly for the {channel} writer")
        result.append({
            "channel": channel,
            "address": "0x" + marker["rip"].replace("`", ""),
            "destination": "0x" + marker["rcx"].replace("`", ""),
            "vector": {"left": "0x" + marker["left"].replace("`", ""),
                       "right": "0x" + marker["right"].replace("`", "")},
            "instruction": {
                "bytes": disassembly[1],
                "mnemonic": disassembly[2],
                "operands": disassembly[3].strip(),
            },
            "registers": registers,
            "xmm0": [float(value) for value in xmm0[1].split()],
            "xmm1": [float(value) for value in xmm1[1].split()],
            "sourceRdx": rdx_source,
            "sourceR8": r8_source,
            "sampleAfter": after,
            "stack": stack[:20],
            "log": str(log),
        })
    return result


def wav_block(path, start, count):
    with path.open("rb") as f:
        header = f.read(12)
        check(header[:4] == b"RIFF" and header[8:] == b"WAVE", "Expected a RIFF WAV")
        fmt = None
        while chunk := f.read(8):
            tag, size = struct.unpack("<4sI", chunk)
            pos = f.tell()
            check(pos + size <= path.stat().st_size, "Truncated WAV chunk")
            if tag == b"fmt ":
                check(size >= 16, "Short WAV format chunk")
                fmt = struct.unpack("<HHIIHH", f.read(16))
            if tag == b"data":
                check(fmt == (3, 2, 48000, 384000, 8, 32), "Expected stereo float32 at 48000 Hz")
                check(size % 8 == 0 and 0 <= start and start + count <= size // 8,
                      "The complete block is outside the aligned WAV")
                f.seek(pos + start * 8)
                data = f.read(count * 8)
                check(len(data) == count * 8, "Short stereo block")
                return list(struct.iter_unpack("<ff", data))
            f.seek(pos + size + size % 2)
    raise ValueError("Missing WAV data")


def selection(index, a, key, repeats, pre, block, runner_hash, reference_hash):
    i = json.loads(index.read_bytes())
    check(i["campaign"] == CASES[a.case] and i["reference"]["version"] == "2.5.2"
          and i["reference"]["vst3Sha256"].lower() == reference_hash
          and i["executable"]["sha256"].lower() == runner_hash, "Runner or reference identity changed")
    check(i["selectedCases"] == i["renderedCases"] == i["reportRows"] == len(i["cases"]) == 1,
          "The filter did not render exactly one case")
    row = i["cases"][0]
    check(row["case"] == key and row["sameInputConstruction"] is True
          and row["inputReadbackMatches"] is True, "Missing case or input identity")
    dry = i["inputs"]["dryInputAudio"]["equator2Artifacts"]
    target = row["audioFiles"]["equator2Artifacts"]
    check(len(dry) == len(target) == repeats, "Unexpected dry or reference repeat count")
    is_dry = a.repeat <= repeats
    phase = "dry" if is_dry else "reference"
    repeat = a.repeat if is_dry else a.repeat - repeats
    item = (dry if is_dry else target)[repeat - 1]
    latency = row["dryInputLatencyFrames" if is_dry else "targetLatencyFrames"]
    check(isinstance(latency, int) and latency >= 0, "Invalid latency")
    start = a.sample_position - pre - latency
    audio = (index.parent / item["path"]).resolve(strict=True)
    check(audio.is_relative_to((index.parent / "audio").resolve()), "WAV path is outside this run")
    check(hashlib.sha256(audio.read_bytes()).hexdigest() == item["wavSha256"].lower(), "WAV hash mismatch")
    samples = wav_block(audio, start, block)
    for ch, name in enumerate(("left", "right")):
        output = struct.pack(f"<{block}f", *(pair[ch] for pair in samples))
        (index.parent / (name + ".f32")).write_bytes(output)
    left = samples[a.offset][0]
    right = samples[a.right_offset][1]
    check(math.isfinite(left) and math.isfinite(right), "Nonfinite selected samples")
    (index.parent / "selected.json").write_text(json.dumps({
        "left": {"offset": a.offset, "value": left}, "right": {"offset": a.right_offset, "value": right}
    }), encoding="utf-8")
    return dict(phase=phase, repeat=repeat, dryRepeats=len(dry), referenceRepeats=len(target),
                projectSamplePosition=a.sample_position, alignedWavFrame=start, frames=block,
                directory=str(index.parent))


def launch(a):
    check(a.case in CASES, f"Unsupported Equator campaign: {a.case}")
    exe = a.runner.resolve(strict=True)
    check(exe.name.lower() == "solstice_tests_host_differential.exe" and amd64(exe),
          "Choose the AMD64 Solstice host differential runner")
    tree = a.worktree.resolve(strict=True) if a.worktree else next(
        (p for p in exe.parents if (p / "tests" / "host" / "DifferentialProof.cpp").is_file()), None)
    check(tree, "Pass --worktree for a runner outside its build tree")
    proof = tree / "tests" / "host" / "DifferentialProof.cpp"
    check(f'TEST_CASE("{a.case}")' in proof.read_text(encoding="utf-8"), "Missing doctest source")
    block = source_number(proof, "blockSize")
    manifest = tree / "test-data" / "equator2-2.0.11" / "evidence" / "equator2-differential-effects" / "equator2-effect-fixtures.jsonl"
    families = None if a.case == EFFECTS else (
        ("Model Delay", "Grain Delay") if a.case == MODEL
        else ("Simple Delay",) if a.case == SIMPLE else ("Noise Gate",))
    filt = a.filter.strip().casefold()
    cases = [
        row for line in manifest.read_text(encoding="utf-8-sig").splitlines() if line.strip()
        for row in [json.loads(line)]
        if (families is None or row["family"] in families)
        and filt and filt in row["case"].casefold()
    ]
    if a.mode == "inventory":
        return {
            "mode": "inventory",
            "campaign": a.case,
            "filter": a.filter,
            "count": len(cases),
            "families": sorted({row["family"] for row in cases}),
            "cases": [row["case"] for row in cases],
        }
    check(a.sample_position is not None, "Pass --sample-position")
    check(a.offset is not None, "Pass --offset")
    check(1 <= a.repeat, "Repeat must be positive")
    if a.right_offset is None:
        a.right_offset = a.offset
    if a.case == EFFECTS:
        repeats = 2
        pre = 0
        max_repeat = repeats
    else:
        header = proof.with_name("DifferentialCampaign.h")
        repeats = source_number(
            proof, "noiseGateRepeats" if a.case == NOISE_GATE else "deterministicRepeats")
        pre = source_number(header, "preRollFrames")
        max_repeat = 2 * repeats
    check(0 < block <= 8192 and 0 <= a.offset < block and 0 <= a.right_offset < block,
          f"Each sample offset must be in [0,{block})")
    check(a.sample_position >= pre and a.sample_position % block == 0, "Choose an aligned exported block")
    check(a.repeat <= max_repeat, f"Repeat must be in [1,{max_repeat}]")
    check(len(cases) == 1, f"The differential filter selected {len(cases)} cases instead of one")
    fixture = cases[0]
    check(fixture["blockSize"] == block and a.sample_position + block <= pre + fixture["frames"],
          "The requested block is outside this fixture")
    callback_index = None
    if a.case == EFFECTS:
        callback_index = ((a.repeat - 1) * fixture["frames"] // block
                          + a.sample_position // block + 1)
    cdb = debugger(a.cdb)
    root = output_root(a.output)
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("SOLSTICE_DIFFERENTIAL_") and not k.startswith("SOLSTICE_EFFECT_")}
    env["SOLSTICE_REAL_HOST"] = "1"
    if a.case == EFFECTS:
        env["SOLSTICE_EFFECT_CASE_FILTER"] = a.filter
    else:
        env["SOLSTICE_DIFFERENTIAL_FILTER"] = a.filter
    args = [str(exe), "--no-colors", "--test-case=" + a.case]
    listing = subprocess.run([*args, "--list-test-cases"], cwd=tree, env=env, capture_output=True,
                             text=True, errors="replace", timeout=20)
    check(listing.returncode == 0 and listing.stdout.splitlines().count(a.case) == 1
          and re.search(r"passing the current filters:\s*1\s*$", listing.stdout),
          "The runner did not list the requested doctest")
    result = dict(mode=a.mode, case=fixture["case"], family=fixture["family"], doctest=a.case,
                  runner=str(exe), cdb=str(cdb), selectedRepeat=a.repeat, blockSize=block,
                  preRoll=pre, processRva=hex(a.process_rva), engineRva=hex(a.engine_rva),
                  writerRva=hex(a.writer_rva))
    if a.mode == "plan":
        return result
    if a.mode in {"capture", "writer"}:
        check(fixture["equator2Vst3Sha256"].lower() == REFERENCE_252, "Unexpected reference in fixture")
        reference_binary(proof)
    check(a.mode != "capture" or a.case != EFFECTS,
          "The generic effect campaign has no indexed WAV output. Use --mode writer.")
    directory = root / ("trace-" + uuid.uuid4().hex)
    directory.mkdir(parents=True)
    env["SOLSTICE_DIFFERENTIAL_ARTIFACT_ROOT"] = str(directory)
    files = []

    def script(name, lines):
        path = directory / name
        path.write_text("\n".join(lines) + "\n", encoding="ascii")
        files.append(path)

    # CDB resolves handler paths in its working directory. Resume only from the event handler.
    try:
        handlers = (writer_handlers(
                        a.sample_position, a.repeat, a.offset, a.right_offset,
                        a.process_rva, a.engine_rva, a.writer_rva,
                        block, callback_index)
                    if a.mode == "writer"
                    else callback_handlers(
                        a.sample_position, a.repeat, block, a.mode == "proof", a.process_rva))
        for name, commands in handlers.items():
            script(name, commands)
        load = 'sxe -c "$$><module.cmd" ld:Equator2.vst3'
        if a.mode == "proof":
            script("entry.cmd", [".echo SOLSTICE_CDB_PROOF", f"r @$t0 = {a.repeat - 1:#x}", "$$><position.cmd"])
            script("start.cmd", ["r @$t0=0; r @$t8=0", load, "$$><entry.cmd"])
            args.append("--list-test-cases")
        else:
            script("start.cmd", ["r @$t0=0; r @$t8=0", load, "g"])
        command = [str(cdb), "-nosqm", "-sins", "-y", str(directory), "-G", "-cf", "start.cmd", *args]
        with (directory / "cdb.log").open("w", encoding="utf-8") as log:
            try:
                subprocess.run(command, cwd=directory, env=env, stdout=log, stderr=subprocess.STDOUT,
                               stdin=subprocess.DEVNULL, check=True, timeout=a.timeout)
            except subprocess.CalledProcessError:
                if a.mode != "writer":
                    raise
        text = (directory / "cdb.log").read_text(encoding="utf-8", errors="replace")
        marker = "SOLSTICE_CDB_PROOF" if a.mode == "proof" else "SOLSTICE_EQUATOR_LOAD"
        check(marker in {s.strip() for s in text.splitlines()}, f"CDB did not execute {marker}. See {directory}")
        if a.mode == "proof":
            check(a.case in text and re.search(r"passing the current filters:\s*1\b", text),
                  "The proof did not complete enumeration")
            check(f"SOLSTICE_BLOCK {a.repeat}" in text.splitlines() and "SOLSTICE_STEREO32" in text.splitlines(),
                  f"The CDB selection and stereo handlers did not complete. See {directory}")
            return dict(result, handlerProof=True, directory=str(directory))
        if a.mode == "writer":
            writers = parse_writer(directory / "cdb.log", a.writer_rva)
            return dict(result, callbackIndex=callback_index,
                        writer=writers, directory=str(directory))
        check(re.search(r"test cases:\s*1\s*\|\s*1 passed\s*\|\s*0 failed", text),
              f"The selected doctest did not pass. See {directory}")
        hits = [int(x) for x in re.findall(r"^SOLSTICE_BLOCK (\d+)\s*$", text, re.M)]
        check(hits == list(range(1, 2 * repeats + 1)), f"Unexpected callback sequence {hits}. See {directory}")
        check(sum(s.strip() == "SOLSTICE_STEREO32" for s in text.splitlines()) == 1,
              f"No unique public stereo output at the requested repeat. See {directory}")
        indexes = list(directory.glob("*/index.json"))
        check(len(indexes) == 1, f"Missing or ambiguous index. See {directory}")
        return dict(result, callbackHits=hits, stereoOutput=True,
                    block=selection(indexes[0], a, fixture["case"], repeats, pre, block,
                                    hashlib.sha256(exe.read_bytes()).hexdigest(), REFERENCE_252))
    finally:
        for path in files:
            path.unlink(missing_ok=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--runner", required=True, type=Path)
    p.add_argument("--worktree", type=Path)
    p.add_argument("--cdb", type=Path)
    p.add_argument("--case", choices=CASES, default=MODEL)
    p.add_argument("--filter", default=PING)
    p.add_argument("--sample-position", type=lambda s: int(s, 0))
    p.add_argument("--repeat", type=int, default=1)
    p.add_argument("--offset", type=lambda s: int(s, 0))
    p.add_argument("--right-offset", type=lambda s: int(s, 0))
    p.add_argument("--mode", choices=["inventory", "plan", "proof", "capture", "writer"],
                   default="plan")
    p.add_argument("--process-rva", type=lambda s: int(s, 0), default=PROCESS_RVA)
    p.add_argument("--engine-rva", type=lambda s: int(s, 0), default=ENGINE_RVA)
    p.add_argument("--writer-rva", type=lambda s: int(s, 0), default=WRITER_RVA)
    p.add_argument("--output", type=Path, default=Path.home() / "SolsticeLocal" / "Blocks")
    p.add_argument("--timeout", type=int, default=120)
    a = p.parse_args()
    a.filter = a.filter.strip()
    if a.right_offset is None and a.offset is not None:
        a.right_offset = a.offset
    try:
        check(0 < a.timeout <= 1800, "Timeout must be 1..1800 seconds")
        print(json.dumps(launch(a), separators=(",", ":"), allow_nan=False))
    except (OSError, ValueError, KeyError, TypeError, struct.error, subprocess.SubprocessError) as e:
        print(json.dumps(dict(mode=a.mode, error=str(e)), separators=(",", ":")))
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
