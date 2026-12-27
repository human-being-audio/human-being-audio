#!/usr/bin/env python3
"""Run a folder's unittest suite in several processes: run_tests.py factory/quality [--jobs N].

Every CI job waits for factory/quality, and each of its tests stands alone, so CI runs them side by side.
`python3 -m unittest discover -s <folder>` runs the same tests one after another."""

from __future__ import annotations

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import unittest
from collections.abc import Iterator, Sequence
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def names(suite: unittest.TestSuite) -> Iterator[str]:
    for test in suite:
        if isinstance(test, unittest.TestSuite):
            yield from names(test)
        else:
            yield test.id()


def free_cores() -> int:
    """All of them on a quiet computer. Several sessions test at once on a Mac, so a busy one gives what is left, and a
    quarter of its cores at least."""
    cores = os.cpu_count() or 1
    busy = int(os.getloadavg()[0]) if hasattr(os, "getloadavg") else 0
    return max(1, cores // 4, cores - busy)


def run(folder: Path, jobs: int) -> int:
    """The exit status: 0 only when every test discovery found has run and passed."""
    sys.path[:0] = [str(ROOT), str(folder)]
    loader = unittest.TestLoader()
    found = list(names(loader.discover(str(folder))))
    if loader.errors:
        print("\n".join(str(error) for error in loader.errors))
        return 1
    if not found:
        print(f"No tests found in {folder}")
        return 1
    environment = {**os.environ, "PYTHONPATH": os.pathsep.join([str(ROOT), str(folder)])}

    def share(tests: Sequence[str]) -> subprocess.CompletedProcess[str]:
        command = [sys.executable, "-m", "unittest", *tests]
        return subprocess.run(
            command, cwd=ROOT, env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, check=False
        )

    # Neighbours in a file tend to cost alike, so each process takes every Nth test.
    shares = [part for part in (found[start::jobs] for start in range(jobs)) if part]
    failed, ran = False, 0
    with concurrent.futures.ThreadPoolExecutor(len(shares)) as pool:
        for result in pool.map(share, shares):
            ran += sum(int(count) for count in re.findall(r"(?m)^Ran (\d+) tests? in ", result.stdout))
            if result.returncode != 0:
                failed = True
                print(result.stdout)
    print(f"Ran {ran} of {len(found)} tests in {len(shares)} processes: {'FAILED' if failed else 'OK'}")
    return int(failed or ran != len(found))


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--jobs", type=int, default=0, help="processes (default: the free cores)")
    args = parser.parse_args(argv)
    return run(args.folder.resolve(), max(1, args.jobs or free_cores()))


if __name__ == "__main__":
    sys.exit(main())
