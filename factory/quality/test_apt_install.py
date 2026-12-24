"""cmake/apt-install.sh against a stand-in apt: where it fetches from when a mirror is slow, and what it leaves behind."""

from __future__ import annotations

import os
import stat
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "cmake" / "apt-install.sh"

# Every command the script gives sudo, one a line. A fetch or an install is answered by where it reads from: RUNNER and
# ARCHIVE each say how often that server fails before it answers, and a cache restored from the other's lists fails too.
SUDO = r"""#!/bin/bash
echo "$*" >>"$LOG"
case "$*" in *apt-get*) ;; *) exit 0 ;; esac
where=RUNNER
case "$*" in *Dir::Etc::sourceparts=*)
    where=ARCHIVE
    parts=$(printf '%s\n' "$@" | sed -n 's/^Dir::Etc::sourceparts=//p')
    cat "$parts"/*.sources >"$LOG.sources"
    ;;
esac
case "$*" in
*--no-download*) [ -z "${LISTS:-}" ] || [ "$LISTS" = "$where" ] ;;
*--download-only*)
    asked=$(cat "$LOG.$where" 2>/dev/null || echo 0)
    echo $((asked + 1)) >"$LOG.$where"
    [ "$asked" -ge "${!where}" ] || exit 124
    ;;
esac
"""


class AptInstall(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        for name, body in (("sudo", SUDO), ("sleep", "#!/bin/bash\n")):
            path = self.folder / "bin" / name
            path.parent.mkdir(exist_ok=True)
            path.write_text(body, encoding="utf-8")
            path.chmod(path.stat().st_mode | stat.S_IXUSR)
        (self.folder / "os-release").write_text("NAME=Ubuntu\nVERSION_CODENAME=resolute\n", encoding="utf-8")

    def run_script(self, *, runner: int = 0, archive: int = 0, **extra: str) -> tuple[int, list[str]]:
        log = self.folder / "log"
        env = {
            **os.environ,
            "PATH": f"{self.folder / 'bin'}{os.pathsep}{os.environ['PATH']}",
            "LOG": str(log),
            "RUNNER": str(runner),
            "ARCHIVE": str(archive),
            "HBA_OS_RELEASE": str(self.folder / "os-release"),
            "TMPDIR": str(self.folder),
            "HBA_APT_CACHE": "",
            **extra,
        }
        done = subprocess.run(
            ["bash", str(SCRIPT), "ccache", "ninja-build"], check=False, env=env, capture_output=True, text=True
        )
        self.output = done.stdout + done.stderr
        return done.returncode, log.read_text(encoding="utf-8").splitlines()

    @staticmethod
    def steps(commands: list[str]) -> list[str]:
        """Each apt-get as "<where> <what>": update, download, read (a cache's lists tried) or install."""
        found = []
        for command in commands:
            if "apt-get" not in command:
                continue
            offline = "--no-download" in command
            fetch = "--download-only" in command
            what = "read" if offline and fetch else "install" if offline else "download" if fetch else "update"
            found.append(("archive " if "Dir::Etc::sourceparts=" in command else "runner ") + what)
        return found

    def test_a_mirror_that_answers_is_the_only_one_asked(self) -> None:
        code, commands = self.run_script()
        self.assertEqual((0, ["runner update", "runner download", "runner install"]), (code, self.steps(commands)))

    def test_a_mirror_too_slow_to_finish_is_left_for_the_archive_alone(self) -> None:
        # On 2026-12-24 three release builds failed though archive.ubuntu.com had sent every list in 9 s: it was added
        # beside the slow mirror, so the update still waited for that one.
        code, commands = self.run_script(runner=99)
        self.assertEqual(
            (0, ["runner update", "runner download", "archive update", "archive download", "archive install"]),
            (code, self.steps(commands)),
            self.output,
        )
        archive = [c for c in commands if "Dir::Etc::sourceparts=" in c]
        self.assertTrue(all("Dir::Etc::sourcelist=/dev/null" in c for c in archive), archive)
        sources = (self.folder / "log.sources").read_text(encoding="utf-8")
        self.assertIn("URIs: http://archive.ubuntu.com/ubuntu/\n", sources)
        self.assertIn("Suites: resolute resolute-updates resolute-security\n", sources)
        self.assertFalse([c for c in commands if "/etc/apt" in c], "the machine's own sources stay as they were")

    def test_the_mirror_is_asked_again_when_the_archive_fails_too(self) -> None:
        code, commands = self.run_script(runner=1, archive=99)
        self.assertEqual(0, code, self.output)
        self.assertEqual(["runner update", "runner download", "runner install"], self.steps(commands)[-3:])

    def test_nothing_is_installed_when_no_server_answers(self) -> None:
        code, commands = self.run_script(runner=99, archive=99)
        self.assertEqual(1, code)
        self.assertNotIn("install", " ".join(self.steps(commands)))

    def test_a_cache_filled_from_the_archive_is_read_back(self) -> None:
        cache = self.folder / "cache"
        (cache / "lists").mkdir(parents=True)
        (cache / "lists" / "archive.ubuntu.com_ubuntu_dists_resolute_InRelease").write_text("", encoding="utf-8")
        code, commands = self.run_script(HBA_APT_CACHE=str(cache), LISTS="ARCHIVE")
        self.assertEqual(
            (0, ["runner read", "archive read", "archive install"]), (code, self.steps(commands)), self.output
        )

    def test_it_leaves_no_folder_behind(self) -> None:
        self.run_script(runner=99)
        self.assertEqual(
            {"bin", "log", "log.RUNNER", "log.ARCHIVE", "log.sources", "os-release"}, set(os.listdir(self.folder))
        )


if __name__ == "__main__":
    unittest.main()
