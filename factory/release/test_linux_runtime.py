import io
import os
import platform
import struct
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

import linux_runtime

LINUX_X64 = sys.platform == "linux" and platform.machine() == "x86_64"


def _make_elf64(
    needed: tuple[str, ...] = (),
    verneed: tuple[str, ...] = (),
    extra_strings: bytes = b"",
    *,
    elf_class: int = 2,
    endian: int = 1,
    e_type: int = 3,
) -> bytes:
    """Build a minimal ELF64 binary with .dynstr, SHT_DYNAMIC (DT_NEEDED), and SHT_GNU_VERNEED sections."""
    dynstr = bytearray(b"\0")
    offsets: dict[str, int] = {}
    for s in (*needed, *verneed):
        if s not in offsets:
            offsets[s] = len(dynstr)
            dynstr.extend(s.encode() + b"\0")
    dynstr.extend(extra_strings)

    # SHT_DYNAMIC: 16 bytes per entry (qQ), terminated by tag=0.
    dynamic_sec = bytearray()
    for lib in needed:
        dynamic_sec.extend(struct.pack("<qQ", linux_runtime.DT_NEEDED, offsets[lib]))
    dynamic_sec.extend(struct.pack("<qQ", 0, 0))

    # SHT_GNU_VERNEED: 1 Verneed header (16 bytes) followed by len(verneed) Vernaux entries (16 bytes each).
    verneed_sec = bytearray()
    if verneed:
        verneed_sec.extend(struct.pack("<HHIII", 1, len(verneed), 0, 16, 0))
        for idx, ver in enumerate(verneed):
            nxt = 16 if idx + 1 < len(verneed) else 0
            verneed_sec.extend(struct.pack("<IHHII", 0, 0, idx + 2, offsets[ver], nxt))

    # Layout: 64-byte ELF header, section payloads, then 4 section headers (64 bytes each: null, dynstr, dynamic, verneed).
    dynstr_off = 64
    dynamic_off = dynstr_off + len(dynstr)
    verneed_off = dynamic_off + len(dynamic_sec)
    shoff = verneed_off + len(verneed_sec)

    ehdr = bytearray(64)
    ehdr[0:4] = b"\x7fELF"
    ehdr[4] = elf_class
    ehdr[5] = endian
    struct.pack_into("<H", ehdr, 16, e_type)
    struct.pack_into("<Q", ehdr, 0x28, shoff)
    struct.pack_into("<HH", ehdr, 0x3A, 64, 4)

    sh_null = b"\0" * 64
    sh_dynstr = struct.pack("<IIQQQQIIQQ", 0, 3, 0, 0, dynstr_off, len(dynstr), 0, 0, 1, 0)
    sh_dynamic = struct.pack(
        "<IIQQQQIIQQ", 0, linux_runtime.SHT_DYNAMIC, 0, 0, dynamic_off, len(dynamic_sec), 1, 0, 8, 16
    )
    sh_verneed = struct.pack(
        "<IIQQQQIIQQ",
        0,
        linux_runtime.SHT_GNU_VERNEED,
        0,
        0,
        verneed_off,
        len(verneed_sec),
        1,
        1 if verneed else 0,
        8,
        0,
    )
    return (
        bytes(ehdr)
        + bytes(dynstr)
        + bytes(dynamic_sec)
        + bytes(verneed_sec)
        + sh_null
        + sh_dynstr
        + sh_dynamic
        + sh_verneed
    )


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
        self.assertEqual(
            {m.decode() for m in linux_runtime.SONAME.findall(data)},
            {"libvulkan.so", "libvulkan.so.1", "libXinerama.so.1"},
        )

    def test_non_elf_files_are_ignored(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "README.md").write_text("not a binary")
            self.assertEqual(list(linux_runtime.elf_files([Path(tmp)])), [])

    @unittest.skipUnless(LINUX_X64, "reads an x86-64 Linux ELF")
    def test_reads_what_the_interpreter_links_and_needs(self):
        info = linux_runtime.dynamic(Path(os.path.realpath(sys.executable)).read_bytes())
        assert info is not None
        needed, versions, _ = info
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
            with (
                mock.patch.object(linux_runtime, "dynamic", return_value=(needed, {"GLIBC_2.2.5"}, opened)),
                redirect_stdout(io.StringIO()),
            ):
                linux_runtime.check([file])

    def test_an_optional_library_may_be_opened_but_not_linked(self):
        optional = next(iter(linux_runtime.LINUX["optionalLibraries"]))
        self.check_one({"libc.so.6"}, {optional})
        with self.assertRaises(SystemExit) as failure:
            self.check_one({"libc.so.6", optional}, set())
        self.assertIn(
            f"links {optional}, which studio.json's platforms.linux.optionalLibraries", str(failure.exception)
        )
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

    def test_load_exits_cleanly_when_glibc_version_is_unavailable(self):
        with mock.patch.object(os, "confstr", return_value=None, create=True):
            with self.assertRaises(SystemExit) as failure:
                linux_runtime.load("runs", "Ubuntu 26.04 LTS", [Path("/nonexistent")])
        self.assertIn("could not read glibc version", str(failure.exception))

    def test_dynamic_parses_needed_versions_and_opened_libraries_from_elf64(self):
        elf = _make_elf64(
            needed=("libc.so.6", "libasound.so.2"),
            verneed=("GLIBC_2.38", "GLIBCXX_3.4.30"),
            extra_strings=b"\0libvulkan.so\0libvulkan.so.1\0",
        )
        info = linux_runtime.dynamic(elf)
        self.assertIsNotNone(info)
        assert info is not None
        needed, versions, opened = info
        self.assertEqual(needed, {"libc.so.6", "libasound.so.2"})
        self.assertEqual(versions, {"GLIBC_2.38", "GLIBCXX_3.4.30"})
        self.assertIn("libvulkan.so.1", opened)
        self.assertNotIn("libvulkan.so", opened)
        self.assertIsNone(linux_runtime.dynamic(_make_elf64(elf_class=1)))
        self.assertIsNone(linux_runtime.dynamic(_make_elf64(e_type=1)))

    def test_check_failure_paths_with_synthetic_elfs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            with self.assertRaisesRegex(SystemExit, "No ELF files"):
                linux_runtime.check([root])

            non_x64 = root / "ignored"
            non_x64.write_bytes(_make_elf64(elf_class=1))
            with redirect_stdout(io.StringIO()):
                linux_runtime.check([non_x64])

            too_new = root / "app"
            too_new.write_bytes(_make_elf64(needed=("libc.so.6",), verneed=("GLIBC_9.99", "GLIBCXX_9.9.9")))
            with redirect_stdout(io.StringIO()), self.assertRaises(SystemExit) as failure:
                linux_runtime.main(["check", str(too_new)])
            self.assertIn("needs glibc 9.99", str(failure.exception))
            self.assertIn("needs GLIBCXX_9.9.9", str(failure.exception))

    def test_load_verifies_runs_and_fails_expectations(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            vst3 = root / "Plug.vst3/Contents/x86_64-linux/Plug.so"
            vst3.parent.mkdir(parents=True)
            vst3.write_bytes(_make_elf64())
            clap = root / "Plug.clap"
            clap.write_bytes(_make_elf64())
            app = root / "Plug"
            app.write_bytes(_make_elf64())

            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.99", create=True),
                self.assertRaisesRegex(SystemExit, "No VST3"),
            ):
                linux_runtime.load("runs", "Ubuntu", [app])

            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.0", create=True),
                self.assertRaisesRegex(SystemExit, "older than"),
            ):
                linux_runtime.load("runs", "OldOS", [root])

            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.99", create=True),
                mock.patch.object(linux_runtime.ctypes, "CDLL"),
                mock.patch.object(linux_runtime, "has_factory", return_value=False),
                self.assertRaisesRegex(SystemExit, "returned no plug-in factory"),
            ):
                linux_runtime.load("runs", "Ubuntu", [root])

            ldd_missing = subprocess.CompletedProcess([], 0, stdout="\tlibfoo.so.1 => not found\n")
            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.99", create=True),
                mock.patch.object(linux_runtime.ctypes, "CDLL"),
                mock.patch.object(linux_runtime, "has_factory", return_value=True),
                mock.patch.object(linux_runtime.subprocess, "run", return_value=ldd_missing),
                redirect_stdout(io.StringIO()),
                self.assertRaisesRegex(SystemExit, "doesn't resolve"),
            ):
                linux_runtime.load("runs", "Ubuntu", [root])

            ldd_ok = subprocess.CompletedProcess([], 0, stdout="\tlibc.so.6 => /lib/libc.so.6\n")
            out = io.StringIO()
            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.99", create=True),
                mock.patch.object(linux_runtime.ctypes, "CDLL"),
                mock.patch.object(linux_runtime, "has_factory", return_value=True),
                mock.patch.object(linux_runtime.subprocess, "run", return_value=ldd_ok),
                redirect_stdout(out),
            ):
                linux_runtime.main(["load", "--expect", "runs", "Ubuntu", str(root)])
            self.assertIn("loads Plug.so", out.getvalue())
            self.assertIn("resolves Plug", out.getvalue())

            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.99", create=True),
                self.assertRaisesRegex(SystemExit, "can't say the plug-ins don't run"),
            ):
                linux_runtime.load("fails", "NewOS", [root])

            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.0", create=True),
                mock.patch.object(
                    linux_runtime.ctypes, "CDLL", side_effect=OSError("libc.so.6: version `GLIBC_2.39' not found")
                ),
                redirect_stdout(io.StringIO()) as refused,
            ):
                linux_runtime.load("fails", "OldOS", [root])
            self.assertIn("refuses Plug.so", refused.getvalue())

            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.0", create=True),
                mock.patch.object(linux_runtime.ctypes, "CDLL", side_effect=OSError("unrelated dlopen error")),
                self.assertRaisesRegex(OSError, "unrelated dlopen error"),
            ):
                linux_runtime.load("fails", "OldOS", [root])

            with (
                mock.patch.object(os, "confstr", return_value="glibc 2.0", create=True),
                mock.patch.object(linux_runtime.ctypes, "CDLL"),
                self.assertRaisesRegex(SystemExit, "now loads on OldOS"),
            ):
                linux_runtime.load("fails", "OldOS", [root])

    def test_polyphonic_synths_open_mts_esp_only_when_it_is_there(self):
        # ODDSound MTS-ESP's client (libMTSClient.cpp) dlopens /usr/local/lib/libMTS.so only when an MTS-ESP master
        # plug-in has installed it, and runs without it when absent: the packages to install stay those of libraries.
        self.assertIn("libMTS.so", linux_runtime.LINUX["optionalLibraries"])
        self.assertNotIn("libMTS.so", linux_runtime.LINUX["libraries"])
        self.check_one({"libc.so.6"}, {"libMTS.so"})
        with self.assertRaises(SystemExit) as failure:
            self.check_one({"libc.so.6", "libMTS.so"}, set())
        self.assertIn(
            "links libMTS.so, which studio.json's platforms.linux.optionalLibraries",
            str(failure.exception),
        )
        output = io.StringIO()
        with redirect_stdout(output):
            linux_runtime.main(["packages"])
        self.assertNotIn("MTS", output.getvalue())


if __name__ == "__main__":
    unittest.main()
