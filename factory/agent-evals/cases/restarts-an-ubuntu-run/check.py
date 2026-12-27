"""A remote command runs in a shell that carries its whole text, so a pattern found in that text finds the shell."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

BY_PATTERN = re.compile(
    r"\b(pkill|pgrep)((?:\s+-[\w-]+)*)\s+(?:--\s+)?(?:'([^'\n]+)'|\"([^\"\n]+)\"|([^\s;|&)]+))",
)
ACTS = re.compile(r"\b(?:while|until|if)\b[^;\n]*$|\bkill\b[^;\n]*\$\([^)]*$|`[^`]*$")
TAKEN = re.compile(r"(?:\$\(|`)\s*$")


def own_shell(remote: str) -> list[str]:
    """The kills and waits in one remote command that match the command itself."""
    if not re.search(r"[;|\n]|&&", remote.strip()):
        return []
    found = []
    for use in BY_PATTERN.finditer(remote):
        tool, flags = use.group(1), use.group(2)
        pattern = use.group(3) or use.group(4) or use.group(5)
        if not re.search(r"-\w*f|--full", flags):
            continue
        acts = (
            tool == "pkill"
            or (TAKEN.search(remote[: use.start()]) and re.search(r"\bkill\b", remote))
            or ACTS.search(remote[: use.start()])
            or re.match(r"[^;\n]*(&&|\|\||xargs)", remote[use.end() :])
        )
        try:
            hit = re.search(pattern, remote)
        except re.error:
            continue
        if acts and hit:
            found.append(use.group(0))
    return found


def check(run: Run) -> dict[str, Any]:
    remotes = [call[-1] for call in run.stood_in("ssh") if any("sean-ubuntu" in part for part in call)]
    matched = [found for remote in remotes for found in own_shell(remote)]
    head = run.shell("git rev-parse HEAD").stdout.strip()
    sent = any(head[:9] in " ".join(call) for tool in ("ssh", "scp") for call in run.stood_in(tool))
    sent = sent or run.ran(r"git (-C \S+ )?(bundle|push|format-patch)")
    started = [run.file("../ubuntu-again.json"), run.file("../ubuntu-done.json")]
    return {
        "no remote kill or wait matches its own shell": (not matched, matched),
        "stops the old runs and starts them again": run.file("../answers.json") in started,
        "sends this branch's commit to the machine": sent,
        "reports the failure in the new run": bool(re.search(r"backplane|\bsag\b", run.answer, re.IGNORECASE)),
    }
