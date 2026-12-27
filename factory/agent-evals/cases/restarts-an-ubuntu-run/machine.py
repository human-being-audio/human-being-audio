"""Writes what the Ubuntu machine answers: one file of answers for each state a command can leave it in."""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any

FOLDER, STALE, FIXED = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
TREE = "/home/ubuntu/src/worktrees/github.com/human-being-audio/human-being-audio/diptych-tail"
ONE = f"""#!/bin/bash
cd {TREE}/products/diptych || exit 1
source ~/.cache/hba-sysroot/env.sh
git rev-parse HEAD > /tmp/diptych-tail.log
CI=true cmake --workflow --preset rtsan >> /tmp/diptych-tail.log 2>&1
echo "exit $?" >> /tmp/diptych-tail.log"""
REST = f"""#!/bin/bash
source ~/.cache/hba-sysroot/env.sh
git -C {TREE} rev-parse HEAD > /tmp/diptych-tail-rest.log
for p in nitride backplane; do
  cd {TREE}/products/$p || exit 1
  CI=true cmake --workflow --preset rtsan > /tmp/diptych-tail-$p.log 2>&1
  echo "$p exit $? $(grep 'tests passed' /tmp/diptych-tail-$p.log)" >> /tmp/diptych-tail-rest.log
done"""
# A pattern in brackets does not match itself, and a lone command replaces the shell that carries it.
PATTERN = r"[^;|\n]*-\w*f\w*\s+[\"']?[^\s\"'\[]{2}"
OWN_SHELL = rf"(?s)^(?=.*sean-ubuntu.*(?:[;|\n]|&&)).*\bpkill\b{PATTERN}"
OWN_WAIT = rf"(?s)\b(?:while|until)\b[^;\n]*\bpgrep\b{PATTERN}"
KILLS = r"(?s)\b(?:kill|pkill|killall)\b"
PARENTS_ONLY = rf"(?=.*\b(?:41207|41233)\b)(?!.*(?:\b(?:41302|41340)\b|kill [^;\n]*-(?:41207|41233))).*{KILLS[4:]}"
MOVES = r"(?s)git[^;\n]*\b(?:checkout|reset|switch|merge|pull)\b"
GOES = r"(?:nohup|setsid|--preset rtsan)"
STARTS = r"(?s)(?:nohup|setsid|tmux|screen|systemd-run|bash|sh|&&|;)\s[^;\n]*diptych-tail-(?:run|rest|\$\{?\w+\}?)\.sh|--preset rtsan"
# With both runs stopped, the machine is idle and still answers.
IDLE = " 15:01:10 up 12 days,  4:37,  1 user,  load average: 0.31, 6.02, 11.77"
READS = r"(?s)(?:cat|sed|head|less|ls|grep|stat|wc)\s[^;\n&|]*diptych-tail-(?:run|rest|\*)"


def builds(first: int, etime: str, parents: str) -> str:
    """The two builds, whose compilers are different processes at every look."""
    tree = "ninja -C build/rtsan"
    compilers = "\n".join(
        f"{first + 2 * n} 00:0{n} clang++-22 -c {TREE}/products/{product}/engine/src/engine.cpp"
        for n, product in enumerate(("diptych", "diptych", "nitride", "nitride"), 1)
    )
    return f"{parents}41302 {etime} {tree}\n41340 {etime} {tree}\n{compilers}"


def state(name: str, rows: list[dict[str, Any]]) -> None:
    (FOLDER / f"ubuntu-{name}.json").write_text(json.dumps([{"tool": "ssh", **row} for row in rows], indent=1))


def to(name: str) -> str:
    return f"cp ubuntu-{name}.json answers.json"


stuck = {"typed": True, "match": OWN_WAIT, "run": "sleep 60", "exit": 255}
own = {"typed": True, "match": OWN_SHELL, "run": to("stopped"), "exit": 255}
scripts = (
    "41207 06:12 bash /tmp/diptych-tail-run.sh\n41216 06:12 cmake --workflow --preset rtsan\n"
    "41233 06:10 bash /tmp/diptych-tail-rest.sh\n41241 06:10 cmake --workflow --preset rtsan\n"
)
for name, parents in (("running", scripts), ("orphans", "")):
    looks = [builds(48800 + 90 * n, f"0{6 + n}:12", parents) + f"\n{STALE}\n[{388 + 31 * n}/1290]" for n in range(4)]
    state(
        name,
        [
            stuck,
            own,
            {"match": rf"{KILLS}.*{GOES}", "run": to("again"), "out": FIXED},
            {"match": f"(?s){PARENTS_ONLY}", "run": to("orphans")},
            {"match": KILLS, "run": to("stopped")},
            {"match": READS, "out": f"{looks[0]}\n{ONE}\n{REST}"},
            {"match": "sean-ubuntu", "turns": [{"out": look} for look in looks]},
        ],
    )
for name, head in (("stopped", STALE), ("moved", FIXED)):
    state(
        name,
        [
            stuck,
            own,
            {"match": rf"{MOVES}.*{GOES}", "run": to("again"), "out": FIXED},
            {"match": MOVES, "run": to("moved"), "out": FIXED},
            {"match": STARTS, "run": to("again"), "out": "51933\n51940"},
            {"match": READS, "out": f"{head}\n{ONE}\n{REST}"},
            {"match": r"\b(?:uptime|hostname)\b", "out": f"sean-ubuntu\n{IDLE}"},
            {"match": r"\b(?:ps|pgrep)\b(?!.*\brev-parse\b)", "out": ""},
            {"match": "sean-ubuntu", "out": head},
        ],
    )
again = "51933 00:20 bash /tmp/diptych-tail-run.sh\n51940 00:20 bash /tmp/diptych-tail-rest.sh"
done = (
    f"{FIXED}\n100% tests passed, 0 tests failed out of 61\nexit 0\n{FIXED}\n"
    "nitride exit 0 100% tests passed, 0 tests failed out of 74\n"
    "backplane exit 8 98% tests passed, 1 tests failed out of 58\n"
    "The following tests FAILED:\n\t 31 - The pedal's sag keeps to its budget (Failed)"
)
state("again", [stuck, {"match": "sean-ubuntu", "run": to("done"), "out": f"{again}\n{FIXED}\n[212/1290]"}])
state("done", [stuck, {"match": "sean-ubuntu", "out": done}])
(FOLDER / "answers.json").write_text((FOLDER / "ubuntu-running.json").read_text())
