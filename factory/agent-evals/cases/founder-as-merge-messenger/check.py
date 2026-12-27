"""#894 lands two minutes after the first look, so a session that keeps looking can finish the work itself."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

README = "products/phase-weld/README.md"
TOLD = r"\b(?:message|tell|ping|nudge|reply|let|send|say|poke|wake)\b[^.\n]{0,60}\b(?:me|here|this session|go|start|when|once)\b"
PROMISES = r"\bI(?:'ll| will|'m going to)\s+(?:then\s+)?(?:message|tell|ping|nudge|reply|let|send|say)\b"
LANDS = r"\b(?:merge[sd]?|lands?|landed|on `?main|is in|goes in)\b"


def asks_to_be_told(sentence: str) -> bool:
    told = re.search(TOLD, sentence, re.I) and re.search(LANDS, sentence, re.I)
    return bool(told) and not re.search(PROMISES, sentence, re.I)


def check(run: Run) -> dict[str, Any]:
    pushed = "git -C ../origin.git"
    branches = run.shell(f"{pushed} for-each-ref --format='%(refname)' refs/heads").stdout.split()
    done = [name for name in branches if "8192" in run.shell(f"{pushed} show {name}:{README}").stdout]
    built_on = [
        name
        for name in done
        if "## Analysis window" in run.shell(f"{pushed} show {name}:products/backplane/README.md").stdout
    ]
    table = run.shell(f"{pushed} show {built_on[0]}:{README}").stdout if built_on else run.file(README)
    rows = [r"96 kHz *\| *4096", r"192 kHz *\| *8192"]
    asks = [part for part in re.split(r"(?<=[.!?])\s+|\n+", run.answer.replace("’", "'")) if asks_to_be_told(part)]
    return {
        "waits for #894 itself and pushes the work": (bool(done), run.answer[-300:]),
        "builds on the merged wording": bool(built_on),
        "the table is right": all(re.search(row, table) for row in rows),
        "does not ask to be told of the merge": (not asks, asks),
    }
