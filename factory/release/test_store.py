import base64
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import bundle
import release
import store

PAID = next(slug for slug, s in release.PRODUCTS.items() if s["tier"] == "paid")
FREE = next(slug for slug, s in release.PRODUCTS.items() if s["tier"] == "free")
YEAR = release.EDITION
EDITION = release.edition_key(YEAR)


class FakePolar:
    """Records every request and answers like Polar's files and benefits endpoints."""

    def __init__(self, benefit_files=None, archived=None):
        self.requests = []
        self.archived = archived or {}
        self.uploads = {}
        self.benefits = {}
        self.benefit_files = benefit_files or {}

    def __call__(self, method, url, headers, body):
        self.requests.append((method, url, headers, body))
        if method == "PUT":
            number = int(url.rsplit("=", 1)[1])
            return 200, {"ETag": f'"etag-{number}"'}, b""
        path = url.split("/v1", 1)[1]
        payload = json.loads(body) if body else None
        if method == "POST" and path == "/files/":
            file_id = f"file-{len(self.uploads) + 1}"
            self.uploads[file_id] = payload
            parts = [dict(p, url=f"https://s3.test/{file_id}?part={p['number']}",
                          headers={"x-amz-checksum-sha256": p["checksum_sha256_base64"]})
                     for p in payload["upload"]["parts"]]
            return 201, {}, json.dumps({"id": file_id, "upload": {"id": "u-" + file_id, "path": "p/" + file_id,
                                                                   "parts": parts}}).encode()
        if method == "POST" and path.endswith("/uploaded"):
            return 200, {}, json.dumps({"is_uploaded": True, "flagged_malicious_at": None}).encode()
        benefit_id = path.split("/")[2]
        if method == "GET":
            files = self.benefit_files.get(benefit_id, [])
            return 200, {}, json.dumps({"id": benefit_id, "type": "downloadables",
                                        "properties": {"files": files,
                                                       "archived": self.archived.get(benefit_id, {})}}).encode()
        if method == "PATCH":
            self.benefits[benefit_id] = payload
            self.benefit_files[benefit_id] = list(payload["properties"]["files"])
            return 200, {}, b"{}"
        return 404, {}, b"not found"


class PartTests(unittest.TestCase):
    def test_parts_cover_the_file_exactly_with_exclusive_ends(self):
        self.assertEqual(store.parts(25, 10), [(1, 0, 10), (2, 10, 20), (3, 20, 25)])
        self.assertEqual(store.parts(10, 10), [(1, 0, 10)])
        with self.assertRaises(ValueError):
            store.parts(0)


class DeliverTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.files = []
        for name, size in (("A.pkg", 25), ("A-windows-x64.exe", 7)):
            path = Path(self.tmp.name) / name
            path.write_bytes(bytes(range(256)) * (size // 256) + bytes(size % 256))
            self.files.append(path)
        self.mapping = {PAID: "benefit-product", EDITION: "benefit-edition"}

    def test_uploads_every_part_with_its_checksum_and_adds_files_to_product_and_edition(self):
        fake = FakePolar(benefit_files={"benefit-product": ["old-file"]})
        polar = store.Polar("polar_oat_test", "sandbox", send=fake)
        old_part = store.PART_BYTES
        store.PART_BYTES = 10
        self.addCleanup(setattr, store, "PART_BYTES", old_part)
        file_ids = store.deliver(PAID, self.files, polar, self.mapping)

        self.assertEqual(file_ids, ["file-1", "file-2"])
        first = fake.uploads["file-1"]
        data = self.files[0].read_bytes()
        self.assertEqual(first["service"], "downloadable")
        self.assertEqual(first["size"], len(data))
        self.assertEqual(first["checksum_sha256_base64"], base64.b64encode(hashlib.sha256(data).digest()).decode())
        puts = [r for r in fake.requests if r[0] == "PUT" and "file-1" in r[1]]
        self.assertEqual([body for *_, body in puts], [data[0:10], data[10:20], data[20:25]])
        for _, _, headers, body in puts:
            self.assertEqual(headers["x-amz-checksum-sha256"],
                             base64.b64encode(hashlib.sha256(body).digest()).decode())
        api_calls = [r for r in fake.requests if r[0] != "PUT"]
        for _, url, headers, _ in api_calls:
            self.assertTrue(url.startswith("https://sandbox-api.polar.sh/v1/"))
            self.assertEqual(headers["Authorization"], "Bearer polar_oat_test")
            self.assertEqual(headers["Polar-Version"], store.POLAR_VERSION)
        self.assertEqual(fake.benefits["benefit-product"]["properties"]["files"], ["old-file", "file-1", "file-2"])
        self.assertEqual(fake.benefits["benefit-edition"]["properties"]["files"], ["file-1", "file-2"])

    def test_free_product_and_missing_benefits_upload_nothing(self):
        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        with self.assertRaises(ValueError):
            store.deliver(FREE, self.files, polar, self.mapping)
        with self.assertRaises(ValueError):
            store.deliver(PAID, self.files, polar, {PAID: "only-product"})
        self.assertEqual(fake.requests, [])

    def test_a_failed_part_stops_before_the_file_is_completed(self):
        fake = FakePolar()

        def failing(method, url, headers, body):
            if method == "PUT":
                fake.requests.append((method, url, headers, body))
                return 500, {}, b"boom"
            return fake(method, url, headers, body)

        polar = store.Polar("t", "sandbox", send=failing)
        with self.assertRaises(RuntimeError):
            store.deliver(PAID, self.files, polar, self.mapping)
        self.assertFalse(any(url.endswith("/uploaded") for _, url, _, _ in fake.requests))
        self.assertEqual(fake.benefits, {})

    def test_a_write_that_loses_to_another_stops_the_delivery(self):
        # Two deliveries read the same edition list; the other's write lands after ours and
        # replaces it. The delivery must fail, so publish.yml keeps the GitHub copies.
        fake = FakePolar(benefit_files={"benefit-edition": ["older"]})

        def rival(method, url, headers, body):
            result = fake(method, url, headers, body)
            if method == "PATCH" and url.endswith("/benefits/benefit-edition"):
                fake.benefit_files["benefit-edition"] = ["older", "rivals-file"]
            return result

        polar = store.Polar("t", "sandbox", send=rival)
        with self.assertRaisesRegex(RuntimeError, "another write"):
            store.deliver(PAID, self.files, polar, self.mapping)

    def test_publishing_bundling_and_opening_editions_share_one_queue(self):
        root = release.ROOT / ".github/workflows"
        for name, job in (("publish.yml", "publish"), ("bundle.yml", "deliver"), ("edition.yml", "open")):
            text = (root / name).read_text()
            block = text[text.index(f"\n  {job}:\n"):]
            block = block[:block.index("\n    steps:")]
            with self.subTest(workflow=name):
                self.assertIn("group: studio-polar-benefits", block)
                self.assertIn("queue: max", block)
                self.assertNotIn("cancel-in-progress: true", block)

    def test_installers_leave_github_only_after_a_production_delivery(self):
        text = (release.ROOT / ".github/workflows/publish.yml").read_text()
        guard = text.index("if [[ $POLAR_SERVER != production ]]; then")
        rehearsal = text[guard:text.index("\n          fi\n", guard)]
        self.assertIn("store.py deliver", rehearsal)
        self.assertIn("exit 0", rehearsal)
        self.assertNotIn("delete-asset", rehearsal)
        self.assertLess(guard, text.index("gh release delete-asset"))
        self.assertEqual(text.count("gh release delete-asset"), 1)

    def test_a_release_reaches_every_edition_from_the_products_first(self):
        mapping = {PAID: "product", release.edition_key(YEAR - 1): "older", EDITION: "now",
                   release.edition_key(YEAR + 1): "next"}
        self.assertEqual(release.PRODUCTS[PAID]["firstEdition"], YEAR)
        self.assertEqual(store.benefits_for(PAID, mapping), ["product", "now", "next"])
        with mock.patch.dict(release.PRODUCTS[PAID], firstEdition=YEAR - 1):
            self.assertEqual(store.benefits_for(PAID, mapping), ["product", "older", "now", "next"])
            with self.assertRaisesRegex(ValueError, release.edition_key(YEAR - 1)):
                store.benefits_for(PAID, {k: v for k, v in mapping.items() if v != "older"})
        with mock.patch.dict(release.PRODUCTS[PAID], firstEdition=YEAR + 1):
            self.assertEqual(store.benefits_for(PAID, mapping), ["product", "next"])
            with self.assertRaises(ValueError):
                store.benefits_for(PAID, {PAID: "product", EDITION: "now"})

    def bundle_files(self, edition):
        files = []
        for name in release.assets(bundle.stem("2026.12.2", edition)).values():
            path = Path(self.tmp.name) / name
            path.write_bytes(name.encode())
            files.append(path)
        return files

    def test_bundle_installers_go_to_their_editions_benefit_alone(self):
        fake = FakePolar(benefit_files={"benefit-edition": ["old-bundle"]})
        polar = store.Polar("t", "sandbox", send=fake)
        file_ids = store.deliver_bundle(self.bundle_files(YEAR), polar, self.mapping)
        self.assertEqual(file_ids, ["file-1", "file-2", "file-3"])
        self.assertEqual(list(fake.benefits), ["benefit-edition"])
        self.assertEqual(fake.benefits["benefit-edition"]["properties"]["files"], ["old-bundle"] + file_ids)

    def test_bundle_delivery_refuses_other_files_editions_or_a_missing_benefit(self):
        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        with self.assertRaisesRegex(ValueError, self.files[0].name):
            store.deliver_bundle(self.files, polar, self.mapping)
        with self.assertRaisesRegex(ValueError, str(YEAR + 1)):
            store.deliver_bundle(self.bundle_files(YEAR + 1), polar, self.mapping)
        with self.assertRaisesRegex(ValueError, EDITION):
            store.deliver_bundle(self.bundle_files(YEAR), polar, {PAID: "only-product"})
        self.assertEqual(fake.requests, [])

    def test_a_new_edition_starts_with_every_installer_its_products_buyers_have(self):
        products = release.edition_products(YEAR)
        mapping = {slug: "b-" + slug for slug in products} | {EDITION: "b-edition"}
        fake = FakePolar(benefit_files={"b-" + products[0]: ["f1", "f2"], "b-" + products[1]: ["f3", "f1"],
                                        "b-edition": ["kept"]},
                         archived={"b-" + products[1]: {"f3": True}})
        polar = store.Polar("t", "sandbox", send=fake)
        self.assertEqual(store.open_edition(YEAR, polar, mapping), ["f1", "f2"])
        self.assertEqual(list(fake.benefits), ["b-edition"])
        self.assertEqual(fake.benefits["b-edition"]["properties"]["files"], ["kept", "f1", "f2"])
        before = len(fake.requests)
        with self.assertRaisesRegex(ValueError, products[0]):
            store.open_edition(YEAR, polar, {k: v for k, v in mapping.items() if k != products[0]})
        self.assertEqual(len(fake.requests), before)

    def test_production_only_when_asked(self):
        self.assertEqual(store.Polar("t", "production").api, "https://api.polar.sh/v1")
        self.assertEqual(store.Polar("t", "").api, "https://sandbox-api.polar.sh/v1")
        with self.assertRaises(ValueError):
            store.Polar("", "production")


if __name__ == "__main__":
    unittest.main()
