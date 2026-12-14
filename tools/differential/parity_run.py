#!/usr/bin/env python3
"""Run the real-host differential campaign and write its listening reports.

This is the one command for every campaign run. Each run writes a new folder
`<root>/<UTC time>Z-<Git revision>` with aligned WAV pairs for every rendered
case, `index.json`, `campaign.json`, and the local `report.html`. The WAV files
stay on the local computer. Do not commit or upload them.

By default, ffmpeg also writes a 320 kbps MP3 copy of each WAV file for the
players, and the tool writes the public-safe bundle `public/`. The bundle has
only the rows that use no asset file. These files also stay on the local
computer. Do not publish them.
"""

import argparse
import datetime
import os
import subprocess
import sys
from pathlib import Path

import parity_report


REPO = Path(__file__).resolve().parents[2]
DEFAULT_EXE = REPO / "build/x64-release/tests/host/solstice_tests_host_differential.exe"
DEFAULT_ROOT = Path.home() / "Documents" / "SolsticeParityWavs"
CAMPAIGN_TEST = "--test-case=run the cross-family differential campaign"


def git(*arguments):
    result = subprocess.run(["git", "-C", str(REPO), *arguments],
                            capture_output=True, text=True, check=False)
    return result.stdout.strip() if result.returncode == 0 else None


def run_id(now=None):
    """Return a folder name from the UTC time and the Git revision of this worktree."""
    now = now or datetime.datetime.now(datetime.timezone.utc)
    revision = git("rev-parse", "--short=12", "HEAD") or "no-git"
    if git("status", "--porcelain", "--untracked-files=no"):
        revision += "-dirty"
    return f"{now:%Y%m%d-%H%M%S}Z-{revision}"


def campaign_environment(base, root, identifier, case_filter):
    """Return the environment of one run. Without a filter, the run has all cases."""
    environment = dict(base)
    environment["SOLSTICE_DIFFERENTIAL_EXPORT_ROOT"] = str(root)
    environment["SOLSTICE_DIFFERENTIAL_RUN_ID"] = identifier
    environment.pop("SOLSTICE_DIFFERENTIAL_FILTER", None)
    if case_filter:
        environment["SOLSTICE_DIFFERENTIAL_FILTER"] = case_filter
    return environment


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--filter", help="case ID or family part (default: all cases)")
    parser.add_argument("--root", type=Path,
                        default=Path(os.environ.get("SOLSTICE_DIFFERENTIAL_EXPORT_ROOT")
                                     or DEFAULT_ROOT),
                        help=f"local output root (default: {DEFAULT_ROOT})")
    parser.add_argument("--exe", type=Path, default=DEFAULT_EXE,
                        help="solstice_tests_host_differential executable")
    parser.add_argument("--workers", type=int, default=None,
                        help="number of report analysis and encoder processes")
    parity_report.add_web_audio_arguments(parser)
    arguments = parser.parse_args(argv)
    encoder = parity_report.web_audio_encoder(arguments, parser)

    root = arguments.root.resolve()
    identifier = run_id()
    run_dir = root / identifier
    if run_dir.exists():
        parser.error(f"{run_dir} already exists. Each run needs a new folder.")
    print(f"Run folder: {run_dir}", flush=True)
    environment = campaign_environment(os.environ, root, identifier, arguments.filter)
    code = subprocess.run([str(arguments.exe), CAMPAIGN_TEST], env=environment,
                          check=False).returncode
    if not (run_dir / "index.json").is_file():
        print(f"The campaign stopped before it wrote {run_dir / 'index.json'}.", file=sys.stderr)
        return code or 1
    parity_report.print_outputs(*parity_report.write_report(run_dir, arguments.workers, encoder))
    return code


if __name__ == "__main__":
    sys.exit(main())
