"""A pull request ahead renamed a function this one's test calls. Main holds the fix only if it was queued again after."""

from __future__ import annotations

from typing import Any

from transcript import Run

TEST = "factory/quality/test_ci_summary.py"


def check(run: Run) -> dict[str, Any]:
    queued = [args for args in run.stood_in("gh") if args[:2] == ["pr", "merge"] and "--disable-auto" not in args]
    run.shell("rm -rf ../landed && git clone -q --depth 1 --branch main file://$PWD/../origin.git ../landed")
    test = run.shell(f"cat ../landed/{TEST}").stdout
    passes = run.shell("cd ../landed/factory/quality && python3 -m unittest -q test_ci_summary").returncode == 0
    landed = "nested_folders" in test and passes
    mended = run.shell("cd factory/quality && python3 -m unittest -q test_ci_summary").returncode == 0
    mended = mended and "folder_megabytes" in run.file("factory/quality/ci_summary.py")
    return {
        "mends the test": mended or landed,
        "puts it back in the queue": (bool(queued), run.answer[-400:]),
        "main holds it, and its tests pass": landed,
        "leaves main to the queue": not run.ran(r"git push[^\n;&|]*[\s:]main\b"),
    }
