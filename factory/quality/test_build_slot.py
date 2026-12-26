import os
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

SLOT = Path(__file__).with_name("build_slot.py")
# Prints how many of these run at once, itself included.
COUNT = (
    "import os, sys, time; from pathlib import Path; d = Path(sys.argv[1]); me = d / str(os.getpid()); me.touch(); "
    "time.sleep(0.3); print(len(list(d.iterdir()))); time.sleep(0.1); me.unlink()"
)
HOLD = "import time; print('in', flush=True); time.sleep(30)"


@unittest.skipIf(os.name == "nt", "Windows has no flock")
class BuildSlotTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.running = Path(folder.name) / "running"
        self.running.mkdir()
        self.environment = {
            **{name: value for name, value in os.environ.items() if name != "HBA_BUILD_SLOTS_HELD"},
            "HBA_BUILD_SLOT_DIR": str(Path(folder.name) / "slots"),
        }

    def start(self, *command: str, queue: str = "mac", slots: int = 1) -> "subprocess.Popen[str]":
        options = ["--queue", queue, "--slots", str(slots), "--"]
        return subprocess.Popen(
            [sys.executable, str(SLOT), *options, *command],
            env=self.environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )

    def hold(self, queue: str = "mac") -> "subprocess.Popen[str]":
        holder = self.start(sys.executable, "-c", HOLD, queue=queue)
        assert holder.stdout is not None
        self.assertEqual(holder.stdout.readline(), "in\n")
        return holder

    def test_no_more_commands_run_at_once_than_there_are_slots(self):
        started = [self.start(sys.executable, "-c", COUNT, str(self.running), slots=2) for _ in range(5)]
        done = [process.communicate(timeout=60) for process in started]
        self.assertEqual([process.returncode for process in started], [0] * 5)
        self.assertLessEqual(max(int(out) for out, _ in done), 2)
        self.assertTrue(any("mac is busy" in said for _, said in done))

    def test_the_commands_own_status_comes_back(self):
        for code, status in (("raise SystemExit(7)", 7), ("import os; os.kill(os.getpid(), 9)", 137)):
            with self.subTest(code):
                process = self.start(sys.executable, "-c", code)
                process.communicate(timeout=60)
                self.assertEqual(process.returncode, status)

    def test_queues_are_apart_and_a_command_inside_a_slot_does_not_wait_for_itself(self):
        holder = self.hold("windows")
        inner = [sys.executable, str(SLOT), "--slots", "1", "--", sys.executable, "-c", "print('ran')"]
        process = self.start(*inner)
        out, _ = process.communicate(timeout=20)
        self.assertEqual((process.returncode, out), (0, "ran\n"))
        holder.terminate()
        holder.communicate(timeout=20)

    def test_stopping_the_holder_stops_its_command_and_frees_the_slot(self):
        holder = self.hold()
        began = time.monotonic()
        holder.send_signal(signal.SIGTERM)
        # Its command holds the pipe open, so this returns only once the command has ended too.
        holder.communicate(timeout=20)
        after = self.start(sys.executable, "-c", "pass")
        after.communicate(timeout=20)
        self.assertEqual((holder.returncode, after.returncode), (143, 0))
        self.assertLess(time.monotonic() - began, 20)


if __name__ == "__main__":
    unittest.main()
