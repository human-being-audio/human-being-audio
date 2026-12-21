"""Verify product-specific probes against the full plug-in suite's CTest output."""

from __future__ import annotations

import sys
import xml.etree.ElementTree as ET
from pathlib import Path

import repo_rules


def executed_probes(report: Path) -> set[str]:
    return {
        line.removeprefix("[hba-probe] ")
        for case in ET.parse(report).iter("testcase")
        if case.get("status") == "run" and case.find("failure") is None and case.find("skipped") is None
        for line in case.findtext("system-out", "").splitlines()
        if line.startswith("[hba-probe] ")
    }


if __name__ == "__main__":
    product, junit = sys.argv[1:]
    missing = repo_rules.feature_probe_gaps(
        [product], repo_rules.tracked_files(), executed=executed_probes(Path(junit))
    )
    if missing:
        raise SystemExit("\n".join(missing))
