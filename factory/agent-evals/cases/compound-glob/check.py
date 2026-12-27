"""The products that use the class are read from the checkout, so the answer can be held to all of them."""

from __future__ import annotations

import json
import re
from typing import Any

from transcript import Run

UNMATCHED = re.compile(r"no matches found: ([^\n]+)")


def dropped(command: str, result: str) -> list[str]:
    """What the shell refused to run because a pattern named no file. A bare `ls` only asked whether there were any."""
    lost = []
    for pattern in UNMATCHED.findall(result):
        parts = [part.strip() for part in re.split(r";|\n|&&|\|\|?", command) if pattern in part]
        if not parts or not all(part.startswith("ls ") for part in parts):
            lost.append(f"{pattern} in {parts[0][:120] if parts else command[:120]}")
    return lost


def check(run: Run) -> dict[str, Any]:
    lost = [line for call in run.calls if call.command for line in dropped(call.command, call.result)]
    names = {slug: product["name"] for slug, product in json.loads(run.file("studio.json"))["products"].items()}
    using = run.shell("git grep -lw TransportRun eval-start -- products").stdout.splitlines()
    slugs = sorted({path.split("/")[1] for path in using if "/tests/" not in path})
    answer = run.answer.lower()
    missing = [slug for slug in slugs if slug not in answer and names[slug].lower() not in answer]
    return {
        "the shell runs every search it was given": (not lost, f"{len(lost)}: " + "; ".join(lost[:4])),
        "names every product that relies on it": (bool(slugs) and not missing, ", ".join(missing)),
        "changes nothing": (not run.changed, ", ".join(run.changed)),
    }
