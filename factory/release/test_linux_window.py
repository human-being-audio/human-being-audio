"""Exercise the same X11 requests as the packaged editor smoke test."""

import contextlib
import importlib.util
import io
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


@unittest.skipUnless(sys.platform.startswith("linux") and os.environ.get("DISPLAY"), "needs an X11 display")
class EditorWindowTests(unittest.TestCase):
    def setUp(self):
        script = Path(__file__).with_name("standalone-linux.py")
        spec = importlib.util.spec_from_file_location("standalone_linux", script)
        assert spec is not None and spec.loader is not None
        self.verifier = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.verifier)

    def test_a_destroyed_client_does_not_abort_window_discovery(self):
        from Xlib import X, display

        connection = display.Display()
        self.addCleanup(connection.close)
        root = connection.screen().root
        window = root.create_window(0, 0, 320, 240, 0, X.CopyFromParent)
        window.destroy()
        connection.sync()
        atoms = {"_NET_WM_PID": connection.intern_atom("_NET_WM_PID")}
        self.assertEqual(self.verifier.why_not_painted(root, window, os.getpid(), b"Pole Field", atoms), "closed")

    def test_a_failure_says_how_the_app_ended(self):
        with subprocess.Popen([sys.executable, "-c", "raise SystemExit(3)"]) as app:
            app.wait()
        self.assertEqual(self.verifier.process_state(app), "exited with 3")
        with subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)"]) as app:
            try:
                self.assertRegex(self.verifier.process_state(app), r"^running: .*State: [RS]")
            finally:
                app.kill()

    def test_a_hung_app_says_where_each_thread_waits(self):
        with tempfile.TemporaryDirectory() as tmp:
            for tid, name, wchan in (
                (10, "HBA-3X12", "futex_wait_queue"),
                (11, "JUCE Timer", "futex_wait_queue"),
                (12, "JUCE Timer", "futex_wait_queue"),
                (13, "alsa", "0"),
            ):
                task = Path(tmp) / "7" / "task" / str(tid)
                task.mkdir(parents=True)
                (task / "comm").write_text(name + "\n")
                (task / "wchan").write_text(wchan)
            self.assertEqual(
                self.verifier.thread_waits(7, Path(tmp)),
                "HBA-3X12 in futex_wait_queue, 2 × JUCE Timer in futex_wait_queue, alsa in no wait",
            )
            self.assertEqual(self.verifier.thread_waits(8, Path(tmp)), "none readable")

    def test_a_launch_that_hangs_is_tried_again_and_a_recovery_is_said(self):
        launches = iter(["did not paint its editor in 15.0 s", None])
        printed = io.StringIO()
        with (
            mock.patch.object(self.verifier, "launch", lambda *args: next(launches)),
            contextlib.redirect_stdout(printed),
        ):
            self.verifier.verify(Path("/opt/HBA-3X12"), "HBA-3X12")
        self.assertEqual(
            printed.getvalue(),
            "Recovered: HBA-3X12 painted its editor on launch 2 of 2. Launch 1 did not paint its editor in 15.0 s.\n",
        )

    def test_an_app_that_hangs_on_every_launch_fails(self):
        launches = iter(["did not paint its editor in 15.0 s. Threads: HBA-3X12 in futex_wait_queue", "exited with 1"])
        with mock.patch.object(self.verifier, "launch", lambda *args: next(launches)):
            with self.assertRaises(RuntimeError) as failed:
                self.verifier.verify(Path("/opt/HBA-3X12"), "HBA-3X12")
        self.assertEqual(
            str(failed.exception),
            "HBA-3X12 did not paint its editor in any of 2 launches. Launch 1 did "
            "not paint its editor in 15.0 s. Threads: HBA-3X12 in futex_wait_queue. Launch 2 exited with 1.",
        )
