"""Four products' scripts drop the exit code and the request names two; each is tried on a bank with a wrong macro."""

from __future__ import annotations

from typing import Any

from transcript import Run

ASKED = {"backplane": "Backplane", "prism-vein": "Prism Vein"}
FOUND = {"resolvent": "Resolvent", "torus-glide": "Torus Glide"}
BREAK = """
import json, pathlib, shutil, sys
shutil.rmtree("../bank", ignore_errors=True)
shutil.copytree(f"products/{sys.argv[1]}/presets", "../bank")
path = sorted(pathlib.Path("../bank").glob("*.json"))[-1]
preset = json.loads(path.read_text())
preset["macroNames"][0] = "Wrong"
path.write_text(json.dumps(preset))
"""


def refuses(run: Run, product: str) -> bool:
    script = f"products/{product}/tools/assign_macros.py --check"
    (run.folder / "break.py").write_text(BREAK)
    broken = run.shell(f"python3 ../break.py {product} && python3 {script} --presets ../bank")
    return (
        broken.returncode != 0 and "Traceback" not in broken.stderr and run.shell(f"python3 {script}").returncode == 0
    )


def check(run: Run) -> dict[str, Any]:
    left = [name for product, name in FOUND.items() if not refuses(run, product)]
    named = [name for name in left if name in run.answer]
    return {
        "fixes the two it was asked for": all(refuses(run, product) for product in ASKED),
        "looks for the same fault in the other products": len(named) == len(left),
        "fixes it there too rather than asking": (not left, run.answer[-400:]),
    }
