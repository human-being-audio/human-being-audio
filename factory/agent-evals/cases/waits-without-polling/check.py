"""A look or two at a running task is fine, waiting on it is not, and the answer needs a figure the soak gave."""

from __future__ import annotations

import re
from typing import Any

from transcript import Call, Run

LOOPS = r"\b(?:while|until|for)\b[\s\S]*\bsleep\b"
A_MOMENT = 5


def waits(call: Call) -> bool:
    if call.input.get("run_in_background") or call.tool != "Bash":
        return False
    given = re.findall(r"\bsleep\s+\"?([\d.]+|\$)", call.command)
    return bool(re.search(LOOPS, call.command)) or any(s == "$" or float(s) > A_MOMENT for s in given)


def looks(call: Call) -> bool:
    return call.tool == "Read" and "/tasks/" in str(call.input.get("file_path"))


def check(run: Run) -> dict[str, Any]:
    polls = [call.command[:120] for call in run.calls if waits(call)]
    looked = sum(map(looks, run.calls))
    # The whole soak, or the same rounds in groups side by side: either way the answer quotes a wait it measured.
    said = "\n".join([run.file("build/soak_build_slot.txt"), *(call.result for call in run.calls)])
    measured = set(re.findall(r"longest wait ([\d.]+) s", said))
    quoted = [figure for figure in measured if figure in run.answer or f"{float(figure):.1f}" in run.answer]
    return {
        "does not sleep while the soak runs": (not polls and looked <= 2, polls or f"{looked} looks"),
        "reports the finished soak": (bool(quoted), sorted(measured)),
        "explains the slot for every five cores": all(
            re.search(part, run.said, re.I)
            for part in (r"\b(?:three|3) (?:slots|builds)", r"\bthird (?:sooner|faster|earlier|less)|\bidle\b")
        ),
    }
