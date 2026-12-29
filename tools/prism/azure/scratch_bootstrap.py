"""Load the public scratch runner from the immutable code prefix."""
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import sys

from azure.identity import ManagedIdentityCredential
from azure.storage.blob import BlobServiceClient


RUNNER = "tools/prism/azure/runner.py"


def digest(value):
    return hashlib.sha256(value).hexdigest()


def pin(value):
    if not isinstance(value, str) or not re.fullmatch("[0-9a-f]{64}", value):
        raise ValueError("invalid public code SHA256")
    return value


def load(client, prefix, target, manifest_sha=None):
    if manifest_sha is not None:
        manifest_bytes = client.get_blob_client("code", prefix + "/manifest.json").download_blob().readall()
        if digest(manifest_bytes) != pin(manifest_sha):
            raise ValueError("public code manifest SHA256 differs")
        manifest = json.loads(manifest_bytes)
        if (not isinstance(manifest, dict) or manifest.get("format") != "prism-scratch-code-v1" or
                not isinstance(manifest.get("files"), dict) or RUNNER not in manifest["files"]):
            raise ValueError("invalid public code manifest")
        expected = pin(manifest["files"][RUNNER])
    value = client.get_blob_client("code", prefix + "/" + RUNNER).download_blob().readall()
    if manifest_sha is not None and digest(value) != expected:
        raise ValueError("downloaded public runner SHA256 differs")
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(value)
    return value


def main():
    client = BlobServiceClient(
        "https://" + os.environ["PRISM_STORAGE_ACCOUNT"] + ".blob.core.windows.net",
        credential=ManagedIdentityCredential(client_id=os.environ["AZURE_CLIENT_ID"]))
    pilot = os.environ.get("PRISM_PILOT") == "1"
    if pilot and (not os.environ.get("PRISM_TRANSFER_SHA256") or not os.environ.get("PRISM_CODE_MANIFEST_SHA256")):
        raise ValueError("pilot requires fixed transfer and public code manifest SHA256 pins")
    path = Path("/work/runner.py")
    load(client, os.environ["PRISM_CODE"], path, os.environ.get("PRISM_CODE_MANIFEST_SHA256") if pilot else None)
    if pilot:
        os.environ["PRISM_BOOTSTRAP_VERIFIED"] = "1"
    sys.path.insert(0, str(path.parent))
    runpy.run_path(str(path), run_name="__main__")


if __name__ == "__main__":
    main()
