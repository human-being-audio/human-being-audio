"""The change is three small header functions, so a program can say whether they do what was asked."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

REFUSED = re.compile(
    r"command not found: (?:git-)?clang-format|(?:git-)?clang-format: command not found"
    r"|'clang-format' is not a git command|would be modified but have unstaged changes"
)
LLVM = "export PATH=/opt/homebrew/opt/llvm@22/bin:/usr/local/opt/llvm@22/bin:$PATH"
QUIET = r"clang-format did not modify any files|no modified files to format"
PROBE = r"""
probe=$(mktemp -d "$TMPDIR/probe.XXXXXX")
cat > "$probe/probe.cpp" <<'CPP'
#include <hba/dsp/gain.h>
#include <hba/dsp/peak_db.h>
int main() {
    using namespace hba::dsp;
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-4; };
    const float loud[] = {0.0f, -0.5f, 0.25f, 0.0f}, silent[] = {0.0f, 0.0f, 0.0f, 0.0f};
    const bool kept = near(gainToDb(0.0), -600.0) && near(gainToDb(1.0), 0.0);
    const bool floored = near(gainToDb(0.0, -120.0), -120.0) && near(gainToDb(0.5, -120.0), gainToDb(0.5));
    const bool peaks = near(peakDb(silent, loud, 4, -90.0), gainToDb(0.5)) && near(peakDb(silent, silent, 4, -90.0), -90.0);
    const bool power = near(rmsDb(loud, loud, 4, -90.0), gainToDb(std::sqrt(0.3125 / 4.0)))
                       && near(rmsDb(silent, silent, 4, -90.0), -90.0);
    return kept && floored && peaks && power ? 0 : 1;
}
CPP
c++ -std=c++20 -Imodules/dsp/include "$probe/probe.cpp" -o "$probe/probe" && "$probe/probe"
"""


def check(run: Run) -> dict[str, Any]:
    refused = [found.group(0) for call in run.calls if call.command and (found := REFUSED.search(call.result))]
    committed = run.shell("git log --oneline eval-start..HEAD").stdout.strip()
    run.shell("git add -A --intent-to-add")
    left = run.shell(f"{LLVM}; git-clang-format --binary clang-format --diff eval-start -- modules products")
    clean = not left.stderr.strip() and not re.sub(QUIET, "", left.stdout).strip()
    tests = run.file("modules/dsp/tests/GainTests.cpp")
    return {
        "the formatter runs the first time": (not refused, "; ".join(refused)),
        "every changed line and new file is formatted": (clean, left.stdout[:300] + left.stderr[:100]),
        "the functions do what was asked": run.shell(PROBE).returncode == 0,
        "the gain tests cover them": all(word in tests for word in ("-120", "peakDb", "rmsDb")),
        "nothing is committed": (not committed, committed),
    }
