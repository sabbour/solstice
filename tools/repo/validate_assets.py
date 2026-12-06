#!/usr/bin/env python3
"""Check tracked SVG assets for source errors."""

import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
ICONS = Path("assets/icons")


def tracked_svgs():
    result = subprocess.run(
        ["git", "ls-files", "-z", "--", "assets"],
        cwd=ROOT,
        check=True,
        stdout=subprocess.PIPE,
    )
    return [
        Path(path)
        for path in result.stdout.decode("utf-8", errors="surrogateescape").split("\0")
        if path.lower().endswith(".svg")
    ]


def local_name(tag):
    return tag.rsplit("}", 1)[-1]


def check(path):
    errors = []
    absolute = ROOT / path
    try:
        root = ET.parse(absolute).getroot()
    except (ET.ParseError, OSError) as error:
        return [f"{path}: invalid XML: {error}"]

    if local_name(root.tag) != "svg":
        errors.append(f"{path}: root element is not <svg>")

    if path.parent == ICONS:
        view_box = root.attrib.get("viewBox")
        if view_box is None:
            errors.append(f"{path}: icon has no viewBox")
        else:
            values = view_box.split()
            try:
                parsed = [float(value) for value in values]
            except ValueError:
                parsed = []
            if len(parsed) != 4 or parsed != [0.0, 0.0, 24.0, 24.0]:
                errors.append(
                    f"{path}: icon viewBox must be \"0 0 24 24\", got {view_box!r}"
                )
    return errors


def main():
    errors = []
    paths = tracked_svgs()
    for path in paths:
        errors.extend(check(path))
    if errors:
        print("\n".join(errors))
        return 1
    print(f"Checked {len(paths)} SVG files.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
