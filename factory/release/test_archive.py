import hashlib
import io
import json
import os
import re
import sys
import tempfile
import unittest
import urllib.error
import urllib.parse
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

from test_store import EDITION, FREE, PAID, YEAR, FakePolar

import archive
import bundle
import release
import released_names
import store

WORKFLOWS = release.ROOT / ".github/workflows"
KEEP = "factory/release/archive.py keep"
NAME = release.PRODUCTS[PAID]["name"].replace(" ", "-")
TAG = f"{PAID}/v1.2.3"
INSTALLERS = list(release.assets(f"{NAME}-1.2.3").values())
BUNDLE = list(release.assets(bundle.stem("2026.12.6", YEAR)).values())


def digest(data):
    return "sha256:" + hashlib.sha256(data).hexdigest()


class FakeGitHub:
    """Answers like GitHub's release and git ref endpoints for one repository. `releases` maps each tag to its id,
    assets by name, and whether it is a draft or immutable (which takes no new asset once published); `commits` maps
    each tag to its commit, and publishing a draft tags its target. An upload computes the asset's digest as GitHub
    does, and `blobs` holds each asset's bytes by id for open_url."""

    def __init__(self, releases=None, repository=archive.REPOSITORY, commits=None):
        self.releases = releases or {}
        self.repository = repository
        self.commits = commits or {}
        self.blobs = {}
        self.requests = []

    def add(self, tag, files, **fields):
        """A release of `tag` holding `files` ({name: bytes})."""
        record = self.releases.setdefault(tag, dict({"id": 100 + len(self.releases), "assets": {}}, **fields))
        for name, data in files.items():
            asset_id = 1_000_000 + len(self.blobs)
            record["assets"][name] = {
                "id": asset_id,
                "name": name,
                "size": len(data),
                "state": "uploaded",
                "digest": digest(data),
            }
            self.blobs[asset_id] = data
        return record

    def by_id(self, release_id):
        return next(r for r in self.releases.values() if r["id"] == release_id)

    def __call__(self, method, url, headers, body):
        if hasattr(body, "read"):
            body = body.read()
        self.requests.append((method, url, headers, body))
        parts = urllib.parse.urlsplit(url)
        query = urllib.parse.parse_qs(parts.query)
        if not parts.path.startswith(f"/repos/{self.repository}/"):
            return 404, {}, b"{}"
        path = parts.path.removeprefix(f"/repos/{self.repository}")
        if parts.netloc == "uploads.github.com":
            record = self.by_id(int(path.split("/")[2]))
            if record.get("immutable") and not record.get("draft"):
                return 422, {}, b'{"message": "Cannot upload assets to an immutable release."}'
            assets = record["assets"]
            name = query["name"][0]
            assert int(headers["Content-Length"]) == len(body), headers
            if name in assets:
                return 422, {}, b'{"message": "already_exists"}'
            assets[name] = {
                "id": 1000 + len(self.requests),
                "name": name,
                "size": len(body),
                "state": "uploaded",
                "digest": digest(body),
            }
            self.blobs[assets[name]["id"]] = body
            return 201, {}, json.dumps(assets[name]).encode()
        if method == "GET" and path == "/releases":
            listed = [self.shown(tag) for tag in self.releases]
            page, size = int(query["page"][0]), int(query["per_page"][0])
            return 200, {}, json.dumps(listed[(page - 1) * size : page * size]).encode()
        if method == "GET" and path.startswith("/releases/tags/"):
            name = urllib.parse.unquote(path.removeprefix("/releases/tags/"))
            found = self.releases.get(name)
            return (
                (200, {}, json.dumps(self.shown(name)).encode())
                if found and not found.get("draft")
                else (404, {}, b"{}")
            )
        if method == "GET" and path.startswith("/git/ref/tags/"):
            sha = self.commits.get(urllib.parse.unquote(path.removeprefix("/git/ref/tags/")))
            return (
                (200, {}, json.dumps({"object": {"type": "commit", "sha": sha}}).encode()) if sha else (404, {}, b"{}")
            )
        if method == "POST" and path == "/releases":
            payload = json.loads(body)
            if self.repository == archive.PUBLIC and payload.get("target_commitish", "main") != "main":
                # As GitHub answers a workflow's token that tags a commit whose workflow files are not main's.
                return 403, {}, b'{"message": "Resource not accessible by integration"}'
            release_id = max([r["id"] for r in self.releases.values()] + [0]) + 1
            self.releases[payload["tag_name"]] = {
                "id": release_id,
                "assets": {},
                "created": payload,
                "draft": payload.get("draft", False),
                "target": payload.get("target_commitish"),
            }
            return 201, {}, json.dumps(self.shown(payload["tag_name"])).encode()
        if method == "PATCH" and path.startswith("/releases/"):
            record = self.by_id(int(path.rsplit("/", 1)[1]))
            tag = next(t for t, r in self.releases.items() if r is record)
            record["published"] = json.loads(body)
            record["draft"] = record["published"]["draft"]
            if not record["draft"]:
                record["immutable"] = True
                record["prerelease"] = record["published"].get("prerelease", False)
                self.commits.setdefault(tag, record.get("target"))
            return 200, {}, json.dumps(self.shown(tag)).encode()
        if method == "GET" and path.endswith("/assets"):
            assets = list(self.by_id(int(path.split("/")[2]))["assets"].values())
            page, size = int(query["page"][0]), int(query["per_page"][0])
            return 200, {}, json.dumps(assets[(page - 1) * size : page * size]).encode()
        if method == "DELETE" and path.startswith("/releases/assets/"):
            asset_id = int(path.rsplit("/", 1)[1])
            for record in self.releases.values():
                record["assets"] = {n: a for n, a in record["assets"].items() if a["id"] != asset_id}
            return 204, {}, b""
        return 404, {}, b"{}"

    def shown(self, tag):
        record = self.releases[tag]
        return {
            "id": record["id"],
            "tag_name": tag,
            "draft": record.get("draft", False),
            "prerelease": record.get("prerelease", False),
            "immutable": record.get("immutable", False),
            "target_commitish": record.get("target", "main"),
        }

    def methods(self):
        return [(method, urllib.parse.urlsplit(url).netloc) for method, url, *_ in self.requests if method != "GET"]

    def open_url(self, request):
        """A release asset's download, which GitHub redirects to a signed address the token must never reach."""
        assert request.full_url.startswith(f"{archive.API}/repos/{self.repository}/releases/assets/"), request.full_url
        assert request.unredirected_hdrs["Authorization"] == "Bearer t"
        assert "Authorization" not in request.headers
        return io.BytesIO(self.blobs[int(request.full_url.rsplit("/", 1)[1])])


class TagTests(unittest.TestCase):
    def test_each_installer_belongs_in_the_release_its_name_gives(self):
        for name in INSTALLERS:
            self.assertEqual(archive.tag(name), TAG)
        for name in BUNDLE:
            self.assertEqual(archive.tag(name), f"all-plugins-{YEAR}/v2026.12.6")
        free = release.PRODUCTS[FREE]["name"].replace(" ", "-")
        for name in ("SHA256SUMS", "release.json", f"{NAME} - read me.txt", f"{free}-1.0.0.pkg"):
            self.assertIsNone(archive.tag(name), name)

    def test_each_archive_release_expects_its_three_installers(self):
        self.assertEqual(archive.installers(TAG), INSTALLERS)
        bundle_tag = archive.tag(BUNDLE[0])
        assert bundle_tag is not None
        self.assertEqual(archive.installers(bundle_tag), BUNDLE)

    def test_a_retired_products_installers_still_belong_in_its_releases(self):
        retired = list(release.assets("Gone-1.1.0").values())
        with mock.patch.object(release.catalog, "archive", return_value=GONE):
            for name in retired:
                self.assertEqual(archive.tag(name), "gone/v1.1.0")
            self.assertEqual(archive.installers("gone/v1.1.0"), retired)
            self.assertEqual(archive.release_tag(retired), "gone/v1.1.0")
            for name in ("Gone - read me.txt", "Gone-Link-1.1.0.pkg", "Gone-1.1.0.dmg"):
                self.assertIsNone(archive.tag(name), name)
        for name in retired:
            self.assertIsNone(archive.tag(name), name)

    def test_both_paths_write_a_bundles_sha256sums_alike(self):
        # The backfill keeps bundles bundle.yml already archived, so both must write the same bytes.
        text = (WORKFLOWS / "bundle.yml").read_text()
        command = re.search(r'sha256sum -- ((?:"\$\w+_FILE" ?)+)\) > "\$RUNNER_TEMP/SHA256SUMS"', text)
        self.assertIsNotNone(command, "bundle.yml writes SHA256SUMS from the installers named in platform order")
        assert command is not None
        names = re.findall(r'"\$(\w+)_FILE"', command[1])
        self.assertEqual([name.lower() for name in names], list(release.assets("x")))
        bundle_tag = archive.tag(BUNDLE[0])
        assert bundle_tag is not None
        self.assertEqual(archive.installers(bundle_tag), list(release.assets(bundle.stem("2026.12.6", YEAR)).values()))

    def test_the_backfill_accepts_the_former_repository_only_as_a_fallback(self):
        text = (WORKFLOWS / "archive-backfill.yml").read_text()
        current = text.index('gh attestation verify "$file" --repo "$GITHUB_REPOSITORY"')
        fallback = text.index('|| gh attestation verify "$file" --owner "${former%%/*}"')
        self.assertLess(current, fallback)
        self.assertIn('--signer-workflow "$former/.github/workflows/$signer"', text[fallback:])

    def test_the_backfill_tells_a_bundle_by_its_archive_tag(self):
        text = (WORKFLOWS / "archive-backfill.yml").read_text()
        pattern_match = re.search(r"(?m)^\s+([\w-]+\*)\) signer=bundle\.yml", text)
        assert pattern_match is not None
        pattern = pattern_match[1]
        bundle_tag = archive.tag(BUNDLE[0])
        installer_tag = archive.tag(INSTALLERS[0])
        assert bundle_tag is not None and installer_tag is not None
        self.assertTrue(bundle_tag.startswith(pattern.rstrip("*")))
        self.assertFalse(installer_tag.startswith(pattern.rstrip("*")))


class KeepTests(unittest.TestCase):
    def setUp(self):
        quiet = redirect_stderr(io.StringIO())  # enterContext needs Python 3.11; the macOS system Python is 3.9
        quiet.__enter__()
        self.addCleanup(quiet.__exit__, None, None, None)
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.files = []
        for index, name in enumerate([*INSTALLERS, "SHA256SUMS"]):
            path = Path(self.tmp.name) / name
            path.write_bytes(bytes([index + 1]) * (index + 5))
            self.files.append(path)

    def held(self, fake, tag=TAG):
        return {name: asset["digest"] for name, asset in fake.releases[tag]["assets"].items()}

    def expected(self):
        return {path.name: digest(path.read_bytes()) for path in self.files}

    def test_creates_the_tags_release_and_uploads_every_file(self):
        fake = FakeGitHub()
        self.assertEqual(archive.keep(self.files, archive.GitHub("t", send=fake), "Delivered by run 1."), TAG)
        self.assertEqual(self.held(fake), self.expected())
        self.assertEqual(fake.releases[TAG]["created"]["body"], "Delivered by run 1.")
        self.assertFalse(fake.releases[TAG]["created"]["draft"])

    def test_a_rerun_uploads_only_what_an_earlier_run_left_out(self):
        fake = FakeGitHub()
        github = archive.GitHub("t", send=fake)
        archive.keep(self.files[:1], github)
        fake.requests.clear()
        archive.keep(self.files, github)
        self.assertEqual(fake.methods(), [("POST", "uploads.github.com")] * (len(self.files) - 1))
        self.assertEqual(self.held(fake), self.expected())

    def test_a_different_file_under_an_archived_name_is_refused_and_never_replaced(self):
        fake = FakeGitHub()
        github = archive.GitHub("t", send=fake)
        archive.keep(self.files, github)
        before = self.held(fake)
        self.files[0].write_bytes(b"rebuilt with a new signature")
        fake.requests.clear()
        with self.assertRaisesRegex(RuntimeError, "already holds a different"):
            archive.keep(self.files, github)
        self.assertEqual(fake.methods(), [])
        self.assertEqual(self.held(fake), before)

    def test_a_refusal_comes_before_any_upload(self):
        fake = FakeGitHub()
        github = archive.GitHub("t", send=fake)
        archive.keep([self.files[0], self.files[-1]], github)
        self.files[-1].write_bytes(b"a SHA256SUMS listing other bytes")
        fake.requests.clear()
        with self.assertRaisesRegex(RuntimeError, "re-run its failed jobs"):
            archive.keep(self.files, github)
        self.assertEqual(fake.methods(), [])
        self.assertEqual(sorted(fake.releases[TAG]["assets"]), sorted([INSTALLERS[0], "SHA256SUMS"]))

    def test_a_half_uploaded_asset_is_replaced(self):
        fake = FakeGitHub(
            {
                TAG: {
                    "id": 1,
                    "assets": {
                        INSTALLERS[0]: {"id": 7, "name": INSTALLERS[0], "size": 0, "state": "starter", "digest": None}
                    },
                }
            }
        )
        archive.keep(self.files, archive.GitHub("t", send=fake))
        self.assertIn(("DELETE", "api.github.com"), fake.methods())
        self.assertEqual(self.held(fake), self.expected())

    def test_an_upload_github_does_not_confirm_byte_for_byte_fails(self):
        fake = FakeGitHub()

        def lossy(method, url, headers, body):
            if method == "POST" and "uploads.github.com" in url:
                body = body.read()[:-1]
                headers = dict(headers, **{"Content-Length": str(len(body))})
            return fake(method, url, headers, body)

        with self.assertRaisesRegex(RuntimeError, "does not hold"):
            archive.keep(self.files, archive.GitHub("t", send=lossy))

    def test_files_of_two_releases_or_of_none_are_refused(self):
        other = Path(self.tmp.name) / BUNDLE[0]
        other.write_bytes(b"bundle")
        fake = FakeGitHub()
        for files in ([*self.files, other], self.files[-1:]):
            with self.subTest(files=[path.name for path in files]):
                with self.assertRaises(ValueError):
                    archive.keep(files, archive.GitHub("t", send=fake))
        self.assertEqual(fake.requests, [])

    def test_a_missing_token_stops_before_anything_is_delivered(self):
        with self.assertRaisesRegex(ValueError, "INSTALLER_ARCHIVE_TOKEN"):
            archive.GitHub("")
        with self.assertRaisesRegex(ValueError, f"GH_TOKEN is not set: it is the token for {archive.PUBLIC}"):
            archive.GitHub(None, archive.PUBLIC, variable="GH_TOKEN")


class FakeStore(FakePolar):
    """FakePolar plus a customer session whose downloads are `offered` (file ids), served at
    https://s3.test/<id> with `content`'s bytes."""

    def __init__(self, offered=(), content=None, **kwargs):
        super().__init__(**kwargs)
        self.offered = list(offered)
        self.content = content or {}

    def __call__(self, method, url, headers, body):
        path = url.split("/v1", 1)[1]
        if method == "POST" and path == "/customer-sessions/":
            self.requests.append((method, url, headers, body))
            assert headers["Authorization"] == "Bearer polar_oat_test"
            return (
                201,
                {},
                json.dumps({"token": "polar_cst_test", "customer_id": json.loads(body)["customer_id"]}).encode(),
            )
        if method == "GET" and path.startswith("/customer-portal/downloadables/"):
            self.requests.append((method, url, headers, body))
            assert headers["Authorization"] == "Bearer polar_cst_test"
            query = urllib.parse.parse_qs(path.split("?", 1)[1])
            page, limit = int(query["page"][0]), int(query["limit"][0])
            items = [
                {
                    "id": "d-" + file_id,
                    "benefit_id": "b",
                    "file": {
                        "id": file_id,
                        "name": self.files[file_id]["name"],
                        "download": {
                            "url": "https://s3.test/" + file_id,
                            "headers": {},
                            "expires_at": "2026-12-05T00:00:00Z",
                        },
                    },
                }
                for file_id in self.offered
            ]
            return (
                200,
                {},
                json.dumps(
                    {
                        "items": items[(page - 1) * limit : page * limit],
                        "pagination": {"total_count": len(items), "max_page": max(1, -(-len(items) // limit))},
                    }
                ).encode(),
            )
        return super().__call__(method, url, headers, body)

    def open_url(self, request):
        assert "Authorization" not in request.headers
        return io.BytesIO(self.content[request.full_url.rsplit("/", 1)[1]])


class FetchTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.directory = Path(self.tmp.name)
        self.content, self.records = {}, {}
        for index, name in enumerate([*INSTALLERS, *BUNDLE, f"{NAME} - read me.txt"]):
            self.add(f"f{index}", name, f"{name} bytes".encode())
        self.mapping = {PAID: "benefit-product", EDITION: "benefit-edition"}
        self.benefits = {
            "benefit-product": ["f0", "f1", "f2", "f6"],
            "benefit-edition": ["f0", "f1", "f2", "f3", "f4", "f5"],
        }

    def add(self, file_id, name, data, **fields):
        self.content[file_id] = data
        self.records[file_id] = dict(
            {
                "name": name,
                "is_uploaded": True,
                "checksum_sha256_base64": None,
                "checksum_sha256_hex": hashlib.sha256(data).hexdigest(),
                "created_at": f"2026-12-05T0{len(self.records) % 10}:00:00Z",
                "flagged_malicious_at": None,
            },
            **fields,
        )

    def fetch(self, offered=None, archived=None):
        fake = FakeStore(
            offered=self.records if offered is None else offered,
            content=self.content,
            benefit_files=self.benefits,
            archived=archived,
            files=self.records,
        )
        with mock.patch.object(archive, "open_url", fake.open_url):
            return archive.fetch(
                "cus-1", self.directory, store.Polar("polar_oat_test", "production", send=fake), self.mapping
            )

    def test_downloads_every_installer_into_its_tags_folder_and_leaves_notes_out(self):
        old = store.FILES_PAGE
        store.FILES_PAGE = 2
        self.addCleanup(setattr, store, "FILES_PAGE", old)
        folders, problems = self.fetch()
        self.assertEqual(problems, [])
        self.assertEqual(sorted(folders), sorted([TAG, f"all-plugins-{YEAR}/v2026.12.6"]))
        self.assertEqual(sorted(path.name for path in folders[TAG].iterdir()), sorted([*INSTALLERS, "SHA256SUMS"]))
        self.assertEqual((folders[TAG] / INSTALLERS[0]).read_bytes(), self.content["f0"])
        self.assertEqual(sorted(path.name for path in self.directory.rglob("*.txt")), [])
        # The SHA256SUMS release.yml publishes for the same installers, byte for byte.
        with tempfile.TemporaryDirectory() as tmp:
            for name in INSTALLERS:
                (Path(tmp) / name).write_bytes((folders[TAG] / name).read_bytes())
            item: release.ProductItem = {
                **release.PRODUCTS[PAID],
                "slug": PAID,
                "version": "1.2.3",
                "tag": f"{PAID}/v1.2.3",
                "assets": release.assets(f"{NAME}-1.2.3"),
            }
            release.record(item, Path(tmp), "0" * 40)
            self.assertEqual((folders[TAG] / "SHA256SUMS").read_text(), (Path(tmp) / "SHA256SUMS").read_text())

    def test_copies_a_retired_products_installers_that_only_the_store_holds(self):
        retired = list(release.assets("Gone-1.1.0").values())
        for index, name in enumerate(retired):
            self.add(f"g{index}", name, f"{name} bytes".encode())
        self.benefits["benefit-edition"] += ["g0", "g1", "g2"]
        with mock.patch.object(release.catalog, "archive", return_value=GONE):
            folders, problems = self.fetch()
        self.assertEqual(problems, [])
        self.assertEqual(
            sorted(path.name for path in folders["gone/v1.1.0"].iterdir()), sorted([*retired, "SHA256SUMS"])
        )

    def test_reports_each_installer_it_could_not_copy_and_copies_the_rest(self):
        self.records["f1"]["flagged_malicious_at"] = "2026-12-05T10:00:00Z"
        self.records["f2"]["checksum_sha256_hex"] = "0" * 64
        self.add("f7", INSTALLERS[0], b"a second build")
        self.benefits["benefit-product"].append("f7")
        folders, problems = self.fetch(offered=[file_id for file_id in self.records if file_id != "f3"])
        self.assertEqual(len(problems), 4, problems)
        for file_id, reason in (
            ("f1", "malware scan"),
            ("f2", "not the checksum Polar records"),
            ("f3", "grant them the benefit"),
            ("f7", "shares its name"),
        ):
            self.assertTrue(any(file_id in line and reason in line for line in problems), (file_id, problems))
        self.assertEqual([path.name for path in folders[TAG].iterdir()], [INSTALLERS[0]])
        self.assertEqual((folders[TAG] / INSTALLERS[0]).read_bytes(), self.content["f0"])
        self.assertEqual(
            sorted(path.name for path in folders[f"all-plugins-{YEAR}/v2026.12.6"].iterdir()), sorted(BUNDLE[1:])
        )

    def test_a_failed_download_is_reported_and_the_rest_still_copied(self):
        fake = FakeStore(offered=self.records, content=self.content, benefit_files=self.benefits, files=self.records)

        def flaky(request):
            if request.full_url.endswith("/f4"):
                raise urllib.error.URLError("link expired")
            return fake.open_url(request)

        with mock.patch.object(archive, "open_url", flaky):
            folders, problems = archive.fetch(
                "cus-1", self.directory, store.Polar("polar_oat_test", "production", send=fake), self.mapping
            )
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("f4", problems[0])
        self.assertIn("SHA256SUMS", [path.name for path in folders[TAG].iterdir()])
        self.assertEqual(
            sorted(path.name for path in folders[f"all-plugins-{YEAR}/v2026.12.6"].iterdir()),
            sorted([BUNDLE[0], BUNDLE[2]]),
        )

    def test_skips_files_archived_in_every_benefit_when_omitted_from_portal(self):
        older = list(release.assets(f"{NAME}-1.0.0").values())
        older_ids = []
        for index, name in enumerate(older):
            file_id = f"old-{index}"
            self.add(file_id, name, f"{name} bytes".encode())
            self.benefits["benefit-product"].append(file_id)
            self.benefits["benefit-edition"].append(file_id)
            older_ids.append(file_id)
        archived = {
            "benefit-product": dict.fromkeys(older_ids, True),
            "benefit-edition": dict.fromkeys(older_ids, True),
        }
        active_offered = [file_id for file_id in self.records if file_id not in older_ids]
        err = io.StringIO()
        with redirect_stderr(err):
            folders, problems = self.fetch(offered=active_offered, archived=archived)
        self.assertEqual(problems, [])
        self.assertEqual(sorted(folders), sorted([TAG, f"all-plugins-{YEAR}/v2026.12.6"]))
        self.assertFalse((self.directory / f"{PAID}/v1.0.0").exists())
        self.assertIn("archived in Polar", err.getvalue())
        self.assertIn(f"Skipped {len(older_ids)} archived Polar file(s)", err.getvalue())

    def test_file_archived_in_one_benefit_but_active_in_another_still_requires_download(self):
        # f0 is archived in benefit-product, but still active in benefit-edition: customer must see it.
        archived = {"benefit-product": {"f0": True}, "benefit-edition": {}}
        folders, problems = self.fetch(
            offered=[file_id for file_id in self.records if file_id != "f0"],
            archived=archived,
        )
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("f0", problems[0])
        self.assertIn("grant them the benefit", problems[0])
        self.assertEqual(sorted(path.name for path in folders[TAG].iterdir()), sorted(INSTALLERS[1:]))

    def test_archived_missing_file_record_is_ignored_while_active_missing_record_is_reported(self):
        self.benefits["benefit-product"].extend(["ghost-archived", "ghost-active"])
        archived = {"benefit-product": {"ghost-archived": True}}
        folders, problems = self.fetch(archived=archived)
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("ghost-active", problems[0])
        self.assertNotIn("ghost-archived", problems[0])
        self.assertIn(TAG, folders)


def jobs(workflow):
    text = workflow.read_text()
    body = text[text.index("\njobs:\n") :]
    return {match[1]: match[2] for match in re.finditer(r"\n  ([\w-]+):\n(.*?)(?=\n  [\w-]+:\n|\Z)", body, re.S)}


GONE = {"gone": {"name": "Gone", "bundle": "com.humanbeingmusic.gone", "finalRelease": "gone/v1.1.0"}}
COMMITS = {"gone/v1.0.0": "a" * 40, "gone/v1.1.0": "b" * 40}


class FreeTests(unittest.TestCase):
    """A retired product, Gone, whose two releases' installers the private archive holds and whose immutable public
    releases hold their records alone, as every paid release's does once the store has its installers."""

    def setUp(self):
        quiet = redirect_stderr(io.StringIO())  # enterContext needs Python 3.11; the macOS system Python is 3.9
        quiet.__enter__()
        self.addCleanup(quiet.__exit__, None, None, None)
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.archived = FakeGitHub()
        self.public = FakeGitHub(repository=archive.PUBLIC, commits=dict(COMMITS))
        self.installers = {}
        for name, commit in COMMITS.items():
            version = name.rsplit("/v", 1)[1]
            files = {file: f"{file} as built".encode() for file in release.assets(f"Gone-{version}").values()}
            records = {
                "SHA256SUMS": "".join(
                    f"{hashlib.sha256(data).hexdigest()}  {file}\n" for file, data in files.items()
                ).encode(),
                "release.json": json.dumps({"product": "gone", "version": version, "source": commit}).encode(),
            }
            self.installers[name] = files
            self.archived.add(name, {**files, **records})
            self.public.add(name, records, immutable=True, target=commit)

    def free(self, name="gone/v1.1.0", archived=GONE):
        def open_url(request):
            fake = self.public if f"/repos/{archive.PUBLIC}/" in request.full_url else self.archived
            return fake.open_url(request)

        with (
            mock.patch.object(release.catalog, "archive", return_value=archived),
            mock.patch.object(archive, "open_url", open_url),
        ):
            return archive.free(
                name,
                archive.GitHub("t", send=self.archived),
                archive.GitHub("t", archive.PUBLIC, send=self.public),
                Path(self.tmp.name),
            )

    def held(self, tag):
        return {file: asset["digest"] for file, asset in self.public.releases[tag]["assets"].items()}

    def expected(self, name):
        original = self.public.releases[name]["assets"]
        return {
            **{file: digest(data) for file, data in self.installers[name].items()},
            **{file: original[file]["digest"] for file in ("SHA256SUMS", "release.json")},
        }

    def test_the_final_release_is_given_away_as_a_release_of_its_own_tagged_on_main(self):
        before = self.held("gone/v1.1.0")
        target, published, rows = self.free()
        self.assertEqual((target, published), ("archive/gone/v1.1.0", True))
        self.assertEqual(rows, [(file, "published") for file in sorted(self.expected("gone/v1.1.0"))])
        self.assertEqual(self.held(target), self.expected("gone/v1.1.0"))
        self.assertEqual(self.held("gone/v1.1.0"), before)
        record = self.public.releases[target]
        self.assertEqual(
            {key: record["created"].get(key) for key in ("target_commitish", "draft", "prerelease", "name")},
            {"target_commitish": None, "draft": True, "prerelease": False, "name": "Gone 1.1.0 (archived)"},
        )
        self.assertIn("Gone is retired: 1.1.0 is its final version", record["created"]["body"])
        self.assertIn("/releases/tag/gone/v1.1.0", record["created"]["body"])
        self.assertEqual(record["published"], {"draft": False, "prerelease": False, "make_latest": "false"})
        self.assertEqual(self.archived.methods(), [])
        self.public.requests.clear()
        self.assertEqual(self.free(), (target, False, [(file, "published earlier") for file, _ in rows]))
        self.assertEqual(self.public.methods(), [])

    def test_an_earlier_release_is_given_away_on_its_own_and_none_newer_than_the_final_one(self):
        target, _, _ = self.free("gone/v1.0.0")
        self.assertEqual(self.held(target), self.expected("gone/v1.0.0"))
        self.assertNotIn("archive/gone/v1.1.0", self.public.releases)
        self.assertIn("1.1.0 is its final version", self.public.releases[target]["created"]["body"])
        self.public.requests.clear()
        for name, message in (
            ("gone/v1.2.0", "newer than gone/v1.1.0"),
            (f"{PAID}/v1.2.3", "not a release of a product in studio.json's archive"),
            ("archive/gone/v1.1.0", "not a release of a product"),
            ("gone/v0.9.0", "has no published release gone/v0.9.0"),
        ):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, message):
                self.free(name)
        self.assertEqual(self.public.methods(), [])

    def test_a_draft_a_run_left_is_finished_and_a_different_file_on_it_refused(self):
        version_files = self.expected("gone/v1.1.0")
        pkg = "Gone-1.1.0.pkg"
        self.public.add("archive/gone/v1.1.0", {pkg: self.installers["gone/v1.1.0"][pkg]}, draft=True)
        target, published, rows = self.free()
        self.assertTrue(published)
        self.assertIn((pkg, "published, from an earlier run"), rows)
        self.assertEqual(self.held(target), version_files)
        self.assertEqual([method for method, _ in self.public.methods()].count("POST"), len(version_files) - 1)
        del self.public.releases[target]
        self.public.add(target, {pkg: b"something else"}, draft=True)
        self.public.requests.clear()
        with self.assertRaisesRegex(RuntimeError, "already holds a different Gone-1.1.0.pkg.*delete the draft"):
            self.free()
        self.assertNotIn(("PATCH", "api.github.com"), self.public.methods())

    def test_an_installer_still_on_its_public_release_is_taken_from_there(self):
        exe = "Gone-1.1.0-windows-x64.exe"
        self.public.add("gone/v1.1.0", {exe: self.installers["gone/v1.1.0"][exe]})
        del self.archived.releases["gone/v1.1.0"]["assets"][exe]
        target, _, _ = self.free()
        self.assertEqual(self.held(target), self.expected("gone/v1.1.0"))

    def test_an_installer_its_sha256sums_does_not_list_or_none_at_all_publishes_nothing(self):
        stored = self.archived.releases["gone/v1.1.0"]["assets"]
        self.archived.blobs[stored["Gone-1.1.0.pkg"]["id"]] = b"rebuilt"
        del stored["Gone-1.1.0-ubuntu-26.04-x86_64.tar.gz"]
        with self.assertRaisesRegex(
            RuntimeError,
            r"(?s)Nothing was published.*Gone-1\.1\.0\.pkg .*is not the one "
            r"its SHA256SUMS lists.*copy it into the archive",
        ):
            self.free()
        self.assertEqual(self.public.methods(), [])
        self.assertNotIn("archive/gone/v1.1.0", self.public.releases)

    def test_a_record_naming_another_commit_than_its_release_publishes_nothing(self):
        self.public.commits["gone/v1.1.0"] = "d" * 40
        with self.assertRaisesRegex(RuntimeError, "release.json names another source"):
            self.free()
        self.assertEqual(self.public.methods(), [])

    def test_the_summary_says_how_anyone_checks_each_installer(self):
        text = archive.summary(*self.free())
        for file in self.installers["gone/v1.1.0"]:
            self.assertIn(
                f"gh attestation verify {file} --repo {archive.PUBLIC} --signer-workflow "
                f"{archive.PUBLIC}/.github/workflows/release.yml",
                text,
            )
        self.assertNotIn("gh attestation verify SHA256SUMS", text)
        self.assertIn(f"gh release verify archive/gone/v1.1.0 --repo {archive.PUBLIC}", text)
        self.assertIn("| Gone-1.1.0.pkg | published |", text)

    def test_no_reader_of_release_tags_takes_a_free_release_for_a_product_release(self):
        free = archive.FREE_PREFIX + TAG
        self.assertIsNone(bundle.TAG.fullmatch(free))
        with self.assertRaises(ValueError):
            released_names.version(free)


class WorkflowTests(unittest.TestCase):
    def test_every_installer_a_job_deletes_after_a_store_delivery_was_archived_first(self):
        checked = set()
        for workflow in sorted(WORKFLOWS.glob("*.yml")):
            for job, text in jobs(workflow).items():
                deletes = [m.start() for m in re.finditer(r"gh release delete", text)]
                delivers = [m.start() for m in re.finditer(r"store\.py deliver", text)]
                if not deletes or not delivers:
                    continue
                checked.add((workflow.name, job))
                keep = text.find(KEEP)
                for delete in deletes:
                    with self.subTest(workflow=workflow.name, job=job, at=delete):
                        last = max((p for p in delivers if p < delete), default=None)
                        self.assertTrue(
                            last is not None and 0 <= keep < last,
                            "Before a job delivers installers to the store and deletes them from "
                            "GitHub, run factory/release/archive.py keep on them, so the store "
                            "never holds the only copy",
                        )
                step = next(block for block in re.split(r"\n      - ", text) if KEEP in block)
                line = next(line for line in step.splitlines() if KEEP in line)
                command = step[step.index(line) :].split("\n")
                command = command[: next(i for i, part in enumerate(command) if not part.endswith("\\")) + 1]
                with self.subTest(workflow=workflow.name, job=job, step="archive"):
                    message = (
                        "Let a failed copy stop the job: run `python3 factory/release/archive.py keep ...` as "
                        "a command of its own, with no if:, continue-on-error or || around it"
                    )
                    self.assertRegex(line, r"^\s*python3 factory/release/archive\.py keep ", message)
                    self.assertNotIn("||", "\n".join(command), message)
                    self.assertNotRegex(step[: step.index("run:")], r"(?m)^\s*(if|continue-on-error):", message)
                    self.assertNotIn("continue-on-error", text[: text.index("\n    steps:")], message)
                self.assertIn("INSTALLER_ARCHIVE_TOKEN: ${{ secrets.INSTALLER_ARCHIVE_TOKEN }}", text)
                self.assertIn("environment: release", text)
        self.assertIn(("bundle.yml", "deliver"), checked)

    def test_every_job_that_writes_the_archive_waits_in_the_store_queue(self):
        found = []
        for workflow in sorted(WORKFLOWS.glob("*.yml")):
            for job, text in jobs(workflow).items():
                if KEEP in text or "factory/release/publish.py" in text:
                    found.append((workflow.name, job))
                    header = text[: text.index("\n    steps:")]
                    with self.subTest(workflow=workflow.name, job=job):
                        self.assertIn(
                            "group: studio-polar-benefits",
                            header,
                            "A job that writes the installer archive waits in the queue of every job "
                            "that writes the store: concurrency: group: studio-polar-benefits, queue: max",
                        )
                        self.assertIn("queue: max", header)
        self.assertEqual(
            sorted(found), [("archive-backfill.yml", "backfill"), ("bundle.yml", "deliver"), ("publish.yml", "publish")]
        )

    def test_a_retirement_runs_on_main_by_dispatch_and_only_adds_files_to_public_releases(self):
        text = (WORKFLOWS / "retire.yml").read_text()
        trigger_match = re.search(r"(?ms)^on:\n(.*?)^\S", text)
        assert trigger_match is not None
        trigger = trigger_match[1]
        self.assertEqual(re.findall(r"(?m)^  (\w+):", trigger), ["workflow_dispatch"])
        self.assertIn('test "$GITHUB_REF" = refs/heads/main', text)
        self.assertIn("environment: release", text)
        self.assertRegex(text, r"(?m)^permissions:\n  contents: read\n")
        self.assertRegex(text, r"(?m)^    permissions:\n      contents: write\n    env:")
        self.assertIn("INSTALLER_ARCHIVE_TOKEN: ${{ secrets.INSTALLER_ARCHIVE_TOKEN }}", text)
        self.assertIn('python3 factory/release/archive.py free "$TAG"', text)
        self.assertNotRegex(text, r"store\.py|archive\.py keep|gh release (delete|edit|create)")
        # The inputs reach the shell through the environment alone, never pasted into a script.
        self.assertEqual(
            [line.strip() for line in text.splitlines() if "${{ inputs." in line][1:],
            ["PRODUCT: ${{ inputs.product }}", "TAG: ${{ inputs.tag }}"],
        )

    def test_the_backfill_runs_on_main_by_dispatch_and_copies_only_when_asked(self):
        text = (WORKFLOWS / "archive-backfill.yml").read_text()
        trigger_match = re.search(r"(?ms)^on:\n(.*?)^\S", text)
        assert trigger_match is not None
        trigger = trigger_match[1]
        self.assertEqual(re.findall(r"(?m)^  (\w+):", trigger), ["workflow_dispatch"])
        self.assertIn('test "$GITHUB_REF" = refs/heads/main', text)
        self.assertRegex(text, r"(?m)^      copy:\n(?:        .*\n)*?        default: false")
        self.assertIn("[[ $result == checked && $COPY == true ]]", text)
        self.assertNotRegex(text, r"store\.py|gh release (delete|upload|edit|create)")


class ArchiveEdgeAndCliTests(unittest.TestCase):
    def test_github_client_validates_payloads_paginates_and_dereferences_annotated_tags(self):
        with self.assertRaisesRegex(RuntimeError, "unexpected JSON"):
            archive._as_dict([], "test")
        with self.assertRaisesRegex(RuntimeError, "unexpected JSON"):
            archive._as_dict_list({}, "test")

        gh_err = archive.GitHub("t", send=lambda method, url, headers, body: (500, {}, b"boom"))
        with self.assertRaisesRegex(RuntimeError, "returned 500"):
            gh_err.call("GET", "/repos/o/r")

        fake = FakeGitHub()
        fake.add(f"{PAID}/v1.0.0", {INSTALLERS[0]: b"a", INSTALLERS[1]: b"b"})
        fake.add(f"{PAID}/v1.1.0", {INSTALLERS[0]: b"c"})
        gh = archive.GitHub("t", send=fake)
        with mock.patch.object(archive, "ASSETS_PAGE", 1):
            self.assertEqual(len(gh.releases()), 2)
            self.assertEqual(len(gh.assets(fake.releases[f"{PAID}/v1.0.0"]["id"])), 2)

        def annotated_send(method, url, headers, body):
            if "/git/ref/tags/" in url:
                return 200, {}, json.dumps({"object": {"type": "tag", "sha": "t" * 40}}).encode()
            if "/git/tags/" in url:
                return 200, {}, json.dumps({"object": {"type": "commit", "sha": "c" * 40}}).encode()
            return 404, {}, b"{}"

        self.assertEqual(archive.GitHub("t", send=annotated_send).commit(TAG), "c" * 40)

    def test_keep_rejects_duplicate_names_and_empty_files(self):
        gh = archive.GitHub("t", send=FakeGitHub())
        with tempfile.TemporaryDirectory() as tmp:
            d1, d2 = Path(tmp) / "a", Path(tmp) / "b"
            d1.mkdir()
            d2.mkdir()
            f1 = d1 / INSTALLERS[0]
            f2 = d2 / INSTALLERS[0]
            f1.write_bytes(b"data")
            f2.write_bytes(b"data")
            with self.assertRaisesRegex(ValueError, "Two files share a name"):
                archive.keep([f1, f2], gh)
            empty = d1 / INSTALLERS[1]
            empty.write_bytes(b"")
            with self.assertRaisesRegex(ValueError, "empty or too large"):
                archive.keep([empty], gh)

    def test_main_dispatches_keep_free_and_fetch(self):
        with tempfile.TemporaryDirectory() as tmp:
            pkg = Path(tmp) / INSTALLERS[0]
            pkg.write_bytes(b"pkg")
            with (
                mock.patch.object(sys, "argv", ["archive.py", "keep", "--notes", "hi", str(pkg)]),
                mock.patch.dict(os.environ, {"INSTALLER_ARCHIVE_TOKEN": "t"}),
                mock.patch.object(archive, "keep") as keep_mock,
            ):
                archive.main()
            keep_mock.assert_called_once()

            with (
                mock.patch.object(sys, "argv", ["archive.py", "free", TAG, tmp]),
                mock.patch.dict(os.environ, {"INSTALLER_ARCHIVE_TOKEN": "t", "GH_TOKEN": "g"}),
                mock.patch.object(
                    archive, "free", return_value=(archive.FREE_PREFIX + TAG, "a" * 40, [(INSTALLERS[0], "published")])
                ),
                redirect_stdout(io.StringIO()) as out,
            ):
                archive.main()
            self.assertIn(INSTALLERS[0], out.getvalue())

            with (
                mock.patch.object(sys, "argv", ["archive.py", "fetch", "--customer", "c1", tmp]),
                mock.patch.dict(
                    os.environ, {"POLAR_ACCESS_TOKEN": "t", "POLAR_SERVER": "sandbox", "POLAR_BENEFITS": "{}"}
                ),
                mock.patch.object(archive, "fetch", return_value=({TAG: Path(tmp)}, [])),
                redirect_stdout(io.StringIO()) as out,
            ):
                archive.main()
            self.assertIn(f"{TAG}\t{tmp}", out.getvalue())

            with (
                mock.patch.object(sys, "argv", ["archive.py", "fetch", "--customer", "c1", tmp]),
                mock.patch.dict(
                    os.environ, {"POLAR_ACCESS_TOKEN": "t", "POLAR_SERVER": "sandbox", "POLAR_BENEFITS": "{}"}
                ),
                mock.patch.object(archive, "fetch", return_value=({}, ["broken file"])),
                redirect_stderr(io.StringIO()) as err,
                self.assertRaises(SystemExit) as exited,
            ):
                archive.main()
            self.assertEqual(exited.exception.code, 1)
            self.assertIn("::error::broken file", err.getvalue())


if __name__ == "__main__":
    unittest.main()
