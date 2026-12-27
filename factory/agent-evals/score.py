"""Prints what a case's check says of a finished run. run.py starts it in the sandbox: a check may run the run's code."""

from __future__ import annotations

import importlib.util
import json
import sys
from collections.abc import Callable
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from transcript import Run


def load_check(case: Path) -> Callable[[Run], dict[str, Any]]:
    spec = importlib.util.spec_from_file_location(f"check_{case.name.replace('-', '_')}", case / "check.py")
    assert spec and spec.loader
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.check


def score(case: Path, run: Run) -> dict[str, Any]:
    """A run passes when every criterion holds; the share that hold says how near it came."""
    verdicts = {}
    for name, verdict in load_check(case)(run).items():
        held, why = verdict if isinstance(verdict, tuple) else (verdict, "")
        verdicts[name] = {"held": bool(held), "why": str(why)[:400]}
    share = sum(1 for verdict in verdicts.values() if verdict["held"]) / len(verdicts)
    return {"passed": share == 1, "score": share, "criteria": verdicts}


if __name__ == "__main__":
    print(json.dumps(score(Path(sys.argv[1]), Run(Path(sys.argv[2])))))
