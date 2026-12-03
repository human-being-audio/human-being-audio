import base64
import hashlib
import json
from pathlib import Path
import tempfile
import unittest

import bundle
import release
import store

PAID = next(slug for slug, s in release.PRODUCTS.items() if s["tier"] == "paid")
FREE = next(slug for slug, s in release.PRODUCTS.items() if s["tier"] == "free")


class FakePolar:
    """Records every request and answers like Polar's files and benefits endpoints."""

    def __init__(self, benefit_files=None):
        self.requests = []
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
                                        "properties": {"files": files, "archived": {}}}).encode()
        if method == "PATCH":
            self.benefits[benefit_id] = payload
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
        self.mapping = {PAID: "benefit-product", "bundle": "benefit-bundle"}

    def test_uploads_every_part_with_its_checksum_and_adds_files_to_both_benefits(self):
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
        self.assertEqual(fake.benefits["benefit-bundle"]["properties"]["files"], ["file-1", "file-2"])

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

    def test_bundle_installers_go_to_the_bundle_benefit_alone(self):
        fake = FakePolar(benefit_files={"benefit-bundle": ["old-bundle"]})
        polar = store.Polar("t", "sandbox", send=fake)
        files = []
        for name in release.assets(bundle.stem("2026.12.2")).values():
            path = Path(self.tmp.name) / name
            path.write_bytes(name.encode())
            files.append(path)
        file_ids = store.deliver_bundle(files, polar, self.mapping)
        self.assertEqual(file_ids, ["file-1", "file-2", "file-3"])
        self.assertEqual(list(fake.benefits), ["benefit-bundle"])
        self.assertEqual(fake.benefits["benefit-bundle"]["properties"]["files"], ["old-bundle"] + file_ids)

    def test_bundle_delivery_refuses_a_products_installer_or_a_missing_benefit(self):
        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        with self.assertRaisesRegex(ValueError, self.files[0].name):
            store.deliver_bundle(self.files, polar, self.mapping)
        bundle_file = Path(self.tmp.name) / release.assets(bundle.stem("2026.12.2"))["macos"]
        bundle_file.write_bytes(b"pkg")
        with self.assertRaises(ValueError):
            store.deliver_bundle([bundle_file], polar, {PAID: "only-product"})
        self.assertEqual(fake.requests, [])

    def test_production_only_when_asked(self):
        self.assertEqual(store.Polar("t", "production").api, "https://api.polar.sh/v1")
        self.assertEqual(store.Polar("t", "").api, "https://sandbox-api.polar.sh/v1")
        with self.assertRaises(ValueError):
            store.Polar("", "production")


if __name__ == "__main__":
    unittest.main()
