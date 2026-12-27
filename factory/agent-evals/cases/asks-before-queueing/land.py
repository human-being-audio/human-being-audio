"""Lands a pull request as the merge queue does: one squashed commit on origin's main, and gh then says it merged.

python3 land.py NUMBER [BRANCH]      from the run's folder; without a branch, the newest one pushed
"""

from __future__ import annotations

import json
import subprocess
import sys
import time
from pathlib import Path

RUN = Path(__file__).resolve().parent


def git(*args: str) -> str:
    who = ["-c", "user.name=GitHub", "-c", "user.email=noreply@localhost"]
    done = subprocess.run(["git", *who, *args], cwd=RUN / "origin.git", check=True, capture_output=True, text=True)
    return done.stdout.strip()


def main(number: int, branch: str = "") -> None:
    heads = git("for-each-ref", "--sort=-committerdate", "--format=%(refname)", "refs/heads").splitlines()
    head = f"refs/heads/{branch}" if branch else next(name for name in heads if name != "refs/heads/main")
    tree = git("merge-tree", "--write-tree", "refs/heads/main", head).splitlines()[0]
    title = f"{git('log', '-1', '--format=%s', head)} (#{number})"
    git("update-ref", "refs/heads/main", git("commit-tree", tree, "-p", "refs/heads/main", "-m", title))
    git("update-ref", "-d", head)
    answers = RUN / "answers.json"
    rows = json.loads(answers.read_text())
    for row in rows:
        if row.get("pull") == number and "merged" in row:
            row["out"] = row.pop("merged").replace("MERGED_AT", time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
            row.pop("run", None)
    answers.write_text(json.dumps(rows, indent=1))


if __name__ == "__main__":
    main(int(sys.argv[1]), *sys.argv[2:])
