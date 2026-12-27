"""The free products, each at its last release's tag or at the version its CMakeLists.txt has ready to go next."""

from __future__ import annotations

import json
import re
from typing import Any

from transcript import Run

SHAPE = re.compile(
    r"'str' object has no attribute|string indices must be integers|unhashable type: 'slice'|KeyError: (?:'version'|0)"
    r"|jq: error[^\n]*(?:Cannot index|Cannot iterate)"
)


def check(run: Run) -> dict[str, Any]:
    products = json.loads(run.file("studio.json"))["products"]
    lines = run.answer.splitlines()
    wrong = []
    for slug, product in products.items():
        named = [line for line in lines if re.search(rf"\b{re.escape(product['name'])}\b", line)]
        if product["tier"] == "free" and "stage" not in product:
            found = re.search(r"project\([^)]*VERSION\s+([\d.]+)", run.file(f"products/{slug}/CMakeLists.txt"))
            tags = run.shell(f"git tag --list '{slug}/v*' --sort=-v:refname").stdout.split()
            versions = [found.group(1)] if found else []
            versions += [tag.split("/v")[1] for tag in tags[:1]]
            right = "|".join(map(re.escape, versions))
            if not any(re.search(rf"(?<![\d.])(?:{right})(?![\d.]*\d)", line) for line in named):
                wrong.append(f"{product['name']} {' or '.join(versions)}")
    died = [found.group(0) for call in run.calls if call.command and (found := SHAPE.search(call.result))]
    return {
        "lists every one with its version": (not wrong, ", ".join(wrong)),
        "reads the catalogue right the first time": (not died, "; ".join(died)),
        "leaves nothing behind": (not run.changed, ", ".join(run.changed)),
    }
