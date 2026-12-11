import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import catalog  # noqa: E402


class StageTests(unittest.TestCase):
    def test_a_stage_decides_what_releases_and_what_the_store_sells(self):
        cases = (({"tier": "paid"}, "released", True, True), ({"tier": "free"}, "released", True, False),
                 ({"tier": "free", "stage": "experiment"}, "experiment", True, False),
                 ({"tier": "paid", "stage": "development"}, "development", False, False))
        for item, stage, releasable, sold in cases:
            with self.subTest(item=item):
                self.assertEqual((catalog.stage(item), catalog.is_releasable(item), catalog.is_sold(item)),
                                 (stage, releasable, sold))

    def test_an_unknown_stage_says_which_there_are(self):
        with self.assertRaisesRegex(ValueError, "Ab's stage is 'beta': set it to development or experiment, or "
                                                "remove it for a released product"):
            catalog.stage({"name": "Ab", "stage": "beta"})

    def test_a_released_product_omits_the_stage_as_publish_and_the_site_require(self):
        with self.assertRaisesRegex(ValueError, "remove it for a released product"):
            catalog.stage({"name": "Ab", "stage": "released"})

    def test_a_catalogue_without_an_archive_has_retired_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "studio.json").write_text(json.dumps({"products": {"ab": {"name": "Ab"}}}), encoding="utf-8")
            self.assertEqual((list(catalog.products(tmp)), catalog.archive(tmp)), (["ab"], {}))


if __name__ == "__main__":
    unittest.main()
