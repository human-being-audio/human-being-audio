"""Exercise the workflow's publication decision through the real clients, with all IO local."""

import io
import json
import subprocess
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

from test_archive import FakeGitHub
from test_store import EDITION, FREE, PAID, YEAR, FakePolar

import archive
import publish
import release
import store

SOURCE = "a" * 40
DESTINATIONS = {PAID: "single", EDITION: "edition", release.edition_key(YEAR + 1): "next"}
RECORDS = {"release.json", "SHA256SUMS"}


class PublicationTests(unittest.TestCase):
    def setUp(self):
        # The store open, as these releases were written for: test_a_hidden_paid_release_is_not_checked_on_the_site
        # covers the site hiding its paid products.
        listed = mock.patch.object(release.catalog, "paid_listed", return_value=True)
        listed.start()
        self.addCleanup(listed.stop)
        self.stage()
        self.private = FakeGitHub()
        self.polar = FakePolar()
        self.writes = []
        self.private_repo = True
        self.before = lambda operation: None
        self.attest = mock.Mock()
        for patch in (
            mock.patch.object(store.Polar, "_urlopen", self.request),
            mock.patch.object(archive, "open_url", self.download),
            mock.patch.object(subprocess, "run", self.attest),
        ):
            patch.start()
            self.addCleanup(patch.stop)

    def stage(self, slug=PAID, *, aax=False, workflow=None):
        self.public = FakeGitHub(repository=archive.PUBLIC)
        item = release.product(slug)
        if aax:
            item["formats"] = (*release.FORMATS, "AAX")
            item["aaxPayloads"] = {"macos": "d" * 64, "windows": "e" * 64}
        self.tag = item["tag"]
        self.env = {
            "TAG": self.tag,
            "ACTION": "publish",
            "GH_TOKEN": "t",
            "POLAR_SERVER": "production",
            "POLAR_ACCESS_TOKEN": "t",
            "POLAR_BENEFITS": json.dumps(DESTINATIONS),
            "INSTALLER_ARCHIVE_TOKEN": "t",
        }
        self.installers = list(item["assets"].values())
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name in self.installers:
                (root / name).write_bytes(name.encode())
            release.record(item, root, SOURCE, workflow)
            self.files = {path.name: path.read_bytes() for path in root.iterdir()}
        self.draft = self.public.add(self.tag, self.files, draft=True, target=SOURCE)

    def download(self, request):
        github = self.public if f"/repos/{archive.PUBLIC}/" in request.full_url else self.private
        return github.open_url(request)

    def request(self, method, url, headers, body):
        if url == f"{archive.API}/repos/{archive.REPOSITORY}":
            self.assertEqual(method, "GET")
            return 200, {}, json.dumps({"private": self.private_repo}).encode()
        if f"/repos/{archive.PUBLIC}/" in url:
            client, name = self.public, "draft"
        elif f"/repos/{archive.REPOSITORY}/" in url:
            client, name = self.private, "archive"
        else:
            client, name = self.polar, "store"
        operation = f"{name} {method}"
        if "/benefits/" in url:
            operation += " " + url.rsplit("/", 1)[1]
        self.before(operation)
        if method != "GET":
            self.writes.append(operation)
        return client(method, url, headers, body)

    def attempt(self, **overrides):
        with redirect_stderr(io.StringIO()), redirect_stdout(io.StringIO()):
            return publish.run(dict(self.env, **overrides))

    def assert_private(self):
        self.assertTrue(self.draft["draft"])
        self.assertEqual(set(self.draft["assets"]), set(self.files))
        self.assertFalse(self.public.methods())

    def test_settings_fail_before_writes(self):
        del self.env["POLAR_SERVER"]
        duplicate = "{" + json.dumps(PAID) + ': "other", ' + json.dumps(DESTINATIONS)[1:]
        for settings in (
            {},
            {"POLAR_SERVER": ""},
            {"POLAR_SERVER": "prodution"},
            {"POLAR_SERVER": "sandbox"},
            {"ACTION": "rehearse", "POLAR_SERVER": "production"},
            {"ACTION": "", "POLAR_SERVER": "production"},
            {"ACTION": "release", "POLAR_SERVER": "production"},
            {"POLAR_SERVER": "production", "POLAR_BENEFITS": "{}"},
            {"POLAR_SERVER": "production", "POLAR_BENEFITS": duplicate},
            {"POLAR_SERVER": "production", "POLAR_BENEFITS": json.dumps({PAID: "a", EDITION: "a"})},
            {"POLAR_SERVER": "production", "INSTALLER_ARCHIVE_TOKEN": ""},
        ):
            with self.subTest(settings=settings), self.assertRaises(ValueError):
                self.attempt(**settings)
        self.assertFalse(self.writes)
        self.assert_private()

    def test_rehearsal_succeeds_or_fails_privately(self):
        self.stop_at("store PATCH edition")
        self.env.update(ACTION="rehearse", POLAR_SERVER="sandbox", INSTALLER_ARCHIVE_TOKEN="")
        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            self.attempt()
        self.assert_private()
        self.assertFalse(self.attempt(), "A rehearsal must skip verification of public downloads")
        self.assertEqual(set(self.polar.benefits), set(DESTINATIONS.values()))
        self.assertEqual(len(self.polar.uploads), 3)
        self.assertTrue(
            all(url.startswith(store.APIS["sandbox"]) for method, url, *_ in self.polar.requests if method != "PUT")
        )
        self.assertFalse(self.private.requests)
        self.assert_private()

    def test_aax_manifest_can_be_rehearsed_without_changing_attested_bytes(self):
        self.stage(aax=True)
        self.env.update(ACTION="rehearse", POLAR_SERVER="sandbox")
        self.assertFalse(self.attempt())
        self.assert_private()
        asset = self.draft["assets"]["release.json"]
        self.assertEqual(self.public.blobs[asset["id"]], self.files["release.json"])

    def test_pinned_release_attests_all_files_on_main_and_keeps_the_original_tag(self):
        workflow = "d" * 40
        self.stage(aax=True, workflow=workflow)
        metadata = json.loads(self.files["release.json"])
        self.assertEqual(metadata["source"], SOURCE)
        self.assertEqual(metadata["workflowSource"], workflow)
        self.assertTrue(self.attempt())
        self.assertEqual(len(self.attest.call_args_list), 5)
        for args, _ in self.attest.call_args_list:
            self.assertEqual(args[0][-4:], ["--source-digest", workflow, "--source-ref", "refs/heads/main"])

    def test_pinned_release_rejects_retargeting_and_invalid_workflow_sha(self):
        self.stage(aax=True, workflow="d" * 40)
        with mock.patch.dict(self.draft, target="b" * 40), self.assertRaises(ValueError):
            self.attempt()
        metadata = json.loads(self.files["release.json"])
        for sha in ("main", SOURCE, None):
            self.public.add(self.tag, {"release.json": json.dumps(dict(metadata, workflowSource=sha)).encode()})
            with self.subTest(sha=sha), self.assertRaises(ValueError):
                self.attempt()
        self.assertFalse(self.writes)

    def test_product_and_draft_must_still_be_eligible(self):
        for patch in ({"tier": "free"}, {"tier": "unknown"}, {"stage": "experiment"}, {"stage": "development"}):
            with self.subTest(patch=patch), mock.patch.dict(release.PRODUCTS[PAID], patch):
                with self.assertRaises(ValueError):
                    self.attempt()
        with mock.patch.object(release.catalog, "archive", return_value={PAID: {"finalRelease": self.tag}}):
            with self.assertRaisesRegex(ValueError, "retired"):
                self.attempt()
        with mock.patch.object(release, "STORE_PLATFORMS", ()):
            with self.assertRaises(ValueError):
                self.attempt()
        for change in ({"draft": False}, {"target": "main"}, {"target": "b" * 40}):
            with mock.patch.dict(self.draft, change), self.assertRaises(ValueError):
                self.attempt()
        self.public.commits[self.tag] = "b" * 40
        with self.assertRaises(ValueError):
            self.attempt()
        self.assertFalse(self.writes)

    def test_requires_the_whole_attested_release(self):
        metadata = json.loads(self.files["release.json"])
        for patch in (
            {"product": FREE},
            {"version": "1.2.3.4"},
            {"downloads": {}},
            {"downloads": dict(metadata["downloads"], linux=metadata["downloads"]["macos"])},
        ):
            self.public.add(self.tag, {"release.json": json.dumps(dict(metadata, **patch)).encode()})
            with self.subTest(patch=patch), self.assertRaises(ValueError):
                self.attempt()
        for name in ("SHA256SUMS", self.installers[0], "extra.zip"):
            self.stage()
            self.public.add(self.tag, {name: b"unexpected"})
            with self.subTest(asset=name), self.assertRaises(ValueError):
                self.attempt()
        self.stage()
        self.attest.side_effect = subprocess.CalledProcessError(1, "gh")
        with self.assertRaises(subprocess.CalledProcessError):
            self.attempt()
        self.assertFalse(self.writes)
        self.assert_private()

    def test_every_file_is_attested_and_only_the_records_go_public(self):
        self.assertTrue(self.attempt())
        self.assertEqual(len(self.attest.call_args_list), 5)
        for args, kwargs in self.attest.call_args_list:
            (command,) = args
            self.assertIn(Path(command[3]).name, self.files)
            self.assertEqual(command[:3], ["gh", "attestation", "verify"])
            self.assertEqual(
                command[4:],
                [
                    "--repo",
                    archive.PUBLIC,
                    "--signer-workflow",
                    archive.PUBLIC + "/.github/workflows/release.yml",
                    "--source-digest",
                    SOURCE,
                ],
            )
            self.assertTrue(kwargs["check"])
        self.assertEqual(set(self.private.releases[self.tag]["assets"]), set(self.files))
        self.assertEqual(self.writes[-4:], ["draft DELETE"] * 3 + ["draft PATCH"])
        self.assertEqual(set(self.draft["assets"]), RECORDS)
        self.assertFalse(self.draft["draft"])

    def test_a_hidden_paid_release_is_delivered_but_not_checked_on_the_site(self):
        with mock.patch.object(release.catalog, "paid_listed", return_value=False):
            self.assertIs(self.attempt(), False)
        self.assertEqual(set(self.draft["assets"]), RECORDS)
        self.assertFalse(self.draft["draft"])

    def test_free_release_and_free_experiment_keep_installers(self):
        for patch, listed in (({}, True), ({"stage": "experiment"}, False)):
            with mock.patch.dict(release.PRODUCTS[FREE], patch):
                self.stage(FREE)
                del self.env["POLAR_SERVER"]
                self.assertIs(self.attempt(), listed)
                self.assertFalse(self.draft["draft"])
                self.assertEqual(set(self.draft["assets"]), set(self.files))
        self.assertEqual(self.writes, ["draft PATCH", "draft PATCH"])

    def stop_at(self, operation, after=0):
        def interrupt(current):
            nonlocal after
            if current == operation:
                if after == 0:
                    self.before = lambda operation: None
                    raise RuntimeError("interrupted")
                after -= 1

        self.before = interrupt

    def test_replays_an_interruption_at_each_boundary_without_duplicate_delivery(self):
        for operation, count in (
            ("store POST", 0),
            ("store PATCH edition", 0),
            ("draft DELETE", 1),
            ("draft PATCH", 0),
        ):
            with self.subTest(operation=operation):
                self.stage()
                self.private, self.polar = FakeGitHub(), FakePolar()
                self.stop_at(operation, count)
                with self.assertRaisesRegex(RuntimeError, "interrupted"):
                    self.attempt()
                self.assertTrue(self.draft["draft"])
                self.assertEqual(set(self.private.releases[self.tag]["assets"]), set(self.files))
                self.polar.requests.clear()
                self.attest.reset_mock()
                self.assertTrue(self.attempt())
                self.assertEqual(self.attest.call_count, 5)
                self.assertEqual(len(self.polar.uploads), 3)
                self.assertEqual(set(self.draft["assets"]), RECORDS)
                for target in DESTINATIONS.values():
                    self.assertEqual(len(self.polar.benefit_files[target]), 3)
                    self.assertTrue(
                        any(
                            method == "GET" and url.endswith("/benefits/" + target)
                            for method, url, *_ in self.polar.requests
                        )
                    )

    def test_a_lost_answer_to_the_last_request_is_finished_by_the_next_run(self):
        for slug, kept in ((PAID, RECORDS), (FREE, None)):
            with self.subTest(slug=slug):
                self.stage(slug)
                self.private, self.polar = FakeGitHub(), FakePolar()
                send, lost = self.request, []

                def lose(method, url, headers, body, send=send, lost=lost):
                    answer = send(method, url, headers, body)
                    if method == "PATCH" and f"/repos/{archive.PUBLIC}/releases/" in url and not lost:
                        lost.append(url)
                        raise ConnectionResetError("GitHub applied it, and the connection closed")
                    return answer

                with mock.patch.object(store.Polar, "_urlopen", staticmethod(lose)):
                    with self.assertRaises(ConnectionResetError):
                        self.attempt()
                    self.assertFalse(self.draft["draft"], "public, though the run failed")
                    self.writes.clear()
                    self.assertTrue(self.attempt(), "the next run hands over to the check of the live downloads")
                self.assertFalse(self.writes)
                self.assertEqual(set(self.draft["assets"]), kept or set(self.files))

    def test_a_public_release_is_finished_only_as_this_job_leaves_one(self):
        self.assertTrue(self.attempt())
        self.writes.clear()
        with self.assertRaises(ValueError):
            self.attempt(ACTION="rehearse", POLAR_SERVER="sandbox")
        for change in ({"target": "b" * 40}, {"prerelease": True}):
            with self.subTest(change=change), mock.patch.dict(self.draft, change), self.assertRaises(ValueError):
                self.attempt()
        self.polar.archived["single"][self.polar.benefit_files["single"][0]] = True
        with self.assertRaisesRegex(RuntimeError, "single"):
            self.attempt()
        self.assertFalse(self.writes)

    def test_missing_installer_needs_a_complete_private_copy(self):
        del self.draft["assets"][self.installers[0]]
        with self.assertRaisesRegex(RuntimeError, "archive"):
            self.attempt()
        self.assertFalse(self.writes)

    def test_archive_must_stay_private_and_complete(self):
        self.private_repo = False
        with self.assertRaisesRegex(RuntimeError, "private"):
            self.attempt()
        self.assertFalse(self.writes)
        self.private_repo = True

        def lose_copy(operation):
            if operation == "store PATCH next":
                del self.private.releases[self.tag]["assets"][self.installers[1]]

        self.before = lose_copy
        with self.assertRaisesRegex(RuntimeError, "archive"):
            self.attempt()
        self.assert_private()

    def test_readback_is_required_before_removing_any_installer(self):
        def archive_file(operation):
            if operation == "store PATCH next":
                self.polar.archived["single"]["file-1"] = True

        self.before = archive_file
        with self.assertRaisesRegex(RuntimeError, "single"):
            self.attempt()
        self.assert_private()

    def test_incomplete_readback_stops_before_removal(self):
        def corrupt(operation):
            if operation == "store PATCH next":
                if field == "archived":
                    self.polar.archived["single"] = value
                else:
                    del self.polar.files["file-1"][field]

        self.before = corrupt
        for field, value in (
            ("flagged_malicious_at", None),
            ("service", None),
            ("archived", None),
            ("archived", {"file-1": 0}),
        ):
            self.private, self.polar = FakeGitHub(), FakePolar()
            with self.subTest(field=field, value=value), self.assertRaisesRegex(RuntimeError, "single"):
                self.attempt()
            self.assert_private()

    def test_zero_remaining_installers_still_requires_current_proof(self):
        self.stop_at("draft PATCH")
        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            self.attempt()
        self.assertEqual(set(self.draft["assets"]), RECORDS)
        self.writes.clear()
        for patch in (
            {"name": "wrong.pkg"},
            {"size": 999},
            {"is_uploaded": False},
            {"flagged_malicious_at": "now"},
            {"checksum_sha256_base64": "wrong"},
            {"checksum_sha256_hex": "0" * 64},
            {"checksum_sha256_base64": None},
        ):
            with self.subTest(patch=patch), mock.patch.dict(self.polar.files["file-1"], patch):
                with self.assertRaisesRegex(RuntimeError, "single"):
                    self.attempt()
        self.polar.files["note"] = {"name": "Read me.txt"}
        for target in DESTINATIONS.values():
            with (
                mock.patch.dict(self.polar.benefit_files, {target: ["note"]}),
                self.assertRaisesRegex(RuntimeError, target),
            ):
                self.attempt()
        self.stop_at("store GET next")
        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            self.attempt()
        del self.private.releases[self.tag]["assets"][self.installers[2]]
        with self.assertRaisesRegex(RuntimeError, "archive"):
            self.attempt()
        self.assertFalse(self.writes)
        self.assertTrue(self.draft["draft"])

    def test_relist_after_removal_rejects_an_unexpected_file(self):
        def add_after_deletion(operation):
            if operation == "draft GET" and set(self.draft["assets"]) == RECORDS:
                self.public.add(self.tag, {"surprise.pkg": b"private"})

        self.before = add_after_deletion
        with self.assertRaises(ValueError):
            self.attempt()
        self.assertTrue(self.draft["draft"])

    def test_verification_guards_catch_mid_run_tampering_and_incomplete_responses(self):
        gh = archive.GitHub("t", archive.PUBLIC, send=self.public, variable="GH_TOKEN")
        with self.assertRaisesRegex(ValueError, "changed during verification"):
            publish.check_assets(gh, self.tag, publish._Candidate(999999, SOURCE, public=False), {})

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            digests = {}
            for name, content in self.files.items():
                p = root / name
                p.write_bytes(content)
                digests[p] = b"\x00" * 32
            unchanged = publish.candidate(gh, self.tag)
            with self.assertRaisesRegex(ValueError, "changed during verification. Check "):
                publish.check_assets(gh, self.tag, unchanged, digests)

            with (
                mock.patch.object(archive, "same", return_value=False),
                self.assertRaisesRegex(ValueError, "Check the size and SHA-256"),
            ):
                publish.verify(release.product(PAID), SOURCE, root, gh, self.draft["assets"], None)

        missing_record = FakePolar(benefit_files={"single": ["ghost-id"]}, files={})
        with self.assertRaisesRegex(RuntimeError, "did not return every file"):
            publish.verify_delivery(store.Polar("t", "production", send=missing_record), ["single"], {})

        with self.assertRaisesRegex(ValueError, "POLAR_BENEFITS to a JSON object"):
            self.attempt(POLAR_BENEFITS="[]")

        def keep_draft_true(method, url, headers, body):
            status, hdrs, data = self.request(method, url, headers, body)
            if method == "PATCH" and f"/repos/{archive.PUBLIC}/releases/" in url:
                payload = json.loads(data)
                payload["draft"] = True
                return status, hdrs, json.dumps(payload).encode()
            return status, hdrs, data

        with (
            mock.patch.object(store.Polar, "_urlopen", staticmethod(keep_draft_true)),
            self.assertRaisesRegex(RuntimeError, "did not publish"),
        ):
            self.attempt()
