"""Job entry point for PRISM training on Azure Container Apps.

It downloads one dataset prefix and one code prefix from blob storage with the
job's managed identity, runs the training script, and uploads everything that
the script writes to the output folder. It uploads changed output files every minute too, so metrics.jsonl shows each
epoch and a replica timeout keeps the last checkpoint.

Environment:
  AZURE_CLIENT_ID        client ID of the user-assigned identity
  PRISM_STORAGE_ACCOUNT  storage account name
  PRISM_RUN_ID           output prefix in the "models" container
  PRISM_DATASET          prefix in the "data" container
  PRISM_CODE             prefix in the "code" container
  PRISM_ENTRY            script path inside the code prefix
  PRISM_ARGS             extra arguments for the script; {data} and {out} name the folders
"""
import json
import os
import re
import shlex
import subprocess
import sys
import threading
import time
from pathlib import Path

from azure.identity import ManagedIdentityCredential
from azure.storage.blob import BlobServiceClient

WORK = Path("/work")
DATA, CODE, OUT = WORK / "data", WORK / "code", WORK / "out"
# Each sync uploads only changed files, so metrics.jsonl in blob storage shows each epoch soon after it ends.
SYNC_SECONDS = int(os.environ.get("PRISM_SYNC_SECONDS", "60"))


def service():
    credential = ManagedIdentityCredential(client_id=os.environ["AZURE_CLIENT_ID"])
    account = os.environ["PRISM_STORAGE_ACCOUNT"]
    return BlobServiceClient(f"https://{account}.blob.core.windows.net", credential=credential)


def download(client, container, prefix, target):
    prefix = prefix.strip("/") + "/"
    count = size = 0
    cc = client.get_container_client(container)
    for blob in cc.list_blobs(name_starts_with=prefix):
        path = target / blob.name[len(prefix):]
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, "wb") as f:
            cc.download_blob(blob.name, max_concurrency=8).readinto(f)
        count += 1
        size += blob.size
    if count == 0:
        raise SystemExit(f"no blobs under {container}/{prefix}")
    print(f"downloaded {count} files, {size / 1e9:.2f} GB from {container}/{prefix}", flush=True)


def download_metadata(client, prefix, target):
    container = client.get_container_client("data")
    root = prefix.strip("/") + "/"
    for blob in container.list_blobs(name_starts_with=root):
        name = blob.name[len(root):]
        if (name not in ("manifest.json", "transfer.json",
                         "contracts/2.0.11.document.json", "contracts/2.0.11.field-values.json",
                         "contracts/scratch-model.json") and
                not re.fullmatch("completion/[0-9]+\\.json", name) and
                not (re.fullmatch("[0-9]+\\.json\\.gz", name))):
            continue
        path = target / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("wb") as stream:
            container.download_blob(blob.name, max_concurrency=8).readinto(stream)


def download_resume(client, run_id, target):
    container = client.get_container_client("models")
    names = ("checkpoint.pt", "coverage.json", "metrics.jsonl", "model.onnx", "manifest.json")
    present = {blob.name for blob in container.list_blobs(name_starts_with=run_id + "/")}
    if run_id + "/checkpoint.pt" not in present:
        raise ValueError("scratch resume requires a cloud checkpoint")
    for name in names:
        if run_id + "/" + name in present:
            with (target / name).open("wb") as stream:
                container.download_blob(run_id + "/" + name, max_concurrency=8).readinto(stream)


uploaded = {}
upload_lock = threading.Lock()


def upload(client, run_id):
    with upload_lock:
        cc = client.get_container_client("models")
        for path in OUT.rglob("*"):
            if not path.is_file():
                continue
            if os.environ.get("PRISM_STREAM") == "1" and path.name not in {
                    "checkpoint.pt", "coverage.json", "metrics.jsonl", "model.onnx",
                    "manifest.json", "train.log", "job.json"}:
                continue
            stat = path.stat()
            key = (stat.st_size, stat.st_mtime_ns)
            if uploaded.get(path) == key:
                continue
            with open(path, "rb") as f:
                cc.upload_blob(f"{run_id}/{path.relative_to(OUT).as_posix()}", f,
                               overwrite=True, max_concurrency=8)
            uploaded[path] = key


def gpu_name():
    try:
        import torch
        return torch.cuda.get_device_name(0) if torch.cuda.is_available() else "none"
    except Exception as e:
        return f"error: {e}"


def main():
    run_id = os.environ["PRISM_RUN_ID"]
    client = service()
    for d in (DATA, CODE, OUT):
        d.mkdir(parents=True, exist_ok=True)
    started = time.time()
    download(client, "code", os.environ["PRISM_CODE"], CODE)
    if os.environ.get("PRISM_STREAM") == "1":
        download_metadata(client, os.environ["PRISM_DATASET"], DATA)
        if os.environ.get("PRISM_RESUME") == "1":
            download_resume(client, run_id, OUT)
    else:
        download(client, "data", os.environ["PRISM_DATASET"], DATA)

    stop = threading.Event()

    def sync():
        while not stop.wait(SYNC_SECONDS):
            try:
                upload(client, run_id)
            except Exception as e:
                print(f"periodic upload failed: {e}", flush=True)

    threading.Thread(target=sync, daemon=True).start()
    # PRISM_ARGS can place the folders with {data} and {out}. Otherwise the
    # runner adds --data and --out.
    arguments = os.environ.get("PRISM_ARGS", "")
    if "{data}" in arguments or "{out}" in arguments:
        extra = [a.replace("{data}", str(DATA)).replace("{out}", str(OUT)) for a in shlex.split(arguments)]
    else:
        extra = ["--data", str(DATA), "--out", str(OUT), *shlex.split(arguments)]
    command = [sys.executable, "-u", str(CODE / os.environ["PRISM_ENTRY"]), *extra]
    print("running:", " ".join(command), flush=True)
    scratch = os.environ.get("PRISM_STREAM") == "1"
    log_path = WORK / "train.log" if scratch else OUT / "train.log"
    with open(log_path, "wb") as log, subprocess.Popen(
            command, cwd=CODE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT) as process:
        for line in process.stdout:
            sys.stdout.buffer.write(line)
            sys.stdout.flush()
            log.write(line)
            log.flush()
        code = process.wait()
    stop.set()
    if scratch:
        import shutil
        shutil.copyfile(log_path, OUT / "train.log")
    (OUT / "job.json").write_text(json.dumps({
        "run_id": run_id, "exit_code": code, "gpu": gpu_name(),
        "seconds": round(time.time() - started, 1),
        "dataset": os.environ["PRISM_DATASET"], "code": os.environ["PRISM_CODE"],
        "replica": os.environ.get("CONTAINER_APP_REPLICA_NAME", ""),
    }, indent=2))
    upload(client, run_id)
    print(f"uploaded outputs to models/{run_id}, exit code {code}", flush=True)
    sys.exit(code)


if __name__ == "__main__":
    main()
