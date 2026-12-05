from contextlib import redirect_stderr, redirect_stdout
import io
import json
from pathlib import Path
import re
import tempfile
import unittest

import release
import verify_product


class ReleaseRecordTests(unittest.TestCase):
    def test_manifest_binds_all_three_archives_to_the_source_commit(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            product = release.product("tract-form")
            for filename in product["assets"].values():
                (directory / filename).write_bytes(filename.encode())
            release.record(product, directory, "a" * 40)
            record = json.loads((directory / "release.json").read_text())
            self.assertEqual(record["source"], "a" * 40)
            self.assertEqual(set(record["downloads"]), {"macos", "windows", "linux"})
            for row in record["downloads"].values():
                self.assertEqual(len(row["sha256"]), 64)
                self.assertEqual(row["bytes"], len(row["file"]))
                self.assertIn(row["file"], (directory / "SHA256SUMS").read_text())

    def test_missing_package_cannot_produce_release_record(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(FileNotFoundError):
                release.record(release.product("livecut-redux"), Path(tmp), "a" * 40)
            self.assertFalse((Path(tmp) / "release.json").exists())

class StoreTierTests(unittest.TestCase):
    def test_every_product_has_a_known_tier_and_paid_products_a_price(self):
        for slug, settings in release.PRODUCTS.items():
            with self.subTest(product=slug):
                self.assertIn(settings["tier"], ("free", "paid"))
                if settings["tier"] == "paid":
                    self.assertGreater(settings["price"], 0)

    def test_free_products_publish_everything(self):
        free = [slug for slug, s in release.PRODUCTS.items() if s["tier"] == "free"]
        self.assertTrue(free)
        for slug in free:
            self.assertEqual(release.store_files(release.product(slug)), [])

    def test_paid_products_sell_every_installer(self):
        paid = [slug for slug, s in release.PRODUCTS.items() if s["tier"] == "paid"]
        self.assertTrue(paid)
        for slug in paid:
            item = release.product(slug)
            self.assertEqual(release.store_files(item), [item["assets"]["macos"], item["assets"]["windows"],
                                                         item["assets"]["linux"]],
                             "A paid product's Linux archive is sold with its macOS and Windows installers: "
                             "studio.json's store.storePlatforms lists all three")

    def test_store_files_follow_the_drafts_record_not_mains_version(self):
        slug = next(s for s, v in release.PRODUCTS.items() if v["tier"] == "paid")
        metadata = {"product": slug, "version": "0.0.1",
                    "downloads": {"macos": {"file": "Old.pkg"}, "windows": {"file": "Old.exe"},
                                  "linux": {"file": "Old.tar.gz"}}}
        item = release.from_record(release.product(slug), metadata)
        self.assertEqual(release.store_files(item), ["Old.pkg", "Old.exe", "Old.tar.gz"])
        with self.assertRaises(ValueError):
            release.from_record(release.product("datum"), metadata)

    def test_publish_workflows_store_files_command_reads_the_drafts_record(self):
        slug = next(s for s, v in release.PRODUCTS.items() if v["tier"] == "paid")
        metadata = {"product": slug, "version": "0.0.1",
                    "downloads": {"macos": {"file": "Old.pkg"}, "windows": {"file": "Old.exe"},
                                  "linux": {"file": "Old.tar.gz"}}}
        workflow = (release.ROOT / ".github/workflows/publish.yml").read_text()
        self.assertIn('release.py store-files "${BASH_REMATCH[1]}" --record dist/release.json', workflow)
        with tempfile.TemporaryDirectory() as tmp:
            record = Path(tmp) / "release.json"
            record.write_text(json.dumps(metadata))
            with redirect_stdout(io.StringIO()) as out:
                release.main(["store-files", slug, "--record", str(record)])
            self.assertEqual(out.getvalue().split(), ["Old.pkg", "Old.exe", "Old.tar.gz"])
            with self.assertRaises(ValueError):
                release.main(["store-files", "datum", "--record", str(record)])
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                release.main(["notes", slug, "--record", str(record)])

    def test_drafts_built_before_the_move_verify_under_the_former_owner_only_as_a_fallback(self):
        # GitHub keeps attestations made before a transfer with the former owner, so publish.yml
        # tries the current repository first, then the former owner pinned to the former
        # repository's release workflow and the draft's source commit.
        here, former = (release.STUDIO[key].removeprefix("https://github.com/")
                        for key in ("repository", "formerRepository"))
        self.assertRegex(former, r"^[\w.-]+/[\w.-]+$")
        self.assertNotEqual(former.split("/")[0], here.split("/")[0])
        workflow = (release.ROOT / ".github/workflows/publish.yml").read_text()
        current = workflow.index('gh attestation verify "dist/$file" --repo "$GITHUB_REPOSITORY"')
        fallback = workflow.index('|| gh attestation verify "dist/$file" --owner "${former%%/*}"')
        self.assertLess(current, fallback)
        self.assertIn("jq -r '.formerRepository | ltrimstr(\"https://github.com/\")' studio.json", workflow)
        self.assertIn('--signer-workflow "$former/.github/workflows/release.yml" --source-digest "$target"',
                      workflow[fallback:])

    def test_unknown_tier_is_refused(self):
        item = dict(release.product("datum"), tier="donationware")
        with self.assertRaises(ValueError):
            release.store_files(item)


class ProductNotesTests(unittest.TestCase):
    def test_every_installer_has_its_product_notices(self):
        for slug in release.PRODUCTS:
            for name in ("LICENSE", "README.md"):
                with self.subTest(product=slug, notice=name):
                    notice = release.ROOT / "products" / slug / name
                    self.assertTrue(notice.read_text(encoding="utf-8").strip())

    def test_notes_bind_current_product_to_exact_source(self):
        sha = "f" * 40
        for slug in release.PRODUCTS:
            item = release.product(slug)
            text = release.notes(item, sha)
            self.assertIn(item["name"], text)
            self.assertIn(item["version"], text)
            self.assertIn(f"/tree/{sha}/products/{slug}", text)
            self.assertIn("SHA256SUMS", text)


class ReleaseSelectorTests(unittest.TestCase):
    def test_release_dispatch_offers_every_catalogue_product_in_order(self):
        workflow = (release.ROOT / ".github/workflows/release.yml").read_text()
        options = re.search(r"^\s+options:\s*\[([^\]]*)\]", workflow, re.M)
        self.assertIsNotNone(options, "release.yml product choice must stay a one-line options list")
        self.assertEqual([slug.strip() for slug in options.group(1).split(",")], list(release.PRODUCTS))


class ProductIdentityTests(unittest.TestCase):
    def test_derived_vst3_class_ids_match_historical_reference_bundles(self):
        expected = {
            "livecut-redux": ("ABCDEF019182FAEB5364726E4C766374", "ABCDEF011234ABCD5364726E4C766374"),
            "tract-form": ("ABCDEF019182FAEB48626D755472666D", "ABCDEF011234ABCD48626D755472666D"),
            "pole-field": ("ABCDEF019182FAEB48626D75506C6664", "ABCDEF011234ABCD48626D75506C6664"),
            "cutline": ("ABCDEF019182FAEB48626D7543746C6E", "ABCDEF011234ABCD48626D7543746C6E"),
            "torus-glide": ("ABCDEF019182FAEB48626D755472676C", "ABCDEF011234ABCD48626D755472676C"),
            "strike-body": ("ABCDEF019182FAEB48626D7553746264", "ABCDEF011234ABCD48626D7553746264"),
            "lineage": ("ABCDEF019182FAEB48626D754C6E6731", "ABCDEF011234ABCD48626D754C6E6731"),
            "datum": ("ABCDEF019182FAEB48626D7544746D31", "ABCDEF011234ABCD48626D7544746D31"),
            "prism-vein": ("ABCDEF019182FAEB48626D755072766E", "ABCDEF011234ABCD48626D755072766E"),
            "ligature": ("ABCDEF019182FAEB48626D754C677472", "ABCDEF011234ABCD48626D754C677472"),
            "valence": ("ABCDEF019182FAEB48626D75566C6E63", "ABCDEF011234ABCD48626D75566C6E63"),
            "continuum": ("ABCDEF019182FAEB48626D75436E746D", "ABCDEF011234ABCD48626D75436E746D"),
            "bench": ("ABCDEF019182FAEB48626D75426E6368", "ABCDEF011234ABCD48626D75426E6368"),
            "conduit": ("ABCDEF019182FAEB48626D75436E6474", "ABCDEF011234ABCD48626D75436E6474"),
            "diptych": ("ABCDEF019182FAEB48626D7544707479", "ABCDEF011234ABCD48626D7544707479"),
        }
        self.assertEqual(set(expected), set(release.PRODUCTS))
        for slug, pair in expected.items():
            self.assertEqual(verify_product.class_ids(slug), pair)


if __name__ == "__main__":
    unittest.main()
