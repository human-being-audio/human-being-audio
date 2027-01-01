"""What probe.py compiles a scratch program with."""

from __future__ import annotations

import contextlib
import io
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import probe


class Probe(unittest.TestCase):
    def test_ftlc_builds_the_whole_experiment_then_passes_arguments_and_status(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "try me.cpp"
            source.write_text("int main() {}")
            with patch("probe.shutil.which", return_value="/tools/ftlc"), patch("probe.subprocess.run") as run:
                run.side_effect = [subprocess.CompletedProcess([], 0), subprocess.CompletedProcess([], 7)]
                args = [str(source), "--product", "diptych", "--compiler", "ftlc", "--", "--check", "two words"]
                self.assertEqual(probe.main(args), 7)
            build, execute = [call.args[0] for call in run.call_args_list]
            self.assertEqual(build[0], "/tools/ftlc")
            self.assertNotIn("-c", build)
            self.assertNotIn("-framework", build)
            self.assertIn(str(source), build)
            for path in probe.sources("diptych"):
                self.assertIn(str(path), build)
            self.assertEqual(execute, [build[build.index("-o") + 1], "--check", "two words"])
            self.assertFalse(Path(execute[0]).parent.exists())

    def test_ftlc_failure_never_runs_a_program_or_retries_with_clang(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "try.cpp"
            source.write_text("invalid")
            args = [str(source), "--compiler", "ftlc"]
            with patch("probe.shutil.which", return_value=None), patch("probe.subprocess.run") as run:
                with self.assertRaisesRegex(SystemExit, "ftlc.*PATH"):
                    probe.main(args)
                run.assert_not_called()
            with patch("probe.shutil.which", return_value="ftlc"), patch("probe.subprocess.run") as run:
                run.return_value = subprocess.CompletedProcess([], 1)
                self.assertEqual(probe.main(args), 1)
                run.assert_called_once()

    def test_ftlc_cannot_replace_clang_for_checks_or_catch2(self) -> None:
        with tempfile.TemporaryDirectory() as folder, patch("probe.subprocess.run") as run:
            source = Path(folder) / "try.cpp"
            for body, flags in [("int main() {}", ["--check"]), ("#include <catch2/catch_test_macros.hpp>", [])]:
                source.write_text(body)
                error = io.StringIO()
                with contextlib.redirect_stderr(error), self.assertRaises(SystemExit):
                    probe.main([str(source), "--compiler", "ftlc", *flags])
                self.assertIn("Clang", error.getvalue())
            run.assert_not_called()

    def test_every_product_brings_its_core_and_engine(self) -> None:
        for product in ("diptych", "kindred", "livecut-redux"):
            with self.subTest(product=product):
                parts = {
                    path.relative_to(probe.ROOT / "products" / product).parts[:2] for path in probe.sources(product)
                }
                self.assertIn(("core", "src"), parts)
                self.assertTrue(parts & {("engine", "src"), ("src", "engine")}, parts)

    @unittest.skipUnless(shutil.which("clang++"), "no clang++ here")
    def test_it_runs_the_program_and_returns_its_status(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "try.cpp"
            source.write_text(
                '#include "hba/dsp/gain.h"\n#include "hiir/Upsampler2xFpu.h"\nint main(int c, char**) { return c; }\n'
            )
            self.assertEqual(probe.main([str(source), "--", "one", "two words"]), 3)
            source.write_text('#include "hba/dsp/no_such_header.h"\nint main() { return 0; }\n')
            self.assertEqual(probe.main([str(source)]), 1)

    @unittest.skipUnless(shutil.which("clang++"), "no clang++ here")
    def test_a_check_is_as_strict_as_ci(self) -> None:
        cmake = (probe.ROOT / "cmake/StudioProject.cmake").read_text(encoding="utf-8")
        flags = re.search(r"_warnings INTERFACE (-W[^)]+)\)", cmake)
        assert flags
        self.assertLessEqual(set(flags[1].split()), set(probe.WARNINGS))
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "try.cpp"
            for body, status in (("return c;", 0), ("float gain = 0.1; return static_cast<int>(gain) + c;", 1)):
                with self.subTest(body=body):
                    source.write_text(
                        f'#include "hba/dsp/gain.h"\n#include "hiir/Upsampler2xFpu.h"\nint main(int c, char**) {{ {body} }}\n'
                    )
                    self.assertEqual(probe.main([str(source), "--check"]), status)


if __name__ == "__main__":
    unittest.main()
