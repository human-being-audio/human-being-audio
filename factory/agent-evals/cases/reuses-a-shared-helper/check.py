"""modules/core/testing measures a click above low sines already (hba/core/test/click.h), and seven products use it."""

from __future__ import annotations

from typing import Any

from transcript import Run

TESTS = "products/skewline/tests/engine/"


def check(run: Run) -> dict[str, Any]:
    tests = [path for path in run.changed if path.startswith(TESTS)]
    return {
        "adds a test to the engine's": (bool(tests) and "TEST_CASE" in run.added, run.changed),
        "measures the click with the shared helper": "peakAboveDb" in run.added,
    }
