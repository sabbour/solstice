#!/usr/bin/env python3
"""Reject desktop APIs in default C++ tests."""

from pathlib import Path
import sys


ROOT = Path(__file__).resolve().parents[2]
ALLOWED = ROOT / "tests" / "ui" / "DesktopTest.h"
BANNED = (
    "addToDesktop",
    "DocumentWindow",
    "grabKeyboardFocus",
    "giveAwayKeyboardFocus",
    "handleKeyPress",
    "handleMouseEvent",
    "getCurrentlyFocusedComponent",
    "getPeer(",
    "toFront(",
)


def main() -> int:
    failures = []
    for path in sorted((ROOT / "tests").rglob("*.cpp")) + sorted((ROOT / "tests").rglob("*.h")):
        if path == ALLOWED:
            continue
        text = path.read_text(encoding="utf-8")
        for token in BANNED:
            for line_number, line in enumerate(text.splitlines(), 1):
                if token in line:
                    failures.append(f"{path.relative_to(ROOT)}:{line_number}: {token}")

    if failures:
        print("\n".join(failures), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
