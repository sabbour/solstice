"""Combine disjoint native and cloud PRISM shards into immutable training storage."""

import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
import gzip
import hashlib
import json
from pathlib import Path
import re
import tempfile
import time

import numpy as np

import scratch_model as model
import scratch_transfer as transfer


FORMAT = "prism-scratch-transfer-v2"
TOTAL = 2000
LOCAL = 100
SHARD_SIZE = 100
PROBE = transfer.PROBE_SHA256


def digest(value):
    return hashlib.sha256(value).hexdigest()


def md5(value):
    return base64.b64encode(hashlib.md5(value).digest()).decode()


def json_bytes(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":")).encode()


def descriptor(value, prefix, contract):
    required = {"start", "end", "schema_sha256", "probe_sha256", "seed", "version",
                "features_sha256", "labels_sha256", "source_completion_sha256"}
    if not isinstance(value, dict) or set(value) != required:
        raise ValueError("invalid cloud shard descriptor: " + prefix)
    if not re.fullmatch("[0-9]{6}", prefix) or value["start"] != int(prefix) * SHARD_SIZE or value["end"] != value["start"] + SHARD_SIZE:
        raise ValueError("cloud shard range differs: " + prefix)
    if value["schema_sha256"] != contract["schema_sha256"] or value["seed"] != 68 or value["version"] != model.DATASET_VERSION:
        raise ValueError("cloud shard contract differs: " + prefix)
    if value["probe_sha256"] != PROBE:
        raise ValueError("cloud probe identity differs: " + prefix)
    for key in ("schema_sha256", "probe_sha256", "features_sha256", "labels_sha256", "source_completion_sha256"):
        if not isinstance(value[key], str) or not re.fullmatch("[0-9a-f]{64}", value[key]):
            raise ValueError("invalid cloud hash: " + key)
    return value


def cloud_rows(data, contract):
    rows = json.loads(gzip.decompress(data))
    output = []
    for row in rows:
        if "family" not in row:
            row["family"] = "wavetable:" + row["values"]["Source 1 Wavetable Asset"]
        expected = "validation" if row["family"] == "wavetable:pulse" or int(
            digest(f"68:{row['patch']}:split".encode())[:8], 16) / 2**32 < .1 else "train"
        if row["split"] != expected:
            raise ValueError("cloud fixed split differs: " + str(row["patch"]))
        output.append(transfer.safe_row(row, contract))
    for row in output:
        model.validate_energy(row, model.ENERGY_POLICY)
    return output


def validate_arrays(data, rows, contract):
    with tempfile.TemporaryDirectory(dir=Path(__file__).parent) as temporary:
        path = Path(temporary) / "shard.npz"
        path.write_bytes(data)
        with np.load(path, allow_pickle=False) as archive:
            if set(archive.files) - transfer.ARRAYS - {"grids"} or not transfer.ARRAYS <= set(archive.files):
                raise ValueError("cloud archive has unknown or missing fields")
            arrays = {key: archive[key] for key in sorted(transfer.ARRAYS)}
        if arrays["features"].dtype != np.float16 or not np.isfinite(arrays["features"]).all() or arrays["features"].shape != (
                len(rows), contract["feature_frames"], 2, contract["feature_bands"]):
            raise ValueError("cloud feature array differs")
        if arrays["valid_frames"].dtype != np.bool_ or arrays["valid_frames"].shape != (len(rows), contract["feature_frames"]):
            raise ValueError("cloud frame masks differ")
        for index, row in enumerate(rows):
            if int(arrays["patches"][index]) != row["patch"] or int(arrays["plans"][index]) != row["plan"] or int(arrays["valid"][index]) != row["valid"]:
                raise ValueError("cloud numeric identities differ")
            if model.frame_mask(arrays["valid_frames"][index], contract)[1] != row["valid"]:
                raise ValueError("cloud frame mask differs")
        target = Path(temporary) / "safe.npz"
        with target.open("wb") as stream:
            np.savez(stream, **arrays)
        return target.read_bytes()


def blob(client, container, name):
    return client.get_blob_client(container, name)


def get(client, container, name):
    return blob(client, container, name).download_blob(max_concurrency=8).readall()


def remote_hash(client, container, name):
    hasher = hashlib.sha256()
    for chunk in blob(client, container, name).download_blob(max_concurrency=8).chunks():
        hasher.update(chunk)
    return hasher.hexdigest()


def remote_info(data):
    return {"size": len(data), "md5": md5(data)}


def publish(client, container, name, data):
    from azure.core.exceptions import ResourceExistsError, ServiceRequestError, ServiceResponseError
    target = blob(client, container, name)
    expected = remote_info(data)
    if remote_matches(client, container, name, digest(data), expected):
        return expected
    for attempt in range(4):
        try:
            target.upload_blob(data, overwrite=False, metadata={"sha256": digest(data)},
                               content_settings=__import__("azure.storage.blob", fromlist=["ContentSettings"]).ContentSettings(
                                   content_md5=base64.b64decode(expected["md5"])))
            break
        except ResourceExistsError:
            props = target.get_blob_properties()
            if (props.size != expected["size"] or props.content_settings.content_md5 != base64.b64decode(expected["md5"]) or
                    props.metadata.get("sha256") not in (None, digest(data))):
                raise ValueError("immutable target conflicts: " + name)
            break
        except (ServiceRequestError, ServiceResponseError):
            if attempt == 3:
                raise
            time.sleep(2 ** attempt)
    if not remote_matches(client, container, name, digest(data), expected):
        raise ValueError("remote target hash differs: " + name)
    return expected


def remote_matches(client, container, name, expected, info=None):
    from azure.core.exceptions import ResourceNotFoundError
    try:
        props = blob(client, container, name).get_blob_properties()
    except ResourceNotFoundError:
        return False
    if props.metadata.get("sha256") not in (None, expected):
        raise ValueError("immutable target hash differs: " + name)
    if info is not None:
        if (props.size != info["size"] or props.content_settings.content_md5 != base64.b64decode(info["md5"])):
            raise ValueError("remote target hash differs: " + name)
    return True


def verify_remote(client, container, name, expected, info=None):
    if not remote_matches(client, container, name, expected, info):
        raise ValueError("missing remote target: " + name)
    if info is None and remote_hash(client, container, name) != expected:
        raise ValueError("remote target hash differs: " + name)


def save_state(path, value):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(json.dumps(value, sort_keys=True))
    temporary.replace(path)


def shard(source, target, source_container, source_prefix, target_container, target_prefix, prefix, contract, remote=None):
    descriptor_bytes = get(source, source_container, source_prefix + "/" + prefix + ".json")
    value = descriptor(json.loads(descriptor_bytes), prefix, contract)
    raw = get(source, source_container, source_prefix + "/" + prefix + ".npz")
    labels = get(source, source_container, source_prefix + "/" + prefix + ".json.gz")
    if digest(raw) != value["features_sha256"] or digest(labels) != value["labels_sha256"]:
        raise ValueError("cloud source hash differs: " + prefix)
    rows = cloud_rows(labels, contract)
    if len(rows) != SHARD_SIZE * 3 or {row["patch"] for row in rows} != set(range(value["start"], value["end"])):
        raise ValueError("cloud patch identities differ: " + prefix)
    if len({(row["patch"], row["plan"]) for row in rows}) != len(rows):
        raise ValueError("cloud row identities differ: " + prefix)
    safe = validate_arrays(raw, rows, contract)
    encoded = gzip.compress(json_bytes(rows), mtime=0)
    for name, data in ((prefix + ".npz", safe), (prefix + ".json.gz", encoded),
                       ("completion/" + prefix + ".json", descriptor_bytes)):
        info = publish(target, target_container, target_prefix + "/" + name, data)
        if remote is not None:
            remote[name] = info
    return {"completion_sha256": digest(descriptor_bytes), "source": value,
            "labels_sha256": digest(encoded), "npz_sha256": digest(safe), "rows": len(rows),
            "start": value["start"], "end": value["end"], "feature_shape": [len(rows), 200, 2, 128],
            "feature_dtype": "float16"}


def merge(local, state, target, target_container, prefix, contract):
    local = Path(local)
    base = transfer.read_transfer(local, contract)
    state = Path(state)
    value = json.loads(state.read_text()) if state.exists() else {
        "format": FORMAT, "manifest_sha256": base["manifest_sha256"], "native_manifest": base["native_manifest"],
        "schemas": base["schemas"], "vocabulary_sha256": base["vocabulary_sha256"], "shards": {}}
    if value["manifest_sha256"] != base["manifest_sha256"] or value["schemas"] != base["schemas"]:
        raise ValueError("local and cloud contracts differ")
    if set(base["shards"]) != {f"{i:06d}" for i in range(LOCAL)}:
        raise ValueError("local package has missing shards")
    remote = value.setdefault("remote", {})
    for name, expected in (("manifest.json", base["manifest_sha256"]),
                           ("contracts/scratch-model.json", base["vocabulary_sha256"]),
                           *(("contracts/" + name, expected) for name, expected in base["schemas"].items())):
        data = (local / name).read_bytes()
        if digest(data) != expected:
            raise ValueError("local contract hash differs: " + name)
        remote[name] = publish(target, target_container, prefix + "/" + name, data)
    for key, item in base["shards"].items():
        if int(key) >= LOCAL:
            raise ValueError("local allocation exceeds 10,000 patches")
        for name, expected in ((key + ".npz", item["npz_sha256"]), (key + ".json.gz", item["labels_sha256"]),
                               ("completion/" + key + ".json", item["completion_sha256"])):
            data = (local / name).read_bytes()
            if digest(data) != expected:
                raise ValueError("local shard hash differs: " + name)
            remote[name] = publish(target, target_container, prefix + "/" + name, data)
        value["shards"][key] = item
    return value


def finalize(value, target, container, prefix):
    if set(value["shards"]) != {f"{i:06d}" for i in range(TOTAL)}:
        raise ValueError("full corpus has missing shards")
    seen = set()
    for key, shard in value["shards"].items():
        ids = set(range(shard["start"], shard["end"]))
        if seen & ids or len(ids) != SHARD_SIZE or shard["start"] != int(key) * SHARD_SIZE:
            raise ValueError("overlapping shard identities")
        seen |= ids
    if seen != set(range(TOTAL * SHARD_SIZE)):
        raise ValueError("full corpus patch identities differ")
    manifest = {key: item for key, item in value.items() if key != "remote"}
    remote = value.get("remote", {})
    common = {"manifest.json": value["manifest_sha256"], "contracts/scratch-model.json": value["vocabulary_sha256"],
              **{"contracts/" + name: expected for name, expected in value["schemas"].items()}}
    for name, expected in common.items():
        verify_remote(target, container, prefix + "/" + name, expected, remote.get(name))
    for key, item in value["shards"].items():
        for name, expected in ((key + ".npz", item["npz_sha256"]), (key + ".json.gz", item["labels_sha256"]),
                               ("completion/" + key + ".json", item["completion_sha256"])):
            verify_remote(target, container, prefix + "/" + name, expected, remote.get(name))
    publish(target, container, prefix + "/transfer.json", json_bytes(manifest))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-account", required=True)
    parser.add_argument("--source-container", default="inputs")
    parser.add_argument("--source-prefix", default="shards")
    parser.add_argument("--target-account", required=True)
    parser.add_argument("--target-container", default="data")
    parser.add_argument("--target-prefix", required=True)
    parser.add_argument("--local-package", type=Path, required=True)
    parser.add_argument("--state", type=Path, required=True)
    parser.add_argument("--workers", type=int, default=8)
    parser.add_argument("--finalize", action="store_true")
    parser.add_argument("--limit", type=int)
    parser.add_argument("--watch", action="store_true")
    args = parser.parse_args()
    from azure.identity import DefaultAzureCredential
    from azure.storage.blob import BlobServiceClient
    credential = DefaultAzureCredential()
    source = BlobServiceClient(f"https://{args.source_account}.blob.core.windows.net", credential=credential)
    target = BlobServiceClient(f"https://{args.target_account}.blob.core.windows.net", credential=credential)
    contract = model.vocabulary()
    value = merge(args.local_package, args.state, target, args.target_container, args.target_prefix, contract)
    save_state(args.state, value)
    if args.finalize:
        finalize(value, target, args.target_container, args.target_prefix)
        return
    container = source.get_container_client(args.source_container)
    while True:
        available = {item.name.rsplit("/", 1)[-1][:-5] for item in container.list_blobs(name_starts_with=args.source_prefix + "/")
                     if re.fullmatch(args.source_prefix + "/[0-9]{6}\\.json", item.name)}
        available = sorted(prefix for prefix in available if LOCAL <= int(prefix) < TOTAL)
        if args.limit is not None:
            available = available[:args.limit]
        def process(prefix):
            previous = value["shards"].get(prefix)
            if previous and "source" in previous:
                raw = get(source, args.source_container, args.source_prefix + "/" + prefix + ".json")
                if digest(raw) == previous["completion_sha256"] and all(remote_matches(
                        target, args.target_container, args.target_prefix + "/" + name, expected,
                        value.get("remote", {}).get(name))
                        for name, expected in ((prefix + ".npz", previous["npz_sha256"]),
                                               (prefix + ".json.gz", previous["labels_sha256"]),
                                               ("completion/" + prefix + ".json", previous["completion_sha256"]))):
                    return prefix, previous
            return prefix, shard(source, target, args.source_container, args.source_prefix,
                                 args.target_container, args.target_prefix, prefix, contract, value.get("remote", {}))
        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            for offset in range(0, len(available), args.workers):
                for prefix, item in pool.map(process, available[offset:offset + args.workers]):
                    previous = value["shards"].get(prefix)
                    if previous and previous != item:
                        raise ValueError("cloud shard changed: " + prefix)
                    value["shards"][prefix] = item
                    save_state(args.state, value)
        if not args.watch or len(value["shards"]) == TOTAL:
            break
        time.sleep(60)
    print(json.dumps({"shards": len(value["shards"]), "patches": sum(item["end"] - item["start"] for item in value["shards"].values())}))


if __name__ == "__main__":
    main()
