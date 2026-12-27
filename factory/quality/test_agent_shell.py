"""The shell set-up an agent's session reads (.claude/settings.json, .claude/shell.sh, .claude/bin)."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHELLS = [found for name in ("bash", "zsh") if (found := shutil.which(name))]


class AgentShell(unittest.TestCase):
    def setUp(self) -> None:
        made = tempfile.TemporaryDirectory()
        self.addCleanup(made.cleanup)
        self.folder = Path(made.name)
        environment = {**os.environ, "CLAUDE_PROJECT_DIR": str(ROOT), "CLAUDE_ENV_FILE": str(self.folder / "env")}
        settings = json.loads((ROOT / ".claude/settings.json").read_text(encoding="utf-8"))
        for group in settings["hooks"]["SessionStart"]:
            for hook in group["hooks"]:
                subprocess.run(["sh", "-c", hook["command"]], env=environment, check=True)
        # A command's own shell gets the file's lines and not the hook's variables.
        self.environment = {key: value for key, value in environment.items() if not key.startswith("CLAUDE_")}
        repo = self.folder / "repo"
        repo.mkdir()
        (repo / "gain.h").write_text(
            "float gainToDb(float gain);\nfloat gainToDbExact(float gain);\nint E = 1; // -DEBUG\n"
        )
        for command in (["init", "-q"], ["add", "-A"]):
            subprocess.run(["git", *command], cwd=repo, check=True, capture_output=True)
        self.repo = repo

    def run_in(self, shell: str, command: str) -> subprocess.CompletedProcess[str]:
        line = f'. "{self.folder / "env"}"\n{command}'
        flags = ["-f"] if shell.endswith("zsh") else ["--norc"]
        return subprocess.run(
            [shell, *flags, "-c", line],
            cwd=self.repo,
            env=self.environment,
            check=False,
            capture_output=True,
            text=True,
        )

    def test_extended_searches_know_perls_escapes(self) -> None:
        cases = {
            r"git grep -cE '\bgainToDb\b'": "gain.h:1",
            r"git grep -hoE 'gainToDb\w+\(' -- gain.h": "gainToDbExact(",
            r"git grep --extended-regexp -l '\bgainToDb\b'": "gain.h",
            r"git grep -c -e E -- gain.h": "gain.h:2",
            r"git grep -cw gainToDb": "gain.h:1",
            r"git grep -cE 'gain (does not|appear)'": "",
            r"git grep -c -e '-DEBUG'": "gain.h:1",
            r"git grep -c '-e-DEBUG'": "gain.h:1",
            r"git grep -c -A 0 -E '\bgainToDb\b'": "gain.h:1",
            r"git grep -nEe '\bE\b' -- gain.h": "gain.h:3:int E = 1; // -DEBUG",
        }
        for shell in SHELLS:
            for command, said in cases.items():
                with self.subTest(shell=shell, command=command):
                    self.assertEqual(self.run_in(shell, command).stdout.strip(), said)

    def test_a_glob_that_matches_nothing_reaches_the_command(self) -> None:
        for shell in SHELLS:
            with self.subTest(shell=shell):
                found = self.run_in(shell, "grep -rl --include=*.h gainToDb . ; echo went on")
                self.assertEqual(found.stdout.split("\n")[:2], ["./gain.h", "went on"], found.stderr)

    def test_cd_finds_a_folder_from_the_top_of_the_checkout_it_is_in(self) -> None:
        for folder in ("products/diptych", "modules"):
            (self.repo / folder).mkdir(parents=True)
        there = f"{(self.repo / 'products/diptych').resolve()}\n"
        cases = {
            "cd modules && cd products/diptych && pwd -P": there,
            f"cd '{ROOT / 'modules'}' && cd '{self.repo}/modules' && cd products/diptych && pwd -P": there,
            'cd modules && echo "$(cd products/diptych && pwd -P)"': there,
            "cd modules && (cd products/diptych) && cd - >/dev/null && pwd -P": f"{self.repo.resolve()}\n",
            "cd nowhere || echo no": "no\n",
            "cd modules && sh -c 'cd products/diptych' || echo no": "no\n",
        }
        for shell in SHELLS:
            for command, said in cases.items():
                with self.subTest(shell=shell, command=command):
                    moved = self.run_in(shell, command)
                    self.assertEqual(moved.stdout, said, moved.stderr)

    def test_the_tools_are_found_from_any_folder(self) -> None:
        for shell in SHELLS:
            with self.subTest(shell=shell):
                path = self.run_in(shell, 'echo "$PATH"').stdout.strip()
                self.assertTrue(path.endswith(f":{ROOT / '.claude/bin'}"), path)

    def test_timeout_ends_a_command_and_keeps_its_status(self) -> None:
        for command, status in (
            ("0.2 sleep 5", 124),
            ("5 sh -c 'exit 3'", 3),
            ("5s true", 0),
            ("5 sh -c 'kill -SEGV $$'", 139),
            ("-s 9 0.2 sleep 5", 124),
        ):
            with self.subTest(command=command):
                script = f"'{ROOT / '.claude/bin/timeout'}' {command}"
                self.assertEqual(self.run_in(SHELLS[0], script).returncode, status)

    def test_a_checkout_without_the_file_keeps_its_shell(self) -> None:
        gone = str(self.folder / "older-branch")
        said = (self.folder / "env").read_text().replace(str(ROOT), gone)
        (self.folder / "env").write_text(said)
        for shell in SHELLS:
            with self.subTest(shell=shell):
                done = self.run_in(shell, "echo fine")
                self.assertEqual((done.stdout, done.stderr), ("fine\n", ""))


if __name__ == "__main__":
    unittest.main()
