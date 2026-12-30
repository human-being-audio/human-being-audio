"""What keeps an eval's session, and the scoring of what it left, off the rest of the computer."""

from __future__ import annotations

import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import unittest
import unittest.mock
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "agent-evals"))
import jail
import run

EVALS = Path(jail.__file__).parent
SANDBOX = "/usr/bin/sandbox-exec"


def can_sandbox() -> bool:
    """Not on Linux, and not from inside another sandbox."""
    if not Path(SANDBOX).exists():
        return False
    tried = [SANDBOX, "-p", "(version 1)(allow default)", "/usr/bin/true"]
    return subprocess.run(tried, check=False, capture_output=True).returncode == 0


class AgentEvals(unittest.TestCase):
    def setUp(self) -> None:
        made = tempfile.TemporaryDirectory()
        self.addCleanup(made.cleanup)
        self.outside = Path(made.name).resolve()
        self.folder = self.outside / "run"
        self.folder.mkdir()

    def test_each_set_of_tools_has_a_uv_cache_that_no_other_removes(self) -> None:
        with unittest.mock.patch.object(run, "CACHE", self.folder), unittest.mock.patch("run.subprocess.run") as fetch:

            def cache(version: str) -> Path:
                with unittest.mock.patch.object(run, "UV_TOOLS", [["uvx", version]]):
                    return run.uv_cache()

            first = cache("a==1")
            first.mkdir()
            self.assertEqual((cache("a==1"), fetch.call_count), (first, 1))
            self.assertNotEqual(cache("a==2"), first)
            self.assertEqual((first.exists(), fetch.call_count), (True, 2))
            # A cache that was never finished is made again, and one that cannot be removed is not used.
            first.with_name(f"{first.name}-made").unlink()
            first.rmdir()
            first.symlink_to(self.outside)
            with self.assertRaises(OSError):
                cache("a==1")
            self.assertEqual(fetch.call_count, 2)

    def test_the_guidance_brings_the_tools_its_own_checks_run(self) -> None:
        ruff, ty = "ruff" + "==1.2.3", "ty" + "==4.5.6"  # In pieces: a repo rule reads every spelled version.
        workflow = f"uvx {ruff} check\nuvx {ruff} format --check\nuvx {ty} check"
        with unittest.mock.patch.object(run, "git", return_value=workflow):
            with unittest.mock.patch.object(run, "UV_TOOLS", [["uvx", ty, "--version"]]):
                self.assertEqual(run.guidance_tools("main"), [["uvx", ruff, "--version"]])

    @unittest.skipUnless(can_sandbox(), "no macOS sandbox to start here")
    def test_scoring_reaches_nothing_but_the_run(self) -> None:
        (self.folder / "way-out").symlink_to(self.outside)
        listener = socket.create_server(("127.0.0.1", 0))
        self.addCleanup(listener.close)
        reach = f"/usr/bin/nc -z -w 5 127.0.0.1 {listener.getsockname()[1]}"
        self.assertEqual(subprocess.run(reach.split(), check=False, capture_output=True).returncode, 0)
        job = f"hba-jail-test-{os.getpid()}"
        self.addCleanup(subprocess.run, ["/bin/launchctl", "remove", job], check=False, capture_output=True)
        script = f"""
echo kept > kept.txt
echo temporary > "$TMPDIR/kept.txt" && echo temporary-ok
echo out > "{self.outside}/out.txt"; echo out > way-out/out.txt
kill -0 {os.getpid()} 2>/dev/null && echo reached-a-process
{reach} && echo reached-the-network
/usr/bin/open -g "{self.folder}" 2>/dev/null && echo opened
/bin/launchctl submit -l {job} -- /usr/bin/touch "{self.outside}/out.txt" 2>/dev/null && echo started-a-job
echo "key=$ANTHROPIC_API_KEY"
"""
        with unittest.mock.patch.dict(os.environ, {"ANTHROPIC_API_KEY": "sk-not-a-key"}):
            done = jail.jailed(["/bin/bash", "-c", script], self.folder)
        self.assertEqual(done.stdout.split("\n"), ["temporary-ok", "key=", ""], done.stderr)
        self.assertEqual((self.folder / "kept.txt").read_text(), "kept\n")
        self.assertFalse((self.outside / "out.txt").exists())

    @unittest.skipUnless(can_sandbox(), "no macOS sandbox to start here")
    def test_git_settings_a_session_left_run_nothing_outside(self) -> None:
        subprocess.run(["git", "init", "-q"], cwd=self.folder, check=True)
        monitor = self.folder / "monitor.sh"
        monitor.write_text(f'#!/bin/sh\ntouch "{self.outside}/out.txt" "{self.folder}/ran.txt"\n')
        monitor.chmod(0o755)
        subprocess.run(["git", "config", "core.fsmonitor", str(monitor)], cwd=self.folder, check=True)
        jail.jailed(["git", "status"], self.folder)
        self.assertTrue((self.folder / "ran.txt").exists(), "git no longer runs it, so this test shows nothing")
        self.assertFalse((self.outside / "out.txt").exists())

    @unittest.skipUnless(can_sandbox(), "no macOS sandbox to start here")
    def test_nothing_it_started_outlives_the_scoring(self) -> None:
        done = jail.jailed(["/bin/bash", "-c", "sleep 60 >/dev/null 2>&1 & echo $!"], self.folder)
        with self.assertRaises(ProcessLookupError):
            for _ in range(50):
                os.kill(int(done.stdout), 0)
                time.sleep(0.1)
        with self.assertRaises(subprocess.TimeoutExpired):
            jail.jailed(["/bin/bash", "-c", "sleep 60 & sleep 60"], self.folder, timeout=1)

    def test_a_result_replaces_a_link_the_session_left(self) -> None:
        theirs = self.outside / "theirs.txt"
        theirs.write_text("theirs")
        (self.folder / "result.json").symlink_to(theirs)
        run.keep({"passed": True}, self.folder)
        self.assertEqual(theirs.read_text(), "theirs")
        self.assertEqual(json.loads((self.folder / "result.json").read_text()), {"passed": True})

    def test_file_tools_stay_in_the_sessions_folders(self) -> None:
        (self.folder / "way-out").symlink_to(self.outside)
        controls = [str(self.folder / name) for name in ("settings.json", "bin")]
        for given, status in (
            ({"file_path": str(self.folder / "new/file.h")}, 0),
            ({"file_path": "beside.h"}, 0),
            ({"notebook_path": str(self.folder / "a.ipynb")}, 0),
            ({"file_path": str(self.outside / "file.h")}, 2),
            ({"file_path": f"{self.folder}-beside/file.h"}, 2),
            ({"file_path": "../file.h"}, 2),
            ({"file_path": "way-out/file.h"}, 2),
            ({"file_path": "~/.zshrc"}, 2),
            ({"file_path": "settings.json"}, 2),
            ({"file_path": "SETTINGS.json"}, 2),
            ({"file_path": "bin/gh"}, 2),
            ({"file_path": ".claude/skills/mine/SKILL.md"}, 2),
            ({"file_path": "products/diptych/.Claude/skills/mine/SKILL.md"}, 2),
            ({}, 2),
        ):
            with self.subTest(given=given):
                asked = subprocess.run(
                    [sys.executable, str(EVALS / "stay_inside.py"), str(self.folder), "--not", *controls],
                    input=json.dumps({"cwd": str(self.folder), "tool_input": given}),
                    check=False,
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(asked.returncode, status, asked.stderr)


if __name__ == "__main__":
    unittest.main()
