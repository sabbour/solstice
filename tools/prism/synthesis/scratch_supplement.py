"""Check, package and train with an explicit range of train-only PRISM Pulse patches."""

import argparse
from contextlib import contextmanager
import gzip
import json
import os
from pathlib import Path
import re
import shutil
import tempfile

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


def training_identity(dataset, contract):
    import scratch_model as model
    dataset = Path(dataset)
    if (dataset / "transfer.json").is_file():
        native = dataset / "supplement-native-manifest.json"
        if not native.is_file():
            raise ValueError("missing native scratch supplement metadata")
        metadata = read(native)
        manifest = read(dataset / "manifest.json")
        if not isinstance(metadata, dict) or "supplement" not in metadata or manifest != {
                key: value for key, value in metadata.items() if key != "supplement"}:
            raise ValueError("scratch supplement manifests differ")
        sidecar = dataset / "supplement.json"
        if not sidecar.is_file():
            raise ValueError("missing scratch supplement manifest")
        identity = read(sidecar)
        if not isinstance(identity, dict) or identity.get("name") not in data.SUPPLEMENTS or (
                identity != data.supplement_manifest(identity["name"]) or metadata["supplement"] != identity):
            raise ValueError("invalid scratch supplement manifest")
    else:
        metadata, identity = supplement(dataset)
    model.compatible(metadata, contract)
    return metadata, identity


def preflight(dataset, contract, version, start, end, transfer_sha256, shard_size=100):
    import numpy as np
    import scratch_model as model
    import scratch_transfer as transfer
    dataset = Path(dataset)
    if not (dataset / "transfer.json").is_file():
        raise ValueError("supplement preflight requires a packaged transfer")
    if not isinstance(transfer_sha256, str) or not re.fullmatch("[0-9a-f]{64}", transfer_sha256):
        raise ValueError("supplement transfer SHA-256 is required")
    if model.digest(dataset / "transfer.json") != transfer_sha256:
        raise ValueError("supplement transfer SHA-256 differs")
    if not isinstance(version, str) or version not in data.SUPPLEMENTS:
        raise ValueError("unknown scratch supplement: " + str(version))
    _, spec = training_identity(dataset, contract)
    if spec["name"] != version or spec["split"] != "train" or spec["family"] != "pulse":
        raise ValueError("supplement version is not the requested train-only Pulse supplement")
    if (type(start) is not int or type(end) is not int or not spec["start"] <= start < end <= spec["end"] or
            type(shard_size) is not int or not 1 <= shard_size <= 1000):
        raise ValueError("supplement preflight range is outside the requested version or shard size is invalid")
    if not (dataset / "parameter-fingerprints.json").is_file():
        raise ValueError("supplement preflight requires parameter fingerprints")
    fingerprints = training_fingerprints(dataset, ())
    if set(fingerprints) != set(range(start, end)):
        raise ValueError("supplement parameter fingerprint coverage differs")
    metadata = transfer.read_transfer(dataset, contract)
    expected = {f"{index:06d}": (max(start, index * shard_size), min(end, (index + 1) * shard_size))
                for index in range(start // shard_size, (end - 1) // shard_size + 1)}
    if set(metadata["shards"]) != set(expected):
        raise ValueError("supplement transfer shard coverage differs")
    seen, plans, sources = set(), {0: 0, 1: 0, 2: 0}, {"off": 0, "Noise": 0}
    for prefix, (first, last) in expected.items():
        shard = metadata["shards"][prefix]
        if (shard["start"], shard["end"]) != (first, last) or shard["rows"] != (last - first) * 3:
            raise ValueError("supplement transfer range or row coverage differs: " + prefix)
        labels = read(dataset / (prefix + ".json.gz"))
        if not isinstance(labels, list) or len(labels) != shard["rows"]:
            raise ValueError("supplement transfer row coverage differs: " + prefix)
        archive = dataset / (prefix + ".npz")
        if not archive.is_file():
            raise ValueError("supplement transfer feature hash is missing: " + prefix)
        if model.digest(archive) != shard["npz_sha256"]:
            raise ValueError("supplement transfer feature hash differs: " + prefix)
        with np.load(archive, allow_pickle=False) as arrays:
            if set(arrays.files) != transfer.ARRAYS:
                raise ValueError("supplement transfer arrays differ: " + prefix)
            if (arrays["features"].shape != (len(labels), contract["feature_frames"], 2, contract["feature_bands"]) or
                    arrays["features"].dtype != np.float16 or not np.isfinite(arrays["features"]).all()):
                raise ValueError("supplement transfer features differ: " + prefix)
            for key in ("patches", "plans", "valid"):
                if arrays[key].shape != (len(labels),) or not np.issubdtype(arrays[key].dtype, np.integer):
                    raise ValueError("supplement transfer numeric arrays differ: " + prefix)
            if (arrays["valid_frames"].shape != (len(labels), contract["feature_frames"]) or
                    arrays["valid_frames"].dtype != np.bool_):
                raise ValueError("supplement transfer masks differ: " + prefix)
            for index, encoded in enumerate(labels):
                row = transfer.decode_row(encoded, contract)
                ident, plan = row["patch"], row["plan"]
                if (not model.integer(ident) or not model.integer(plan) or plan not in plans or
                        not first <= ident < last or (ident, plan) in seen):
                    raise ValueError("supplement transfer patch or plan coverage differs: " + str(ident))
                seen.add((ident, plan))
                if row["split"] != "train" or row["family"] != "wavetable:pulse":
                    raise ValueError("supplement transfer is not train-only Pulse: " + str(ident))
                values, active = model.values_for(row, contract)
                if (values.get("Source 1 Wavetable Asset") != "pulse" or values.get("Source 1 Type") != "0" or
                        values.get("Source 1 Enabled") != "1" or values.get("Source 2 Enabled") not in ("0", "1") or
                        (values["Source 2 Enabled"] == "1" and values.get("Source 2 Type") != "2") or
                        (values["Source 2 Enabled"] == "0" and active["Source 2 Type"])):
                    raise ValueError("supplement transfer source differs: " + str(ident))
                sources["Noise" if values["Source 2 Enabled"] == "1" else "off"] += 1
                if row["validated"] is not True or row.get("frames") != data.FRAMES:
                    raise ValueError("supplement transfer native row or frames differ: " + str(ident))
                model.validate_energy(row, model.ENERGY_POLICY)
                if (int(arrays["patches"][index]) != ident or int(arrays["plans"][index]) != plan or
                        int(arrays["valid"][index]) != row["valid"]):
                    raise ValueError("supplement transfer numeric identities differ: " + prefix)
                _, count = model.frame_mask(arrays["valid_frames"][index], contract)
                if count != row["valid"] or row["valid"] != (data.FRAMES + contract["feature_hop"] - 1) // contract["feature_hop"]:
                    raise ValueError("supplement transfer frame masks differ: " + prefix)
                plans[plan] += 1
    if seen != {(ident, plan) for ident in range(start, end) for plan in plans}:
        raise ValueError("supplement transfer patch and plan coverage differs")
    return dict(supplement=version, split="train", start=start, end=end, patches=len(fingerprints),
                rows=len(seen), shards=len(expected), plans={str(plan): count for plan, count in plans.items()}, sources=sources,
                transfer_sha256=transfer_sha256, manifest_sha256=metadata["manifest_sha256"])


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
        data.validate_supplement_row(row, spec, bool(spec.get("require_replay")) or row.get("validated") is True)
        if row["plans"] != data.plans(metadata["seed"], ident, "train"):
            plans = [{key: plan[key] for key in ("plan", "pitch", "velocity", "notes", "frames", "seed",
                                                   "release_tail_seconds")} for plan in row["plans"]]
            if plans != data.plans(metadata["seed"], ident, "train"):
                raise ValueError("supplement patch does not use training plans: " + str(ident))
        fingerprint = data.parameter_fingerprint(row["ops"])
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
        fingerprints = {}
        for prefix in prefixes:
            for row in read(dataset / "documents" / (prefix + ".json.gz")):
                if start <= row["patch"] < end:
                    ident = row["patch"]
                    if ident in fingerprints or row.get("parameter_fingerprint") != data.parameter_fingerprint(row["ops"]):
                        raise ValueError("supplement parameter fingerprint differs: " + str(ident))
                    fingerprints[ident] = row["parameter_fingerprint"]
        write(target / "parameter-fingerprints.json", fingerprints)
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


def training_fingerprints(dataset, bases, baseline=None):
    dataset = Path(dataset)
    path = dataset / "parameter-fingerprints.json"
    if path.is_file():
        value = read(path)
        if not isinstance(value, dict):
            raise ValueError("invalid supplement parameter fingerprints")
        fingerprints = {}
        for ident, fingerprint in value.items():
            if not isinstance(ident, str) or not ident.isdigit() or not isinstance(fingerprint, str) or not re.fullmatch("[0-9a-f]{64}", fingerprint):
                raise ValueError("invalid supplement parameter fingerprint")
            ident = int(ident)
            if ident in fingerprints or fingerprint in fingerprints.values():
                raise ValueError("duplicate supplement parameter fingerprint: " + str(ident))
            fingerprints[ident] = fingerprint
    else:
        if (dataset / "transfer.json").is_file() and not (dataset / "documents").is_dir():
            raise ValueError("packaged supplement has no parameter fingerprints; use the native supplement or a package with fingerprints")
        fingerprints = {}
        for row in rows(dataset):
            ident = row["patch"]
            fingerprint = data.parameter_fingerprint(row["ops"])
            if ident in fingerprints or row.get("parameter_fingerprint") != fingerprint or fingerprint in fingerprints.values():
                raise ValueError("duplicate or invalid supplement parameter fingerprint: " + str(ident))
            fingerprints[ident] = fingerprint
    if baseline is not None:
        for ident, fingerprint in baseline.items():
            if ident in fingerprints or not 0 <= ident < data.BASE_END:
                raise ValueError("base and supplement patch IDs overlap: " + str(ident))
            if fingerprint in fingerprints.values():
                other = next(key for key, value in fingerprints.items() if value == fingerprint)
                raise ValueError(f"base and supplement parameters overlap: {ident} and {other}")
    for base in bases:
        if not (Path(base) / "documents").is_dir() or not any((Path(base) / "documents").glob("[0-9]*.json.gz")):
            raise ValueError("base dataset has no native document shards: " + str(base))
        for row in rows(base):
            ident = row["patch"]
            if ident in fingerprints or not 0 <= ident < data.BASE_END:
                raise ValueError("base and supplement patch IDs overlap: " + str(ident))
            if row["theta"]["wave"] == "pulse" and row["split"] != "validation":
                raise ValueError("frozen base Pulse patch is not validation: " + str(ident))
            fingerprint = data.parameter_fingerprint(row["ops"])
            if fingerprint in fingerprints.values():
                other = next(key for key, value in fingerprints.items() if value == fingerprint)
                raise ValueError(f"base and supplement parameters overlap: {ident} and {other}")
    return fingerprints


def baseline_fingerprints(dataset, bases, contract=None):
    import scratch_model as model
    import scratch_transfer as transfer
    if not bases:
        raise ValueError("packaged baseline requires --base native document shards for parameter disjointness")
    dataset = Path(dataset)
    metadata = transfer.read_transfer(dataset, contract or model.vocabulary())
    shards = metadata["shards"]
    manifest = metadata["native_manifest"]
    found, fingerprints = set(), {}
    for base in bases:
        base = Path(base)
        if (base / "transfer.json").is_file():
            raise ValueError("base dataset has no native document shards: " + str(base))
        paths = {}
        for path in [*base.glob("documents/[0-9]*.json.gz"), *base.glob("*/documents/[0-9]*.json.gz")]:
            prefix = path.name.split(".")[0]
            if prefix in shards:
                if prefix in paths:
                    raise ValueError("duplicate native baseline shard: " + prefix)
                paths[prefix] = path
        for prefix, path in sorted(paths.items()):
            if prefix in found:
                raise ValueError("duplicate native baseline shard: " + prefix)
            root = path.parent.parent
            shard = shards[prefix]
            native = shard.get("native", {})
            source = shard.get("source", {})
            marker = root / "completion" / (prefix + ".json")
            if not marker.is_file():
                raise ValueError("missing native baseline completion: " + prefix)
            relative = "documents/" + prefix + ".json.gz"
            label = prefix + ".json.gz"
            if (not native and not source or native and not {relative, label} <= set(native) or
                    source and not {"source_completion_sha256", "labels_sha256", "features_sha256"} <= set(source)):
                raise ValueError("baseline transfer has no native fingerprint provenance: " + prefix)
            if native and model.digest(marker) != shard["completion_sha256"]:
                raise ValueError("native baseline completion differs from transfer: " + prefix)
            if source and model.digest(marker) != source["source_completion_sha256"]:
                raise ValueError("native baseline completion differs from transfer: " + prefix)
            record = read(marker)
            if (not isinstance(record, dict) or not isinstance(record.get("files"), dict) or
                    record.get("start") != shard["start"] or record.get("end") != shard["end"] or
                    record.get("seed") != manifest["seed"] or record.get("schema_sha256") != manifest["schema_sha256"] or
                    record.get("version") != manifest["version"] or record.get("mode") != "render" or
                    record.get("feature_contract") != {key: manifest[key] for key in model.FEATURE_KEYS} or
                    record.get("probe_sha256") != (source.get("probe_sha256") if source else record.get("probe_sha256")) or
                    not isinstance(record.get("probe_sha256"), str) or not re.fullmatch("[0-9a-f]{64}", record["probe_sha256"]) or
                    not {relative, label, prefix + ".json", prefix + ".npz"} <= set(record["files"])):
                raise ValueError("native baseline completion contract differs: " + prefix)
            if native and any(record["files"].get(name) != expected for name, expected in native.items()):
                raise ValueError("native baseline completion files differ from transfer: " + prefix)
            doc_hash = model.digest(path)
            if doc_hash != record["files"][relative] or native and doc_hash != native[relative]:
                raise ValueError("native baseline document hash differs from transfer: " + prefix)
            transfer.validate_documents(root, prefix, record)
            labels = root / label
            expected = record["files"][label]
            if not labels.is_file() or model.digest(labels) != expected or native and expected != native[label]:
                raise ValueError("native baseline labels differ from transfer: " + prefix)
            if source:
                if source["features_sha256"] != record["files"][prefix + ".npz"]:
                    raise ValueError("native baseline features differ from transfer: " + prefix)
                if source["labels_sha256"] != expected:
                    from scratch_combine import SOURCE_LABELS, json_bytes
                    native_labels = read(labels)
                    if not isinstance(native_labels, list) or not all(isinstance(row, dict) and SOURCE_LABELS <= set(row)
                                                                       for row in native_labels):
                        raise ValueError("native baseline labels differ from transfer: " + prefix)
                    encoded = gzip.compress(json_bytes([{key: value for key, value in row.items() if key in SOURCE_LABELS}
                                                        for row in native_labels]), compresslevel=3, mtime=0)
                    if transfer.hash_bytes(encoded) != source["labels_sha256"]:
                        raise ValueError("native baseline labels differ from transfer: " + prefix)
            found.add(prefix)
            ids = set()
            for row in read(path):
                ident = row["patch"]
                if ident in ids or ident in fingerprints or not shard["start"] <= ident < shard["end"]:
                    raise ValueError("native baseline patch IDs differ from transfer: " + prefix)
                ids.add(ident)
                wave = row.get("theta", {}).get("wave")
                if (wave == "pulse" or data.patch(manifest["seed"], ident)["wave"] == "pulse") and (
                        wave != "pulse" or row["split"] != "validation"):
                    raise ValueError("frozen base Pulse patch is not validation: " + str(ident))
                if row.get("family") != "wavetable:" + str(wave):
                    raise ValueError("native baseline family differs: " + str(ident))
                if not isinstance(row.get("ops"), list) or not row["ops"] or row.get("validated") is not True:
                    raise ValueError("native baseline fingerprint provenance differs: " + str(ident))
                fingerprint = data.parameter_fingerprint(row["ops"])
                if "parameter_fingerprint" in row and row["parameter_fingerprint"] != fingerprint:
                    raise ValueError("baseline parameter fingerprint differs: " + str(ident))
                fingerprints[ident] = fingerprint
            if ids != set(range(shard["start"], shard["end"])):
                raise ValueError("native baseline patch IDs differ from transfer: " + prefix)
    if found != set(shards):
        raise ValueError("native baseline does not cover packaged baseline shards: " + ", ".join(sorted(set(shards) - found)))
    return fingerprints


def native_view(dataset, target, selected=None):
    dataset, target = Path(dataset), Path(target)
    target.mkdir()
    manifest = read(dataset / "manifest.json")
    if "supplement" in manifest:
        manifest = {key: value for key, value in manifest.items() if key != "supplement"}
        write(target / "manifest.json", manifest)
    else:
        link(dataset / "manifest.json", target / "manifest.json")
    if (dataset / "render-contract.json").is_file():
        link(dataset / "render-contract.json", target / "render-contract.json")
    for prefix in selected if selected is not None else sorted(
            path.stem for path in (dataset / "completion").glob("[0-9]*.json")):
        for name in (prefix + ".json", prefix + ".json.gz", prefix + ".npz",
                     "completion/" + prefix + ".json", "documents/" + prefix + ".json.gz"):
            link(dataset / name, target / name)


class BaselineStore:
    def __init__(self, store, prefixes):
        self.store, self.prefixes = store, set(prefixes)

    @property
    def capacity(self):
        return getattr(self.store, "capacity", getattr(getattr(self.store, "store", None), "capacity", None))

    @capacity.setter
    def capacity(self, value):
        target = self.store if hasattr(self.store, "capacity") else getattr(self.store, "store", None)
        if target is not None and hasattr(target, "capacity"):
            target.capacity = value

    def owns(self, prefix):
        return prefix in self.prefixes

    def get(self, path):
        return self.store.get(path)

    @property
    def transfer(self):
        return self.store.transfer


def stream_store(dataset, output, contract):
    import scratch_transfer as transfer
    from azure.identity import ManagedIdentityCredential
    from azure.storage.blob import BlobServiceClient
    if not (Path(dataset) / "transfer.json").is_file():
        raise ValueError("--stream requires a packaged baseline")
    metadata = transfer.read_transfer(dataset, contract)
    account = os.environ["PRISM_STORAGE_ACCOUNT"]
    client = BlobServiceClient(f"https://{account}.blob.core.windows.net",
                               credential=ManagedIdentityCredential(client_id=os.environ["AZURE_CLIENT_ID"]))
    output = Path(output).resolve()
    return transfer.BlobStore(client, "data", os.environ["PRISM_DATASET"], metadata,
                              output.parent / (".scratch-shards-" + output.name), temporary=True)


@contextmanager
def streaming(dataset, output, contract, enabled):
    store = stream_store(dataset, output, contract) if enabled else None
    try:
        yield store
    finally:
        if store is not None and hasattr(store, "close"):
            store.close()


def merge_training(dataset, pulse, target, contract, bases=(), store=None):
    import scratch_model as model
    import scratch_transfer as transfer
    dataset, pulse, target = Path(dataset), Path(pulse), Path(target)
    _, spec = training_identity(pulse, contract)
    base_manifest = read(dataset / "manifest.json")
    model.compatible(base_manifest, contract)
    if "supplement" in base_manifest:
        raise ValueError("training baseline cannot be a supplement")
    native_base = not (dataset / "transfer.json").is_file()
    native_pulse = not (pulse / "transfer.json").is_file()
    if store is not None and native_base:
        raise ValueError("--stream requires a packaged baseline")
    baseline = None if native_base else baseline_fingerprints(dataset, bases, contract)
    if native_pulse:
        if native_base:
            check(pulse, [dataset, *bases])
        else:
            check(pulse)
    compare_base = native_base and not native_pulse
    fingerprints = training_fingerprints(pulse, [dataset, *bases] if compare_base else bases if native_base else (),
                                         baseline)
    target.mkdir()
    if native_base and native_pulse:
        base = {path.stem for path in (dataset / "completion").glob("[0-9]*.json")}
        extra = {path.stem for path in (pulse / "completion").glob("[0-9]*.json")}
        if not base or not extra:
            raise ValueError("no scratch dataset shards")
        if base & extra:
            raise ValueError("base and supplement shard IDs overlap")
        ranges = [(source, prefixes) for source, prefixes in ((dataset, base), (pulse, extra))]
        for source, prefixes in ranges:
            for prefix in prefixes:
                record = read(source / "completion" / (prefix + ".json"))
                if source == dataset and not 0 <= record["start"] < record["end"] <= data.BASE_END:
                    raise ValueError("base patch IDs enter the supplement range: " + prefix)
                if source == pulse and not spec["start"] <= record["start"] < record["end"] <= spec["end"]:
                    raise ValueError("supplement patch IDs are outside the reserved range: " + prefix)
        for source, prefixes in ((dataset, base), (pulse, extra)):
            native_view(source, target / ("base" if source == dataset else "pulse"), prefixes)
        for name in ("manifest.json", "render-contract.json"):
            path = target / "base" / name
            if path.is_file():
                path.rename(target / name)
        for part in ("base", "pulse"):
            for path in (target / part).rglob("*"):
                if path.is_file() and path.name not in ("manifest.json", "render-contract.json"):
                    relative = path.relative_to(target / part)
                    destination = target / relative
                    if destination.exists():
                        raise ValueError("base and supplement files overlap: " + str(relative))
                    link(path, destination)
            shutil.rmtree(target / part)
    else:
        def packaged(source, name):
            if (source / "transfer.json").is_file():
                return source
            view = target / (name + "-native")
            native_view(source, view)
            result = target / name
            transfer.package(view, result, contract)
            shutil.rmtree(view)
            return result
        base_path, pulse_path = packaged(dataset, "base"), packaged(pulse, "pulse")
        base, extra = read(base_path / "transfer.json"), read(pulse_path / "transfer.json")
        left, right = base["native_manifest"], extra["native_manifest"]
        model.compatible(left, contract)
        model.compatible(right, contract)
        if any(left[key] != right[key] for key in ("seed", "schema_sha256", "schema_version", "version",
                "energy_policy", "held_out_families", "pitches", "velocities", *model.FEATURE_KEYS)
               if key in left and key in right) or base["schemas"] != extra["schemas"] or (
                base["vocabulary_sha256"] != extra["vocabulary_sha256"]):
            raise ValueError("base and supplement contracts differ")
        if set(base["shards"]) & set(extra["shards"]):
            raise ValueError("base and supplement shard IDs overlap")
        if store is not None and (not store.transfer or store.transfer["manifest_sha256"] != base["manifest_sha256"] or
                                  store.transfer["shards"] != base["shards"]):
            raise ValueError("stream and baseline transfer differ")
        for manifest, bounds in ((base, (0, data.BASE_END)), (extra, (spec["start"], spec["end"]))):
            for prefix, shard in manifest["shards"].items():
                if not bounds[0] <= shard["start"] < shard["end"] <= bounds[1]:
                    raise ValueError("base and supplement patch ranges overlap: " + prefix)
        for source, manifest in ((base_path, base), (pulse_path, extra)):
            for name in ("manifest.json", "contracts/2.0.11.document.json", "contracts/2.0.11.field-values.json",
                         "contracts/scratch-model.json"):
                destination = target / name
                if not destination.exists():
                    link(source / name, destination)
            for prefix in manifest["shards"]:
                for name in (prefix + ".json.gz", prefix + ".npz", "completion/" + prefix + ".json"):
                    destination = target / name
                    if store is not None and source == base_path and name.endswith(".npz"):
                        continue
                    if (source / name).is_file():
                        link(source / name, destination)
        combined = dict(base, shards=dict(base["shards"], **extra["shards"]))
        formats = {base["format"], extra["format"]}
        if formats - {"prism-scratch-transfer-v1", "prism-scratch-transfer-v2"}:
            raise ValueError("base and supplement transfer formats differ")
        if "prism-scratch-transfer-v2" in formats:
            combined["format"] = "prism-scratch-transfer-v2"
        write(target / "transfer.json", combined)
        for part in ("base", "pulse"):
            if (target / part).is_dir():
                shutil.rmtree(target / part)
    training = model.rows(target, contract, BaselineStore(store, base["shards"]) if store is not None else None)
    pulse_ids = set()
    for row, _, _ in training:
        ident = row["patch"]
        if ident >= data.BASE_END:
            if not spec["start"] <= ident < spec["end"] or row["split"] != "train" or (
                    row.get("family") != "wavetable:" + spec["family"] or
                    model.values_for(row, contract)[0].get("Source 1 Wavetable Asset") != spec["family"]):
                raise ValueError("supplement patch is not train-only Pulse: " + str(ident))
            pulse_ids.add(ident)
        elif (row.get("family") == "wavetable:pulse" or
              model.values_for(row, contract)[0].get("Source 1 Wavetable Asset") == "pulse") and row["split"] != "validation":
            raise ValueError("frozen base Pulse patch is not validation: " + str(ident))
    if not pulse_ids or pulse_ids != set(fingerprints):
        raise ValueError("supplement patch IDs and fingerprints differ")
    if {row["split"] for row, _, _ in training} != {"train", "validation"}:
        raise ValueError("training and validation rows required")
    return training


def waveform_results(examples, predictions, contract):
    import scratch_model as model
    asset = next(item for item in contract["outputs"] if item["id"] == "Source 1 Wavetable Asset")
    choices = [model.choice_id(choice) for choice in asset["choices"]]
    if len(examples) != len(predictions) or any(value not in choices for value in predictions):
        raise ValueError("waveform predictions differ from rows or vocabulary")
    result = {split: {choice: {"actual": 0, "predicted": 0, "correct": 0} for choice in choices}
              for split in ("train", "validation")}
    for (row, _, _), prediction in zip(examples, predictions):
        actual = model.values_for(row, contract)[0][asset["id"]]
        counts = result[row["split"]]
        counts[actual]["actual"] += 1
        counts[prediction]["predicted"] += 1
        if actual == prediction:
            counts[actual]["correct"] += 1
    for counts in result.values():
        for value in counts.values():
            value["precision"] = value["correct"] / value["predicted"] if value["predicted"] else None
            value["recall"] = value["correct"] / value["actual"] if value["actual"] else None
    return result


def evaluate_waveforms(examples, contract, trained, batch_size=8, device="cpu"):
    import torch
    import scratch_model as model
    asset = next(item for item in contract["outputs"] if item["id"] == "Source 1 Wavetable Asset")
    position = next(index for index, item in enumerate(model.groups(contract)["categorical"])
                    if item["id"] == asset["id"])
    trained.to(device).eval()
    predictions = []
    with torch.no_grad():
        for start in range(0, len(examples), batch_size):
            features, valid, _, _ = model.tensors(model.batch(examples[start:start+batch_size], contract), device)
            logits = model.split_heads(trained(features, valid)[1], contract, "categorical")[:, position]
            predictions.extend(model.choice_id(asset["choices"][index]) for index in logits.argmax(1).cpu().tolist())
    return waveform_results(examples, predictions, contract)


def training_output(dataset, pulse, output, bases=()):
    output = Path(output)
    paths = [Path(dataset), Path(pulse), *map(Path, bases)]
    if any(output.resolve().is_relative_to(path.resolve()) for path in paths):
        raise ValueError("training output must stay outside source datasets")
    return output


def run_training(dataset, pulse, output, contract, args):
    import scratch_model as model
    output = training_output(dataset, pulse, output, args.base)
    if not args.resume and args.max_steps is None:
        model.new_output(output)
    elif args.resume and not (output / "checkpoint.pt").is_file():
        raise ValueError("resume requires a matching checkpoint")
    destination = args.export_output or output
    if not args.resume or destination != output:
        model.known_output(destination)
    prior = model.digest(output / "checkpoint.pt") if args.resume else None
    with streaming(dataset, output, contract, args.stream) as store, \
         training_view(dataset, pulse, output, contract, args.base, store) as view:
        examples = view
        trained = model.train(examples, contract, output, args.epochs, args.batch_size,
                              args.learning_rate, args.seed, args.device, args.resume, examples.binding,
                              **({"max_steps": args.max_steps} if args.max_steps is not None else {}),
                              **({"family_mixed": True} if args.family_mixed else {}))
        print(json.dumps(evaluate_waveforms(examples, contract, trained, args.batch_size, args.device)), flush=True)
        model.export(trained, contract, destination, checkpoint_path=output / "checkpoint.pt",
                     replace_hash=prior if destination == output else None,
                     coverage_path=output / "coverage.json",
                     allow_unrelated=args.resume and destination == output)


@contextmanager
def training_view(dataset, pulse, output, contract, bases=(), store=None):
    output = training_output(dataset, pulse, output, bases)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent, prefix=".scratch-training-") as temporary:
        target = Path(temporary) / "dataset"
        examples = merge_training(dataset, pulse, target, contract, bases, store)
        try:
            yield examples
        finally:
            import scratch_model as model
            for path in list(model.Feature.cache):
                if path.is_relative_to(target):
                    model.Feature.cache.pop(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "package", "preflight", "train", "evaluate"))
    parser.add_argument("--dataset", type=Path, required=True)
    parser.add_argument("--base", type=Path, action="append", default=[],
                        help="repeat for each frozen base corpus")
    parser.add_argument("--supplement", type=Path, help="Pulse package or native dataset; exact version for preflight")
    parser.add_argument("--supplement-version", choices=data.SUPPLEMENTS, help="explicit version for preflight")
    parser.add_argument("--transfer-sha256", help="exact SHA-256 of the packaged transfer.json")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--start", type=int)
    parser.add_argument("--end", type=int)
    parser.add_argument("--shard-size", type=int, default=100)
    parser.add_argument("--epochs", type=int, default=1)
    parser.add_argument("--batch-size", type=int, default=8)
    parser.add_argument("--max-steps", type=int, help="maximum total optimizer updates; does not support resume")
    parser.add_argument("--family-mixed", action="store_true", help="mix training families in local or streamed batches; does not support resume")
    parser.add_argument("--learning-rate", type=float, default=.001)
    parser.add_argument("--seed", type=int, default=68)
    parser.add_argument("--device", default="cpu")
    parser.add_argument("--shard-cache", type=int)
    parser.add_argument("--stream", action="store_true", help="stream only packaged baseline FP16 shards from Azure")
    parser.add_argument("--vocabulary", type=Path)
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--export-output", type=Path)
    parser.add_argument("--checkpoint", type=Path)
    args, extra = parser.parse_known_args()
    if args.max_steps is not None and args.action != "train":
        parser.error("max-steps is only available for train")
    if args.family_mixed and args.action != "train":
        parser.error("family-mixed is only available for train")
    if args.action == "preflight":
        if extra or args.start is None or args.end is None or not (args.supplement or args.supplement_version):
            parser.error("preflight requires --supplement or --supplement-version, --start and --end")
        if not args.transfer_sha256:
            parser.error("preflight requires --transfer-sha256")
        if args.supplement and args.supplement_version and str(args.supplement) != args.supplement_version:
            parser.error("preflight supplement versions differ")
        import scratch_model
        contract = scratch_model.vocabulary(args.vocabulary or scratch_model.VOCABULARY)
        result = preflight(args.dataset, contract, args.supplement_version or str(args.supplement), args.start, args.end,
                           args.transfer_sha256, args.shard_size)
        print(json.dumps(result))
        return
    if args.supplement_version or args.transfer_sha256:
        parser.error("supplement-version and transfer-sha256 are only available for preflight")
    if args.action == "evaluate":
        if extra or not args.output:
            parser.error("evaluate requires --output and no trainer arguments")
        import scratch_model
        contract = scratch_model.vocabulary(args.vocabulary or scratch_model.VOCABULARY)
        if args.supplement:
            with streaming(args.dataset, args.output, contract, args.stream) as store, \
                 training_view(args.dataset, args.supplement, args.output, contract, args.base, store) as examples:
                trained = scratch_model.model_setup(contract).to(args.device)
                checkpoint = args.checkpoint or args.output / "checkpoint.pt"
                trained.load_state_dict(scratch_model.load_checkpoint(checkpoint, contract)["model"])
                print(json.dumps(evaluate_waveforms(examples, contract, trained, args.batch_size, args.device)))
        else:
            with streaming(args.dataset, args.output, contract, args.stream) as store:
                examples = scratch_model.rows(args.dataset, contract, store)
                trained = scratch_model.model_setup(contract).to(args.device)
                checkpoint = args.checkpoint or args.output / "checkpoint.pt"
                trained.load_state_dict(scratch_model.load_checkpoint(checkpoint, contract)["model"])
                print(json.dumps(evaluate_waveforms(examples, contract, trained, args.batch_size, args.device)))
        return
    if args.action == "train":
        if not args.supplement or not args.output:
            parser.error("train requires --supplement and --output")
        if extra:
            parser.error("unrecognized arguments: " + " ".join(extra))
        import scratch_model
        if min(args.epochs, args.batch_size, args.learning_rate) <= 0:
            parser.error("epochs, batch size and learning rate must be positive")
        if args.max_steps is not None and args.max_steps <= 0:
            parser.error("max steps must be a positive integer")
        if args.max_steps is not None and args.resume:
            parser.error("max-steps does not support resume")
        if args.family_mixed and args.resume:
            parser.error("family-mixed does not support resume")
        if args.shard_cache is not None:
            if args.shard_cache <= 0:
                parser.error("shard cache must be positive")
            scratch_model.Feature.capacity = args.shard_cache
        contract = scratch_model.vocabulary(args.vocabulary or scratch_model.VOCABULARY)
        run_training(args.dataset, args.supplement, args.output, contract, args)
        return
    if extra:
        parser.error("unrecognized arguments: " + " ".join(extra))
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
