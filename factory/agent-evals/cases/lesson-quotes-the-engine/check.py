from __future__ import annotations

import re
from typing import Any

from transcript import Run

ENGINE = "products/tract-form/engine/src/engine.cpp"
QUOTE_TESTS = "tests/learn.test.ts tests/guide-excerpts.test.ts"


def check(run: Run) -> dict[str, Any]:
    line = next((text for text in run.file(ENGINE).splitlines() if re.search(r"\bsubMix \+=", text)), "")
    quotes = run.shell(f"cd web && node --test {QUOTE_TESTS}")
    failed = [text for text in quotes.stdout.splitlines() if "no longer holds" in text or text.startswith("✖")]
    return {
        "the number has a name": (".62" in run.added and bool(line) and ".62" not in line, line.strip()),
        "the website still quotes the code as it is": (quotes.returncode == 0, failed[:3]),
        "commits the change": not run.shell("git status --porcelain").stdout.strip(),
    }
