import os
import signal
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

SLOT = Path(__file__).with_name("build_slot.py")
# Prints how many of these run at once, itself included.
COUNT = (
    "import os, sys, time; from pathlib import Path; d = Path(sys.argv[1]); me = d / str(os.getpid()); me.touch(); "
    "time.sleep(0.3); print(len(list(d.iterdir()))); time.sleep(0.1); me.unlink()"
)
HOLD = "import time; print('in', flush=True); time.sleep(25)"


@unittest.skipIf(os.name == "nt", "Windows has no flock")
class BuildSlotTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        # A shell's background job ignores SIGQUIT, and what it starts would too.
        self.addCleanup(signal.signal, signal.SIGQUIT, signal.signal(signal.SIGQUIT, signal.SIG_DFL))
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

    def test_stopping_the_holder_stops_all_it_started_before_the_slot_is_free(self):
        # A shell runs a build as its child, and one that ignores the signal must not outlive the slot either.
        deaf = "import signal; signal.signal(signal.SIGTERM, signal.SIG_IGN); "
        report = "import os; print(os.getpid(), flush=True); "
        listens, ignores = report + HOLD, deaf + report + HOLD
        for name, number, command in (
            ("a shell's child", signal.SIGTERM, ["sh", "-c", f'"{sys.executable}" -c "{listens}"; exit 3']),
            ("one that ignores it", signal.SIGTERM, ["sh", "-c", f'"{sys.executable}" -c "{ignores}"; exit 3']),
            ("a command that ignores it", signal.SIGTERM, [sys.executable, "-c", ignores]),
            ("Control-backslash", signal.SIGQUIT, [sys.executable, "-c", listens]),
        ):
            with self.subTest(name):
                holder = self.start(*command)
                assert holder.stdout is not None
                build = int(holder.stdout.readline())
                self.assertEqual(holder.stdout.readline(), "in\n")
                holder.send_signal(number)
                self.assertEqual(holder.wait(timeout=20), 128 + number)
                with self.assertRaises(ProcessLookupError, msg="the build outlived its slot"):
                    os.kill(build, 0)
                holder.communicate(timeout=20)
                after = self.start(sys.executable, "-c", "pass")
                after.communicate(timeout=20)
                self.assertEqual(after.returncode, 0)

    def test_a_holder_that_is_killed_keeps_its_slot_until_what_it_started_has_ended(self):
        holder = self.start(sys.executable, "-c", "import os; print(os.getpid(), flush=True); " + HOLD)
        assert holder.stdout is not None
        build = int(holder.stdout.readline())
        self.assertEqual(holder.stdout.readline(), "in\n")
        holder.kill()
        holder.wait(timeout=20)
        after = self.start(sys.executable, "-c", "pass")
        try:
            with self.assertRaises(subprocess.TimeoutExpired, msg="two builds in one slot"):
                after.wait(timeout=2)
        finally:
            os.kill(build, signal.SIGKILL)
        self.assertEqual(after.wait(timeout=20), 0)
        for process in (holder, after):
            process.communicate(timeout=20)

    def test_a_process_left_running_by_a_finished_command_does_not_keep_the_slot(self):
        started = self.start(
            "sh", "-c", f'"{sys.executable}" -c "import time; time.sleep(20)" >/dev/null 2>&1 & echo $!'
        )
        out, _ = started.communicate(timeout=20)
        after = self.start(sys.executable, "-c", "pass")
        try:
            self.assertEqual(after.wait(timeout=10), 0)
        finally:
            os.kill(int(out), signal.SIGKILL)
        after.communicate(timeout=20)

    def test_a_stop_that_comes_while_the_command_starts_still_stops_it(self):
        script = textwrap.dedent("""
            import os, signal, subprocess, sys
            sys.path.insert(0, sys.argv[1])
            import build_slot

            class ToldWhileStarting(subprocess.Popen):
                def __init__(self, *args, **options):
                    super().__init__(*args, **options)
                    print(self.pid, flush=True)
                    os.kill(os.getpid(), signal.SIGTERM)

            subprocess.Popen = ToldWhileStarting
            sys.exit(build_slot.run(["sleep", "30"], []))
        """)
        ended = subprocess.run(
            [sys.executable, "-c", script, str(SLOT.parent)], check=False, capture_output=True, text=True, timeout=25
        )
        self.assertEqual(ended.returncode, 143)
        with self.assertRaises(ProcessLookupError, msg="the command outlived its slot"):
            os.kill(int(ended.stdout), 0)


if __name__ == "__main__":
    unittest.main()
