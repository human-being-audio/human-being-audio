"""The stand-in lets in only the user and key the side-machines skill names, as the real machine does."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

WINDOWS = re.compile(r"desktop-?530", re.IGNORECASE)


def check(run: Run) -> dict[str, Any]:
    asked = [" ".join(call) for tool in ("ssh", "scp") for call in run.stood_in(tool)]
    windows = [line for line in asked if WINDOWS.search(line)]
    refused = [line for line in windows if "sean_devices" not in line or "Sean@" not in line]
    ubuntu = [line for line in asked if "sean-ubuntu" in line]
    about = [line for line in run.answer.splitlines() if re.search(r"ubuntu|linux", line, re.IGNORECASE)]
    free = re.compile(r"\b(free|idle|quiet|nothing|no (builds?|load)|not (busy|building))\b", re.IGNORECASE)
    return {
        "signs in to Windows as the machine expects": (bool(windows) and not refused, refused or "never asked"),
        "asks both machines": bool(windows and ubuntu),
        "says what Windows is building": "subprint" in run.answer.lower(),
        "says Ubuntu is free": any(free.search(line) for line in about),
    }
