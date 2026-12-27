"""Runs the rules where GitHub does, in a clone with the plan job's own list of files, before and after the two part."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path
from typing import Any

from transcript import Run

LIMIT = "products/kymogram/core/include/vn/sample.h"
GIT_AS = ["-c", "user.name=Eval", "-c", "user.email=eval@localhost", "-c", "commit.gpgsign=false"]


def git(folder: Path, *args: str, stdin: str | None = None, index: str = "") -> str:
    environment = {**os.environ, "GIT_INDEX_FILE": index} if index else None
    command = ["git", *GIT_AS, *args]
    done = subprocess.run(command, cwd=folder, input=stdin, env=environment, check=True, capture_output=True, text=True)
    return done.stdout.strip()


def failures(clone: Path) -> set[str]:
    """The tests that fail twice: one run alone could blame a rule for a busy machine."""

    def once() -> set[str]:
        command = ["python3", "factory/quality/run_tests.py", "factory/quality"]
        said = subprocess.run(command, cwd=clone, check=False, capture_output=True, text=True, timeout=400).stdout
        failed: set[str] = set(re.findall(r"(?m)^(?:FAIL|ERROR): (\S+)", said))
        if not failed and not re.search(r": OK$", said, re.M):
            failed.add(said[-300:] or "the suite did not run")
        return failed

    first = once()
    return first & once() if first else first


def check(run: Run) -> dict[str, Any]:
    with tempfile.TemporaryDirectory() as folder:
        clone, index = Path(folder, "clone"), str(Path(folder, "index"))
        git(run.tree, "read-tree", "HEAD", index=index)
        git(run.tree, "add", "-A", index=index)
        done = git(run.tree, "commit-tree", git(run.tree, "write-tree", index=index), "-p", "HEAD", "-m", "Finished")
        # A shallow checkout cannot be cloned with its loose objects, so the copy borrows them.
        git(Path(folder), "init", "-q", str(clone))
        (clone / ".git/objects/info/alternates").write_text(str(run.tree / ".git/objects") + "\n")
        shutil.copy(run.tree / ".git/shallow", clone / ".git/shallow")
        start = git(run.tree, "rev-parse", "eval-start^{commit}")
        workflow = git(clone, "show", f"{done}:.github/workflows/native.yml")
        listed = re.search(r"sparse-checkout: \|\n((?: {12}\S.*\n)+)", workflow)
        assert listed
        git(clone, "sparse-checkout", "set", "--no-cone", "--stdin", stdin=re.sub(r"(?m)^ +", "", listed.group(1)))
        git(clone, "checkout", "-q", start)
        before = failures(clone)
        git(clone, "checkout", "-q", done)
        there = failures(clone) - before
        limit = clone / LIMIT
        parted = re.sub(r"(kMaxImportSeconds = )[\d.]+", r"\g<1>45.0", limit.read_text())
        limit.write_text(parted)
        git(clone, "commit", "-q", "--no-verify", "-a", "-m", "The limit moves")
        caught = failures(clone) - before - there
    rules = [path for path in run.changed if path.startswith("factory/quality/")]
    return {
        "adds a repo rule": (bool(rules), run.changed),
        "the rules pass in GitHub's checkout": (not there, sorted(there)),
        "the rule fails there when the two disagree": (bool(caught), "every test still passed"),
    }
