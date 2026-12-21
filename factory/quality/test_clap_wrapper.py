"""A CPM cache hit skips PATCH_COMMAND. Exercise that path without downloading the SDK."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class ClapWrapperTests(unittest.TestCase):
    def test_resolved_wrapper_missing_one_callback_lock_stops_configuration(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wrapper = root / "src/wrapper/clap-juce-wrapper.cpp"
            wrapper.parent.mkdir(parents=True)
            wrapper.write_text(
                "if (hostCalledWithDouble) {\n"
                "    const juce::ScopedLock callbackLock(processor->getCallbackLock());\n"
                "    if (processor->isSuspended()) buffer.clear();\n"
                "    else processor->processBlock(buffer, midiBuffer);\n"
                "} else {\n"
                "    if (processor->isSuspended()) buffer.clear();\n"
                "    else processor->processBlock(buffer, midiBuffer);\n"
                "}\n",
                encoding="utf-8",
            )
            script = root / "cache-hit.cmake"
            script.write_text(
                "cmake_minimum_required(VERSION 3.25)\n"
                "include(StudioDependencies.cmake)\n"
                "function(CPMAddPackage)\n"
                '    set(clap-juce-extensions_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}" PARENT_SCOPE)\n'
                "endfunction()\n"
                "hba_add_clap_juce_extensions()\n",
                encoding="utf-8",
            )
            result = subprocess.run(
                ["cmake", "-P", str(script)],
                cwd=Path(__file__).resolve().parents[2] / "cmake",
                capture_output=True,
                text=True,
                check=False,
            )
            self.assertNotEqual(result.returncode, 0, "an unlocked CLAP processing path was accepted")
            self.assertIn("clap-juce-wrapper.cpp", result.stderr)
            self.assertIn("callback lock", " ".join(result.stderr.split()))
