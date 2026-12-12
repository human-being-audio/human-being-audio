"""Exercise the same X11 requests as the packaged editor smoke test."""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import unittest


@unittest.skipUnless(sys.platform.startswith("linux") and os.environ.get("DISPLAY"), "needs an X11 display")
class EditorWindowTests(unittest.TestCase):
    def setUp(self):
        script = Path(__file__).with_name("standalone-linux.py")
        spec = importlib.util.spec_from_file_location("standalone_linux", script)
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
