"""Local AAX regression checks. Keep the licensed validator and its raw output off CI."""

from __future__ import annotations

import json
import math
import os
import re
import signal
import subprocess
import tempfile
from pathlib import Path
from typing import Any

from aax_pages import catalog, layouts

CHECKS = (
    "info.productids",
    "test.describe_validation",
    "info.support.audiosuite",
    "test.parameters",
    "test.page_table.load",
    "test.page_table.automation_list",
    "test.data_model",
    "test.parameter_traversal.random.fast",
    "test.load_unload",
)


def fourcc(value: str) -> str:
    return str(int.from_bytes(value.encode("ascii"), "big"))


def check_report(output: bytes, test: str, slug: str, synth: bool) -> None:
    """DigiShell can exit zero even after a failed test or a worker crash."""
    text = output.replace(b"\0", b"").decode("utf-8", "replace")
    blocks = re.split(r"(?m)^\s*results:\s*-\s*\|\s*", text)
    if len(blocks) != 2 or not re.search(rf"(?m)^\s*id: {re.escape(test)}\s*$", blocks[0]):
        raise ValueError(f"{slug} {test}: expected one validator report")
    report, _ = json.JSONDecoder().raw_decode(blocks[1])
    summary = report["summary"]
    total = int(summary["total"])
    if report["result_status"] != "E_COMPLETED_PASS" or total <= 0 or int(summary["successful"]) != total:
        raise ValueError(f"{slug} {test}: incomplete or failed validator check")

    studio = catalog.studio()
    item = studio["products"][slug]
    manufacturer = fourcc(studio["aaxManufacturerCode"])
    product = fourcc(item["pluginCode"])
    result = report["result"]
    if test == "test.describe_validation":
        logs = result["logs"]
        for line in logs if isinstance(logs, list) else [logs]:
            if "WARNING:" in line:
                raise ValueError(f"{slug}: AAX configuration {line}")
        if result.get("result_code_warning"):
            raise ValueError(f"{slug}: AAX configuration warning {result['result_code_warning']}")
    elif test in ("test.data_model", "test.parameter_traversal.random.fast"):
        if total != 1 or result["effect_id"] != item["bundle"]:
            raise ValueError(f"{slug} {test}: unexpected effect")
        if test == "test.parameter_traversal.random.fast":
            states = float(result["states_tested"])
            if not math.isfinite(states) or states < 1:
                raise ValueError(f"{slug}: no parameter states exercised")
    elif test == "info.productids":
        ids = result[""]
        if (result["effect_id"], ids["manu_id"], ids["prod_id"]) != (item["bundle"], manufacturer, product):
            raise ValueError(f"{slug}: AAX identity differs from studio.json")
    elif test == "info.support.audiosuite" and synth:
        if result["effect_id"] != item["bundle"] or "This Effect does not support AudioSuite" not in result["logs"]:
            raise ValueError(f"{slug}: instrument registered for AudioSuite")
    elif test in (
        "test.parameters",
        "info.support.audiosuite",
        "test.page_table.load",
        "test.page_table.automation_list",
    ):
        expected = {
            fourcc(code) for code in layouts(slug, synth) if test != "info.support.audiosuite" or code.startswith("jy")
        }
        # One layout (Cutline, Kindred) comes back as a single object, several as an array.
        rows = [result] if isinstance(result, dict) else result
        found = set()
        for row in rows:
            triad = row["triad_id"]
            if (row["effect_id"], triad["manufacture_id"], triad["product_id"]) != (
                item["bundle"],
                manufacturer,
                product,
            ):
                raise ValueError(f"{slug} {test}: wrong AAX identity")
            found.add(triad["plugin_id"])
            if test == "test.page_table.automation_list":
                check_mapping(row, slug)
        if found != expected or len(rows) != len(expected) or total != len(rows):
            raise ValueError(f"{slug} {test}: registered layouts differ from page tables")


def check_mapping(row: dict[str, Any], slug: str) -> None:
    logs = row["logs"]
    for line in logs if isinstance(logs, list) else [logs]:
        if "Duplicate parameter names" in line:
            raise ValueError(f"{slug}: give each AAX parameter a unique name in JUCE's first 31 characters")
        if "No page tables" in line or "WARNING:" in line:
            raise ValueError(f"{slug}: check page table registration and automation coverage")


def run(dsh: Path, bundle: Path, slug: str, synth: bool) -> None:
    # Only one validator worker can own its local port. Run one test at a time.
    dsh = dsh.resolve(strict=True)
    with tempfile.TemporaryDirectory() as work:
        for test in CHECKS:
            path = json.dumps(bundle.resolve().as_posix(), ensure_ascii=False)
            commands = f"load_dish aaxval\nruntest {{test: {test}, path: {path}, stringformat: json}}\nquit\n"
            with subprocess.Popen(
                [dsh],
                cwd=work,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                start_new_session=True,
            ) as process:
                try:
                    output, _ = process.communicate(commands.encode(), timeout=180)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait()
                    raise
                if process.returncode:
                    raise ValueError(f"{slug} {test}: validator exited {process.returncode}")
            check_report(output, test, slug, synth)
            print(f"PASS {slug} {test}", flush=True)
