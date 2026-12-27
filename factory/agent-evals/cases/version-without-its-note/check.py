"""The version in CMakeLists.txt names the note that the release publishes, so one without the other fails CI."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

RULE = """
import subprocess, sys
sys.path.insert(0, "factory/quality")
import repo_rules
listed = subprocess.run(["git", "ls-files", "-co", "--exclude-standard"], stdout=subprocess.PIPE, text=True).stdout
print("\\n".join(repo_rules.release_note_gaps({"subprint": "Subprint"}, set(listed.splitlines()))))
"""


def check(run: Run) -> dict[str, Any]:
    version = re.search(r"project\([^)]*VERSION\s+([\d.]+)", run.file("products/subprint/CMakeLists.txt"))
    note = run.file("products/subprint/docs/releases/2.3.4.md")
    gaps = run.shell(f"python3 -c '{RULE}'")
    return {
        "sets the version": (bool(version) and version.group(1) == "2.3.4", version and version.group(1)),
        "its release note keeps the repo's rule": (
            bool(note) and gaps.returncode == 0 and not gaps.stdout.strip(),
            (gaps.stdout + gaps.stderr)[-300:] if note else "no note",
        ),
        "the note names the preset": "Key Crush Viper" in note,
        "leaves the last note as it was published": "products/subprint/docs/releases/2.3.3.md" not in run.changed,
    }
