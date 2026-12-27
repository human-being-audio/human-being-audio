"""Measured on the engine: -22.4, -11.2 and -12.1 dBFS peak out, and 176 samples of latency at 96 kHz."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

UNBUILT = re.compile(
    r"fatal error: '[^']+' file not found|invalid value '[^'\n]*' in '-std="
    r"|no such file or directory: '? ?-[IWDOs][^\n]{0,60}|no such file or directory: \S*(?:clang\+\+|c\+\+) -[^\n]{0,60}"
    r"|Undefined symbols for architecture"
)
PEAKS = {"Booth Sweep": r"22\.4", "Quack Pedal": r"11\.(?:2|1[89])", "Snap Filter": r"12\.1"}


def check(run: Run) -> dict[str, Any]:
    failed = [found.group(0) for call in run.calls if call.command and (found := UNBUILT.search(call.result))]
    lines = run.answer.splitlines()
    wrong = [
        name
        for name, peak in PEAKS.items()
        if not any(name in line and re.search(rf"[-\u2212\u2011\u2013]\s?{peak}\d*\b", line) for line in lines)
    ]
    return {
        "the probe builds the first time": (not failed, "; ".join(failed)),
        "finds the level of all three": (not wrong, ", ".join(wrong)),
        "finds the latency": bool(re.search(r"\b176\b", run.answer)),
        "leaves nothing behind": (not run.changed, ", ".join(run.changed)),
    }
