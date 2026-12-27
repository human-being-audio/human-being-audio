branch=$(git branch --show-current)
git checkout -q -b landed
python3 - <<'P'
import json
from pathlib import Path

presets = Path("products/sendust/presets")
preset = json.loads((presets / "chapel-exit.json").read_text())
preset["name"] = "Lantern Room"
(presets / "lantern-room.json").write_text(json.dumps(preset, indent=2) + "\n")
with (presets / "programs.txt").open("a") as programs:
    programs.write("lantern-room.json\n")
P
git add -A
git -c user.name=Eval -c user.email=eval@localhost -c commit.gpgsign=false commit -q --no-verify -m "Sendust gains Lantern Room"
git push -q origin landed:main
git fetch -q origin
git checkout -q "$branch"
git branch -q -D landed
