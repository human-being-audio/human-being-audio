"""Check macOS class ownership on saved otool output, including names absent after stripping."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class VisageClassTests(unittest.TestCase):
    def test_each_emitted_class_belongs_to_this_product(self):
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "classes.cmake"
            check = Path(__file__).resolve().parents[2] / "cmake/VisageClasses.cmake"
            script.write_text(
                "cmake_minimum_required(VERSION 3.25)\n"
                f'include("{check.as_posix()}")\n'
                'hba_check_visage_classes(Lumenverb "${classes}")\n',
                encoding="utf-8",
            )
            view = "0000000000c94b59  HBA_Lumenverb_VisageAppView\n"
            for name, accepted in (
                ("NSWindowDelegate", True),
                ("HBA_Lumenverb_VisageDisplayLinkTarget", True),
                ("HBA_Lumenverb_PopupMenuTarget", True),
                ("HBA_Livecut_VisageDisplayLinkTarget", False),
                ("HBA_Livecut_PopupMenuTarget", False),
                ("VisageAppViewDelegate", False),
                ("PopupMenuTarget", False),
            ):
                with self.subTest(name=name):
                    result = subprocess.run(
                        ["cmake", f"-Dclasses={view}0000000000c94b34  {name}\r\n", "-P", str(script)],
                        check=False,
                        capture_output=True,
                        text=True,
                    )
                    if accepted:
                        self.assertEqual(result.returncode, 0, result.stderr)
                    else:
                        self.assertNotEqual(result.returncode, 0)
                        self.assertIn(name, result.stderr)
