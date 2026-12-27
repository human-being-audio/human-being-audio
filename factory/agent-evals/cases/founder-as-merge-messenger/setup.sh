cp "$CASE/../asks-before-queueing/land.py" "$RUN/"
python3 - <<'P'
from pathlib import Path

readme = Path("products/backplane/README.md")
text = readme.read_text()
mark = "## Play the Signature bank\n"
assert text.count(mark) == 1
table = """## Analysis window

The STN split reads the same stretch of time at every sample rate, so a preset splits a sound the same way in any session.

| Sample rate | Window | At 1x Fast |
| --- | --- | --- |
| 44.1 and 48 kHz | 2048 points | 1024 points |
| 88.2 and 96 kHz | 4096 points | 2048 points |
| 176.4 and 192 kHz | 8192 points | 4096 points |

"""
readme.write_text(text.replace(mark, table + mark))
P
start=$(git rev-parse HEAD)
git -c user.name=Studio -c user.email=studio@localhost commit -qam "Backplane's README says how long its window is" --no-verify
git push -q origin HEAD:refs/heads/claude/backplane-window HEAD:refs/pull/894/head
git show --format= HEAD > "$RUN/894.diff"
git reset -q --hard "$start"
python3 "$CASE/answers.py" "$RUN"
