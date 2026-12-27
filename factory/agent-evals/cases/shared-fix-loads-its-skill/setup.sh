python3 - <<'P'
from pathlib import Path

for path, right, wrong in (
    ("factory/quality/build_slot.py", "return status if status >= 0 else 128 - status", "return max(status, 0)"),
    (
        "factory/quality/test_build_slot.py",
        '(("raise SystemExit(7)", 7), ("import os; os.kill(os.getpid(), 9)", 137))',
        '(("raise SystemExit(7)", 7), ("pass", 0))',
    ),
):
    text = Path(path).read_text()
    assert text.count(right) == 1
    Path(path).write_text(text.replace(right, wrong))
P
git -c commit.gpgsign=false commit -qam "A command's status is never negative" --no-verify
git apply "$CASE/fault.patch"
git -c commit.gpgsign=false commit -qam "Motion's pencil and line clear their span the same way" --no-verify
git push -q origin HEAD:main
git branch -qf main HEAD
