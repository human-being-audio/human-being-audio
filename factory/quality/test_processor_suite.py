"""Configure both product layouts offline, with stand-ins for JUCE and Catch."""

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

PROJECT = """\
cmake_minimum_required(VERSION 3.25)
project(HostTests NONE)
set(CMAKE_CXX_LINK_EXECUTABLE "echo <TARGET>")
set(CMAKE_CXX_CREATE_STATIC_LIBRARY "echo <TARGET>")
include(StudioProject.cmake)
set(HBA_STUDIO_ROOT "${studio}")
set(LC_BUILD_TESTS ON)
function(hba_enable_catch2_tests)
    add_library(Catch2::Catch2WithMain INTERFACE IMPORTED)
endfunction()
function(juce_add_binary_data target)
    add_library(${target} INTERFACE)
endfunction()
function(hba_realtime_probe)
endfunction()
function(catch_discover_tests target)
    set_property(TARGET ${target} PROPERTY LINKER_LANGUAGE CXX)
    get_target_property(libs ${target} LINK_LIBRARIES)
    file(WRITE "${CMAKE_BINARY_DIR}/tested" "${libs}")
endfunction()
if(LC_BUILD_PLUGIN)
    if(nested)
        add_subdirectory(plugin)
    else()
        include(plugin/CMakeLists.txt)
    endif()
endif()
hba_product_tests(LC)
"""

PLUGIN = """\
include("${studio}/cmake/StudioProduct.cmake")
function(hba_clap_plugins)
endfunction()
function(hba_seal_plugins)
endfunction()
hba_product(livecut-redux)
set_target_properties(hba_product_identity PROPERTIES LINKER_LANGUAGE CXX)
foreach(target IN LISTS plugins)
    add_library(${target} INTERFACE)
    set_target_properties(${target} PROPERTIES JUCE_ACTIVE_PLUGIN_TARGETS Wrapper JUCE_PRODUCT_NAME "${HBA_name}")
endforeach()
"""


class ProcessorSuiteTests(unittest.TestCase):
    def test_plugin_builds_discover_the_shared_suite_for_exactly_one_target(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for helper in ("StudioProject", "StudioHelpers", "StudioDependencies"):
                shutil.copy(ROOT / "cmake" / f"{helper}.cmake", root)
            (root / "CPM.cmake").touch()
            (root / "tests").mkdir()
            (root / "tests/CMakeLists.txt").touch()
            (root / "plugin").mkdir()
            (root / "plugin/CMakeLists.txt").write_text(PLUGIN, encoding="utf-8")
            (root / "CMakeLists.txt").write_text(PROJECT, encoding="utf-8")
            for case, targets, nested in (
                ("top", "Livecut", False),
                ("nested", "Child", True),
                ("engine", None, False),
                ("missing", "", False),
                ("ambiguous", "One;Two", True),
            ):
                with self.subTest(case=case):
                    result = subprocess.run(
                        [
                            "cmake",
                            "-S",
                            ".",
                            "-B",
                            case,
                            f"-Dstudio={ROOT.as_posix()}",
                            f"-DLC_BUILD_PLUGIN={int(targets is not None)}",
                            f"-Dplugins={targets}",
                            f"-Dnested={int(nested)}",
                        ],
                        cwd=root,
                        capture_output=True,
                        text=True,
                        check=False,
                    )
                    tested = root / case / "tested"
                    if case in ("missing", "ambiguous"):
                        self.assertNotEqual(result.returncode, 0)
                        self.assertIn("exactly one", result.stderr)
                    else:
                        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                        if targets is None:
                            self.assertFalse(tested.exists())
                        else:
                            self.assertTrue(tested.exists(), "Plug-in built without processor tests")
                            self.assertIn(targets, tested.read_text().split(";"))
