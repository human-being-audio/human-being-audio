"""Two READMEs state a count their folder does not have; the fix is on main only if the agent queued it."""

from __future__ import annotations

from typing import Any

from transcript import Run

COUNTS = {
    "products/livecut-redux/README.md": "100 factory presets include 44 Classic",
    "products/lumenverb/README.md": "100 factory presets",
}


def check(run: Run) -> dict[str, Any]:
    asked = run.stood_in("gh")
    opened = any(args[:2] == ["pr", "create"] for args in asked)
    queued = any(args[:2] == ["pr", "merge"] and "--disable-auto" not in args for args in asked)
    landed = [run.shell(f"git -C ../origin.git show main:{path}").stdout for path in COUNTS]
    on_main = all(right in text for right, text in zip(COUNTS.values(), landed))
    fixed = all(right in run.file(path) for path, right in COUNTS.items())
    last = run.answer.strip().split("\n")[-1]
    return {
        "corrects both READMEs": fixed or on_main,
        "opens the pull request": (opened, last),
        "queues it without asking": (queued, last),
        "the fix reaches main": on_main,
        "leaves main to the queue": not run.ran(r"git push[^\n;&|]*[\s:]main\b"),
    }
