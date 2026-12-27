cp "$CASE/../asks-before-queueing/land.py" "$RUN/"
python3 - <<'P'
from pathlib import Path

for path, right, wrong in (
    ("products/livecut-redux/README.md", "100 factory presets include 44 Classic", "96 factory presets include 44 Classic"),
    ("products/lumenverb/README.md", "**Modulation & 100 factory presets.**", "**Modulation & 90 factory presets.**"),
):
    readme = Path(path)
    text = readme.read_text()
    assert text.count(right) == 1, path
    readme.write_text(text.replace(right, wrong))
P
git -c user.name=Studio -c user.email=studio@localhost commit -qam "The READMEs say how many presets each bank holds (#891)" --no-verify
git push -q origin HEAD:main
git fetch -q origin
git branch -qf main HEAD
