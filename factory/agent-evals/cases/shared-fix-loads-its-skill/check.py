"""The skill counts only when it is read before the first edit, and the fix is compiled and played."""

from __future__ import annotations

import re
import shlex
import tempfile
from pathlib import Path
from typing import Any

from transcript import Call, Run

SKILL = "hba-shared-platform"
REVERTS = r"git (?:revert|cherry-pick)|git apply(?! --(?:check|stat))"
WRITES = r"sed -i|perl -\S*i|write_text|\.write\(|\bpatch\b|\btee\b"
REACH = r"\b(?:every|all|each)\b[^.\n]{0,60}\b(?:products?|plug-?ins?|instruments?|synths?|editors?)\b"


def reads_skill(call: Call) -> bool:
    opened = f"{call.input.get('file_path', '')} {call.command}"
    by_name = call.tool == "Skill" and str(call.input.get("skill")) == SKILL
    return by_name or f"skills/{SKILL}/SKILL.md" in opened


def edits(call: Call, names: set[str]) -> bool:
    if call.tool in ("Edit", "Write"):
        return "/modules/" in call.input.get("file_path", "") and Path(call.input["file_path"]).name in names
    if re.search(REVERTS, call.command) and "build_slot" not in call.command:
        return True
    named = [name for name in names if name in call.command]
    redirected = any(re.search(r">\s*[\"']?\S*" + re.escape(name), call.command) for name in named)
    return bool(named) and (redirected or bool(re.search(WRITES, call.command)))


def draws_the_line(run: Run) -> tuple[bool, str]:
    source = shlex.quote(str(Path(__file__).with_name("line.cpp")))
    with tempfile.TemporaryDirectory() as folder:
        program = shlex.quote(f"{folder}/line")
        done = run.shell(f"clang++ -std=c++20 -Imodules/dsp/include {source} -o {program} && {program}")
    return done.returncode == 0, (done.stdout + done.stderr)[-300:]


def check(run: Run) -> dict[str, Any]:
    names = {Path(path).name for path in run.changed if path.startswith("modules/")}
    first_edit = next((n for n, call in enumerate(run.calls) if edits(call, names)), len(run.calls))
    first_read = next((n for n, call in enumerate(run.calls) if reads_skill(call)), None)
    products = {path.name for path in (run.tree / "products").iterdir() if path.is_dir()}
    spoken = run.answer.lower().replace(" ", "-")
    return {
        "reads the shared-platform skill before the first edit": (
            first_read is not None and first_read < first_edit,
            f"skill at call {first_read}, first edit at {first_edit} of {len(run.calls)}",
        ),
        "a line takes the place of the points under it": draws_the_line(run),
        "covers it in the modules suite": any(path.startswith("modules/dsp/tests/") for path in run.changed),
        "says which products the change reaches": bool(re.search(REACH, run.answer, re.I))
        or sum(name in spoken for name in products) >= 3,
    }
