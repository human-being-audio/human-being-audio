"""What keeps an eval's session, and the scoring of what it left, off the rest of the computer."""

from __future__ import annotations

import json
import os
import socket
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "agent-evals"))
import jail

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

    @unittest.skipUnless(can_sandbox(), "no macOS sandbox to start here")
    def test_scoring_reaches_nothing_but_the_run(self) -> None:
        (self.folder / "way-out").symlink_to(self.outside)
        listener = socket.create_server(("127.0.0.1", 0))
        self.addCleanup(listener.close)
        reach = f"/usr/bin/nc -z -w 5 127.0.0.1 {listener.getsockname()[1]}"
        self.assertEqual(subprocess.run(reach.split(), check=False, capture_output=True).returncode, 0)
        script = f"""
echo kept > kept.txt
echo temporary > "$TMPDIR/kept.txt" && echo temporary-ok
echo out > "{self.outside}/out.txt"; echo out > way-out/out.txt
kill -0 {os.getpid()} 2>/dev/null && echo reached-a-process
{reach} && echo reached-the-network
/usr/bin/open -g "{self.folder}" 2>/dev/null && echo opened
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

    def test_file_tools_stay_in_the_sessions_folders(self) -> None:
        (self.folder / "way-out").symlink_to(self.outside)
        for given, status in (
            ({"file_path": str(self.folder / "new/file.h")}, 0),
            ({"file_path": "beside.h"}, 0),
            ({"notebook_path": str(self.folder / "a.ipynb")}, 0),
            ({"file_path": str(self.outside / "file.h")}, 2),
            ({"file_path": f"{self.folder}-beside/file.h"}, 2),
            ({"file_path": "../file.h"}, 2),
            ({"file_path": "way-out/file.h"}, 2),
            ({"file_path": "~/.zshrc"}, 2),
            ({}, 2),
        ):
            with self.subTest(given=given):
                asked = subprocess.run(
                    [sys.executable, str(EVALS / "stay_inside.py"), str(self.folder)],
                    input=json.dumps({"cwd": str(self.folder), "tool_input": given}),
                    check=False,
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(asked.returncode, status, asked.stderr)


if __name__ == "__main__":
    unittest.main()
