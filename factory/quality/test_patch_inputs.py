"""Exercise the generated build graph with local sources and no network or compiler."""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

PROJECT = """\
cmake_minimum_required(VERSION 3.25)
project(PatchInputs NONE)
include(StudioDependencies.cmake)
set(APPLE TRUE)
set(WIN32 FALSE)
file(WRITE "${CMAKE_BINARY_DIR}/keys" "")
# Stop each dependency function at the call that would populate its patched archive.
macro(CPMAddPackage)
    cmake_parse_arguments(pkg "" "NAME;CUSTOM_CACHE_KEY" "" ${ARGN})
    if(pkg_CUSTOM_CACHE_KEY)
        file(APPEND "${CMAKE_BINARY_DIR}/keys" "${pkg_NAME} ${pkg_CUSTOM_CACHE_KEY}\\n")
        return()
    endif()
endmacro()
hba_add_visage()
hba_add_juce()
hba_add_clap_juce_extensions()
"""


class PatchInputTests(unittest.TestCase):
    def test_build_without_explicit_configure_observes_only_active_patch_edits(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = Path(__file__).resolve().parents[2] / "cmake"
            shutil.copy(source / "StudioDependencies.cmake", root)
            shutil.copytree(source / "patches", root / "patches")
            (root / "CMakeLists.txt").write_text(PROJECT, encoding="utf-8")
            build = root / "build"

            def cmake(*args: str) -> None:
                result = subprocess.run(["cmake", *args], cwd=root, capture_output=True, text=True, check=False)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

            def keys() -> dict[str, str]:
                return dict(line.split() for line in (build / "keys").read_text(encoding="utf-8").splitlines())

            cmake("-S", ".", "-B", "build")
            self.assertEqual(set(keys()), {"visage", "JUCE", "clap-juce-extensions"})
            for pattern, owner in (
                ("juce/juce-*.cmake", "JUCE"),
                ("juce/clap-*.cmake", "clap-juce-extensions"),
                ("visage/*.patch", "visage"),
                ("macos/*.patch", "visage"),
                ("ios/*.patch", None),
            ):
                patches = sorted((root / "patches").glob(pattern))
                self.assertTrue(patches, pattern)
                for patch in patches:
                    with self.subTest(patch=patch.name):
                        before = keys()
                        stamp = (build / "keys").stat().st_mtime_ns
                        with patch.open("ab") as stream:
                            stream.write(b"\n")
                        cmake("--build", "build")
                        after = keys()
                        self.assertEqual({k for k in before if before[k] != after[k]}, {owner} if owner else set())
                        if not owner:
                            self.assertEqual(stamp, (build / "keys").stat().st_mtime_ns)
