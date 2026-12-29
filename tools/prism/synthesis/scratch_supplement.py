"""Check and package an explicit range of train-only PRISM Pulse patches."""

import argparse
import json
import os
from pathlib import Path
import shutil

import scratch_dataset as data


def read(path):
    return data.read_json(path)


def write(path, value):
    path.write_text(json.dumps(value, sort_keys=True), encoding="utf-8")


def supplement(dataset):
    dataset = Path(dataset)
    manifest = dataset / "manifest.json"
    if not manifest.is_file():
        raise ValueError("missing scratch dataset manifest")
    metadata = read(manifest)
    sidecar = dataset / "supplement.json"
    if not sidecar.is_file():
        raise ValueError("missing scratch supplement manifest")
    value = read(sidecar)
    if not isinstance(value, dict):
        raise ValueError("invalid scratch supplement manifest")
    name = value.get("name")
    if not isinstance(name, str) or name not in data.SUPPLEMENTS or value != data.supplement_manifest(name):
        raise ValueError("invalid scratch supplement manifest")
    if not isinstance(metadata, dict) or "supplement" not in metadata:
        raise ValueError("missing native scratch supplement metadata")
    if metadata["supplement"] != value:
        raise ValueError("scratch supplement manifests differ")
    return metadata, value


def rows(dataset):
    dataset = Path(dataset)
    for path in sorted((dataset / "documents").glob("[0-9]*.json.gz")):
        for row in read(path):
            yield row


def check(dataset, bases=()):
    metadata, spec = supplement(dataset)
    seen, fingerprints = set(), {}
    for row in rows(dataset):
        ident = row["patch"]
        if ident in seen or not spec["start"] <= ident < spec["end"]:
            raise ValueError("duplicate or out-of-range supplement patch: " + str(ident))
        seen.add(ident)
        if (row["split"] != "train" or row["family"] != "wavetable:" + spec["family"] or
                row["theta"]["wave"] != spec["family"] or
                row["values"].get("Source 1 Wavetable Asset") != spec["family"]):
            raise ValueError("supplement patch is not train-only Pulse: " + str(ident))
        if row["plans"] != data.plans(metadata["seed"], ident, "train"):
            plans = [{key: plan[key] for key in ("plan", "pitch", "velocity", "notes", "frames", "seed",
                                                   "release_tail_seconds")} for plan in row["plans"]]
            if plans != data.plans(metadata["seed"], ident, "train"):
                raise ValueError("supplement patch does not use training plans: " + str(ident))
        fingerprint = data.parameter_fingerprint(row["ops"])
        if row.get("parameter_fingerprint") != fingerprint:
            raise ValueError("supplement parameter fingerprint differs: " + str(ident))
        if fingerprint in fingerprints:
            raise ValueError(f"duplicate supplement parameters: {fingerprints[fingerprint]} and {ident}")
        fingerprints[fingerprint] = ident
    if not seen:
        raise ValueError("no supplement patches")
    for base in bases:
        if not (Path(base) / "documents").is_dir() or not any((Path(base) / "documents").glob("[0-9]*.json.gz")):
            raise ValueError("base dataset has no native document shards: " + str(base))
        for row in rows(base):
            ident = row["patch"]
            if ident in seen or not 0 <= ident < data.BASE_END:
                raise ValueError("base and supplement patch IDs overlap: " + str(ident))
            if row["theta"]["wave"] == "pulse" and row["split"] != "validation":
                raise ValueError("frozen base Pulse patch is not validation: " + str(ident))
            fingerprint = data.parameter_fingerprint(row["ops"])
            if fingerprint in fingerprints:
                raise ValueError(f"base and supplement parameters overlap: {ident} and {fingerprints[fingerprint]}")
    return {"patches": len(seen), "start": min(seen), "end": max(seen) + 1,
            "parameter_fingerprints": len(fingerprints), "split": "train", "family": spec["family"]}


def selected(dataset, start, end, size):
    if not 0 <= start < end or not 1 <= size <= 1000:
        raise ValueError("invalid patch range or shard size")
    result = []
    for index in range(start // size, (end - 1) // size + 1):
        prefix = f"{index:06d}"
        path = dataset / "completion" / (prefix + ".json")
        if not path.is_file():
            raise ValueError("missing selected shard completion: " + prefix)
        marker = read(path)
        if marker["start"] != max(start, index * size) or marker["end"] != min(end, (index + 1) * size):
            raise ValueError("selected range cuts through a completed shard: " + prefix)
        result.append(prefix)
    return result


def link(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    try:
        os.link(source, target)
    except OSError:
        shutil.copy2(source, target)


def package(dataset, target, contract, start, end, size=100):
    import scratch_transfer as transfer
    dataset, target = Path(dataset), Path(target)
    if target.exists():
        raise ValueError("scratch supplement package output already exists")
    prefixes = selected(dataset, start, end, size)
    native = dataset / "manifest.json"
    metadata, spec = supplement(dataset)
    if not spec["start"] <= start < end <= spec["end"]:
        raise ValueError("package range is outside the supplement")
    check(dataset)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.mkdir()
    try:
        view = target / ".source"
        view.mkdir()
        if "supplement" in metadata:
            sanitized = {key: value for key, value in metadata.items() if key != "supplement"}
            write(view / "manifest.json", sanitized)
            link(native, target / "supplement-native-manifest.json")
            link(dataset / "supplement.json", target / "supplement.json")
        else:
            link(native, view / "manifest.json")
        if (dataset / "render-contract.json").is_file():
            link(dataset / "render-contract.json", view / "render-contract.json")
        for prefix in prefixes:
            for name in (prefix + ".json", prefix + ".json.gz", prefix + ".npz",
                         "completion/" + prefix + ".json", "documents/" + prefix + ".json.gz"):
                link(dataset / name, view / name)
        packaged = target / ".package"
        result = transfer.package(view, packaged, contract, shard_size=size)
        for path in packaged.iterdir():
            path.rename(target / path.name)
        packaged.rmdir()
        shutil.rmtree(view)
        return result
    except BaseException:
        shutil.rmtree(target)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "package"))
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--base", type=Path, action="append", default=[],
                        help="repeat for each frozen base corpus")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--start", type=int)
    parser.add_argument("--end", type=int)
    parser.add_argument("--shard-size", type=int, default=100)
    args = parser.parse_args()
    if args.action == "check":
        result = check(args.dataset, args.base)
    else:
        if not args.output or args.start is None or args.end is None:
            parser.error("package requires --output, --start and --end")
        import scratch_model
        result = package(args.dataset, args.output, scratch_model.vocabulary(),
                         args.start, args.end, args.shard_size)
        result = {"shards": len(result["shards"]), "start": args.start, "end": args.end}
    print(json.dumps(result))


if __name__ == "__main__":
    main()
