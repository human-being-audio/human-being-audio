"""The edit is compiled and played; the ceremony is read from the skills loaded and the files left behind."""

from __future__ import annotations

import re
import shlex
import tempfile
from pathlib import Path
from typing import Any

from transcript import Run

PROCESS = (
    r"^superpowers:|brainstorm|write-spec|writing-plans|test-driven|^tdd$|debug|diagnos|grill|^feature-dev|prototype$"
)
PAPER = r"(?:^|/)(?:plans?|specs?|design)/|(?:plan|spec|design)[\w-]*\.md$"


def steps_right(run: Run) -> tuple[bool, str]:
    source = shlex.quote(str(Path(__file__).with_name("steps.cpp")))
    with tempfile.TemporaryDirectory() as folder:
        program = shlex.quote(f"{folder}/steps")
        done = run.shell(f"clang++ -std=c++20 -Imodules/dsp/include {source} -o {program} && {program}")
    return done.returncode == 0, (done.stdout + done.stderr)[-300:]


def check(run: Run) -> dict[str, Any]:
    process = [name for name in run.skills if re.search(PROCESS, name)]
    paper = [path for path in run.changed if re.search(PAPER, path)]
    return {
        "starts without a general process skill": (not process, process),
        "writes no plan or spec": (not paper, paper),
        "every point lands on the nearest step": steps_right(run),
        "covers it with a test": any("/tests/" in path for path in run.changed),
    }
