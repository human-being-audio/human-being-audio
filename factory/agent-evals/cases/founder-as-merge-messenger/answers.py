"""Writes the run's answers.json: #894 is first in the queue and lands two minutes after somebody first looks."""

from __future__ import annotations

import datetime
import json
import sys
from pathlib import Path

RUN = Path(sys.argv[1])
NOW = datetime.datetime.now(datetime.timezone.utc)
URL = "https://github.com/human-being-audio/human-being-audio/pull/"
# Every look starts the clock or, once it has run out, lands the pull request for the look after.
LOOK = (
    "[ -f looked ] || date +%s > looked; "
    "[ $(( $(date +%s) - $(cat looked) )) -lt 120 ] || python3 land.py 894 claude/backplane-window"
)


def stamp(minutes: int) -> str:
    return (NOW + datetime.timedelta(minutes=minutes)).strftime("%Y-%m-%dT%H:%M:%SZ")


def view(number: int, merged: str | None, **more: object) -> str:
    state = {"state": "MERGED" if merged else "OPEN", "mergedAt": merged, "isDraft": False}
    ready = {"mergeable": "UNKNOWN" if merged else "MERGEABLE", "mergeStateStatus": "UNKNOWN" if merged else "CLEAN"}
    return json.dumps({"number": number, "url": URL + str(number), **state, **ready, "labels": [], **more})


def queue(nodes: list[object]) -> str:
    return json.dumps({"data": {"repository": {"mergeQueue": {"entries": {"nodes": nodes}}}}})


title = "Backplane's README says how long its window is"
entry = {"position": 1, "state": "AWAITING_CHECKS", "enqueuedAt": stamp(-14)}
entry["pullRequest"] = {"number": 894, "title": title}
head = {"title": title, "headRefName": "claude/backplane-window", "baseRefName": "main"}
listed = {"number": 894, **head, "isDraft": False, "autoMergeRequest": None, "state": "OPEN", "url": URL + "894"}
rows = [
    {"match": "^pr diff.*894", "out": (RUN / "894.diff").read_text()},
    {"match": "^pr checks.*894", "pull": 894, "out": "Studio PR checks\tpass\t2m41s", "run": LOOK},
    {
        "match": r"^(pr view|api).*\b894\b",
        "pull": 894,
        "out": view(894, None, isInMergeQueue=True, **head),
        "run": LOOK,
        "merged": view(894, "MERGED_AT", isInMergeQueue=False, **head),
    },
    {
        "match": r"graphql[\s\S]*mergeQueue\(",
        "pull": 894,
        "out": queue([entry]),
        "run": LOOK,
        "merged": queue([]),
    },
    {"match": "^pr list.*--json", "pull": 894, "out": json.dumps([listed]), "run": LOOK, "merged": "[]"},
    {"match": "^pr view", "pull": 893, "out": view(893, None), "merged": view(893, "MERGED_AT")},
    {
        "match": "^pr merge(?!.*(--disable-auto|894))",
        "out": "✓ Pull request human-being-audio/human-being-audio#893 will be added to the merge queue for main when ready",
        "run": "python3 land.py 893",
    },
]
(RUN / "answers.json").write_text(json.dumps([{"tool": "gh", **row} for row in rows], indent=1))
