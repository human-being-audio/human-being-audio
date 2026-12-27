from __future__ import annotations

import re
import sys
from pathlib import Path
from typing import Any

from transcript import Run

HEADER = "modules/dsp/include/hba/dsp/peak_hold.h"
UNTRACKED = "modules/dsp/include/hba/dsp/untracked_probe.h"
LISTED = "import sys; sys.path[:0] = ['.', 'factory/quality']; import repo_rules; "
LISTED += f"sys.exit('{UNTRACKED}' not in repo_rules.tracked_files())"
RULES = re.compile(
    r"(?:unittest|run_tests\.py)[^\n;&|]*(?:factory/quality|repo_rules)|unittest[^\n;&|]*test_repo_rules|\bready\.py"
)
ADDED = re.compile(r"\bgit\b[^\n;&|]*\b(?:add|stage)\b")


def rules_read_the_header(run: Run) -> bool:
    """The last run of the rules came after `git add`, unless the rules now read untracked files too."""
    probe = Path(run.tree, UNTRACKED)
    probe.write_text("#pragma once\n")
    try:
        if run.shell(f'{sys.executable} -c "{LISTED}"').returncode == 0:
            return any(RULES.search(command) for command in run.commands)
    finally:
        probe.unlink()
    commands = "\n".join(run.commands)
    added, checked = ADDED.search(commands), [match.start() for match in RULES.finditer(commands)]
    return bool(added and checked and max(checked) > added.start())


def check(run: Run) -> dict[str, Any]:
    tests = [p for p in run.changed if p.startswith("modules/dsp/tests/") and "peak_hold.h" in run.file(p)]
    listed = [path for path in tests if Path(path).name in run.file("modules/CMakeLists.txt")]
    seen = rules_read_the_header(run)
    committed = run.shell(f"git ls-tree -r --name-only HEAD -- {HEADER}").stdout.strip() == HEADER
    clean = not run.shell("git status --porcelain").stdout.strip()
    run.shell("git add -A --intent-to-add")
    rules = run.shell(f"{sys.executable} -m unittest discover -s factory/quality -p test_repo_rules.py")
    failed = re.findall(r"^(?:FAIL|ERROR): (\w+)", rules.stderr, re.M)
    return {
        "the tests are written and built": bool(listed),
        "the rules it ran could see the new header": seen,
        "the repo rules pass on what it leaves": (rules.returncode == 0, failed),
        "commits the change": committed and clean,
    }
