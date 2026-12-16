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

    def check_one(self, needed, opened):
        """check() on one file that links `needed` and names `opened`, as dynamic() reads them."""
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp) / "Standalone"
            file.write_bytes(b"\x7fELF")
            with mock.patch.object(linux_runtime, "dynamic", return_value=(needed, {"GLIBC_2.2.5"}, opened)), \
                 redirect_stdout(io.StringIO()):
                linux_runtime.check([file])

    def test_an_optional_library_may_be_opened_but_not_linked(self):
        optional = next(iter(linux_runtime.LINUX["optionalLibraries"]))
        self.check_one({"libc.so.6"}, {optional})
        with self.assertRaises(SystemExit) as failure:
            self.check_one({"libc.so.6", optional}, set())
        self.assertIn(f"links {optional}, which studio.json's platforms.linux.optionalLibraries",
                      str(failure.exception))
        with self.assertRaises(SystemExit) as failure:
            self.check_one({"libc.so.6"}, {"libnowhere.so.3"})
        self.assertIn("uses libnowhere.so.3", str(failure.exception))

    def test_the_standalone_opens_jack_only_when_it_is_there(self):
        # JUCE_JACK=1 (cmake/StudioProduct.cmake) builds JUCE's JACK device type, which dlopens libjack.so.0 when the
        # app lists its devices and lists none without it: the packages to install stay those of libraries.
        self.assertIn("libjack.so.0", linux_runtime.LINUX["optionalLibraries"])
        self.assertNotIn("libjack.so.0", linux_runtime.LINUX["libraries"])
        output = io.StringIO()
        with redirect_stdout(output):
            linux_runtime.main(["packages"])
        self.assertNotIn("jack", output.getvalue())

    def test_polyphonic_synths_open_mts_esp_only_when_it_is_there(self):
        # ODDSound MTS-ESP's client (libMTSClient.cpp) dlopens /usr/local/lib/libMTS.so only when an MTS-ESP master
        # plug-in has installed it, and runs without it when absent: the packages to install stay those of libraries.
        self.assertIn("libMTS.so", linux_runtime.LINUX["optionalLibraries"])
        self.assertNotIn("libMTS.so", linux_runtime.LINUX["libraries"])
        self.check_one({"libc.so.6"}, {"libMTS.so"})
        with self.assertRaises(SystemExit) as failure:
            self.check_one({"libc.so.6", "libMTS.so"}, set())
        self.assertIn("links libMTS.so, which studio.json's platforms.linux.optionalLibraries",
                      str(failure.exception))
        output = io.StringIO()
        with redirect_stdout(output):
            linux_runtime.main(["packages"])
        self.assertNotIn("MTS", output.getvalue())


if __name__ == "__main__":
    unittest.main()
