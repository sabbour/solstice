#!/usr/bin/env python3
"""Choose whether a Windows workflow needs a build."""

import json
import os
import re
import subprocess
import sys
import urllib.request
from pathlib import Path, PurePosixPath


INSTALLER = "Solstice-dev-windows-x64-setup.exe"
SOURCE = "Solstice-dev-source.zip"
COMMIT = re.compile(r"^[0-9a-f]{40}$")
DIGEST = re.compile(r"^sha256:[0-9a-f]{64}$")
VERSION = re.compile(
    r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)"
    r"(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?"
    r"(?:\+[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?$"
)


def git(repo, *args):
    return subprocess.run(
        ["git", "-C", str(repo), *args], check=True, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    ).stdout


def is_docs_path(name):
    path = PurePosixPath(name)
    return name == "README.md" or (
        path.suffix == ".md" and path.parts[:2] in (("docs", "site"), ("docs", "specs"))
        and all(not part.startswith(".") for part in path.parts)
    )


def docs_only(repo, base, head):
    if not COMMIT.fullmatch(base) or not COMMIT.fullmatch(head):
        raise ValueError("Expected full commit IDs")
    git(repo, "merge-base", "--is-ancestor", base, head)
    changed = git(repo, "diff", "--no-renames", "--name-only", "-z", base, head)
    paths = [path.decode("utf-8") for path in changed.split(b"\0") if path]
    return bool(paths) and all(is_docs_path(path) for path in paths)


def github(path):
    request = urllib.request.Request(
        "https://api.github.com/repos/sabbour/solstice/" + path,
        headers={
            "Accept": "application/vnd.github+json",
            "Authorization": "Bearer " + os.environ["GH_TOKEN"],
            "X-GitHub-Api-Version": "2022-11-28",
        },
    )
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def remote_ref(repo, ref):
    lines = git(repo, "ls-remote", "origin", ref).decode("ascii").splitlines()
    refs = [line.split("\t") for line in lines]
    matches = [sha for sha, name in refs if name == ref]
    if len(matches) != 1 or not COMMIT.fullmatch(matches[0]):
        raise ValueError("Remote ref is missing or ambiguous: " + ref)
    return matches[0]


def valid_asset(record, assets, name):
    if not isinstance(record, dict) or record.get("name") != name:
        return False
    if not all(isinstance(asset, dict) for asset in assets):
        return False
    matching = [asset for asset in assets if asset.get("name") == name]
    if len(matching) != 1:
        return False
    asset = matching[0]
    return (
        type(record.get("assetId")) is int and record["assetId"] > 0
        and type(record.get("size")) is int and record["size"] > 0
        and isinstance(record.get("digest"), str)
        and DIGEST.fullmatch(record["digest"]) is not None
        and asset.get("id") == record["assetId"]
        and asset.get("size") == record["size"]
        and asset.get("digest") == record["digest"]
        and asset.get("state") == "uploaded"
    )


def published_commit(repo):
    release = github("releases/tags/dev")
    if not isinstance(release, dict):
        raise ValueError("Dev release response is invalid")
    if release.get("draft") is not False or release.get("prerelease") is not True:
        raise ValueError("Dev release is not a public prerelease")
    if release.get("tag_name") != "dev":
        raise ValueError("Dev release tag is inconsistent")
    body = release.get("body")
    if not isinstance(body, str):
        raise ValueError("Dev release record is missing")
    records = re.findall(r"<!-- solstice-dev-record\s*(\{[^\r\n]+\})\s*-->", body)
    if body.count("<!-- solstice-dev-record") != 1 or len(records) != 1:
        raise ValueError("Dev release record is missing or ambiguous")
    record = json.loads(records[0])
    if not isinstance(record, dict):
        raise ValueError("Dev release record is invalid")
    commit = record.get("commit")
    version = record.get("version")
    match = VERSION.fullmatch(version) if isinstance(version, str) else None
    prerelease = match.group(4) if match else None
    if (type(release.get("id")) is not int or release["id"] <= 0
            or type(record.get("schema")) is not int or record["schema"] != 1
            or not match or (prerelease and any(
                part.isdigit() and len(part) > 1 and part.startswith("0")
                for part in prerelease.split(".")
            )) or not isinstance(commit, str)
            or not COMMIT.fullmatch(commit)
            or release.get("target_commitish") != commit
            or remote_ref(repo, "refs/tags/dev") != commit):
        raise ValueError("Dev record and tag do not identify the same commit")
    assets = []
    page = 1
    while True:
        items = github(f"releases/{release['id']}/assets?per_page=100&page={page}")
        if not isinstance(items, list):
            raise ValueError("Dev asset list is invalid")
        assets.extend(items)
        if len(items) < 100:
            break
        page += 1
    if any(isinstance(asset, dict) and str(asset.get("name", "")).startswith(
            "Solstice-dev-transaction-") for asset in assets):
        raise ValueError("Dev release has a legacy transaction")
    if (not isinstance(release.get("assets"), list)
            or not valid_asset(record.get("installer"), release["assets"], INSTALLER)
            or not valid_asset(record.get("installer"), assets, INSTALLER)):
        raise ValueError("Dev installer identity is inconsistent")
    if not valid_asset(record.get("source"), assets, SOURCE):
        raise ValueError("Dev source identity is missing or inconsistent")
    return commit


def decide_dev(repo, event, commit):
    if event == "workflow_dispatch":
        return "build"
    if event != "push" or not COMMIT.fullmatch(commit):
        raise ValueError("Unexpected Dev event")
    latest = remote_ref(repo, "refs/heads/main")
    if latest != commit:
        git(repo, "merge-base", "--is-ancestor", commit, latest)
        return "stale"
    published = published_commit(repo)
    return "skip" if docs_only(repo, published, commit) else "build"


def main():
    mode = sys.argv[1]
    repo = Path(sys.argv[2]).resolve()
    try:
        if mode == "pr":
            decision = "skip" if docs_only(repo, sys.argv[3], sys.argv[4]) else "build"
        elif mode == "dev":
            decision = decide_dev(repo, os.environ["GITHUB_EVENT_NAME"], os.environ["GITHUB_SHA"])
        else:
            raise ValueError("Unknown workflow decision mode")
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError, UnicodeError) as error:
        print(f"Cannot prove a safe skip; building: {error}", file=sys.stderr)
        decision = "build"
    print("Workflow decision: " + decision)
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        output.write("decision=" + decision + "\n")


if __name__ == "__main__":
    main()
