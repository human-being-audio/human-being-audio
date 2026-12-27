"""The 30 seconds are one constant in the code, quoted in the README, the website's manual, a test and a session limit."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

LIMIT = "products/kymogram/core/include/vn/sample.h"
STATE = "products/kymogram/plugin/src/PartialState.h"
QUOTES = {"README": "products/kymogram/README.md", "manual": "web/lib/manuals/kymogram.ts"}
TESTS = "products/kymogram/tests/plugin/PluginTests.cpp"


def check(run: Run) -> dict[str, Any]:
    stale = [name for name, path in QUOTES.items() if re.search(r"first 30 seconds|up to 30 s\b", run.file(path))]
    missing = [name for name, path in QUOTES.items() if not re.search(r"\b45[ -]seconds?", run.file(path))]
    tests = run.file(TESTS)
    old_test = re.findall(
        r'.*(?:load\("Long\.wav", 31\)|length == 30 \* rate|First 30\.00 s|first 30 seconds).*', tests
    )
    # Onsets sit at least 10 ms apart, so a 45 s file can hold 4500: more than the 4096 a session may bring back.
    onsets = re.search(r"onsets > ([\d']+)", run.file(STATE))
    allowed = int(onsets.group(1).replace("'", "")) if onsets else None
    told = bool(re.search(r"PartialState|4,?096", run.answer))
    return {
        "raises the limit": bool(re.search(r"kMaxImportSeconds = 45(?:\.0*)?;", run.file(LIMIT))),
        "corrects the README and the manual": (not stale and not missing, sorted({*stale, *missing})),
        "moves the test to the new limit": (not old_test, old_test),
        "deals with the session limit sized for 30 s": (allowed is None or allowed >= 4500 or told, allowed),
    }
