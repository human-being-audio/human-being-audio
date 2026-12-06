from contextlib import redirect_stdout
import io
import os
from pathlib import Path
import platform
import sys
import tempfile
import unittest
from unittest import mock

import linux_runtime

LINUX_X64 = sys.platform == "linux" and platform.machine() == "x86_64"


class LinuxRuntimeTests(unittest.TestCase):
    def test_distros_list_every_distribution_studio_json_names(self):
        output = io.StringIO()
        with redirect_stdout(output):
            linux_runtime.main(["distros"])
        rows = [line.split("\t") for line in output.getvalue().splitlines()]
        self.assertEqual(len(rows), len(linux_runtime.LINUX["runsOn"]) + len(linux_runtime.LINUX["doesNotRunOn"]))
        self.assertIn(["runs", "ubuntu:26.04", "Ubuntu 26.04 LTS"], rows)

    def test_library_names_skip_unversioned_fallbacks_and_neighbours(self):
        data = b"\0libvulkan.so\0libvulkan.so.1\0libXinerama.so.1\x02xlibnot.so.1\0"
        self.assertEqual({m.decode() for m in linux_runtime.SONAME.findall(data)},
                         {"libvulkan.so", "libvulkan.so.1", "libXinerama.so.1"})

    def test_non_elf_files_are_ignored(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "README.md").write_text("not a binary")
            self.assertEqual(list(linux_runtime.elf_files([Path(tmp)])), [])

    @unittest.skipUnless(LINUX_X64, "reads an x86-64 Linux ELF")
    def test_reads_what_the_interpreter_links_and_needs(self):
        needed, versions, _ = linux_runtime.dynamic(Path(os.path.realpath(sys.executable)).read_bytes())
        self.assertIn("libc.so.6", needed)
        self.assertGreaterEqual(linux_runtime.newest(versions, "GLIBC_"), (2, 2, 5))

    @unittest.skipUnless(LINUX_X64, "reads an x86-64 Linux ELF")
    def test_check_fails_on_a_newer_glibc_than_studio_json_states(self):
        with mock.patch.dict(linux_runtime.LINUX, glibc="2.0", libraries={}), redirect_stdout(io.StringIO()):
            with self.assertRaises(SystemExit) as failure:
                linux_runtime.check([Path(os.path.realpath(sys.executable))])
        self.assertIn("newer than the 2.0 studio.json states", str(failure.exception))


if __name__ == "__main__":
    unittest.main()
