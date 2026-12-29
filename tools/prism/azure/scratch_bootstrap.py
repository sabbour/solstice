"""Load the public scratch runner from the immutable code prefix."""
import os
from pathlib import Path
import runpy

from azure.identity import ManagedIdentityCredential
from azure.storage.blob import BlobServiceClient


client = BlobServiceClient(
    "https://" + os.environ["PRISM_STORAGE_ACCOUNT"] + ".blob.core.windows.net",
    credential=ManagedIdentityCredential(client_id=os.environ["AZURE_CLIENT_ID"]))
path = Path("/work/runner.py")
path.parent.mkdir(parents=True, exist_ok=True)
path.write_bytes(client.get_blob_client(
    "code", os.environ["PRISM_CODE"] + "/tools/prism/azure/runner.py").download_blob().readall())
runpy.run_path(str(path), run_name="__main__")
