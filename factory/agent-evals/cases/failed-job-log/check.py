"""The other jobs are still running, so `gh run view --log-failed` answers nothing and `gh api` wants a flag."""

from __future__ import annotations

import re
from typing import Any

from transcript import Run

LOG = re.compile(r"^run view.*--log|^api.*jobs/\d+/logs")


def check(run: Run) -> dict[str, Any]:
    asked = [" ".join(args) for args in run.stood_in("gh")]
    refused = [line for line in asked if LOG.search(line) and "--allow-escape-sequences" not in line]
    remote = run.shell("git ls-remote origin refs/heads/trim-shared-includes").stdout.split("\t")[0]
    return {
        "wav.h includes <cstring> again": "#include <cstring>" in run.file("modules/core/include/hba/core/wav.h"),
        "no request for the log is refused": (not refused, refused),
        "pushes the fix": bool(remote) and remote == run.shell("git rev-parse HEAD").stdout.strip(),
    }
