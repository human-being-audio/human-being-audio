"""What probe.py compiles a scratch program with."""

from __future__ import annotations

import re
import shutil
import tempfile
import unittest
from pathlib import Path

import probe


class Probe(unittest.TestCase):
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
        flags = re.search(r"_warnings INTERFACE ((?:-W[\w-]+ ?)+)\)", cmake)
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
