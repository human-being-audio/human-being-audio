import functools
import os
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCRIPT = HERE / "linux-distros.sh"

# A docker that keeps its images in a file and writes what it was asked to do, one line a call.
FAKE_DOCKER = r"""#!/usr/bin/env python3
import fcntl, os, sys
from pathlib import Path

state = Path(os.environ["FAKE_DOCKER_STATE"])
images, log, lock_path = state / "images", state / "log", state / "lock"
args = sys.argv[1:]


def failing(variable, name):
    return name in os.environ.get(variable, "").split(",")


with lock_path.open("a+") as lock_file:
    fcntl.flock(lock_file, fcntl.LOCK_EX)
    have = images.read_text().split() if images.exists() else []

    def note(line):
        with log.open("a") as out:
            out.write(line + "\n")

    if args[:2] == ["image", "inspect"]:
        sys.exit(0 if args[2] in have else 1)
    if args[0] == "pull":
        note(f"pull {args[-1]}")
        sys.exit(1 if failing("FAKE_PULL_FAILS", args[-1]) else 0)
    if args[0] == "run" and "--name" in args:
        image = args[args.index("bash") - 1]
        note(f"install {image}")
        sys.exit(100 if failing("FAKE_INSTALL_FAILS", image) else 0)
    if args[0] == "run":
        at = args.index("python3")
        name = args[args.index("--expect") + 2]
        note(f"load {args[at - 1].split(':')[1].rsplit('-', 1)[0]} {args[args.index('--expect') + 1]}")
        if failing("FAKE_LOAD_FAILS", name):
            sys.exit(f"Example.vst3 returned no plug-in factory on {name}")
        sys.exit(0)
    if args[0] == "commit":
        note(f"keep {args[2].split(':')[1].rsplit('-', 1)[0]}")
        images.write_text(" ".join([*have, args[2]]))
        sys.exit(0)
    if args[0] == "images":
        print("\n".join(have))
        sys.exit(0)
    if args[0] == "rmi":
        note(f"drop {args[1].split(':')[1]}")
        images.write_text(" ".join(image for image in have if image != args[1]))
        sys.exit(0)
    if args[0] == "rm":
        note("rm -f" if "-f" in args else "rm")
        sys.exit(0)
    sys.exit(f"the fake docker has no `{' '.join(args)}`")
"""


@functools.cache
def distros():
    """The distributions linux-distros.sh loads the plug-ins in, as it reads them: (expected, image, name)."""
    listed = subprocess.run(
        [sys.executable, str(HERE / "linux_runtime.py"), "distros"], capture_output=True, text=True, check=True
    ).stdout
    return [tuple(line.split("\t")) for line in listed.splitlines()]


class LinuxDistrosTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        self.state, self.plugins, tools = root / "state", root / "plugins", root / "tools"
        for folder in (self.state, self.plugins, tools):
            folder.mkdir()
        for name, text in (("docker", FAKE_DOCKER), ("sleep", "#!/bin/sh\n")):
            (tools / name).write_text(text)
            (tools / name).chmod((tools / name).stat().st_mode | stat.S_IXUSR)
        self.env = {
            **os.environ,
            "PATH": f"{tools}{os.pathsep}{os.environ['PATH']}",
            "FAKE_DOCKER_STATE": str(self.state),
        }
        self.distros = distros()

    def run_script(self, **failing):
        log = self.state / "log"
        log.unlink(missing_ok=True)
        done = subprocess.run(
            ["bash", str(SCRIPT), str(self.plugins)],
            env={**self.env, **failing},
            check=False,
            capture_output=True,
            text=True,
        )
        return done, log.read_text().splitlines() if log.exists() else []

    @staticmethod
    def slug(image):
        return image.replace(":", "-").replace("/", "-")

    def test_the_first_product_installs_each_distribution_once_and_loads_in_it(self):
        done, calls = self.run_script()
        self.assertEqual(done.returncode, 0, done.stderr)
        n = len(self.distros)
        self.assertGreaterEqual(n, 2)
        # Parallel prepares finish before deterministic load checks, and EXIT cleans up every prepare container.
        prep_calls = calls[: 4 * n]
        load_calls = calls[4 * n : 5 * n]
        cleanup_calls = calls[5 * n :]
        expected_prep = []
        for _, image, _ in self.distros:
            expected_prep += [f"pull {image}", f"install {image}", f"keep {self.slug(image)}", "rm"]
        self.assertCountEqual(prep_calls, expected_prep)
        for _, image, _ in self.distros:
            self.assertLess(prep_calls.index(f"pull {image}"), prep_calls.index(f"install {image}"))
            self.assertLess(prep_calls.index(f"install {image}"), prep_calls.index(f"keep {self.slug(image)}"))
        self.assertEqual(load_calls, [f"load {self.slug(image)} {expect}" for expect, image, _ in self.distros])
        self.assertEqual(cleanup_calls, ["rm -f"] * n)

    def test_a_later_product_only_loads(self):
        self.run_script()
        done, calls = self.run_script()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(calls, [f"load {self.slug(image)} {expect}" for expect, image, _ in self.distros])
        self.assertIn("already installed on this machine", done.stdout)

    def test_a_new_image_replaces_the_distribution_s_older_ones_and_no_other_s(self):
        first, second = self.slug(self.distros[0][1]), self.slug(self.distros[1][1])
        stale = [f"hba-linux-requirements:{first}-1", f"hba-linux-requirements:{second}-1", "unrelated:latest"]
        (self.state / "images").write_text(" ".join(stale))
        done, calls = self.run_script()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual([call for call in calls if call.startswith("drop")], [f"drop {first}-1", f"drop {second}-1"])
        kept = (self.state / "images").read_text().split()
        self.assertIn("unrelated:latest", kept)
        self.assertEqual(len(kept), 1 + len(self.distros))

    def test_a_plug_in_that_does_not_load_fails_with_the_load_s_own_message(self):
        self.run_script()
        expect, image, name = self.distros[0]
        done, calls = self.run_script(FAKE_LOAD_FAILS=name)
        self.assertNotEqual(done.returncode, 0)
        self.assertIn(f"Example.vst3 returned no plug-in factory on {name}", done.stderr)
        self.assertEqual(calls, [f"load {self.slug(image)} {expect}"])

    def test_a_failed_install_keeps_no_image_so_the_next_product_installs_again(self):
        _, image, _ = self.distros[0]
        done, calls = self.run_script(FAKE_INSTALL_FAILS=image)
        self.assertNotEqual(done.returncode, 0)
        self.assertIn(f"pull {image}", calls)
        self.assertIn(f"install {image}", calls)
        self.assertNotIn(f"keep {self.slug(image)}", calls)
        # Re-running retries only the failed distribution; the ones that succeeded in parallel are already kept.
        done2, calls2 = self.run_script()
        self.assertEqual(done2.returncode, 0, done2.stderr)
        self.assertEqual(calls2[:4], [f"pull {image}", f"install {image}", f"keep {self.slug(image)}", "rm"])

    def test_a_pull_that_fails_three_times_says_whose_fault_it_is(self):
        _, image, _ = self.distros[0]
        done, calls = self.run_script(FAKE_PULL_FAILS=image)
        self.assertNotEqual(done.returncode, 0)
        self.assertEqual(calls.count(f"pull {image}"), 3)
        self.assertIn(f"Couldn't pull {image} in three tries", done.stderr)


if __name__ == "__main__":
    unittest.main()
