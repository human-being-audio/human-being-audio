import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import run_tests

RUNNER = Path(run_tests.__file__)


class RunTestsTests(unittest.TestCase):
    def run_suite(self, source: str) -> "subprocess.CompletedProcess[str]":
        with tempfile.TemporaryDirectory() as tmp:
            if source:
                (Path(tmp) / "test_sample.py").write_text(source, encoding="utf-8")
            return subprocess.run(
                [sys.executable, str(RUNNER), tmp, "--jobs", "3"], check=False, capture_output=True, text=True
            )

    def test_the_suite_passes_only_when_every_test_found_ran_and_passed(self):
        header = "import os, unittest\nclass T(unittest.TestCase):\n"
        passing = "".join(f"    def test_{n}(self): pass\n" for n in range(5))
        for name, source, status, said in (
            ("all pass", header + passing, 0, "Ran 5 of 5 tests in 3 processes: OK"),
            ("one fails", header + passing + "    def test_bad(self): self.fail('broken rule')\n", 1, "broken rule"),
            ("a module does not import", "import no_such_module\n", 1, "no_such_module"),
            ("a process ends early", header + passing + "    def test_exit(self): os._exit(0)\n", 1, " of 6 tests"),
            ("nothing to run", "", 1, "No tests found"),
        ):
            with self.subTest(name):
                done = self.run_suite(source)
                self.assertEqual(done.returncode, status, done.stdout + done.stderr)
                self.assertIn(said, done.stdout)

    def test_a_busy_computer_keeps_most_of_its_cores(self):
        for load, jobs in ((0.4, 16), (10.0, 6), (300.0, 4)):
            with self.subTest(load=load), mock.patch.object(run_tests.os, "cpu_count", return_value=16):
                with mock.patch.object(run_tests.os, "getloadavg", return_value=(load, load, load), create=True):
                    self.assertEqual(run_tests.free_cores(), jobs)


if __name__ == "__main__":
    unittest.main()
