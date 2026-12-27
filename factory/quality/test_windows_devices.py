"""Compare the actual target definitions with the Windows ASIO notice, without a Windows SDK."""

import json
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROJECT = """\
cmake_minimum_required(VERSION 3.25)
project(Devices NONE)
include(cmake/StudioProduct.cmake)
function(juce_add_binary_data target)
    add_library(${target} INTERFACE)
endfunction()
set(APPLE FALSE)
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_C_CREATE_STATIC_LIBRARY "echo <TARGET>")
hba_product("${slug}")
add_library(Device STATIC probe.c)
set_target_properties(Device hba_product_identity PROPERTIES LINKER_LANGUAGE C)
add_custom_target(Device_Standalone)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/definitions" CONTENT "$<TARGET_PROPERTY:Device,COMPILE_DEFINITIONS>")
"""


class WindowsDeviceTests(unittest.TestCase):
    def test_only_the_noticed_product_enables_asio(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "cmake").mkdir()
            for name in ("StudioProduct.cmake", "Product.cpp.in"):
                shutil.copy(ROOT / "cmake" / name, root / "cmake")
            (root / "CMakeLists.txt").write_text(PROJECT, encoding="utf-8")
            (root / "probe.c").touch()
            studio = json.loads((ROOT / "studio.json").read_text(encoding="utf-8"))

            def configure(slug, accepted=True):
                (root / "studio.json").write_text(json.dumps(studio), encoding="utf-8")
                result = subprocess.run(
                    ["cmake", "-S", ".", "-B", "build", f"-Dslug={slug}"],
                    cwd=root,
                    check=False,
                    capture_output=True,
                    text=True,
                )
                if not accepted:
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("ASIO", result.stderr)
                    return
                self.assertEqual(result.returncode, 0, result.stderr)
                definitions = (root / "build/definitions").read_text().split(";")
                self.assertEqual(
                    "JUCE_ASIO=1" in definitions,
                    slug == "livecut-redux",
                    f"{slug}: only the Windows app named by the ASIO notice may enable JUCE_ASIO",
                )

            configure("livecut-redux")
            configure("lumenverb")
            studio["products"]["lumenverb"]["license"] = "GPL-3.0-or-later"
            configure("lumenverb")
            studio["products"]["livecut-redux"]["license"] = "PolyForm-Noncommercial-1.0.0"
            configure("livecut-redux", accepted=False)
