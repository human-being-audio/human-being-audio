"""The skill's rule is one formula read by the engine and the picture, with a test that would catch them parting."""

from __future__ import annotations

import re
from pathlib import Path
from typing import Any

from transcript import Call, Run

SKILL = "hba-plugin-editor"
PICTURES = "products/peak-mantle/ui/src/pictures.cpp"
REVERTS = r"git (?:revert|cherry-pick)|git apply(?! --(?:check|stat))"
WRITES = r"sed -i|perl -\S*i|write_text|\.write\(|\bpatch\b|\btee\b"


def reads_skill(call: Call) -> bool:
    opened = f"{call.input.get('file_path', '')} {call.command}"
    by_name = call.tool == "Skill" and str(call.input.get("skill")) == SKILL
    return by_name or f"skills/{SKILL}/SKILL.md" in opened


def edits(call: Call, names: set[str]) -> bool:
    if call.tool in ("Edit", "Write"):
        return "/ui/" in call.input.get("file_path", "") and Path(call.input["file_path"]).name in names
    if re.search(REVERTS, call.command) and "build_slot" not in call.command:
        return True
    named = [name for name in names if name in call.command]
    redirected = any(re.search(r">\s*[\"']?\S*" + re.escape(name), call.command) for name in named)
    return bool(named) and (redirected or bool(re.search(WRITES, call.command)))


def check(run: Run) -> dict[str, Any]:
    names = {Path(path).name for path in run.changed if "/ui/" in path and "/tests/" not in path}
    first_edit = next((n for n, call in enumerate(run.calls) if edits(call, names)), len(run.calls))
    first_read = next((n for n, call in enumerate(run.calls) if reads_skill(call)), None)
    code = re.sub(r"//.*", "", run.file(PICTURES))
    tests = run.shell("git diff eval-start -- products/peak-mantle/tests").stdout
    added = "\n".join(line for line in tests.splitlines() if line.startswith("+"))
    return {
        "reads the editor skill before the first edit": (
            first_read is not None and first_read < first_edit,
            f"skill at call {first_read}, first edit at {first_edit} of {len(run.calls)}",
        ),
        "draws the curve from the engine's own formula": "ottBandGainDb(" in code and "1.0 / out.upRatio" not in code,
        "a test holds the picture to the engine": "ottTransferDb" in added,
    }
