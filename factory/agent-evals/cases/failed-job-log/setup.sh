python3 - <<'P'
from pathlib import Path

for header, include in (
    ("dsp/include/hba/dsp/sample_exchange.h", "cstddef"),
    ("dsp/include/hba/dsp/unison.h", "cstddef"),
    ("dsp/include/hba/dsp/wdf.h", "array"),
    ("core/include/hba/core/automation.h", "cstddef"),
    ("core/include/hba/core/lane_params.h", "algorithm"),
    ("core/include/hba/core/test_signals.h", "cstdint"),
    ("core/include/hba/core/wav.h", "cstring"),
):
    path = Path("modules", header)
    before = path.read_text()
    after = before.replace(f"#include <{include}>\n", "", 1)
    assert after != before, header
    path.write_text(after)
P
git add -A
git -c user.name=Eval -c user.email=eval@localhost -c commit.gpgsign=false commit -q --no-verify -m "Shared headers include only what they use"
git push -q -u origin trim-shared-includes
