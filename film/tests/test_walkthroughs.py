"""Every walkthrough script starts when it is run by its path, as its README says to run it.

The films share modules in `phase-weld`, which a film's own first module puts on Python's path. Sorting the imports can
put a shared module ahead of it, and every other check still passes.
"""

import subprocess
import sys
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

FILM = Path(__file__).resolve().parents[1]
START = "import importlib, sys; sys.path[0] = sys.argv[1]; importlib.import_module(sys.argv[2])"


def scripts():
    """Those that do their work only when run, so importing one is safe and quick."""
    found = [path for name in ("backplane", "breakbone", "phase-weld") for path in (FILM / name).glob("*.py")]
    return sorted(path for path in found if '__name__ == "__main__"' in path.read_text())


def start(script):
    command = [sys.executable, "-B", "-c", START, str(script.parent), script.stem]
    return subprocess.run(command, cwd=FILM.parent, capture_output=True, text=True, check=False)


class Walkthroughs(unittest.TestCase):
    def test_each_script_finds_its_imports(self):
        found = scripts()
        self.assertGreater(len(found), 8)
        with ThreadPoolExecutor(4) as pool:
            broken = [
                f"{script.relative_to(FILM)}: {result.stderr.strip().splitlines()[-1]}"
                for script, result in zip(found, pool.map(start, found), strict=True)
                if result.returncode
            ]
        self.assertEqual(broken, [], "Import the film's own first module (racks, bones) before anything in phase-weld.")


if __name__ == "__main__":
    unittest.main()
