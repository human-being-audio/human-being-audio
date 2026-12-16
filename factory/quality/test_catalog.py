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

    def test_the_websites_switch_decides_whether_a_released_paid_product_is_listed(self):
        cases = (({"tier": "paid"}, False, False), ({"tier": "paid"}, True, True), ({"tier": "free"}, False, True),
                 ({"tier": "free", "stage": "experiment"}, True, False),
                 ({"tier": "paid", "stage": "development"}, True, False))
        for item, paid_listed, listed in cases:
            with self.subTest(item=item, paid_listed=paid_listed), tempfile.TemporaryDirectory() as tmp:
                listing = Path(tmp) / catalog.LISTING
                listing.parent.mkdir(parents=True)
                listing.write_text(f"// why\nexport const PAID_PRODUCTS_LISTED: boolean = {str(paid_listed).lower()};\n",
                                   encoding="utf-8")
                self.assertEqual((catalog.paid_listed(tmp), catalog.is_listed(item, tmp)), (paid_listed, listed))

    def test_the_switch_is_read_where_the_website_keeps_it(self):
        self.assertIsInstance(catalog.paid_listed(), bool)
        with tempfile.TemporaryDirectory() as tmp:
            listing = Path(tmp) / catalog.LISTING
            listing.parent.mkdir(parents=True)
            listing.write_text("export const PAID_PRODUCTS_LISTED = process.env.PAID === '1';\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "web/lib/listing.ts must say `export const PAID_PRODUCTS_LISTED"):
                catalog.paid_listed(tmp)

    def test_a_catalogue_without_an_archive_has_retired_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "studio.json").write_text(json.dumps({"products": {"ab": {"name": "Ab"}}}), encoding="utf-8")
            self.assertEqual((list(catalog.products(tmp)), catalog.archive(tmp)), (["ab"], {}))


if __name__ == "__main__":
    unittest.main()
