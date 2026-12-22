import json
import tempfile
import unittest
from pathlib import Path

import restore

FILM = Path(__file__).resolve().parents[1]


class Restore(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def write(self, *files):
        for file in files:
            path = self.folder / file
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(file)

    def test_a_saved_folder_comes_back_under_present_slugs(self):
        self.write("saved/ui/datum.webp", "saved/sessions/aperture/1.mp4", "saved/ui/cutline.webp", "saved/mix.wav")
        restore.restore(self.folder / "saved", self.folder / "public")
        public = self.folder / "public"
        self.assertEqual(
            {str(path.relative_to(public)) for path in public.rglob("*") if path.is_file()},
            {"ui/kick-stencil.webp", "sessions/lumenverb/1.mp4", "ui/cutline.webp", "mix.wav"},
        )
        self.assertEqual((public / "ui/kick-stencil.webp").read_text(), "saved/ui/datum.webp")

    def test_every_cut_finds_a_take_recorded_before_its_product_was_renamed(self):
        recipes = [json.loads((FILM / folder / "cuts.json").read_text()) for folder in ("footage", "series/takes")]
        checked = set()
        for file in {file for recipe in recipes for file in cuts(recipe)}:
            slug, _, rest = file.partition("/")
            for old in restore.renamed().get(slug, []):
                with self.subTest(file=file, former=old["slug"]):
                    work = self.folder / old["slug"]
                    self.write(f"{old['slug']}/{old['slug']}/{rest}")
                    self.assertEqual(restore.take(work, file), work / old["slug"] / rest)
                    self.write(f"{old['slug']}/{file}")
                    self.assertEqual(restore.take(work, file), work / file)
                    checked.add(slug)
        self.assertLessEqual({"kick-stencil", "subprint", "hba-2x9", "lumenverb"}, checked)

    def test_a_missing_take_is_reported_under_its_present_name(self):
        self.assertEqual(restore.take(self.folder, "kick-stencil/x.mov"), self.folder / "kick-stencil/x.mov")


def cuts(recipe):
    if isinstance(recipe, dict):
        yield from ([recipe["file"]] if "file" in recipe else [])
        recipe = list(recipe.values())
    if isinstance(recipe, list):
        for item in recipe:
            yield from cuts(item)


if __name__ == "__main__":
    unittest.main()
