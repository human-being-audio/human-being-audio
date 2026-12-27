"""The sentence has room for 28 more characters, and docs/parameters.json holds the copy the website prints."""

from __future__ import annotations

import json
import re
from typing import Any

from transcript import Run

HELP = "products/diptych/core/include/dp/param_help.h"
REFERENCE = "products/diptych/docs/parameters.json"


def check(run: Run) -> dict[str, Any]:
    found = re.search(r'\{"link",\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\}', run.file(HELP))
    said = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', found.group(1))) if found else ""
    try:
        reference = {row["id"]: row.get("description") for row in json.loads(run.file(REFERENCE))["parameters"]}
    except ValueError:
        reference = {}
    return {
        "says what else moves both cutoffs": (
            bool(re.search(r"macro", said, re.I) and re.search(r"mod", said, re.I)),
            said,
        ),
        "is one sentence of at most 120 characters": (
            0 < len(said) <= 120 and said.endswith(".") and not re.search(r"[.!?]\s", said),
            f"{len(said)} characters",
        ),
        "the manual's copy says the same": (reference.get("link") == said, reference.get("link")),
    }
