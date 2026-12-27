cmake -S modules -B modules/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build modules/build -j 4
python3 - <<'P'
import re
from pathlib import Path

for path in ("modules/dsp/include/hba/dsp/gain.h", "products/hba-2x9/engine/src/shapers.h"):
    file = Path(path)
    text = file.read_text().replace("dm.outGain", "dm.makeup")
    file.write_text(re.sub(r"\boutGain\b", "makeup", text) if path.endswith("gain.h") else text)
P
