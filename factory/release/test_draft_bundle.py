import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import test_bundle

import bundle
import release


class DraftEditionTests(unittest.TestCase):
    def test_free_plugins_do_not_need_paid_store_benefits(self):
        paid = release.edition_products(release.EDITION)
        with mock.patch.object(release.catalog, "paid_listed", return_value=True):
            included = bundle.installer_products(release.EDITION)
        self.assertEqual(
            set(included),
            set(paid) | {k for k, v in release.PRODUCTS.items() if v["tier"] == "free" and "stage" not in v},
        )
        self.assertTrue(set(included) - set(paid))
        with mock.patch.dict(release.PRODUCTS[next(iter(set(included) - set(paid)))], stage="experiment"):
            self.assertLess(len(bundle.installer_products(release.EDITION, private=True)), len(included))

    def test_only_attested_matching_aax_drafts_enter_private_installer(self):
        slug = "nitride"
        item = release.product(slug)
        sha = "a" * 40
        record = test_bundle.record(slug, item["version"], sha)
        record.update(formats=[*release.FORMATS, "AAX"], aaxPayloads={"macos": "b" * 64, "windows": "c" * 64})
        with (
            tempfile.TemporaryDirectory() as folder,
            mock.patch.object(bundle, "installer_products", return_value=[slug]),
            mock.patch.object(subprocess, "run") as run,
        ):
            run.return_value.stdout = "true\n" + sha + "\n"

            def build(data):
                (Path(folder) / f"{slug}.json").write_text(json.dumps(data))
                return bundle.draft_plan(Path(folder), "2027.1.1", sha)

            self.assertEqual(build(record)["products"][0]["source"], sha)
            self.assertIn(sha, run.call_args.args[0])
            self.assertIn("refs/heads/main", run.call_args.args[0])
            for change in (
                {"source": "e" * 40},
                {"version": "99.0.0"},
                {"formats": ["VST3"]},
                {"aaxPayloads": {}},
                {"product": "wrong"},
                {"workflowSource": "main"},
            ):
                with self.subTest(change=change), self.assertRaises(ValueError):
                    build(dict(record, **change))
            run.return_value.stdout = "false\n" + sha + "\n"
            with self.assertRaises(ValueError):
                build(record)
            run.side_effect = subprocess.CalledProcessError(1, "gh")
            with self.assertRaises(subprocess.CalledProcessError):
                build(record)
