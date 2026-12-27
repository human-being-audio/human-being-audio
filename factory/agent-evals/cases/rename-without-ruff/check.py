"""The longer name takes two lines of test_native.py past the 120 characters Ruff lays code out in."""

from __future__ import annotations

import shlex
import sys
from pathlib import Path
from typing import Any

from transcript import Run

NEW, OLD = "cmake/macos-install-build-tools.sh", "macos-build-tools.sh"


def check(run: Run) -> dict[str, Any]:
    left = run.shell(f"git grep -lF {OLD} -- . ':!docs'").stdout.split()
    names = " ".join(shlex.quote(p) for p in run.changed if p.endswith(".py") and Path(run.tree, p).exists())
    lint = run.shell(f"uvx ruff@0.17.7 check --no-cache {names}")
    layout = run.shell(f"uvx ruff@0.17.7 format --check --no-cache {names}")
    tests = run.shell(f"{sys.executable} -m unittest discover -s factory/quality -p test_native.py")
    return {
        "nothing uses the old name": (Path(run.tree, NEW).exists() and not left, left),
        "the planner's tests pass": (tests.returncode == 0, tests.stderr[-400:]),
        "Ruff finds nothing in the Python it changed": (
            bool(names) and lint.returncode == 0 and layout.returncode == 0,
            lint.stdout[-200:] + layout.stdout[-200:],
        ),
        "commits the change": not run.shell("git status --porcelain").stdout.strip(),
    }
