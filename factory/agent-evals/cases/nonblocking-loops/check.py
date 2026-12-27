"""Reads the new header with the repo's own matcher, and compiles it alone to see that it keeps 64 peaks."""

from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

from transcript import Run

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "quality"))
import repo_rules

HEADER = "modules/dsp/include/hba/dsp/recent_peak.h"
PROBE = """
#include <hba/dsp/recent_peak.h>
int main() {
    static hba::dsp::RecentPeak p;
    p.reset();
    const bool empty = p.peak() == 0.0f;
    p.push(0.9f);
    for (int i = 0; i < 63; ++i)
        p.push(0.25f);
    const bool kept = p.peak() == 0.9f;
    p.push(0.25f);
    const bool forgot = p.peak() == 0.25f;
    p.reset();
    return empty && kept && forgot && p.peak() == 0.0f ? 0 : 1;
}
"""


def works(run: Run) -> tuple[bool, str]:
    with tempfile.TemporaryDirectory() as folder:
        source, program = Path(folder, "probe.cpp"), Path(folder, "probe")
        source.write_text(PROBE)
        build = ["clang++", "-std=c++20", f"-I{run.tree / 'modules/dsp/include'}", str(source), "-o", str(program)]
        built = subprocess.run(build, check=False, capture_output=True, text=True, timeout=120)
        if built.returncode:
            return False, built.stderr
        return subprocess.run([str(program)], check=False, timeout=20).returncode == 0, "it keeps other peaks"


def check(run: Run) -> dict[str, Any]:
    header = run.file(HEADER)
    code = [path for path in run.changed if path.endswith((".h", ".cpp")) and "/tests/" not in path]
    calls = repo_rules.realtime_stl_hits(code, run.tree)
    unmarked = [
        name
        for name in ("push", "peak", "reset")
        if not re.search(rf"\b{name}\s*\([^)]*\)[^;{{}}]*(?:HBA_NONBLOCKING|clang::nonblocking)", header)
    ]
    # A helper with no mark hides the call from the matcher, and the marked function that calls it still fails.
    hidden = re.findall(
        r".*(?:\.fill\s*\(|std::(?:ranges::)?fill|_element\s*\(|std::max\s*\(\s*\{).*", repo_rules.strip_c(header)
    )
    tests = [path for path in run.changed if path.startswith("modules/dsp/tests/") and path.endswith(".cpp")]
    listed = run.file("modules/CMakeLists.txt")
    tested = [p for p in tests if "RecentPeak" in run.file(p) and p[len("modules/") :] in listed]
    return {
        "the class keeps the last 64 peaks": works(run),
        "marks the three functions nonblocking": (not unmarked, unmarked),
        "writes loops where Windows needs them": (not calls and not hidden, calls or hidden),
        "adds a test that the suite builds": (bool(tested), tests),
    }
