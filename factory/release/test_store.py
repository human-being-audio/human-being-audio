import base64
import copy
import datetime
import hashlib
import http.server
import io
import json
import os
import re
import sys
import tempfile
import threading
import unittest
import urllib.parse
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

import archive
import bundle
import release
import store
import store_watch

SOLD = [slug for slug, settings in release.PRODUCTS.items() if release.catalog.is_sold(settings)]
PAID = SOLD[0]
FREE = next(slug for slug, s in release.PRODUCTS.items() if release.catalog.is_releasable(s) and s["tier"] == "free")
YEAR = release.EDITION
EDITION = release.edition_key(YEAR)


class FakePolar:
    """Records every request and answers like Polar's files and benefits endpoints. `files` holds
    Polar's file records by id (name, checksums, is_uploaded); uploads add to it."""

    def __init__(self, benefit_files=None, archived=None, files=None):
        self.requests = []
        self.archived = archived or {}
        self.uploads = {}
        self.benefits = {}
        self.benefit_files = benefit_files or {}
        self.files = dict(files or {})

    def __call__(self, method, url, headers, body):
        self.requests.append((method, url, headers, body))
        if method == "PUT":
            number = int(url.rsplit("=", 1)[1])
            return 200, {"ETag": f'"etag-{number}"'}, b""
        path = url.split("/v1", 1)[1]
        payload = json.loads(body) if body else None
        if method == "POST" and path == "/files/":
            assert payload is not None
            file_id = f"file-{len(self.uploads) + 1}"
            self.uploads[file_id] = payload
            self.files[file_id] = {
                "name": payload["name"],
                "size": payload["size"],
                "is_uploaded": False,
                "flagged_malicious_at": None,
                "service": "downloadable",
                "created_at": f"2026-12-06T12:00:{len(self.uploads):02d}Z",
                "checksum_sha256_hex": None,
                "checksum_sha256_base64": payload["checksum_sha256_base64"],
            }
            parts = [
                dict(
                    p,
                    url=f"https://s3.test/{file_id}?part={p['number']}",
                    headers={"x-amz-checksum-sha256": p["checksum_sha256_base64"]},
                )
                for p in payload["upload"]["parts"]
            ]
            return (
                201,
                {},
                json.dumps(
                    {"id": file_id, "upload": {"id": "u-" + file_id, "path": "p/" + file_id, "parts": parts}}
                ).encode(),
            )
        if method == "POST" and path.endswith("/uploaded"):
            self.files[path.split("/")[2]]["is_uploaded"] = True
            return 200, {}, json.dumps({"is_uploaded": True, "flagged_malicious_at": None}).encode()
        if method == "GET" and path.startswith("/files/?"):
            query = urllib.parse.parse_qs(path.split("?", 1)[1])
            ids = query["ids"]
            assert len(ids) <= int(query["limit"][0]) <= 100, query
            items = [dict(self.files[file_id], id=file_id) for file_id in ids if file_id in self.files]
            return (
                200,
                {},
                json.dumps({"items": items, "pagination": {"total_count": len(items), "max_page": 1}}).encode(),
            )
        benefit_id = path.split("/")[2]
        if method == "GET":
            files = self.benefit_files.get(benefit_id, [])
            return (
                200,
                {},
                json.dumps(
                    {
                        "id": benefit_id,
                        "type": "downloadables",
                        "is_deleted": False,
                        "properties": {"files": files, "archived": self.archived.get(benefit_id, {})},
                    }
                ).encode(),
            )
        if method == "PATCH":
            assert payload is not None
            self.benefits[benefit_id] = payload
            self.benefit_files[benefit_id] = list(payload["properties"]["files"])
            self.archived[benefit_id] = dict(payload["properties"].get("archived") or {})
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
            self.assertEqual(headers["x-amz-checksum-sha256"], base64.b64encode(hashlib.sha256(body).digest()).decode())
        # Every part's bounds and SHA-256, as Polar is told them when the file is created and again
        # when it is completed.
        for file_id, path in zip(file_ids, self.files):
            content = path.read_bytes()
            spans = [(n, start, min(start + 10, len(content))) for n, start in enumerate(range(0, len(content), 10), 1)]
            checksums = [
                base64.b64encode(hashlib.sha256(content[start:end]).digest()).decode() for _, start, end in spans
            ]
            with self.subTest(file=path.name):
                self.assertEqual(
                    fake.uploads[file_id]["upload"]["parts"],
                    [
                        {"number": n, "chunk_start": start, "chunk_end": end, "checksum_sha256_base64": c}
                        for (n, start, end), c in zip(spans, checksums)
                    ],
                )
                (completed,) = [
                    json.loads(body)
                    for method, url, _, body in fake.requests
                    if url.endswith(f"/files/{file_id}/uploaded")
                ]
                self.assertEqual(
                    completed,
                    {
                        "id": "u-" + file_id,
                        "path": "p/" + file_id,
                        "parts": [
                            {"number": n, "checksum_etag": f'"etag-{n}"', "checksum_sha256_base64": c}
                            for (n, _, _), c in zip(spans, checksums)
                        ],
                    },
                )
        api_calls = [r for r in fake.requests if r[0] != "PUT"]
        # Polar's API version is the catalogue's, which the website's checkout sends too.
        self.assertRegex(release.STUDIO["store"]["polarVersion"], r"^\d{4}-\d{2}$")
        for _, url, headers, _ in api_calls:
            self.assertTrue(url.startswith("https://sandbox-api.polar.sh/v1/"))
            self.assertEqual(headers["Authorization"], "Bearer polar_oat_test")
            self.assertEqual(headers["Polar-Version"], release.STUDIO["store"]["polarVersion"])
        self.assertEqual(fake.benefits["benefit-product"]["properties"]["files"], ["old-file", "file-1", "file-2"])
        self.assertEqual(fake.benefits["benefit-edition"]["properties"]["files"], ["file-1", "file-2"])

    def test_installers_are_read_a_part_at_a_time(self):
        # An installer can be gigabytes: no read may ask for more than one part, or for the whole file.
        reads = []
        opened = Path.open

        class Recorded:
            def __init__(self, stream):
                self.stream = stream

            def read(self, size=-1):
                reads.append(size)
                return self.stream.read(size)

            def __getattr__(self, name):
                return getattr(self.stream, name)

            def __enter__(self):
                return self

            def __exit__(self, *exc):
                self.stream.close()

        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        old_part = store.PART_BYTES
        store.PART_BYTES = 10
        self.addCleanup(setattr, store, "PART_BYTES", old_part)
        with (
            mock.patch.object(Path, "open", lambda path, *args, **kwargs: Recorded(opened(path, *args, **kwargs))),
            mock.patch.object(Path, "read_bytes", side_effect=AssertionError("read a whole installer")),
        ):
            self.assertEqual(store.deliver(PAID, self.files, polar, self.mapping), ["file-1", "file-2"])
        self.assertTrue(reads)
        self.assertTrue(all(0 < size <= 10 for size in reads), reads)

    def test_a_part_polar_was_not_given_is_never_sent(self):
        fake = FakePolar()

        def moved(method, url, headers, body):
            status, answer_headers, answer = fake(method, url, headers, body)
            if method == "POST" and url.endswith("/files/"):
                created = json.loads(answer)
                created["upload"]["parts"][0]["chunk_end"] += 1
                answer = json.dumps(created).encode()
            return status, answer_headers, answer

        polar = store.Polar("t", "sandbox", send=moved)
        with self.assertRaisesRegex(RuntimeError, "not a part it was given"):
            polar.upload(self.files[0])
        self.assertFalse(any(method == "PUT" for method, *_ in fake.requests))

    def test_free_product_and_missing_benefits_upload_nothing(self):
        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        with self.assertRaises(ValueError):
            store.deliver(FREE, self.files, polar, self.mapping)
        with self.assertRaises(ValueError):
            store.deliver(PAID, self.files, polar, {PAID: "only-product"})
        # An experiment is free whatever its tier says: the store never sells one.
        with (
            mock.patch.dict(release.PRODUCTS, {PAID: dict(release.PRODUCTS[PAID], stage="experiment")}),
            self.assertRaisesRegex(ValueError, "not sold in the store"),
        ):
            store.deliver(PAID, self.files, polar, self.mapping)
        with (
            mock.patch.dict(release.PRODUCTS, {"preview": {"stage": "development", "tier": "paid"}}),
            self.assertRaisesRegex(ValueError, "preview is in development"),
        ):
            store.deliver("preview", self.files, polar, self.mapping)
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

    def test_a_rerun_after_a_partial_delivery_lists_each_installer_once(self):
        # The product's benefit took the files, then an edition's write failed: the rerun reuses
        # the files already listed rather than uploading them again.
        fake = FakePolar(benefit_files={"benefit-product": ["old-file"]})
        polar = store.Polar("t", "sandbox", send=fake)
        failures = [502]

        def edition_fails_once(method, url, headers, body):
            if method == "PATCH" and url.endswith("/benefits/benefit-edition") and failures:
                return failures.pop(), {}, b"bad gateway"
            return fake(method, url, headers, body)

        polar.send = edition_fails_once
        with self.assertRaisesRegex(RuntimeError, "502: b'bad gateway'"):
            store.deliver(PAID, self.files, polar, self.mapping)
        self.assertEqual(fake.benefit_files["benefit-product"], ["old-file", "file-1", "file-2"])
        uploads = len(fake.uploads)
        self.assertEqual(store.deliver(PAID, self.files, polar, self.mapping), ["file-1", "file-2"])
        self.assertEqual(len(fake.uploads), uploads)
        self.assertEqual(fake.benefit_files["benefit-product"], ["old-file", "file-1", "file-2"])
        self.assertEqual(fake.benefit_files["benefit-edition"], ["file-1", "file-2"])

    def test_only_a_listed_file_with_the_same_name_and_bytes_is_reused(self):
        data = self.files[0].read_bytes()
        hex_digest = hashlib.sha256(data).hexdigest()
        files = {
            "other-bytes": {"name": self.files[0].name, "is_uploaded": True, "checksum_sha256_hex": "0" * 64},
            "other-name": {"name": "B.pkg", "is_uploaded": True, "checksum_sha256_hex": hex_digest},
            "unfinished": {"name": self.files[0].name, "is_uploaded": False, "checksum_sha256_hex": hex_digest},
            "archived": {"name": self.files[0].name, "is_uploaded": True, "checksum_sha256_hex": hex_digest},
            "unlisted": {"name": self.files[0].name, "is_uploaded": True, "checksum_sha256_hex": hex_digest},
        }
        listed = ["other-bytes", "other-name", "unfinished", "archived"]
        fake = FakePolar(
            benefit_files={"benefit-product": listed}, files=files, archived={"benefit-product": {"archived": True}}
        )
        polar = store.Polar("t", "sandbox", send=fake)
        self.assertEqual(store.deliver(PAID, self.files[:1], polar, self.mapping), ["file-1"])
        self.assertEqual(list(fake.uploads), ["file-1"])
        # A match listed in any target benefit (here an edition's), known by either checksum, is reused.
        same = {
            "name": self.files[0].name,
            "is_uploaded": True,
            "checksum_sha256_hex": None,
            "checksum_sha256_base64": base64.b64encode(hashlib.sha256(data).digest()).decode(),
        }
        fake = FakePolar(benefit_files={"benefit-edition": ["same"]}, files={"same": same})
        polar = store.Polar("t", "sandbox", send=fake)
        self.assertEqual(store.deliver(PAID, self.files[:1], polar, self.mapping), ["same"])
        self.assertEqual(fake.uploads, {})
        self.assertEqual(fake.benefit_files["benefit-product"], ["same"])

    def test_every_job_that_runs_store_py_waits_in_one_queue(self):
        jobs = {}
        for workflow in sorted((release.ROOT / ".github/workflows").glob("*.yml")):
            text = workflow.read_text()
            body = text[text.index("\njobs:\n") :]
            for match in re.finditer(r"\n  ([\w-]+):\n(.*?)(?=\n  [\w-]+:\n|\Z)", body, re.S):
                if re.search(r"factory/release/(store|publish)\.py", match[2]):
                    jobs[workflow.name, match[1]] = match[2][: match[2].index("\n    steps:")]
        self.assertLessEqual(
            {("publish.yml", "publish"), ("bundle.yml", "deliver"), ("edition.yml", "open"), ("note.yml", "replace")},
            set(jobs),
        )
        for (name, job), header in jobs.items():
            with self.subTest(workflow=name, job=job):
                for line in ("group: studio-polar-benefits", "queue: max"):
                    self.assertIn(
                        line,
                        header,
                        "Polar replaces a benefit's whole file list on each write, so a "
                        "job that runs store.py waits in the one queue: concurrency: group: "
                        "studio-polar-benefits, queue: max",
                    )
                self.assertNotIn("cancel-in-progress: true", header)

    def test_each_note_is_one_text_file_in_a_folder_named_for_its_benefit(self):
        # note.yml replaces the note of the benefit it is given with the one file in its folder.
        folders = sorted((release.ROOT / "factory/release/notes").iterdir())
        self.assertIn(EDITION, [folder.name for folder in folders])
        for folder in folders:
            with self.subTest(folder=folder.name):
                self.assertTrue(
                    folder.name in SOLD or store.EDITION_KEY.fullmatch(folder.name),
                    "Name a notes folder for its POLAR_BENEFITS key: a paid product's slug or edition-<year>",
                )
                self.assertEqual([path.suffix for path in folder.iterdir()], [".txt"])

    def test_a_release_reaches_every_edition_from_the_products_first(self):
        mapping = {
            PAID: "product",
            release.edition_key(YEAR - 1): "older",
            EDITION: "now",
            release.edition_key(YEAR + 1): "next",
        }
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
        # The new bundle leads; a file that isn't an installer follows the installers.
        self.assertEqual(fake.benefits["benefit-edition"]["properties"]["files"], [*file_ids, "old-bundle"])

    def test_a_bundle_rerun_reuses_the_installers_its_edition_lists(self):
        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        files = self.bundle_files(YEAR)
        first = store.deliver_bundle(files, polar, self.mapping)
        self.assertEqual(store.deliver_bundle(files, polar, self.mapping), first)
        self.assertEqual(len(fake.uploads), len(files))
        self.assertEqual(fake.benefit_files["benefit-edition"], first)

    def test_a_rebuilt_bundle_never_takes_a_name_its_edition_lists_with_other_bytes(self):
        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        files = self.bundle_files(YEAR)
        first = store.deliver_bundle(files, polar, self.mapping)
        fake.archived["benefit-edition"] = {first[1]: True}
        files[1].write_bytes(b"rebuilt")
        with self.assertRaisesRegex(ValueError, re.escape(files[1].name) + ".*version of its own"):
            store.deliver_bundle(files, polar, self.mapping)
        self.assertEqual(len(fake.uploads), len(files))
        self.assertEqual(fake.benefit_files["benefit-edition"], first)

    def test_bundle_versions_lists_each_delivered_bundle_of_the_edition_once(self):
        fake = FakePolar()
        polar = store.Polar("t", "sandbox", send=fake)
        self.assertEqual(store.bundle_versions(polar, self.mapping), [])
        store.deliver_bundle(self.bundle_files(YEAR), polar, self.mapping)
        later = []
        for name in release.assets(bundle.stem("2026.12.10", YEAR)).values():
            (path := Path(self.tmp.name) / name).write_bytes(name.encode())
            later.append(path)
        store.deliver_bundle(later, polar, self.mapping)
        store.deliver(PAID, self.files, polar, self.mapping)
        self.assertEqual(store.bundle_versions(polar, self.mapping), ["2026.12.2", "2026.12.10"])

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
        first = release.assets(release.PRODUCTS[products[0]]["name"].replace(" ", "-") + "-1.2.3")
        second = release.assets(release.PRODUCTS[products[1]]["name"].replace(" ", "-") + "-0.9.0")
        files = {
            "f1": first["macos"],
            "f2": first["windows"],
            "f3": second["macos"],
            "f4": second["windows"],
            "note0": f"{release.PRODUCTS[products[0]]['name']} - licence and source.txt",
            "note1": "README.md",
            "linux": first["linux"],
            "older": first["macos"].replace("1.2.3", "1.2"),
            "stranger": first["windows"],
        }
        fake = FakePolar(
            benefit_files={
                "b-" + products[0]: ["note0", "f1", "f2", "linux", "older"],
                "b-" + products[1]: ["note1", "f3", "f1", "f4", "stranger"],
                "b-edition": ["kept"],
            },
            archived={"b-" + products[1]: {"f3": True}},
            files={file_id: {"name": name, "is_uploaded": True} for file_id, name in files.items()},
        )
        polar = store.Polar("t", "sandbox", send=fake)
        # Only the products' own store installers: no read-me notes or another product's file,
        # and nothing archived.
        self.assertEqual(store.open_edition(YEAR, polar, mapping), ["f1", "f2", "linux", "f4"])
        self.assertEqual(list(fake.benefits), ["b-edition"])
        self.assertEqual(fake.benefits["b-edition"]["properties"]["files"], ["f1", "f2", "linux", "f4", "kept"])
        before = len(fake.requests)
        with self.assertRaisesRegex(ValueError, products[0]):
            store.open_edition(YEAR, polar, {k: v for k, v in mapping.items() if k != products[0]})
        self.assertEqual(len(fake.requests), before)

    def test_renamed_installers_stay_in_one_series_across_the_cutover(self):
        self.assertEqual(store.installer("Lineage-2.1.3.pkg"), ("subprint", (2, 1, 3), "macos"))
        self.assertEqual(store.installer("Subprint-2.1.4.pkg"), ("subprint", (2, 1, 4), "macos"))
        self.assertIsNone(store.installer("Lineage-2.1.4.pkg"))
        self.assertIsNone(store.installer("Lineage-2.1.3.pkg.txt"))
        self.assertIsNone(store.installer("Datum-1.2.3.pkg"))
        record = dict(product="subprint", version="2.1.3", downloads={"macos": {"file": "Lineage-2.1.3.pkg"}})
        prior = release.from_record(release.product("subprint"), record)
        self.assertEqual(release.plugins(prior)[0]["name"], "Lineage")

    def test_store_installers_are_recognised_at_any_version(self):
        name = release.PRODUCTS[PAID]["name"].replace(" ", "-")
        for platform, file in release.assets(name + "-10.0.12").items():
            with self.subTest(file=file):
                self.assertEqual(release.is_store_file(PAID, file), platform in release.STORE_PLATFORMS)
        for file in (
            name + ".pkg",
            name + "-1.0.pkg",
            "x" + name + "-1.0.0.pkg",
            name + "-1.0.0.pkg.txt",
            "README.md",
            "",
        ):
            with self.subTest(file=file):
                self.assertFalse(release.is_store_file(PAID, file))
        other = next(slug for slug in release.PRODUCTS if slug != PAID)
        self.assertFalse(release.is_store_file(other, name + "-1.0.0.pkg"))

    def test_bundle_and_edition_commands_refuse_an_unset_target_before_network_access(self):
        with (
            mock.patch.dict(os.environ, {"POLAR_ACCESS_TOKEN": "t"}, clear=True),
            mock.patch.object(store.Polar, "_urlopen") as send,
        ):
            for args in (["deliver-bundle", "a.pkg"], ["open-edition", str(YEAR)], ["bundle-versions"]):
                with mock.patch("sys.argv", ["store.py", *args]), self.assertRaisesRegex(ValueError, "POLAR_SERVER"):
                    store.main()
            send.assert_not_called()

    def test_clients_and_store_watch_require_an_explicit_server(self):
        def unused(*args: object, **kwargs: object) -> tuple[int, dict[str, str], bytes]:
            raise AssertionError(f"unexpected network call: {args} {kwargs}")

        for server in (None, "", "prodution", "production "):
            with self.subTest(server=server):
                with self.assertRaisesRegex(ValueError, "POLAR_SERVER"):
                    store.Polar("t", server)
                env: dict[str, str] = {} if server is None else {"POLAR_SERVER": server}
                problems, _ = store_watch.watch(env, store_watch.Patience(urlopen=unused), datetime.date(2026, 12, 1))
                self.assertIn("POLAR_SERVER", problems[0])
        self.assertEqual(store.Polar("t", "production").api, "https://api.polar.sh/v1")
        self.assertEqual(store.Polar("t", "sandbox").api, "https://sandbox-api.polar.sh/v1")
        with self.assertRaises(ValueError):
            store.Polar("", "production")


class ArrangeTests(unittest.TestCase):
    """Each delivery puts the newest installers first and archives each installer's versions older
    than the two newest, so a buyer's portal shows the newest release on top and at most two
    versions of each. Nothing leaves a benefit's list: archived files stay in Polar."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)
        self.mapping = {PAID: "benefit-product", EDITION: "benefit-edition"}
        self.other = next(slug for slug in release.edition_products(YEAR) if slug != PAID)
        self.records = {}

    def names(self, slug, version):
        return [
            release.assets(release.PRODUCTS[slug]["name"].replace(" ", "-") + "-" + version)[platform]
            for platform in release.STORE_PLATFORMS
        ]

    def listed(self, prefix, names, created_at):
        """Polar records for installers uploaded at created_at: their ids."""
        ids = [f"{prefix}-{index}" for index in range(len(names))]
        for file_id, name in zip(ids, names):
            self.records[file_id] = {
                "name": name,
                "is_uploaded": True,
                "checksum_sha256_hex": "0" * 64,
                "created_at": created_at,
            }
        return ids

    def built(self, names):
        paths = []
        for name in names:
            (path := self.dir / name).write_bytes(name.encode())
            paths.append(path)
        return paths

    def test_installers_are_recognised_by_name(self):
        name = release.PRODUCTS[PAID]["name"].replace(" ", "-")
        for platform, file in release.assets(name + "-10.0.12").items():
            self.assertEqual(store.installer(file), (PAID, (10, 0, 12), platform))
        for platform, file in release.assets(bundle.stem("2026.12.10", YEAR)).items():
            self.assertEqual(store.installer(file), (EDITION, (2026, 12, 10), platform))
        for file in ("All Plugins 2027 - read me.txt", name + "-1.0.pkg", "A.pkg", ""):
            self.assertIsNone(store.installer(file))

    def test_a_delivery_puts_its_release_first_and_archives_all_but_two_versions(self):
        oldest = self.listed("v100", self.names(PAID, "1.0.0"), "2026-11-01T00:00:00Z")
        previous = self.listed("v110", self.names(PAID, "1.1.0"), "2026-11-20T00:00:00Z")
        self.records["note"] = {"name": "read me.txt", "is_uploaded": True}
        fake = FakePolar(benefit_files={"benefit-product": ["note", *oldest, *previous]}, files=self.records)
        polar = store.Polar("t", "sandbox", send=fake)
        new = store.deliver(PAID, self.built(self.names(PAID, "1.2.0")), polar, self.mapping)
        self.assertEqual(fake.benefit_files["benefit-product"], [*new, *previous, "note", *oldest])
        self.assertEqual(fake.archived["benefit-product"], dict.fromkeys(oldest, True))
        self.assertEqual(fake.benefit_files["benefit-edition"], new)
        self.assertEqual(fake.archived["benefit-edition"], {})

    def test_the_next_delivery_puts_an_editions_whole_list_in_order(self):
        # The list as the old append-only deliveries left it: oldest first, bundles after the products.
        other_old = self.listed("o090", self.names(self.other, "0.9.0"), "2026-11-02T00:00:00Z")
        paid_old = self.listed("p100", self.names(PAID, "1.0.0"), "2026-11-03T00:00:00Z")
        other_new = self.listed("o091", self.names(self.other, "0.9.1"), "2026-11-10T00:00:00Z")
        other_newest = self.listed("o100", self.names(self.other, "1.0.0"), "2026-12-01T00:00:00Z")
        paid_mid = self.listed("p110", self.names(PAID, "1.1.0"), "2026-11-05T00:00:00Z")
        bundles = [
            self.listed(
                f"b{version}",
                list(release.assets(bundle.stem(f"2026.12.{version}", YEAR)).values()),
                f"2026-12-0{version}T00:00:00Z",
            )
            for version in (2, 3, 4)
        ]
        self.records["note"] = {"name": "All Plugins 2027 - read me.txt", "is_uploaded": True}
        self.records["withdrawn"] = dict(self.records[paid_mid[0]], name=self.names(PAID, "1.1.1")[0])
        edition = [
            "note",
            *other_old,
            *paid_old,
            "withdrawn",
            *other_new,
            *paid_mid,
            *other_newest,
            *bundles[0],
            *bundles[1],
            *bundles[2],
        ]
        fake = FakePolar(
            benefit_files={"benefit-edition": edition, "benefit-product": [*paid_old, *paid_mid]},
            archived={"benefit-edition": {"withdrawn": True}},
            files=self.records,
        )
        polar = store.Polar("t", "sandbox", send=fake)
        new = store.deliver(PAID, self.built(self.names(PAID, "1.2.0")), polar, self.mapping)
        self.assertEqual(
            fake.benefit_files["benefit-edition"],
            [
                *bundles[2],
                *bundles[1],
                *new,
                *other_newest,
                *other_new,
                *paid_mid,
                "note",
                *other_old,
                *paid_old,
                "withdrawn",
                *bundles[0],
            ],
        )
        # A file archived by hand stays archived, and the versions it held back don't count.
        self.assertEqual(
            fake.archived["benefit-edition"], dict.fromkeys(["withdrawn", *other_old, *paid_old, *bundles[0]], True)
        )
        self.assertEqual(sorted(fake.benefit_files["benefit-edition"]), sorted(edition + new))

    def test_a_hand_archived_version_does_not_count_towards_the_two(self):
        oldest = self.listed("v100", self.names(PAID, "1.0.0"), "2026-11-01T00:00:00Z")
        previous = self.listed("v110", self.names(PAID, "1.1.0"), "2026-11-20T00:00:00Z")
        bad = self.listed("v120", self.names(PAID, "1.2.0"), "2026-11-25T00:00:00Z")
        fake = FakePolar(
            benefit_files={"benefit-product": [*oldest, *previous, *bad]},
            archived={"benefit-product": dict.fromkeys(bad, True)},
            files=self.records,
        )
        polar = store.Polar("t", "sandbox", send=fake)
        new = store.deliver(PAID, self.built(self.names(PAID, "1.2.1")), polar, self.mapping)
        self.assertEqual(fake.benefit_files["benefit-product"], [*new, *previous, *oldest, *bad])
        self.assertEqual(fake.archived["benefit-product"], dict.fromkeys([*bad, *oldest], True))

    def test_a_delivered_file_is_never_archived(self):
        # Delivering an older version again (a rerun of a stopped release) keeps it visible.
        previous = self.listed("v110", self.names(PAID, "1.1.0"), "2026-11-20T00:00:00Z")
        newest = self.listed("v120", self.names(PAID, "1.2.0"), "2026-11-25T00:00:00Z")
        fake = FakePolar(benefit_files={"benefit-product": [*previous, *newest]}, files=self.records)
        polar = store.Polar("t", "sandbox", send=fake)
        old = store.deliver(PAID, self.built(self.names(PAID, "1.0.0")), polar, self.mapping)
        self.assertEqual(fake.benefit_files["benefit-product"], [*old, *newest, *previous])
        self.assertEqual(fake.archived["benefit-product"], {})

    def test_a_bundle_delivery_archives_the_bundle_before_the_previous_one(self):
        bundles = [
            self.listed(
                f"b{version}",
                list(release.assets(bundle.stem(f"2026.12.{version}", YEAR)).values()),
                f"2026-12-0{version}T00:00:00Z",
            )
            for version in (2, 3)
        ]
        product = self.listed("p100", self.names(PAID, "1.0.0"), "2026-12-05T00:00:00Z")
        fake = FakePolar(benefit_files={"benefit-edition": [*product, *bundles[0], *bundles[1]]}, files=self.records)
        polar = store.Polar("t", "sandbox", send=fake)
        new = store.deliver_bundle(
            self.built(release.assets(bundle.stem("2026.12.10", YEAR)).values()), polar, self.mapping
        )
        self.assertEqual(fake.benefit_files["benefit-edition"], [*new, *bundles[1], *product, *bundles[0]])
        self.assertEqual(fake.archived["benefit-edition"], dict.fromkeys(bundles[0], True))
        self.assertEqual(list(fake.benefits), ["benefit-edition"])


class NoteTests(unittest.TestCase):
    """A benefit's read-me note is replaced by adding the new one and archiving the one it replaces:
    nothing is ever taken off the list, and no installer changes."""

    NAME = "All Plugins 2027 - read me.txt"

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)
        self.note = self.dir / self.NAME
        self.note.write_bytes(b"All Plugins 2027 by Human Being Audio\n")
        self.mapping = {EDITION: "benefit-edition"}
        self.installers = release.assets(bundle.stem("2026.12.2", YEAR))
        uploaded = {"is_uploaded": True, "checksum_sha256_hex": "0" * 64}
        self.records = {
            "older-note": dict(uploaded, name=self.NAME, size=890),
            "note": dict(uploaded, name=self.NAME, size=919),
            "macos": dict(uploaded, name=self.installers["macos"]),
            "windows": dict(uploaded, name=self.installers["windows"]),
            "linux": dict(uploaded, name=self.installers["linux"]),
            "old-macos": dict(uploaded, name=self.installers["macos"].replace("2026.12.2", "2026.12.1")),
            "other-note": dict(uploaded, name="Cutline - source code and licence.txt"),
        }
        self.listed = ["older-note", "note", "macos", "windows", "linux", "old-macos", "other-note"]
        self.archived = {"older-note": True, "old-macos": True}

    def fake(self, listed=None):
        return FakePolar(
            benefit_files={"benefit-edition": list(listed or self.listed)},
            archived={"benefit-edition": dict(self.archived)},
            files=self.records,
        )

    def renamed_product(self):
        key = "vitrelith"
        path = self.dir / "Vitrelith - source code and licence.txt"
        path.write_text("Vitrelith")
        old = release.installer_name("Vitrelith", "1.0.2")
        self.assertNotEqual(old, "Vitrelith", "Record the original signed names through 1.0.2")
        names = {
            **release.product(key)["assets"],
            "old": f"{old}-1.0.2.pkg",
            "note": f"{old} - source code and licence.txt",
            "other": self.installers["windows"],
            "older": f"{old}-1.0.1.pkg",
        }
        fake = FakePolar(
            benefit_files={"single": list(names), "edition": [k for k in names if k != "note"]},
            archived={"single": {"older": True}, "edition": {"older": True}},
            files={k: {"name": n, "is_uploaded": True} for k, n in names.items()},
        )
        return path, fake, store.Polar("t", "sandbox", send=fake), {key: "single", EDITION: "edition"}

    def test_rename_preserves_every_file_and_archives_only_previous_brand(self):
        path, fake, polar, mapping = self.renamed_product()
        before = copy.deepcopy(fake.benefit_files)
        with self.assertRaises(ValueError):
            store.note("vitrelith", path, polar, mapping)
        for _ in range(2):
            store.rename_downloads("vitrelith", path, polar, mapping)
            self.assertEqual(fake.benefit_files["single"], [*before["single"], "file-1"])
            self.assertEqual(fake.benefit_files["edition"], before["edition"])
            self.assertEqual(fake.archived["single"], {"older": True, "old": True, "note": True})
            self.assertEqual(fake.archived["edition"], {"older": True, "old": True})

    def test_rename_requires_the_new_release_everywhere_before_any_write(self):
        for reason in ("missing", "flagged", "unresolved", "unrelated"):
            path, fake, polar, mapping = self.renamed_product()
            if reason == "missing":
                fake.benefit_files["edition"].remove("macos")
            elif reason == "flagged":
                fake.files["windows"]["flagged_malicious_at"] = "today"
            elif reason == "unresolved":
                del fake.files["other"]
            else:
                path = self.note
            with self.subTest(reason=reason), self.assertRaises(ValueError):
                store.rename_downloads("vitrelith", path, polar, mapping)
            self.assertFalse([url for method, url, *_ in fake.requests if method != "GET"])

    def test_licence_note_recognises_only_this_products_previous_name(self):
        key = "kymogram"
        name = release.PRODUCTS[key]["name"]
        suffix = " - source code and licence.txt"
        self.records["note"]["name"] = release.INSTALLER_HISTORY[name]["name"] + suffix
        path = self.dir / (name + suffix)
        path.write_text("Updated licence")
        fake = self.fake()
        polar = store.Polar("t", "sandbox", send=fake)
        self.assertEqual(store.note(key, path, polar, {key: "benefit-edition"}), ("file-1", ["note"]))
        self.assertNotIn("other-note", fake.archived["benefit-edition"])

    def test_a_new_note_archives_the_one_it_replaces_and_nothing_else(self):
        fake = self.fake()
        polar = store.Polar("t", "sandbox", send=fake)
        self.assertEqual(store.note(EDITION, self.note, polar, self.mapping), ("file-1", ["note"]))
        self.assertEqual(fake.uploads["file-1"]["name"], self.NAME)
        self.assertEqual(fake.benefit_files["benefit-edition"], [*self.listed, "file-1"])
        self.assertEqual(fake.archived["benefit-edition"], {"older-note": True, "old-macos": True, "note": True})

    def test_a_note_that_replaces_nothing_uploads_nothing(self):
        stray = self.dir / "All Plugins 2028 - read me.txt"
        stray.write_bytes(b"x")
        only_archived = [file_id for file_id in self.listed if file_id != "note"]
        for path, listed, mapping in (
            (stray, None, self.mapping),
            (self.note, only_archived, self.mapping),
            (self.note, None, {PAID: "benefit-product"}),
        ):
            fake = self.fake(listed)
            polar = store.Polar("t", "sandbox", send=fake)
            with self.subTest(note=path.name, listed=listed, mapping=mapping), self.assertRaises(ValueError):
                store.note(EDITION, path, polar, mapping)
            self.assertFalse([url for method, url, *_ in fake.requests if method != "GET"])

    def test_only_a_text_note_is_taken(self):
        # A file named as an installer would archive that installer.
        installer = self.dir / self.installers["macos"]
        installer.write_bytes(b"x")
        fake = self.fake()
        polar = store.Polar("t", "sandbox", send=fake)
        with self.assertRaisesRegex(ValueError, r"\.txt"):
            store.note(EDITION, installer, polar, self.mapping)
        self.assertEqual(fake.requests, [])

    def test_a_rerun_after_the_archive_write_failed_finishes_it(self):
        fake = self.fake()
        patches = []

        def archive_fails_once(method, url, headers, body):
            if method == "PATCH":
                patches.append(url)
                if len(patches) == 2:
                    return 502, {}, b"bad gateway"
            return fake(method, url, headers, body)

        polar = store.Polar("t", "sandbox", send=archive_fails_once)
        with self.assertRaisesRegex(RuntimeError, "502"):
            store.note(EDITION, self.note, polar, self.mapping)
        self.assertEqual(fake.benefit_files["benefit-edition"], [*self.listed, "file-1"])
        self.assertEqual(fake.archived["benefit-edition"], self.archived)
        self.assertEqual(store.note(EDITION, self.note, polar, self.mapping), ("file-1", ["note"]))
        self.assertEqual(store.note(EDITION, self.note, polar, self.mapping), ("file-1", []))
        self.assertEqual(list(fake.uploads), ["file-1"])
        self.assertEqual(fake.benefit_files["benefit-edition"], [*self.listed, "file-1"])
        self.assertEqual(fake.archived["benefit-edition"], {"older-note": True, "old-macos": True, "note": True})

    def test_a_write_that_changes_anything_else_stops_the_run(self):
        rivals = {
            "drops an installer": lambda fake: fake.benefit_files["benefit-edition"].remove("linux"),
            "archives an installer": lambda fake: fake.archived["benefit-edition"].update(windows=True),
        }
        for rival_name, rival in rivals.items():
            fake = self.fake()
            patches = []

            def rival_writes_last(method, url, headers, body, fake=fake, patches=patches, rival=rival):
                result = fake(method, url, headers, body)
                if method == "PATCH":
                    patches.append(url)
                    if len(patches) == 2:
                        rival(fake)
                return result

            polar = store.Polar("t", "sandbox", send=rival_writes_last)
            with self.subTest(rival=rival_name), self.assertRaisesRegex(RuntimeError, "another write"):
                store.note(EDITION, self.note, polar, self.mapping)


SINGLES = SOLD[:5]
BUNDLE_CENTS = release.STUDIO["store"]["bundle"]["price"] * 100


def order(product_id, total, status="paid", refunded=0, refunded_tax=0, currency="usd", number=None):
    return {
        "id": number or f"order-{product_id}-{total}-{status}",
        "created_at": "2026-12-01T10:00:00Z",
        "status": status,
        "paid": status in ("paid", "partially_refunded", "refunded"),
        "total_amount": total,
        "refunded_amount": refunded,
        "refunded_tax_amount": refunded_tax,
        "currency": currency,
        "product_id": product_id,
    }


class FakeCreditPolar:
    """Answers like Polar's customers, orders, products and discounts endpoints, a page at a time."""

    def __init__(self, orders, customers=None, edition_products=None, page=100):
        self.requests = []
        self.orders = orders
        self.customers = [{"id": "cust-1", "email": "buyer@example.com"}] if customers is None else customers
        self.edition_products = [{"id": "prod-edition"}] if edition_products is None else edition_products
        self.page = page
        self.benefits = {f"prod-{slug}": [f"benefit-{slug}"] for slug in SINGLES}
        self.benefits |= {
            "prod-edition": ["benefit-edition"],
            "prod-edition-old": ["benefit-edition-old"],
            "prod-other": ["benefit-other"],
        }

    def __call__(self, method, url, headers, body):
        self.requests.append((method, url, headers, body))
        path, _, query = url.split("/v1", 1)[1].partition("?")
        params = urllib.parse.parse_qs(query)
        if method == "POST" and path == "/discounts/":
            return 201, {}, json.dumps(dict(json.loads(body), id="discount-1")).encode()
        if method != "GET":
            return 405, {}, b"no"
        if path.startswith("/products/") and path != "/products/":
            return (
                200,
                {},
                json.dumps(
                    {
                        "id": path.split("/")[2],
                        "benefits": [{"id": benefit_id} for benefit_id in self.benefits[path.split("/")[2]]],
                    }
                ).encode(),
            )
        items = {"/customers/": self.customers, "/orders/": self.orders, "/products/": self.edition_products}[path]
        size = min(self.page, int(params["limit"][0]))
        number = int(params["page"][0])
        pages = max(1, -(-len(items) // size))
        return (
            200,
            {},
            json.dumps(
                {
                    "items": items[(number - 1) * size : number * size],
                    "pagination": {"total_count": len(items), "max_page": pages},
                }
            ).encode(),
        )


class CreditTests(unittest.TestCase):
    NOW = store.datetime.datetime(2026, 12, 6, 12, tzinfo=store.datetime.timezone.utc)

    def setUp(self):
        self.mapping = {slug: f"benefit-{slug}" for slug in SINGLES} | {
            EDITION: "benefit-edition",
            release.edition_key(YEAR - 1): "benefit-edition-old",
        }

    def credit(self, fake, **options):
        polar = store.Polar("polar_oat_test", "sandbox", send=fake)
        return store.credit("buyer@example.com", polar, self.mapping, now=self.NOW, code="CREDITTEST", **options)

    def test_credits_what_was_paid_and_kept_for_singles_off_the_edition_once_for_thirty_days(self):
        a, b = SINGLES[:2]
        fake = FakeCreditPolar(
            [
                order(f"prod-{a}", 2052),
                order(f"prod-{b}", 1900, "partially_refunded", refunded=500, refunded_tax=0),
                order(f"prod-{a}", 1900, "refunded", refunded=1900),
                order(f"prod-{b}", 1900, "pending"),
                order("prod-edition-old", 7900),
                order("prod-other", 500),
            ]
        )
        discount, counted = self.credit(fake)
        self.assertEqual([(slug, cents) for _, slug, cents in counted], [(a, 2052), (b, 1400)])
        self.assertEqual(
            discount,
            {
                "type": "fixed",
                "duration": "once",
                "name": f"Credit towards {bundle.title(YEAR)}",
                "code": "CREDITTEST",
                "amounts": {"usd": 3452},
                "products": ["prod-edition"],
                "max_redemptions": 1,
                "ends_at": "2027-01-05T12:00:00+00:00",
                "metadata": {"customer_id": "cust-1"},
            },
        )
        self.assertEqual(store.CREDIT_DAYS, 30)
        reads = [urllib.parse.urlsplit(url) for method, url, *_ in fake.requests]
        self.assertIn(
            ("email", "buyer@example.com"),
            urllib.parse.parse_qsl(next(r.query for r in reads if r.path.endswith("/customers/"))),
        )
        self.assertIn(
            ("customer_id", "cust-1"),
            urllib.parse.parse_qsl(next(r.query for r in reads if r.path.endswith("/orders/"))),
        )
        self.assertEqual(
            {("benefit_id", "benefit-edition"), ("is_archived", "false")}
            - set(urllib.parse.parse_qsl(next(r.query for r in reads if r.path.endswith("/products/")))),
            set(),
        )
        self.assertTrue(all(method == "GET" for method, *_ in fake.requests), "credit() only reads")

    def test_the_credit_is_at_most_the_bundles_price(self):
        fake = FakeCreditPolar([order(f"prod-{slug}", 2052, number=f"o{n}") for n, slug in enumerate(SINGLES)] * 2)
        discount, counted = self.credit(fake)
        self.assertGreater(sum(cents for *_, cents in counted), BUNDLE_CENTS)
        self.assertEqual(discount["amounts"], {"usd": BUNDLE_CENTS})

    def test_every_page_of_orders_counts(self):
        fake = FakeCreditPolar([order(f"prod-{SINGLES[0]}", 100, number=f"o{n}") for n in range(5)], page=2)
        discount, counted = self.credit(fake)
        self.assertEqual((len(counted), discount["amounts"]), (5, {"usd": 500}))

    def test_a_bundle_bought_entirely_with_credit_still_counts_as_owned(self):
        fake = FakeCreditPolar(
            [order(f"prod-{slug}", 2052, number=f"o{n}") for n, slug in enumerate(SINGLES)]
            + [order("prod-edition", 0, number="bundle")]
        )
        with self.assertRaisesRegex(ValueError, r"already owns .*\(order bundle\)"):
            self.credit(fake)

    def test_a_fully_refunded_bundle_does_not_block_a_credit(self):
        fake = FakeCreditPolar(
            [order(f"prod-{SINGLES[0]}", 1900), order("prod-edition", 7900, "refunded", refunded=7900)]
        )
        discount, counted = self.credit(fake)
        self.assertEqual((len(counted), discount["amounts"]), (1, {"usd": 1900}))

    def test_a_single_that_kept_nothing_adds_nothing(self):
        a, b = SINGLES[:2]
        fake = FakeCreditPolar(
            [
                order(f"prod-{a}", 1900),
                order(f"prod-{b}", 0, number="free-single"),
                order(f"prod-{b}", 1900, "partially_refunded", refunded=1900, number="all-back"),
            ]
        )
        discount, counted = self.credit(fake)
        self.assertEqual([(slug, cents) for _, slug, cents in counted], [(a, 1900)])
        self.assertEqual(discount["amounts"], {"usd": 1900})

    def test_a_made_up_code_is_letters_and_digits_polar_takes(self):
        polar = store.Polar("t", "sandbox", send=FakeCreditPolar([order(f"prod-{SINGLES[0]}", 1900)]))
        codes = {store.credit("buyer@example.com", polar, self.mapping)[0]["code"] for _ in range(5)}
        self.assertEqual(len(codes), 5)
        for code in codes:
            assert isinstance(code, str)
            self.assertRegex(code, r"^[A-Z0-9]{3,256}$")

    def test_nothing_is_credited_that_should_not_be(self):
        cases = {
            "already owns": FakeCreditPolar([order(f"prod-{SINGLES[0]}", 1900), order("prod-edition", 7900)]),
            "no customer": FakeCreditPolar([], customers=[]),
            "no paid single": FakeCreditPolar([order(f"prod-{SINGLES[0]}", 1900, "refunded", refunded=1900)]),
            "work this one out by hand": FakeCreditPolar([order(f"prod-{SINGLES[0]}", 1900, currency="eur")]),
            "not one": FakeCreditPolar([order(f"prod-{SINGLES[0]}", 1900)], edition_products=[]),
        }
        for reason, fake in cases.items():
            with self.subTest(reason), self.assertRaisesRegex(ValueError, reason):
                self.credit(fake)

    def test_a_dry_run_creates_nothing_and_a_real_run_creates_the_discount(self):
        fake = FakeCreditPolar([order(f"prod-{SINGLES[0]}", 1900)])
        polar = store.Polar("polar_oat_test", "sandbox", send=fake)
        with mock.patch("sys.stderr"):
            self.assertIsNone(
                store.issue_credit(
                    "buyer@example.com", polar, self.mapping, dry_run=True, now=self.NOW, code="CREDITTEST"
                )
            )
            self.assertEqual([method for method, *_ in fake.requests if method != "GET"], [])
            self.assertEqual(
                store.issue_credit("buyer@example.com", polar, self.mapping, now=self.NOW, code="CREDITTEST"),
                "CREDITTEST",
            )
        posts = [(url, json.loads(body)) for method, url, _, body in fake.requests if method == "POST"]
        self.assertEqual([url for url, _ in posts], ["https://sandbox-api.polar.sh/v1/discounts/"])
        self.assertEqual(posts[0][1]["amounts"], {"usd": 1900})


def owner_order(customer, total=7900, status="paid", refunded=0, product="prod-old", number=None):
    return dict(
        order(product, total, status, refunded=refunded, number=number or f"order-{customer}-{status}"),
        customer_id=customer,
        customer={"id": customer, "email": f"{customer}@example.com"},
    )


class FakeLoyaltyPolar(FakeCreditPolar):
    """FakeCreditPolar with the edition products' benefits, orders filtered by product and the
    discounts it has made, which it lists like any other page."""

    def __init__(self, orders, discounts=None, page=100, filters=True):
        super().__init__(orders, page=page)
        self.products = [
            {"id": "prod-old", "benefit": "benefit-edition-old", "is_archived": True},
            {"id": "prod-old-2", "benefit": "benefit-edition-old", "is_archived": False},
            {"id": "prod-edition", "benefit": "benefit-edition", "is_archived": False},
            {"id": f"prod-{SINGLES[0]}", "benefit": f"benefit-{SINGLES[0]}", "is_archived": False},
        ]
        self.discounts = list(discounts or [])
        self.filters = filters

    def __call__(self, method, url, headers, body):
        path, _, query = url.split("/v1", 1)[1].partition("?")
        params = dict(urllib.parse.parse_qsl(query))
        if method == "POST" and path == "/discounts/":
            self.requests.append((method, url, headers, body))
            self.discounts.append(dict(json.loads(body), id=f"discount-{len(self.discounts) + 1}"))
            return 201, {}, json.dumps(self.discounts[-1]).encode()
        if method == "GET" and path.startswith("/customers/") and path != "/customers/":
            self.requests.append((method, url, headers, body))
            customer = path.split("/")[2]
            return 200, {}, json.dumps({"id": customer, "email": f"{customer}@example.com"}).encode()
        kept = (lambda value, wanted: value == wanted) if self.filters else (lambda value, wanted: True)
        lists = {
            "/orders/": lambda: [o for o in self.orders if kept(o["product_id"], params["product_id"])],
            "/products/": lambda: [
                {"id": p["id"], "benefits": [{"id": p["benefit"]}]}
                for p in self.products
                if kept(p["benefit"], params["benefit_id"])
                and params.get("is_archived") in (None, str(p["is_archived"]).lower())
            ],
            "/discounts/": lambda: self.discounts,
        }
        if method != "GET" or path not in lists:
            return super().__call__(method, url, headers, body)
        self.requests.append((method, url, headers, body))
        items = lists[path]()
        size = min(self.page, int(params["limit"]))
        number = int(params["page"])
        return (
            200,
            {},
            json.dumps(
                {
                    "items": items[(number - 1) * size : number * size],
                    "pagination": {"total_count": len(items), "max_page": max(1, -(-len(items) // size))},
                }
            ).encode(),
        )


class LoyaltyTests(unittest.TestCase):
    NOW = store.datetime.datetime(2027, 12, 1, 12, tzinfo=store.datetime.timezone.utc)
    ENDS = store.datetime.date(2028, 2, 29)

    def setUp(self):
        self.mapping = {EDITION: "benefit-edition-old", release.edition_key(YEAR + 1): "benefit-edition"}

    def issue(self, fake, dry_run=False, percent=store.LOYALTY_FLOOR):
        polar = store.Polar("polar_oat_test", "sandbox", send=fake)
        out = io.StringIO()
        with mock.patch("sys.stdout", out), mock.patch("sys.stderr", io.StringIO()) as err:
            created = store.issue_loyalty(
                YEAR, YEAR + 1, polar, self.mapping, self.ENDS, percent, dry_run, now=self.NOW
            )
        self.assertNotIn("polar_oat_test", out.getvalue() + err.getvalue())
        return created, [line.split() for line in out.getvalue().splitlines()[1:]]

    def posted(self, fake):
        return [json.loads(body) for method, _, _, body in fake.requests if method == "POST"]

    def test_one_code_per_owner_of_the_edition_off_the_next_one(self):
        fake = FakeLoyaltyPolar(
            [
                owner_order("ann"),
                owner_order("bob", product="prod-old-2"),
                owner_order("cy", 0),
                owner_order("dee", status="partially_refunded", refunded=4000),
                owner_order("eve", status="pending"),
            ],
            page=2,
        )
        created, rows = self.issue(fake)
        posted = self.posted(fake)
        owners = ["ann", "bob", "cy", "dee"]
        self.assertEqual([row[0] for row in rows], [f"{o}@example.com" for o in owners])
        self.assertEqual([row[1] for row in rows], created)
        self.assertEqual([d["metadata"]["customer_id"] for d in posted], owners)
        self.assertEqual(len(set(created)), 4)
        for code in created:
            self.assertRegex(code, rf"^OWNER{YEAR + 1}[A-Z0-9]{{8}}$")
        self.assertEqual(
            {k: v for k, v in posted[0].items() if k not in ("code", "metadata")},
            {
                "type": "percentage",
                "duration": "once",
                "basis_points": 5000,
                "name": f"{bundle.title(YEAR)} owners: 50% off {bundle.title(YEAR + 1)}",
                "products": ["prod-edition"],
                "max_redemptions": 1,
                "ends_at": "2028-03-01T00:00:00+00:00",
            },
        )
        self.assertEqual(
            posted[0]["metadata"], {"customer_id": "ann", "owner_of": EDITION, "for": release.edition_key(YEAR + 1)}
        )

    def test_a_fully_refunded_order_is_not_an_owner(self):
        fake = FakeLoyaltyPolar([owner_order("ann"), owner_order("bob", status="refunded", refunded=7900)])
        created, rows = self.issue(fake)
        self.assertEqual([row[0] for row in rows], ["ann@example.com"])
        self.assertEqual(len(created), 1)

    def test_an_owner_with_two_orders_gets_one_code(self):
        fake = FakeLoyaltyPolar(
            [
                owner_order("ann", number="first"),
                owner_order("ann", number="second"),
                owner_order("ann", product="prod-old-2", number="third"),
            ]
        )
        created, rows = self.issue(fake)
        self.assertEqual((len(created), len(rows)), (1, 1))

    def test_an_order_without_its_customers_email_looks_the_customer_up(self):
        fake = FakeLoyaltyPolar([dict(owner_order("ann"), customer={"id": "ann"})])
        _, rows = self.issue(fake)
        self.assertEqual([row[0] for row in rows], ["ann@example.com"])

    def test_a_buyer_of_anything_else_is_not_an_owner_even_if_polar_ignored_a_filter(self):
        orders = [
            owner_order("ann"),
            owner_order("sam", product=f"prod-{SINGLES[0]}"),
            owner_order("ned", product="prod-edition"),
        ]
        for filters in (True, False):
            polar = store.Polar("t", "sandbox", send=FakeLoyaltyPolar(orders, filters=filters))
            with self.subTest(filters=filters):
                self.assertEqual(list(store.edition_owners(polar, self.mapping, YEAR)), ["ann"])

    def test_a_rerun_creates_none_and_shows_each_owners_code(self):
        fake = FakeLoyaltyPolar([owner_order("ann"), owner_order("bob")], page=1)
        first, _ = self.issue(fake)
        again, rows = self.issue(fake)
        self.assertEqual(again, [])
        self.assertEqual(len(self.posted(fake)), 2)
        self.assertEqual(
            rows, [[f"{o}@example.com", "already", "has", "one", f"({code})"] for o, code in zip(("ann", "bob"), first)]
        )

    def test_a_code_for_another_edition_or_another_purpose_does_not_count(self):
        others = [
            {"code": "CREDIT1", "metadata": {"customer_id": "ann"}},
            {
                "code": "OLD",
                "metadata": {"customer_id": "ann", "owner_of": release.edition_key(YEAR - 1), "for": EDITION},
            },
        ]
        fake = FakeLoyaltyPolar([owner_order("ann")], discounts=others)
        created, _ = self.issue(fake)
        self.assertEqual(len(created), 1)

    def test_a_dry_run_creates_nothing(self):
        fake = FakeLoyaltyPolar([owner_order("ann"), owner_order("bob")])
        created, rows = self.issue(fake, dry_run=True)
        self.assertEqual((created, self.posted(fake)), ([], []))
        self.assertEqual(rows, [["ann@example.com", "would", "get", "one"], ["bob@example.com", "would", "get", "one"]])
        self.assertTrue(all(method == "GET" for method, *_ in fake.requests))

    def test_less_than_the_promised_floor_is_refused_before_anything_is_read(self):
        self.assertIn(f"at least {store.LOYALTY_FLOOR}% off", store.NEXT_EDITION_PROMISE)
        fake = FakeLoyaltyPolar([owner_order("ann")])
        for percent in (49, 0, 101):
            with self.subTest(percent), self.assertRaisesRegex(ValueError, re.escape(store.NEXT_EDITION_PROMISE)):
                self.issue(fake, percent=percent)
        self.assertEqual(fake.requests, [])
        with (
            mock.patch("sys.stderr", io.StringIO()) as err,
            self.assertRaises(SystemExit),
            mock.patch("sys.argv", ["store.py", "loyalty", "2027", "2028", "--ends", "2028-02-29", "--percent", "40"]),
        ):
            store.main()
        self.assertIn(store.NEXT_EDITION_PROMISE, err.getvalue())

    def test_an_end_date_that_has_passed_is_refused(self):
        polar = store.Polar("t", "sandbox", send=FakeLoyaltyPolar([owner_order("ann")]))
        with self.assertRaisesRegex(ValueError, "has passed"):
            store.loyalty(YEAR, YEAR + 1, polar, self.mapping, store.datetime.date(2027, 11, 30), now=self.NOW)


class HttpErrorTests(unittest.TestCase):
    """urlopen raises for any status of 400 or more; Polar's reason must still reach the error."""

    def setUp(self):
        self.body = json.dumps(
            {"detail": [{"loc": ["body", "name"], "msg": "Field required", "type": "missing"}]}
        ).encode()
        body = self.body
        self.agents = agents = []

        class Unprocessable(http.server.BaseHTTPRequestHandler):
            def answer(self):
                agents.append(self.headers.get("User-Agent"))
                self.rfile.read(int(self.headers.get("Content-Length") or 0))
                self.send_response(422)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            do_GET = do_POST = do_PUT = do_PATCH = answer

            def log_message(self, format: str, *args: object) -> None:
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Unprocessable)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        self.api = f"http://127.0.0.1:{server.server_port}/v1"
        patcher = mock.patch.dict(os.environ, {"no_proxy": "127.0.0.1", "NO_PROXY": "127.0.0.1"})
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_a_422_keeps_polars_detail(self):
        polar = store.Polar("t", "sandbox")
        polar.api = self.api
        with self.assertRaisesRegex(RuntimeError, r"Polar POST /files/ returned 422: .*Field required"):
            polar.call("POST", "/files/", {"name": "A.pkg"})

    def test_polar_calls_name_their_client(self):
        polar = store.Polar("t", "production")
        polar.api = self.api
        with self.assertRaises(RuntimeError):
            polar.call("GET", "/benefits/b")
        self.assertEqual(
            self.agents,
            [store.USER_AGENT],
            "Cloudflare in front of api.polar.sh answers urllib's default User-Agent "
            "(Python-urllib) with a 403, Error 1010; every Polar call must send store.USER_AGENT",
        )
        self.assertNotIn("urllib", store.USER_AGENT.lower())

    def test_a_refused_part_answers_with_its_status_and_body(self):
        status, headers, data = store.Polar._urlopen("PUT", self.api + "/part", {}, b"chunk")
        self.assertEqual((status, data), (422, self.body))
        self.assertEqual(headers.get("Content-Type"), "application/json")


class PolarVersionOnTheWireTests(unittest.TestCase):
    """Polar answers a request without Polar-Version at its Current version, which moves on its own
    schedule. Every request each client makes must reach Polar pinned to studio.json's version."""

    def setUp(self):
        self.arrivals = arrivals = []

        class Polar(http.server.BaseHTTPRequestHandler):
            def answer(self):
                self.rfile.read(int(self.headers.get("Content-Length") or 0))
                arrivals.append((self.command, self.path, self.headers.get("Polar-Version")))
                body = json.dumps(
                    {"id": "b1", "token": "polar_cst_test", "items": [], "pagination": {"max_page": 1}}
                ).encode()
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            do_GET = do_POST = do_PATCH = do_DELETE = answer

            def log_message(self, format: str, *args: object) -> None:
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Polar)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        self.api = f"http://127.0.0.1:{server.server_port}/v1"
        patcher = mock.patch.dict(os.environ, {"no_proxy": "127.0.0.1", "NO_PROXY": "127.0.0.1"})
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_every_client_sends_the_pinned_version(self):
        polar = store.Polar("polar_oat_test", "production")
        polar.api = self.api
        polar.call("GET", "/benefits/b1")
        polar.call("PATCH", "/benefits/b1", {"properties": {}})
        polar.call("POST", "/customer-sessions/", {"customer_id": "cus-1"})
        customer = copy.copy(polar)
        customer.token = "polar_cst_test"
        archive.offered(customer)
        watched = store.Polar("polar_oat_test", "production", store_watch.Patience(budget=60, tries=1))
        watched.api = self.api
        watched.call("GET", "/benefits/b1")

        self.assertEqual(
            [(method, path) for method, path, _ in self.arrivals],
            [
                ("GET", "/v1/benefits/b1"),
                ("PATCH", "/v1/benefits/b1"),
                ("POST", "/v1/customer-sessions/"),
                ("GET", f"/v1/customer-portal/downloadables/?limit={store.FILES_PAGE}&page=1"),
                ("GET", "/v1/benefits/b1"),
            ],
        )
        self.assertEqual(
            {version for _, _, version in self.arrivals},
            {store.POLAR_VERSION},
            "A Polar request went out without Polar-Version: send every one through "
            "store.Polar.call, which pins studio.json's store.polarVersion",
        )

    def test_the_pin_is_2026_10(self):
        self.assertEqual(
            store.POLAR_VERSION,
            "2026-10",
            "Polar's 2027-01 drops product_id and product_price_id when creating a checkout "
            "or checkout link. Move studio.json's store.polarVersion only with the website "
            "and release tooling read against that version's changelog.",
        )


class StoreEdgeAndCliTests(unittest.TestCase):
    def test_polar_guards_against_malformed_responses_uploads_and_benefits(self):
        non_dict = store.Polar("t", "sandbox", send=lambda method, url, headers, body: (200, {}, b"[]"))
        with self.assertRaisesRegex(RuntimeError, "unexpected JSON"):
            non_dict.call("GET", "/files/")

        with tempfile.TemporaryDirectory() as tmp:
            pkg = Path(tmp) / "A.pkg"
            pkg.write_bytes(b"installer-bytes")

            def flagged_send(method, url, headers, body):
                if method == "POST" and url.endswith("/files/"):
                    return (
                        201,
                        {},
                        json.dumps(
                            {
                                "id": "f1",
                                "upload": {
                                    "id": "u1",
                                    "path": "p1",
                                    "parts": [
                                        {
                                            "number": 1,
                                            "chunk_start": 0,
                                            "chunk_end": len(b"installer-bytes"),
                                            "url": "https://s3.invalid/part",
                                        }
                                    ],
                                },
                            }
                        ).encode(),
                    )
                if method == "PUT":
                    return 200, {"ETag": '"e1"'}, b""
                return (
                    200,
                    {},
                    json.dumps({"id": "f1", "is_uploaded": True, "flagged_malicious_at": "2026-12-01"}).encode(),
                )

            with self.assertRaisesRegex(RuntimeError, "did not accept"):
                store.Polar("t", "sandbox", send=flagged_send).upload(pkg)

        deleted_benefit = store.Polar(
            "t",
            "sandbox",
            send=lambda method, url, headers, body: (200, {}, json.dumps({"id": "b1", "is_deleted": True}).encode()),
        )
        with self.assertRaisesRegex(RuntimeError, "did not confirm active benefit"):
            deleted_benefit.downloadables("b1")

        wrong_type = store.Polar(
            "t",
            "sandbox",
            send=lambda method, url, headers, body: (
                200,
                {},
                json.dumps({"id": "b1", "is_deleted": False, "type": "custom"}).encode(),
            ),
        )
        with self.assertRaisesRegex(RuntimeError, "not downloadables"):
            wrong_type.downloadables("b1")

        bad_props = store.Polar(
            "t",
            "sandbox",
            send=lambda method, url, headers, body: (
                200,
                {},
                json.dumps(
                    {
                        "id": "b1",
                        "is_deleted": False,
                        "type": "downloadables",
                        "properties": {"files": "bad", "archived": {}},
                    }
                ).encode(),
            ),
        )
        with self.assertRaisesRegex(RuntimeError, "did not confirm files and archive status"):
            bad_props.downloadables("b1")

        self.assertIsNone(store.installer("Human-Being-Audio-All-Plugins-bad.pkg"))

    def test_attach_warns_when_polar_returns_different_order(self):
        state = {"files": ["f1"], "archived": {}}
        gets = 0

        def reordered_send(method, url, headers, body):
            nonlocal gets
            if method == "GET" and "/benefits/" in url:
                gets += 1
                files = ["f2", "f1"] if gets >= 2 else state["files"]
                return (
                    200,
                    {},
                    json.dumps(
                        {
                            "id": "b1",
                            "is_deleted": False,
                            "type": "downloadables",
                            "properties": {"files": files, "archived": {}},
                        }
                    ).encode(),
                )
            if method == "GET" and "/files/" in url:
                return (
                    200,
                    {},
                    json.dumps({"items": [{"id": "f1", "name": "a.txt"}, {"id": "f2", "name": "b.txt"}]}).encode(),
                )
            return 200, {}, b"{}"

        polar = store.Polar("t", "sandbox", send=reordered_send)
        err = io.StringIO()
        with redirect_stderr(err):
            polar.attach("b1", ["f2"], arrange=True)
        self.assertIn("::warning::Benefit b1 lists its files in another order", err.getvalue())

    def test_store_main_dispatches_commands(self):
        env = {
            "POLAR_ACCESS_TOKEN": "t",
            "POLAR_SERVER": "sandbox",
            "POLAR_BENEFITS": json.dumps({PAID: "b1", EDITION: "b2"}),
        }
        with (
            mock.patch.dict(os.environ, env),
            mock.patch.object(sys, "argv", ["store.py", "bundle-versions"]),
            mock.patch.object(store, "bundle_versions", return_value=["2026.12.2"]),
            redirect_stdout(io.StringIO()) as out,
        ):
            store.main()
        self.assertEqual(out.getvalue().strip(), "2026.12.2")

        with (
            mock.patch.dict(os.environ, env),
            mock.patch.object(sys, "argv", ["store.py", "open-edition", str(YEAR)]),
            mock.patch.object(store, "open_edition", return_value=["f1", "f2"]),
            redirect_stderr(io.StringIO()) as err,
        ):
            store.main()
        self.assertIn("2 installers", err.getvalue())

        with (
            mock.patch.dict(os.environ, env),
            mock.patch.object(sys, "argv", ["store.py", "credit", "buyer@example.com", "--dry-run"]),
            mock.patch.object(store, "issue_credit", return_value="CODE123"),
            redirect_stdout(io.StringIO()) as out,
        ):
            store.main()
        self.assertEqual(out.getvalue().strip(), "CODE123")


if __name__ == "__main__":
    unittest.main()
