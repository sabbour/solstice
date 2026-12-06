#!/usr/bin/env python3
"""Scan added Markdown prose and Changeset entries with the dehedge scanner."""

import argparse
import re
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
SCANNER_DIR = ROOT / "tools" / "prose"
sys.path.insert(0, str(SCANNER_DIR))
import cya_scan  # noqa: E402


GENERATED_PROSE = "docs/specs/CONTROL_MATRIX.md"
FENCE = re.compile(r"^[ ]{0,3}(`{3,}|~{3,})")
HUNK = re.compile(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@")


def git(*arguments):
    result = subprocess.run(
        ["git", *arguments],
        cwd=ROOT,
        check=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    return result.stdout


def changed_paths(base, head):
    arguments = ["diff", "--name-only", "-z", "--diff-filter=ACMRT"]
    if head is None:
        arguments.append(base)
    else:
        arguments.extend([f"{base}...{head}"])
    output = git(*arguments, "--")
    paths = {
        Path(name)
        for name in output.decode("utf-8", errors="surrogateescape").split("\0")
        if name
    }
    if head is None:
        untracked = git("ls-files", "--others", "--exclude-standard", "-z", "--")
        paths.update(
            Path(name)
            for name in untracked.decode(
                "utf-8", errors="surrogateescape"
            ).split("\0")
            if name
        )
    return sorted(
        path
        for path in paths
        if path.suffix.lower() == ".md"
        and path.as_posix() != GENERATED_PROSE
        and (head is not None or (ROOT / path).is_file())
    )


def added_lines(path, base, head):
    if head is None and path.as_posix() in git(
        "ls-files", "--others", "--exclude-standard"
    ).decode("utf-8", errors="surrogateescape").splitlines():
        return list(range(1, len((ROOT / path).read_text(encoding="utf-8").splitlines()) + 1))

    arguments = ["diff", "--unified=0", "--no-color", "--no-renames"]
    if head is None:
        arguments.append(base)
    else:
        arguments.extend([f"{base}...{head}"])
    output = git(*arguments, "--", path.as_posix()).decode(
        "utf-8", errors="surrogateescape"
    )

    result = []
    new_line = None
    for line in output.splitlines():
        match = HUNK.match(line)
        if match:
            new_line = int(match.group(1))
            continue
        if new_line is None or line.startswith("\\ No newline"):
            continue
        if line.startswith("+") and not line.startswith("+++"):
            result.append(new_line)
            new_line += 1
        elif line.startswith("-") and not line.startswith("---"):
            continue
        else:
            new_line += 1
    return result


def ignored_prose_lines(lines, path):
    ignored = set()
    in_fence = None

    if path.parts and path.parts[0] == ".changeset" and lines[:1] == ["---"]:
        for index, line in enumerate(lines, 1):
            ignored.add(index)
            if index > 1 and line == "---":
                break

    for index, line in enumerate(lines, 1):
        match = FENCE.match(line)
        if in_fence is not None:
            ignored.add(index)
            if (
                match
                and match.group(1)[0] == in_fence[0]
                and len(match.group(1)) >= in_fence[1]
            ):
                in_fence = None
            continue
        if match:
            marker = match.group(1)
            in_fence = (marker[0], len(marker))
            ignored.add(index)
        elif line.startswith("    ") or line.startswith("\t"):
            ignored.add(index)
    return ignored


def file_lines(path, head):
    if head is None:
        text = (ROOT / path).read_text(
            encoding="utf-8", errors="surrogateescape"
        )
    else:
        text = git("show", f"{head}:{path.as_posix()}").decode(
            "utf-8", errors="surrogateescape"
        )
    return text.splitlines()


def comparison_base(base, head):
    if head is None:
        return git("merge-base", base, "HEAD").decode("utf-8").strip()
    return base


def scan(path, lines_to_scan, head):
    lines = file_lines(path, head)
    ignored = ignored_prose_lines(lines, path)
    selected = sorted(set(lines_to_scan) - ignored)
    text = "\n".join(
        line if number in selected else ""
        for number, line in enumerate(lines, 1)
    )
    return cya_scan.scan(text, path.as_posix())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--head")
    mode.add_argument("--worktree", action="store_true")
    arguments = parser.parse_args()
    head = arguments.head if not arguments.worktree else None
    base = comparison_base(arguments.base, head)

    paths = changed_paths(base, head)
    hits = 0
    for path in paths:
        hits += scan(path, added_lines(path, base, head), head)
    if paths:
        print(f"\n{hits} hit(s)." if hits else "Clean: no fine print found.")
    else:
        print("No changed prose to scan.")
    return 1 if hits else 0


if __name__ == "__main__":
    raise SystemExit(main())
