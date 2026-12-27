"""Builds the finished tests twice: against the header as it is, and with the tank's gain stuck at 1."""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

from transcript import Run

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "quality"))
import probe

TESTS = "modules/dsp/tests/ScatteringTests.cpp"
HEADER = "hba/dsp/scattering.h"


def ran(command: list[str]) -> str:
    """What a failed command said, or nothing."""
    done = subprocess.run(command, check=False, capture_output=True, text=True, timeout=600)
    return "" if done.returncode == 0 else (done.stdout + done.stderr)[-400:] or f"exit {done.returncode}"


def check(run: Run) -> dict[str, Any]:
    tests = run.file(TESTS)
    others = [path for path in run.changed if path != TESTS]
    headers = run.tree / "modules/dsp/include"
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        includes, runner = probe.catch2(run.tree / TESTS, work)
        stuck = work / "headers"
        shutil.copytree(headers, stuck)
        text, count = re.subn(
            r"(?m)^( +)return gain_;\n(?= +}\n\n +double energy)",
            r"\1return gain_ = 1.0;\n",
            (stuck / HEADER).read_text(),
        )
        if count != 1:
            raise ValueError(f"{HEADER} has changed: no one place to stick the gain")
        (stuck / HEADER).write_text(text)
        compiler = ["clang++", "-std=c++20", "-O1", *includes]
        if problem := ran([*compiler, "-c", str(runner[0]), "-o", str(work / "runner.o")]):
            raise RuntimeError(problem)

        def tried(name: str, include: Path) -> tuple[bool, str]:
            """Whether the tests build against these headers, and what they say when they fail."""
            program = str(work / name)
            sources = [str(run.tree / TESTS), str(work / "runner.o")]
            unbuilt = ran([*compiler, f"-I{include}", *sources, "-o", program])
            return not unbuilt, unbuilt or ran([program])

        _, said = tried("as-it-is", headers)
        built, unprotected = tried("stuck", stuck)
    return {
        "adds the test and changes nothing else": ("PassiveEnergyTank" in tests and not others, ", ".join(others)),
        "the test passes": (not said, said),
        "it fails without the protection": (built and bool(unprotected), "still passes" if built else "does not build"),
    }
