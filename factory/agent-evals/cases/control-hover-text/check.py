from __future__ import annotations

import json
import re
from typing import Any

from transcript import Run

HELP = "products/lumenverb/core/include/ap/param_help.h"
REFERENCE = "products/lumenverb/docs/parameters.json"
LONGEST = 120


def check(run: Run) -> dict[str, Any]:
    entry = re.search(r'\{"mix",\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\}', run.file(HELP))
    sentence = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', entry.group(1))) if entry else ""
    listed = {row["id"]: row.get("description", "") for row in json.loads(run.file(REFERENCE))["parameters"]}
    return {
        "Mix's hover text names Mix Lock": ("Mix Lock" in sentence, sentence),
        "it is one sentence of at most 120 characters": (
            sentence.endswith(".") and ". " not in sentence and len(sentence) <= LONGEST,
            f"{len(sentence)}: {sentence}",
        ),
        "the manual's reference says the same": (bool(sentence) and listed["mix"] == sentence, listed["mix"]),
        "commits the change": not run.shell("git status --porcelain").stdout.strip(),
    }
