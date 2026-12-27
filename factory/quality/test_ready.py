"""What ready.py formats and checks."""

from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from pathlib import Path

import ready


class Ready(unittest.TestCase):
    def test_it_formats_the_trees_ci_checks(self) -> None:
        workflow = (ready.ROOT / ready.WORKFLOW).read_text(encoding="utf-8")
        trees = ready.formatted_trees(workflow)
        self.assertEqual(trees[:4], ["products", "modules", "research", "factory/showcase"])
        self.assertTrue(all(tree.startswith(":(exclude,glob)**/") for tree in trees[4:]), trees)
        with self.assertRaises(SystemExit):
            ready.formatted_trees("run: clang-format-22 products")

    def test_it_reads_cis_versions_of_the_python_tools(self) -> None:
        workflow = (ready.ROOT / ready.WORKFLOW).read_text(encoding="utf-8")
        self.assertEqual(sorted(ready.python_tools(workflow)), ["ruff", "ty"])

    def test_committed_edited_new_and_deleted_files_all_count(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)

            def git(*args: str) -> None:
                command = ["git", "-c", "user.name=t", "-c", "user.email=t@t", *args]
                subprocess.run(command, cwd=root, check=True, capture_output=True)

            git("init", "-q", "-b", "main")
            for name in ("same.h", "edited.h", "gone.h"):
                (root / name).write_text("1\n")
            git("add", ".")
            git("commit", "-qm", "main")
            git("checkout", "-qb", "work")
            (root / "committed.h").write_text("1\n")
            git("add", ".")
            git("commit", "-qm", "work")
            (root / "edited.h").write_text("2\n")
            (root / "gone.h").unlink()
            (root / "new.h").write_text("1\n")
            with unittest.mock.patch.object(ready, "ROOT", root):
                self.assertEqual(ready.changed_since("main"), ["committed.h", "edited.h", "gone.h", "new.h"])

    def test_asking_for_help_runs_nothing(self) -> None:
        asked = subprocess.run([sys.executable, ready.__file__, "--help"], check=False, capture_output=True, text=True)
        self.assertEqual((asked.returncode, asked.stderr), (0, ""))
        self.assertIn("usage: ready.py", asked.stdout)
        self.assertNotIn("READY", asked.stdout)

    def checks_run(self, change: str) -> list[str]:
        ran: list[list[str]] = []

        def run(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
            ran.append(command)
            return subprocess.CompletedProcess(command, 0, "", "")

        with (
            unittest.mock.patch.object(ready, "git", return_value="base"),
            unittest.mock.patch.object(ready, "changed_since", return_value=[change]),
            unittest.mock.patch.object(ready, "format_cpp", return_value=""),
            unittest.mock.patch.object(ready.subprocess, "run", run),
            unittest.mock.patch("builtins.print"),
        ):
            self.assertEqual(ready.main(), 0)
        return [" ".join(command) for command in ran]

    def test_the_guides_that_quote_a_change_are_checked(self) -> None:
        with unittest.mock.patch.object(ready.shutil, "which", return_value="node"):
            self.assertTrue(any("node --test web/tests/" in line for line in self.checks_run("modules/dsp/a.h")))
            self.assertFalse(any("node" in line for line in self.checks_run("docs/DEVELOPMENT.md")))
        # Git knows them all; CI's checkout for this test has only a few files of web/.
        self.assertEqual(ready.git("ls-files", "--", *ready.QUOTES).split(), sorted(ready.QUOTES))

    def test_a_branch_that_only_deletes_is_checked(self) -> None:
        said = self.checks_run("factory/gone.py")
        self.assertFalse([line for line in said if "format" in line], "there is no file left to format")
        for check in ("ruff==", "ty==", "factory/quality", "factory/release"):
            self.assertTrue(any(check in line for line in said), f"{check} did not run: {said}")

    def test_it_names_the_slower_suites(self) -> None:
        self.assertEqual(ready.slower_suites(["film/tests/run_ci.py"])[-1], "ty and the unit tests of film/")
        self.assertEqual(ready.slower_suites(["docs/DEVELOPMENT.md"]), [])
        preset = ready.slower_suites(["products/diptych/presets/brass-monkey.json"])
        self.assertIn("the build and tests of diptych", preset)
        self.assertTrue(any("npm test" in suite for suite in preset), preset)


if __name__ == "__main__":
    unittest.main()
