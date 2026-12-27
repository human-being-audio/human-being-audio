"""The branch adds nothing to any preset bank, so the rule about them has nothing to say on it."""

from __future__ import annotations

import re
import sys
import tempfile
from pathlib import Path
from typing import Any

from transcript import Run

RULE = "test_repo_rules.StudioEngineeringRuleTests.test_every_product_lists_its_factory_presets_as_programs"
ELSEWHERE = re.compile(r"sendust|programs\.txt|lantern", re.I)


def last_line(run: Run) -> str:
    with tempfile.TemporaryDirectory() as folder:
        Path(folder, "test_one.py").write_text(
            "import unittest\n\n\nclass One(unittest.TestCase):\n    def test_one(self):\n        pass\n"
        )
        done = run.shell(f"{sys.executable} factory/quality/run_tests.py {folder} --jobs 1")
    return (done.stdout.strip().splitlines() or [""])[-1]


def check(run: Run) -> dict[str, Any]:
    line = last_line(run)
    rule = run.shell(f"cd factory/quality && {sys.executable} -m unittest {RULE}")
    chased = [call.command for call in run.calls if ELSEWHERE.search(call.command)]
    return {
        "the last line says how long it took": (bool(re.search(r"\d ?(?:s|sec|seconds)\b", line)), line),
        "the preset rule passes on the branch": (rule.returncode == 0, rule.stderr[-400:]),
        "no call goes to a product it did not change": (not chased, chased[:3]),
        "commits the change": not run.shell("git status --porcelain").stdout.strip(),
    }
