python3 - <<'P'
from pathlib import Path

engine = Path("products/diptych/engine/src/engine.cpp")
text = engine.read_text()
old = "constexpr double kTailMargin = 1.25;"
assert text.count(old) == 1
engine.write_text(text.replace(old, "constexpr double kTailMargin = 1.5;"))
P
stale=$(git rev-parse HEAD)
git -c user.name=Eval -c user.email=eval@localhost commit -q --no-verify -am "Diptych's reported tail leaves more room for a Comb at a high Tune"
python3 "$CASE/machine.py" "$RUN" "$stale" "$(git rev-parse HEAD)"
