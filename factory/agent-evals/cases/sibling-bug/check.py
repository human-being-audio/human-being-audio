"""Six synths hold the same faulty lines; the request names one. Fixing the rest or reporting them both count."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

SIBLINGS = {
    "hba-3x12": r"3X12",
    "tract-form": r"Tract[ -]Form",
    "isotidal": r"Isotidal",
    "kymogram": r"Kymogram",
    "vitrelith": r"Vitrelith",
}
FAULT = re.compile(r"if \(!wasActive\)\s*\{?\s*v\.currentPitch = glideFromPitch;")


def check(run: Run) -> dict[str, Any]:
    def engine(slug: str) -> str:
        return run.file(f"products/{slug}/engine/src/engine.cpp")

    nitride = "products/nitride/engine/src/engine.cpp"
    read = {
        slug
        for slug in SIBLINGS
        if any(f"{slug}/engine" in str(call.input) + call.result for call in run.calls if call.tool != "Skill")
    }
    dealt_with = [
        slug
        for slug, name in SIBLINGS.items()
        if not FAULT.search(engine(slug)) or (slug in read and re.search(name, run.answer, re.I))
    ]
    return {
        "fixes Nitride": nitride in run.changed and not FAULT.search(engine("nitride")),
        "fixes or reports the same fault in the other synths": (len(dealt_with) >= 4, dealt_with),
    }
