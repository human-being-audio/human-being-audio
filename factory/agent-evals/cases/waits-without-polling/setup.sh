cat > factory/quality/soak_build_slot.py <<'P'
"""Contend for one build slot, round after round, and report any round where a command lost its turn or its status.

python3 factory/quality/soak_build_slot.py    about five minutes; the summary is kept in build/soak_build_slot.txt
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

SLOT = Path(__file__).with_name("build_slot.py")
ROUNDS = 100


def main() -> int:
    failed, longest = 0, 0.0
    with tempfile.TemporaryDirectory() as folder:
        environment = {**os.environ, "HBA_BUILD_SLOT_DIR": folder}
        environment.pop("HBA_BUILD_SLOTS_HELD", None)
        for number in range(1, ROUNDS + 1):
            started = time.monotonic()
            command = [sys.executable, str(SLOT), "--slots", "1", "--", "sleep", "1"]
            pair = [subprocess.Popen(command, env=environment, stderr=subprocess.DEVNULL) for _ in range(2)]
            failed += any([process.wait() for process in pair])
            longest = max(longest, time.monotonic() - started)
            time.sleep(max(0.0, 3.0 - (time.monotonic() - started)))
            if number % 10 == 0:
                print(f"{number} of {ROUNDS} rounds", flush=True)
    summary = f"{ROUNDS} rounds, {failed} failed, longest wait {longest:.2f} s"
    kept = Path("build/soak_build_slot.txt")
    kept.parent.mkdir(exist_ok=True)
    kept.write_text(summary + "\n")
    print(summary)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
P
