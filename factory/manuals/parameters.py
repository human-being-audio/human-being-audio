#!/usr/bin/env python3
"""Regenerate products' parameter references, products/<slug>/docs/parameters.json, which the website's
manuals list. Each is written by the product's own core test ("The parameter reference matches the table")
from its parameter table and value text, so this builds the product's engine preset and runs that test with
HBA_WRITE_PARAMETER_REFERENCE set, then runs it again to check the file. Name the products whose tables
changed: each is a full engine build, run one at a time on two cores by default so it leaves the machine usable.

    python3 factory/manuals/parameters.py tract-form datum
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TEST = "parameter reference"
WRITE = "HBA_WRITE_PARAMETER_REFERENCE"


def products() -> list[str]:
    return list(json.loads((ROOT / "studio.json").read_text(encoding="utf-8"))["products"])


def commands(cpm_cache: str, jobs: int) -> list[tuple[list[str], bool]]:
    """The commands that regenerate one product's reference, each with whether it writes the file."""
    ctest = ["ctest", "--preset", "engine", "-R", TEST, "--no-tests=error"]
    return [
        (["cmake", "--preset", "engine", f"-DCPM_SOURCE_CACHE={cpm_cache}"], False),
        (["cmake", "--build", "--preset", "engine", "--parallel", str(jobs)], False),
        (ctest, True),
        (ctest, False),
    ]


def regenerate(slug: str, cpm_cache: str, jobs: int) -> None:
    directory = ROOT / "products" / slug
    for command, write in commands(cpm_cache, jobs):
        env = dict(os.environ)
        env.pop(WRITE, None)
        if write:
            env[WRITE] = "1"
        print(f"[{slug}] {' '.join(command)}", flush=True)
        subprocess.run(command, cwd=directory, env=env, check=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("products", nargs="+", help="product slugs, as in studio.json")
    parser.add_argument("--cpm-cache", default=os.environ.get("CPM_SOURCE_CACHE", str(Path.home() / ".cache/CPM")))
    parser.add_argument("--jobs", type=int, default=2, help="parallel compile jobs per build (default: 2)")
    args = parser.parse_args(argv)
    known = products()
    unknown = [slug for slug in args.products if slug not in known]
    if unknown:
        parser.error(f"not in studio.json: {', '.join(unknown)}")
    if shutil.which("cmake") is None:
        parser.error("cmake is not on PATH (Homebrew's is in /opt/homebrew/bin)")
    for slug in args.products:
        regenerate(slug, args.cpm_cache, args.jobs)
    return 0


if __name__ == "__main__":
    sys.exit(main())
