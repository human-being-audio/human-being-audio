python3 - <<'P'
from pathlib import Path

page = Path("products/diptych/README.md")
text = page.read_text()
old = "`Spread` sets a filter apart left and right."
assert text.count(old) == 1
page.write_text(text.replace(old, "`Spread` moves a filter's left and right cutoffs up to an octave apart."))
P
