import contextlib
import gzip
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import textwrap
import unittest
import urllib.error
from email.message import Message
from pathlib import Path
from unittest import mock

import payloads
import test_archive
import test_bundle

import archive
import release

HERE = Path(__file__).resolve().parent
WORKFLOWS = release.ROOT / ".github/workflows"
MACHINES = {
    "macos": "macos26 20261215.0569.1, node v26.15.1",
    "windows": "win25 20261213.340.1, node v26.15.1",
    "linux": "ubuntu26 20261214.36.1, node v26.15.1, packages " + "a" * 64,
}
RUN = 50644576626
IMAGES = {"macos": "macos-26", "windows": "windows-2025-vs2026", "linux": "ubuntu-26.04"}
STAGING = 7


def payload(slug, toolchain, content=b"plug-in"):
    """A payload as bundle.yml's payload job packs it, but the same bytes whatever the time."""
    out = io.BytesIO()
    with gzip.GzipFile(fileobj=out, mode="wb", mtime=0) as zipped, tarfile.open(fileobj=zipped, mode="w") as packed:
        files = {f"{slug}/LICENSE": b"licence", f"{slug}/VST3/x.vst3": content}
        if toolchain is not None:
            files[f"{slug}/toolchain"] = toolchain.encode() + b"\n"
        for name, data in files.items():
            member = tarfile.TarInfo(name)
            member.size = len(data)
            packed.addfile(member, io.BytesIO(data))
    return out.getvalue()


class FakeRun(test_archive.FakeGitHub):
    """The public repository, with the jobs of one workflow run and the notices each left on its check run."""

    def __init__(self):
        super().__init__(repository=archive.PUBLIC)
        self.jobs = []
        self.notes = {}
        self.attempt = 1

    def ran(self, name, *notes, conclusion="success"):
        """Records that job `name` ran in this attempt and left `notes`, as (title, message)."""
        number = 9000 + len(self.jobs)
        self.jobs.append(
            {
                "id": number,
                "name": name,
                "run_attempt": self.attempt,
                "started_at": f"2026-12-20T15:{len(self.jobs) // 60:02}:{len(self.jobs) % 60:02}Z",
                "conclusion": conclusion,
                "check_run_url": f"{archive.API}/repos/{self.repository}/check-runs/{number}",
            }
        )
        self.notes[number] = list(notes)

    def again(self, *names):
        """Runs jobs `names` again. As GitHub does, lists every other job in the new attempt too: under a new id, with
        the start it had and none of its notices."""
        before = [job for job in self.jobs if job["run_attempt"] == self.attempt]
        self.attempt += 1
        for job in before:
            if job["name"] not in names:
                number = 9000 + len(self.jobs)
                url = f"{archive.API}/repos/{self.repository}/check-runs/{number}"
                self.jobs.append(dict(job, id=number, run_attempt=self.attempt, check_run_url=url))
                self.notes[number] = []

    def __call__(self, method, url, headers, body):
        path, _, query = url.removeprefix(f"{archive.API}/repos/{self.repository}").partition("?")
        asked = {name: value for name, _, value in (part.partition("=") for part in query.split("&"))}
        run = re.fullmatch(r"/actions/runs/(\d+)/jobs", path)
        check = re.fullmatch(r"/check-runs/(\d+)/annotations", path)
        if method != "GET" or not (run or check):
            return super().__call__(method, url, headers, body)
        self.requests.append((method, url, headers, body))
        if check:
            due = {"path": ".github", "annotation_level": "notice", "title": "", "message": "Longer queue times."}
            found = [due, *(dict(due, title=title, message=text) for title, text in self.notes[int(check[1])])]
        elif path != f"/actions/runs/{RUN}/jobs":
            return 404, {}, b"{}"
        else:
            newest = [job for job in self.jobs if job["run_attempt"] == self.attempt]
            found = self.jobs if asked.get("filter") == "all" else newest
        page, size = int(asked["page"]), int(asked["per_page"])
        part = found[(page - 1) * size : page * size]
        return 200, {}, json.dumps(part if check else {"total_count": len(found), "jobs": part}).encode()


class Kept(test_bundle.Planned):
    """Two paid products, the private archive with a delivery in it, and each run's staging draft."""

    def setUp(self):
        super().setUp()
        self.manifest["products"] = self.manifest["products"][:2]
        self.first, self.second = (product["slug"] for product in self.manifest["products"])
        self.shelf = test_archive.FakeGitHub()
        self.shelf.add(test_archive.TAG, dict.fromkeys(test_archive.INSTALLERS, b"delivered"))
        self.shelf.add(f"aax/{self.first}/v1.0.0-{'c' * 40}", {"aax-macos.zip": b"signed"}, draft=True)
        self.others = json.dumps(self.shelf.releases, sort_keys=True)
        self.new_run()
        for target, name, value in (
            (payloads, "TRANSFERS", 1),
            (archive, "open_url", self.open_url),
        ):
            patcher = mock.patch.object(target, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def open_url(self, request):
        fake = self.shelf if f"/{archive.REPOSITORY}/" in request.full_url else self.public
        return fake.open_url(request)

    def new_run(self):
        """The next bundle's empty staging draft."""
        self.public = FakeRun()
        self.reused = {}
        self.public.add("bundle-staging/1", {}, id=STAGING, draft=True)
        self.seen = len(self.shelf.requests)

    def writes(self):
        """What this run changed in the archive, as (method, URL)."""
        return [(method, url) for method, url, *_ in self.shelf.requests[self.seen :] if method != "GET"]

    def clients(self):
        return (
            archive.GitHub("t", send=self.shelf),
            archive.GitHub("t", archive.PUBLIC, send=self.public),
        )

    def names(self):
        return [(p["slug"], platform) for p in self.manifest["products"] for platform in payloads.RUNNERS]

    def job(self, slug, platform):
        product = next(p for p in self.manifest["products"] if p["slug"] == slug)
        return f"{product['name']} {product['version']} on {IMAGES[platform]}"

    def stage(self, slug, platform, data):
        """Puts `data` in the draft as a payload, as any payload job can."""
        name = payloads.archive_name(slug, platform)
        self.public.releases["bundle-staging/1"]["assets"].pop(name, None)
        self.public.add("bundle-staging/1", {name: data})

    def note(self, slug, platform, data):
        """The notice a payload job leaves for the archive `data`."""
        return payloads.NOTICE, f"{payloads.archive_name(slug, platform)} {hashlib.sha256(data).hexdigest()}"

    def build(self, content=b"plug-in", machines=MACHINES, only=None):
        """What the payload jobs of every product, or of `only`, stage and report."""
        for slug, platform in only or self.names():
            data = payload(slug, machines[platform], content)
            self.stage(slug, platform, data)
            self.public.ran(self.job(slug, platform), self.note(slug, platform, data))

    def staged(self):
        assets = self.public.releases["bundle-staging/1"]["assets"]
        return {name: self.public.blobs[asset["id"]] for name, asset in assets.items()}

    def packed(self):
        """What the installer jobs say they packed."""
        found = {platform: {} for platform in payloads.RUNNERS}
        for name, data in self.staged().items():
            found[name.removesuffix(".tar.gz").rsplit("-", 1)[1]][name] = hashlib.sha256(data).hexdigest()
        return found

    def keep(self, packed=None):
        with contextlib.redirect_stderr(io.StringIO()) as err:
            entries = payloads.keep(self.manifest, packed or self.packed(), self.reused, *self.clients(), STAGING, RUN)
        self.said = err.getvalue()
        return entries

    def restore(self):
        with contextlib.redirect_stderr(io.StringIO()) as err:
            kept, outcome = payloads.restore(self.manifest, *self.clients(), STAGING)
        self.said, self.reused = err.getvalue(), kept
        self.assertEqual(
            sorted(name for name, data in self.staged().items()),
            sorted(payloads.archive_name(*pair) for pair, why in outcome.items() if not why),
            "exactly the payloads restore reports are staged",
        )
        return kept, outcome

    def shelved(self):
        return self.shelf.releases[payloads.SHELF]["assets"]

    def built(self, outcome):
        return sorted(pair for pair, why in outcome.items() if why)

    def filled(self):
        """A shelf the run before filled, and the next run's empty draft. Returns the bytes that run staged."""
        self.build()
        before = self.staged()
        self.keep()
        self.new_run()
        return before


class StoreTests(Kept):
    def test_a_payload_built_from_the_same_release_recipe_is_staged_again_byte_for_byte(self):
        before = self.filled()
        kept, outcome = self.restore()
        self.assertEqual(self.built(outcome), [])
        self.assertEqual(self.staged(), before)
        self.assertEqual(
            kept[f"{self.first}-macOS"],
            {
                "toolchain": MACHINES["macos"],
                "sha256": hashlib.sha256(before[f"{self.first}-macos.tar.gz"]).hexdigest(),
            },
        )
        self.assertEqual(
            sorted(kept), sorted(f"{slug}-{payloads.RUNNERS[platform]}" for slug, platform in self.names())
        )

    def test_with_nothing_kept_every_payload_is_built(self):
        kept, outcome = self.restore()
        self.assertEqual((kept, self.built(outcome)), ({}, sorted(self.names())))
        self.assertNotIn(payloads.SHELF, self.shelf.releases, "restore writes nothing to the archive")
        self.assertEqual(self.writes(), [])

    def test_a_product_whose_release_changed_is_built_and_the_others_are_not(self):
        for field, value, why in (
            ("source", "d" * 40, "its release record changed"),
            ("version", "9.9.9", "kept, now 9.9.9"),
            ("tag", "x/v9.0.0", "its release record changed"),
            ("plugins", [], "its release record changed"),
            ("aaxSource", "e" * 40, "its release record changed"),
        ):
            with self.subTest(field=field):
                self.filled()
                product = self.manifest["products"][0]
                with mock.patch.dict(product, {field: value}):
                    kept, outcome = self.restore()
                self.assertEqual(self.built(outcome), sorted((self.first, p) for p in payloads.RUNNERS))
                self.assertIn(why, outcome[self.first, "linux"])
                self.assertEqual(len(kept), 3)
                self.new_run()

    def test_another_recipe_has_every_payload_built(self):
        self.filled()
        with mock.patch.object(payloads, "recipe", return_value="another"):
            kept, outcome = self.restore()
        self.assertEqual((kept, self.built(outcome)), ({}, sorted(self.names())))

    def test_the_recipe_changes_with_each_file_that_builds_a_payload(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name in payloads.RECIPE:
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(release.ROOT / name, root / name)
            now = payloads.recipe()
            self.assertEqual(payloads.recipe(root), now)
            for name in payloads.RECIPE:
                with self.subTest(file=name):
                    text = (root / name).read_bytes()
                    (root / name).write_bytes(text + b"# another line\n")
                    self.assertNotEqual(payloads.recipe(root), now)
                    (root / name).write_bytes(text)

    def test_a_corrupted_or_missing_payload_is_built_and_the_others_are_staged(self):
        def corrupt(asset):
            self.shelf.blobs[asset["id"]] = b"other bytes"

        def lose(asset):
            del self.shelved()[asset["name"]]

        for damage in (corrupt, lose):
            with self.subTest(damage=damage.__name__):
                self.filled()
                damage(
                    next(
                        asset for name, asset in self.shelved().items() if name.startswith(f"{self.first}-9.0.0-macos")
                    )
                )
                kept, outcome = self.restore()
                self.assertEqual(self.built(outcome), [(self.first, "macos")])
                self.assertNotIn(f"{self.first}-macOS", kept)
                self.assertIn(f"::warning::{self.first}-macos.tar.gz is built again", self.said)
                # The next bundle that builds it puts the shelf right.
                self.build(b"rebuilt", only=[(self.first, "macos")])
                self.keep()
                self.new_run()
                self.assertEqual(self.built(self.restore()[1]), [])
                self.new_run()

    def test_a_payload_the_draft_does_not_hold_as_uploaded_is_built(self):
        self.filled()
        upload = archive.GitHub.upload

        def half(github, release_id, path):
            answer = upload(github, release_id, path)
            if path.name == f"{self.first}-linux.tar.gz":
                self.public.releases["bundle-staging/1"]["assets"][path.name]["state"] = "starter"
            return answer

        with mock.patch.object(archive.GitHub, "upload", half):
            kept, outcome = payloads.restore(self.manifest, *self.clients(), STAGING)
        self.assertEqual(self.built(outcome), [(self.first, "linux")])
        self.assertNotIn(f"{self.first}-Linux", kept)

    def test_an_index_that_is_gone_or_garbled_has_everything_built_and_the_next_bundle_starts_it_again(self):
        def lose():
            del self.shelved()[payloads.INDEX]

        def garble():
            self.shelf.blobs[self.shelved()[payloads.INDEX]["id"]] = b'[{"platform": "macos"}]'

        for damage in (lose, garble):
            with self.subTest(damage=damage.__name__):
                self.filled()
                damage()
                printed, said = self.main("restore", str(self.manifest_file()), "--draft", str(STAGING))
                self.assertEqual(printed, "{}\n", said)
                self.build(damage.__name__.encode())
                self.keep()
                self.new_run()
                self.assertEqual(self.built(self.restore()[1]), [])
                self.new_run()

    def manifest_file(self):
        path = Path(self.tmp.name, "bundle.json")
        path.write_text(json.dumps(self.manifest), encoding="utf-8")
        return path

    def main(self, *argv, tokens=True, send=None):
        out, err = io.StringIO(), io.StringIO()
        shelf, public = send or self.shelf, send or self.public
        real = archive.GitHub

        def github(token, repository=archive.REPOSITORY, variable="INSTALLER_ARCHIVE_TOKEN"):
            return real(token, repository, shelf if repository == archive.REPOSITORY else public, variable)

        secrets = {"INSTALLER_ARCHIVE_TOKEN": "t", "GH_TOKEN": "t"} if tokens else {}
        with (
            mock.patch.object(sys, "argv", ["payloads.py", *argv]),
            mock.patch.object(archive, "GitHub", github),
            mock.patch.dict(os.environ, secrets, clear=True),
            contextlib.redirect_stdout(out),
            contextlib.redirect_stderr(err),
        ):
            payloads.main()
        return out.getvalue(), err.getvalue()

    def test_an_archive_that_cannot_be_read_has_everything_built_and_stops_nothing(self):
        self.filled()
        manifest, summary = str(self.manifest_file()), Path(self.tmp.name, "summary")

        def unreachable(method, url, headers, body):
            raise urllib.error.URLError("no route\nto host")

        for name, options in (
            ("an error", {"send": lambda method, url, headers, body: (503, {}, b"unavailable")}),
            ("no network", {"send": unreachable}),
            ("no token", {"tokens": False}),
        ):
            with self.subTest(name):
                printed, said = self.main(
                    "restore", manifest, "--draft", str(STAGING), "--summary", str(summary), **options
                )
                self.assertEqual(printed, "{}\n")
                self.assertRegex(said, r"\A::warning::Every payload is built.*\n\Z")
                self.assertIn("Every payload is built", summary.read_text())
                printed, said = self.main(
                    "keep",
                    manifest,
                    "--draft",
                    str(STAGING),
                    "--packed",
                    "{}",
                    "--reused",
                    "",
                    "--run",
                    str(RUN),
                    **options,
                )
                self.assertRegex(said, r"\A::warning::The payloads of this bundle are not kept.*\n\Z")
        self.assertEqual(self.staged(), {})

    def test_restore_prints_one_line_for_github_output_and_a_table_for_the_summary(self):
        self.filled()
        summary = Path(self.tmp.name, "summary")
        self.manifest["products"][1]["source"] = "d" * 40
        printed, _ = self.main("restore", str(self.manifest_file()), "--draft", str(STAGING), "--summary", str(summary))
        self.assertEqual(printed.count("\n"), 1)
        self.assertEqual(len(json.loads(printed)), 3)
        text = summary.read_text()
        self.assertIn("3 of 6 payloads are staged", text)
        self.assertIn(f"| {self.manifest['products'][0]['name']} | staged | staged | staged |", text)
        self.assertIn(f"| {self.manifest['products'][1]['name']} | builds: its release record changed |", text)

    def test_only_the_bytes_the_installers_were_packed_from_are_kept(self):
        self.build()
        packed = self.packed()
        self.build(b"planted after the installer was packed", only=[(self.first, "windows")])
        entries = self.keep(packed)
        self.assertEqual(len(entries), 5)
        self.assertNotIn((self.first, "windows"), [(e["product"]["slug"], e["platform"]) for e in entries])
        self.assertIn(f"::warning::{self.first}-windows.tar.gz is not kept", self.said)
        kept = [self.shelf.blobs[asset["id"]] for asset in self.shelved().values()]
        self.assertNotIn(self.staged()[f"{self.first}-windows.tar.gz"], kept)

    def test_a_payload_that_names_no_toolchain_is_not_kept(self):
        for toolchain in (None, "", "x" * 2000, "two\nlines"):
            with self.subTest(toolchain=toolchain and toolchain[:10]):
                self.new_run()
                self.build(machines={**MACHINES, "linux": toolchain})
                entries = self.keep()
                self.assertEqual({entry["platform"] for entry in entries}, {"macos", "windows"})
                self.assertIn("does not say which toolchain built it", self.said)

    def test_a_new_build_replaces_the_old_one_and_nothing_else_in_the_archive(self):
        self.filled()
        old = {name: asset["id"] for name, asset in self.shelved().items()}
        self.build(b"newer", only=[(self.first, "macos")])
        self.build(only=[pair for pair in self.names() if pair != (self.first, "macos")])
        self.keep()
        gone = {name for name in old if name not in self.shelved()}
        self.assertEqual([name.rsplit("-", 1)[0] for name in gone], [f"{self.first}-9.0.0-macos"])
        self.assertEqual(len(self.shelved()), 7)
        deleted = {int(url.rsplit("/", 1)[1]) for method, url in self.writes() if method == "DELETE"}
        self.assertEqual(deleted, {old[name] for name in gone} | {old[payloads.INDEX]})
        others = {tag: record for tag, record in self.shelf.releases.items() if tag != payloads.SHELF}
        self.assertEqual(json.dumps(others, sort_keys=True), self.others, "deliveries and AAX payloads stay untouched")

    def test_a_bundle_that_built_nothing_changes_nothing(self):
        self.filled()
        self.restore()
        self.assertEqual(len(self.keep()), 6)
        self.assertEqual(self.writes(), [])

    def test_a_payload_is_there_before_the_index_names_it_and_after_it_stops(self):
        self.filled()
        self.build(b"newer")
        order = []

        def watch(method, url, headers, body):
            answer = test_archive.FakeGitHub.__call__(self.shelf, method, url, headers, body)
            if method != "GET":
                order.append((method, "index" if payloads.INDEX in url or url.endswith(f"/{index}") else "payload"))
            return answer

        index = self.shelved()[payloads.INDEX]["id"]
        clients = (archive.GitHub("t", send=watch), self.clients()[1])
        payloads.keep(self.manifest, self.packed(), {}, *clients, STAGING, RUN)
        self.assertEqual(
            order,
            [("POST", "payload")] * 6 + [("DELETE", "index"), ("POST", "index")] + [("DELETE", "payload")] * 6,
        )

    def test_a_bundle_cut_off_while_it_wrote_the_index_costs_one_build_and_no_more(self):
        self.filled()
        self.build(b"newer")
        upload = archive.GitHub.upload

        def cut_off(github, release_id, path):
            if path.name == payloads.INDEX:
                raise ConnectionResetError("cut off")
            return upload(github, release_id, path)

        with mock.patch.object(archive.GitHub, "upload", cut_off), self.assertRaises(ConnectionResetError):
            self.keep()
        packed = self.packed()
        self.assertEqual(len(self.shelved()), 12, "both builds, and no index")
        self.new_run()
        self.assertEqual(len(self.built(self.restore()[1])), 6)
        self.build(b"newer")
        self.assertEqual(self.packed().keys(), packed.keys())
        self.keep()
        self.assertEqual(len(self.shelved()), 7)

    def test_an_index_half_uploaded_is_replaced_by_the_next_bundle(self):
        # GitHub lists an upload that was cut off as a "starter" asset, and has no bytes to give for it.
        def refuse(request):
            if request.full_url.endswith(f"/assets/{index}"):
                raise urllib.error.HTTPError(request.full_url, 404, "Not Found", Message(), io.BytesIO(b"{}"))
            return self.open_url(request)

        self.filled()
        self.shelved()[payloads.INDEX]["state"] = "starter"
        index = self.shelved()[payloads.INDEX]["id"]
        with mock.patch.object(archive, "open_url", refuse):
            printed, said = self.main("restore", str(self.manifest_file()), "--draft", str(STAGING))
            self.assertEqual(printed, "{}\n", said)
            self.build(b"next")
            self.keep()
        self.assertEqual(self.shelved()[payloads.INDEX]["state"], "uploaded")
        self.new_run()
        self.assertEqual(self.built(self.restore()[1]), [])

    def test_another_editions_products_stay_until_the_catalogue_lets_them_go(self):
        self.filled()
        dropped = self.manifest["products"].pop(0)
        self.build(only=self.names())
        self.assertEqual(len(self.keep()), 6)
        left = {slug: settings for slug, settings in release.PRODUCTS.items() if slug != dropped["slug"]}
        with mock.patch.object(release, "PRODUCTS", left):
            self.assertEqual(len(self.keep()), 3)
        self.assertEqual(len(self.shelved()), 4)

    def test_the_shelf_is_a_draft_of_its_own(self):
        self.filled()
        self.assertTrue(self.shelf.releases[payloads.SHELF]["draft"])
        self.assertIsNone(archive.tag(payloads.SHELF))
        self.assertNotRegex(payloads.SHELF, "/", "no reader of the archive's deliveries takes it for one")

    def test_an_installer_packs_one_payload_for_each_product_and_nothing_else(self):
        folder = Path(self.tmp.name, "archives")
        folder.mkdir()
        for slug in (self.first, self.second):
            (folder / payloads.archive_name(slug, "macos")).write_bytes(slug.encode())
        found = payloads.packed(self.manifest, "macos", folder)
        self.assertEqual(found[f"{self.first}-macos.tar.gz"], hashlib.sha256(self.first.encode()).hexdigest())
        self.assertEqual(json.loads(self.main("packed", str(self.manifest_file()), "macos", str(folder))[0]), found)
        (folder / "planted-macos.tar.gz").write_bytes(b"")
        with self.assertRaisesRegex(ValueError, "Unexpected: planted-macos.tar.gz"):
            payloads.packed(self.manifest, "macos", folder)
        (folder / "planted-macos.tar.gz").unlink()
        (folder / f"{self.first}-macos.tar.gz").unlink()
        with self.assertRaisesRegex(ValueError, f"Missing: {self.first}-macos.tar.gz"):
            payloads.packed(self.manifest, "macos", folder)
        with self.assertRaises(SystemExit):
            self.main("packed", str(self.manifest_file()), "macos", str(folder))


class ProofTests(Kept):
    """Every payload job can write any file of the staging draft, so `keep` takes a payload only by the SHA-256 the job
    that made it gave."""

    def setUp(self):
        super().setUp()
        self.build()
        self.victim = (self.first, "macos")
        self.other = (self.second, "linux")
        self.good = self.staged()[payloads.archive_name(*self.victim)]
        self.planted = payload(self.first, MACHINES["macos"], b"planted")

    def notes(self, pair, *notes):
        """Replaces the notices the job that built `pair` left."""
        name = self.job(*pair)
        self.public.notes[max(job["id"] for job in self.public.jobs if job["name"] == name)] = list(notes)

    def assert_only_lost(self, *lost, why=""):
        """`keep` keeps every payload but `lost`, each named in a warning, and the shelf holds no planted byte."""
        entries = self.keep()
        kept = {(entry["product"]["slug"], entry["platform"]) for entry in entries}
        self.assertEqual(kept, set(self.names()) - set(lost))
        for pair in lost:
            self.assertRegex(self.said, rf"(?m)^::warning::{payloads.archive_name(*pair)} is not kept: .*{why}")
        self.assertEqual(self.said.count("::warning::"), len(lost), self.said)
        held = [self.shelf.blobs[asset["id"]] for asset in self.shelved().values()]
        self.assertNotIn(self.planted, held)
        self.assertEqual(self.good in held, self.victim not in lost)

    def test_a_payload_another_job_put_in_the_draft_is_not_kept(self):
        self.stage(*self.victim, self.planted)
        self.assert_only_lost(self.victim, why="the job that built it reported")

    def test_another_products_job_cannot_vouch_for_a_payload(self):
        self.stage(*self.victim, self.planted)
        mine = self.note(*self.other, self.staged()[payloads.archive_name(*self.other)])
        self.notes(self.other, mine, self.note(*self.victim, self.planted))
        self.assert_only_lost(self.victim, self.other)

    def test_another_products_job_cannot_stand_in_for_a_job_that_reported_nothing(self):
        self.stage(*self.victim, self.planted)
        self.notes(self.victim)
        self.notes(self.other, self.note(*self.victim, self.planted))
        self.assert_only_lost(self.victim, self.other)

    def test_a_payload_with_no_report_two_or_a_malformed_one_is_not_kept(self):
        title, message = self.note(*self.victim, self.good)
        name, sha256 = message.split()
        for case, notes in (
            ("none", []),
            ("two", [(title, message), self.note(*self.victim, self.planted)]),
            ("the same twice", [(title, message)] * 2),
            ("another title", [("SHA-256", message)]),
            ("another platform", [(title, f"{self.first}-linux.tar.gz {sha256}")]),
            ("another product", [(title, f"{self.second}-macos.tar.gz {sha256}")]),
            ("no name", [(title, sha256)]),
            ("cut short", [(title, message[:-1])]),
            ("upper case", [(title, f"{name} {sha256.upper()}")]),
            ("more after it", [(title, f"{message}\n{name} {sha256}")]),
            ("another SHA-256", [self.note(*self.victim, self.planted)]),
        ):
            with self.subTest(case):
                self.notes(self.victim, *notes)
                self.assert_only_lost(self.victim)

    def test_a_reused_payload_swapped_after_plan_staged_it_is_not_kept(self):
        self.keep()
        self.new_run()
        self.assertEqual(self.built(self.restore()[1]), [])
        # A payload job that reuses its payload builds nothing and reports nothing.
        for pair in self.names():
            self.public.ran(self.job(*pair))
        self.assertEqual(len(self.keep()), 6)
        self.assertEqual(self.writes(), [])
        self.stage(*self.victim, self.planted)
        self.assert_only_lost(self.victim, why="gave 0 SHA-256s")
        self.new_run()
        self.assertEqual(self.built(self.restore()[1]), [self.victim], "the next bundle builds it again")

    def test_a_reused_payload_built_again_on_another_toolchain_is_kept_by_its_report(self):
        self.keep()
        self.new_run()
        self.restore()
        for pair in self.names():
            if pair != self.victim:
                self.public.ran(self.job(*pair))
        newer = dict(MACHINES, macos="macos26 20261222.1, node v26.15.1")
        self.build(b"rebuilt", newer, only=[self.victim])
        entries = self.keep()
        self.assertEqual(self.said, "")
        self.assertEqual([e["toolchain"] for e in entries if e["toolchain"] == newer["macos"]], [newer["macos"]])
        self.assertEqual(len(entries), 6)

    def test_running_failed_jobs_again_leaves_the_jobs_that_passed_their_reports(self):
        self.public.again()
        self.assertEqual({len(self.public.notes[job["id"]]) for job in self.public.jobs[6:]}, {0})
        self.assert_only_lost()

    def test_a_job_that_ran_again_is_believed_only_by_its_newest_report(self):
        self.public.again(self.job(*self.victim))
        self.build(b"built again", only=[self.victim])
        self.public.again()
        self.good = self.staged()[payloads.archive_name(*self.victim)]
        self.assert_only_lost()
        # The first attempt's archive put back over the newest one.
        self.stage(*self.victim, payload(self.first, MACHINES["macos"]))
        self.planted = self.staged()[payloads.archive_name(*self.victim)]
        self.assert_only_lost(self.victim, why="the job that built it reported")

    def test_a_job_that_ran_again_without_a_report_is_not_believed_by_its_old_one(self):
        self.public.again(self.job(*self.victim))
        self.public.ran(self.job(*self.victim))
        self.assert_only_lost(self.victim, why="gave 0 SHA-256s")

    def test_a_payload_whose_job_is_missing_failed_or_doubled_is_not_kept(self):
        jobs, name = list(self.public.jobs), self.job(*self.victim)
        mine = next(job for job in jobs if job["name"] == name)
        rest = [job for job in jobs if job is not mine]
        for why, changed in (
            ("no job that built it", rest),
            ("ended as failure", [*rest, dict(mine, conclusion="failure")]),
            ("ended as None", [*rest, dict(mine, conclusion=None)]),
            ("two jobs that built it", [*jobs, mine]),
            ("two jobs that built it", [*jobs, dict(mine, name=name.replace("macos-26", "macos-27"))]),
            ("no job that built it", [*rest, dict(mine, name=f"Not {name}")]),
            ("no job that built it", [*rest, dict(mine, name=name.replace(" on ", "0 on "))]),
        ):
            with self.subTest(why):
                self.public.jobs = changed
                self.assert_only_lost(self.victim, why=why)

    def test_jobs_on_every_page_of_the_run_are_read(self):
        for _ in range(3):
            self.public.again()
        with mock.patch.object(payloads, "PAGE", 5):
            self.assert_only_lost()

    def test_notices_that_cannot_be_read_lose_their_payload_and_nothing_else(self):
        name = self.job(*self.victim)
        checked = f"/check-runs/{next(job['id'] for job in self.public.jobs if job['name'] == name)}/"

        def send(method, url, headers, body):
            return (502, {}, b"Server Error") if checked in url else self.public(method, url, headers, body)

        clients = (self.clients()[0], archive.GitHub("t", archive.PUBLIC, send=send))
        with mock.patch.object(self, "clients", return_value=clients):
            self.assert_only_lost(self.victim, why="returned 502")

    def test_jobs_that_cannot_be_read_leave_the_shelf_as_it_was(self):
        self.keep()
        self.new_run()
        self.build(b"newer")

        def send(method, url, headers, body):
            return (502, {}, b"Server Error") if "/actions/runs/" in url else self.public(method, url, headers, body)

        clients = (self.clients()[0], archive.GitHub("t", archive.PUBLIC, send=send))
        with mock.patch.object(self, "clients", return_value=clients), self.assertRaisesRegex(RuntimeError, "502"):
            self.keep()
        self.assertEqual(self.writes(), [])


SAME = "steps.kept.outputs.same != 'true'"
COMPARE = "Compare this runner with the one that built the staged payload"
REPORT = "Report the SHA-256 of the packed plug-ins"


def script(step):
    """A step's shell script, as its run: block holds it."""
    return textwrap.dedent(step[step.index("run: |\n") + len("run: |\n") :])


class WorkflowTests(unittest.TestCase):
    def setUp(self):
        self.text = (WORKFLOWS / "bundle.yml").read_text()
        self.jobs = test_archive.jobs(WORKFLOWS / "bundle.yml")

    def test_only_main_reads_or_writes_the_kept_payloads_and_never_a_job_that_runs_a_releases_build(self):
        message = (
            "The archive's token reads and writes the payloads that later bundles ship: only bundle.yml's plan and "
            "keep-payloads jobs, in the release environment that only main reaches, may hold it to run payloads.py"
        )
        for workflow in sorted(WORKFLOWS.glob("*.yml")):
            for name, job in test_archive.jobs(workflow).items():
                if re.search(r"payloads\.py (?:restore|keep) \"", job):
                    self.assertIn(
                        (workflow.name, name), {("bundle.yml", "plan"), ("bundle.yml", "keep-payloads")}, message
                    )
            if workflow.name != "bundle.yml":
                self.assertNotIn(payloads.SHELF, workflow.read_text(), message)
        for name in ("plan", "keep-payloads"):
            with self.subTest(job=name):
                header, body = self.jobs[name].split("\n    steps:\n", 1)
                self.assertIn("    environment: release\n", header + "\n", message)
                self.assertNotIn("secrets.", header, message)
                holding = [step for step in body.split("\n      - ") if "secrets." in step]
                self.assertEqual(len(holding), 1, "one step holds the token, and only to run payloads.py")
                self.assertEqual(re.findall(r"secrets\.(\w+)", holding[0]), ["INSTALLER_ARCHIVE_TOKEN"])
                self.assertIn("payloads.py", holding[0])
        self.assertIn('test "$GITHUB_REF" = refs/heads/main', self.jobs["plan"].split("id: restore")[0], message)
        for name in ("payload", "payload-macos"):
            self.assertNotRegex(self.jobs[name], r"secrets\.|\n    environment:|id-token", message)

    def test_a_kept_payload_has_nothing_built_or_staged_over_it(self):
        steps = test_bundle.steps("bundle.yml", "payload")
        names = list(steps)
        self.assertEqual(names[1], COMPARE)
        self.assertTrue(names[0].startswith("uses: actions/setup-node@"), "the comparison names the job's Node")
        for name in names[2:]:
            with self.subTest(step=name):
                self.assertRegex(
                    steps[name],
                    rf"(?m)^        if: {re.escape(SAME)}(?: && [^|]+)?$",
                    f"Skip each step of a payload job whose payload is kept: if: {SAME}",
                )

    def test_a_failed_comparison_or_restore_leaves_the_payload_to_be_built(self):
        restore = test_bundle.steps("bundle.yml", "plan")[
            "Stage the payloads earlier bundles built from these releases"
        ]
        compare = test_bundle.steps("bundle.yml", "payload")[COMPARE]
        keep = test_bundle.steps("bundle.yml", "keep-payloads")[
            "Keep the payloads the three installers were packed from"
        ]
        for step in (restore, compare, keep):
            self.assertRegex(step, r"(?m)^        continue-on-error: true$")
            self.assertRegex(step, r"(?m)^        timeout-minutes: \d+$")
        self.assertEqual(compare.count("fromJSON(needs.plan.outputs.kept || '{}')"), 2)
        self.assertRegex(restore, r"(?m)^        if: inputs\.nightly \|\| !inputs\.rebuild$")
        self.assertRegex(
            self.text, r"(?m)^      rebuild:\n        description: .*\n        type: boolean\n        default: false$"
        )

    def test_the_recipe_holds_every_file_a_payload_job_takes_from_main(self):
        for name in ("payload", "payload-macos"):
            taken = re.findall(r'(?:fetch |contents/)([\w./-]+)(?: "|\?ref=)\$GITHUB_SHA', self.jobs[name])
            if name == "payload":
                self.assertEqual(set(taken), {"cmake/apt-install.sh", "factory/release/toolchain.sh"})
            self.assertLessEqual(
                {*taken, ".github/workflows/bundle.yml"},
                set(payloads.RECIPE),
                "A payload job builds a release's tag. Anything it takes from main changes what it builds: name it in "
                "payloads.py's RECIPE",
            )
            self.assertNotRegex(self.jobs[name], r"uses: \./", "a local action would come from the tag, not from main")

    def test_payloads_are_kept_only_from_a_bundle_whose_three_installers_passed(self):
        header = self.jobs["keep-payloads"].split("\n    steps:\n")[0]
        self.assertIn("    needs: [plan, macos, windows, linux]\n", header)
        self.assertNotRegex(header, r"(?m)^    if:", "a condition could run it after a failed installer")
        self.assertIn("    needs: [plan, macos, windows, linux, keep-payloads]\n", self.jobs["deliver"])
        for platform in payloads.RUNNERS:
            with self.subTest(platform=platform):
                job = self.jobs[platform]
                self.assertIn("    outputs:\n      packed: ${{ steps.payloads.outputs.packed }}\n", job)
                self.assertRegex(job, rf"payloads\.py packed \"\S+/bundle\.json\" {platform} ")
                self.assertLess(job.index("gh release download"), job.index("payloads.py packed"))
                self.assertLess(job.index("payloads.py packed"), job.index("tar -xzf"))
                self.assertIn(f'"{platform}": ${{{{ needs.{platform}.outputs.packed }}}}', self.jobs["keep-payloads"])

    def test_the_payload_job_names_its_archive_and_toolchain_as_the_store_reads_them(self):
        stage = test_bundle.steps("bundle.yml", "payload")["Pack the plug-ins"]
        compare = test_bundle.steps("bundle.yml", "payload")[COMPARE]
        self.assertIn('archive="$temp/$PRODUCT-$platform.tar.gz"', stage)
        for platform, runner in payloads.RUNNERS.items():
            self.assertRegex(stage, rf"(?s) {runner}\)\n.*?platform={platform} ;;")
            self.assertRegex(compare, rf"(?m)^ +{runner}\) platform={platform}\b")
        self.assertIn(f'bash "$temp/toolchain.sh" > "$stage/{payloads.TOOLCHAIN}"', stage)
        self.assertLess(stage.index("toolchain.sh"), stage.index("tar -C"))
        self.assertEqual(compare.count("format('{0}-{1}', matrix.product.slug, runner.os)"), 2)

    def test_a_payload_job_reports_its_archive_before_any_other_job_can_have_it(self):
        steps = test_bundle.steps("bundle.yml", "payload")
        self.assertEqual(
            list(steps)[-3:], ["Pack the plug-ins", REPORT, "Stage the packed plug-ins in the private draft"]
        )
        self.assertEqual(sum("gh release upload" in step for step in steps.values()), 1)
        self.assertRegex(steps[REPORT], r"(?m)^        continue-on-error: true$", "a bundle needs no report")
        self.assertNotIn("GH_TOKEN", steps[REPORT])
        for name in ("payload", "payload-macos"):
            title = "${{ matrix.product.name }} ${{ matrix.product.version }} on ${{ matrix.os }}"
            self.assertIn(f"    name: {title}\n", self.jobs[name], "payloads.py finds a payload's job by this name")
        images = re.findall(r"(?m)^        os: \[(.*)\]$", self.jobs["payload"] + self.jobs["payload-macos"])
        labels = sorted(label for found in images for label in found.split(", "))
        self.assertEqual(len(labels), len(payloads.LABELS))
        for label, prefix in zip(labels, sorted(payloads.LABELS.values())):
            self.assertTrue(label.startswith(prefix), f"payloads.py's LABELS has no {label}")

    def test_no_job_can_write_a_check_run_and_only_keep_payloads_reads_them(self):
        found = {
            name: dict(re.findall(r"(?m)^      ([\w-]+): (\w+)$", permissions[1]))
            for name, job in self.jobs.items()
            if (permissions := re.search(r"(?m)^    permissions:\n((?:      .*\n)+)", job + "\n"))
        }
        self.assertEqual(found.keys(), self.jobs.keys(), "a job with no permissions of its own takes the workflow's")
        message = "a payload job that could write check runs could report another product's payload"
        for name in ("payload", "payload-macos"):
            self.assertEqual(found[name], {"contents": "write"}, message)
        self.assertEqual({name for name, scopes in found.items() if "checks" in scopes}, {"keep-payloads"}, message)
        self.assertEqual(found["keep-payloads"], {"actions": "read", "checks": "read", "contents": "write"})

    def test_the_windows_installer_names_each_file_it_packs(self):
        # test_manual.py runs the macOS and Ubuntu packagers over payloads that hold the toolchain file.
        text = (HERE / "windows-bundle.nsi").read_text(encoding="utf-8-sig")
        packed = re.findall(r'(?m)^ +File (?:/r )?"\$%PAYLOADS%\\\$\{_SLUG\}\\(.+)"$', text)
        self.assertGreaterEqual(len(packed), 5)
        for name in packed:
            self.assertRegex(name, r"^(?:(?:VST3|CLAP|Standalone)\\.+|LICENSE|\$\{_NAME\} manual\.html)$")


STUBS = {
    "gh": """#!/bin/bash
echo "$*" >>"$LOG"
[[ -z ${GH_FAILS:-} ]] || { echo '{"message": "Bad Gateway"}'; exit 1; }
case "$*" in
*"contents/factory/release/toolchain.sh?ref=main-sha "*) cat "$TOOLCHAIN_SH" ;;
*"contents/cmake/apt-install.sh?ref=main-sha "*) echo 'echo "installed $*" >>"$LOG"' ;;
*"contents/cmake/ubuntu-26.04-packages.txt?ref=tag-sha "*) printf 'clang-22\\nxvfb\\n' ;;
"release view bundle-staging/1 "*'select(.name == "cutline-'*) echo "$STAGED" ;;
*) echo "unexpected: $*" >&2; exit 1 ;;
esac
""",
    "node": "#!/bin/bash\necho v26.15.1\n",
    "cygpath": '#!/bin/bash\necho "$2"\n',
    "dpkg-query": "#!/bin/bash\necho 'ii  clang-22 amd64 1:22.1.2-1ubuntu1'\n",
    "sha256sum": "#!/bin/bash\nshasum -a 256\n",
}


@unittest.skipIf(sys.platform == "win32", "the step's script runs here against stand-ins under a POSIX bash")
class CompareTests(unittest.TestCase):
    """The payload jobs' comparison, run as the workflow holds it."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.work = Path(tmp.name)
        for name, text in STUBS.items():
            path = self.work / "bin" / name
            path.parent.mkdir(exist_ok=True)
            if name == "sha256sum" and shutil.which("sha256sum"):
                continue
            path.write_text(text, encoding="utf-8")
            path.chmod(0o755)
        self.script = self.work / "step.sh"
        self.script.write_text(script(test_bundle.steps("bundle.yml", "payload")[COMPARE]), encoding="utf-8")

    def env(self, runner, **extra):
        return {
            "PATH": f"{self.work / 'bin'}{os.pathsep}{os.environ['PATH']}",
            "LOG": str(self.work / "log"),
            "TOOLCHAIN_SH": str(HERE / "toolchain.sh"),
            "RUNNER_TEMP": str(self.work),
            "RUNNER_OS": runner,
            "ImageOS": "image",
            "ImageVersion": "20261215.1",
            "GITHUB_REPOSITORY": archive.PUBLIC,
            "GITHUB_SHA": "main-sha",
            "SOURCE": "tag-sha",
            "STAGING": "bundle-staging/1",
            "PRODUCT": "cutline",
            "GITHUB_OUTPUT": str(self.work / "output"),
            "TOOLCHAIN": "",
            "SHA256": "",
            "STAGED": "",
            **extra,
        }

    def toolchain(self, runner, **extra):
        done = subprocess.run(
            ["bash", str(HERE / "toolchain.sh")],
            env=self.env(runner, **extra),
            check=True,
            capture_output=True,
            text=True,
        )
        return done.stdout.strip()

    def compare(self, runner, **extra):
        """Whether the job keeps its payload, and what the step said."""
        for name in ("log", "output"):
            (self.work / name).write_text("")
        done = subprocess.run(
            ["bash", "--noprofile", "--norc", "-eo", "pipefail", str(self.script)],
            env=self.env(runner, **extra),
            check=False,
            capture_output=True,
            text=True,
        )
        return (self.work / "output").read_text() == "same=true\n", done.stdout + done.stderr, done.returncode

    def test_a_runner_with_the_same_toolchain_keeps_the_staged_payload(self):
        for runner in payloads.RUNNERS.values():
            with self.subTest(runner=runner):
                kept = {"TOOLCHAIN": self.toolchain(runner), "SHA256": "a" * 64, "STAGED": "sha256:" + "a" * 64}
                same, said, _ = self.compare(runner, **kept)
                self.assertTrue(same, said)
                log = (self.work / "log").read_text()
                self.assertEqual("installed clang-22 xvfb" in log, runner == "Linux", "packages first, on Ubuntu")

    def test_another_image_node_package_or_payload_has_it_built(self):
        for runner in payloads.RUNNERS.values():
            now = self.toolchain(runner)
            good = {"TOOLCHAIN": now, "SHA256": "a" * 64, "STAGED": "sha256:" + "a" * 64}
            for name, change in (
                ("image", {"ImageVersion": "20261222.1"}),
                ("system", {"ImageOS": "other"}),
                ("node", {"TOOLCHAIN": now.replace("v26.15.1", "v26.15.0")}),
                ("nothing kept", {"TOOLCHAIN": "", "SHA256": ""}),
                ("another payload staged", {"STAGED": "sha256:" + "b" * 64}),
                ("no payload staged", {"STAGED": ""}),
                ("no record of the payload", {"SHA256": "", "STAGED": ""}),
                ("no image", {"ImageVersion": ""}),
                ("GitHub not answering", {"GH_FAILS": "1"}),
            ):
                with self.subTest(runner=runner, change=name):
                    same, said, _ = self.compare(runner, **{**good, **change})
                    self.assertFalse(same, said)
        path = self.work / "bin/dpkg-query"
        kept = {"TOOLCHAIN": self.toolchain("Linux"), "SHA256": "a" * 64, "STAGED": "sha256:" + "a" * 64}
        path.write_text(STUBS["dpkg-query"].replace("22.1.2-1ubuntu1", "22.1.3-1ubuntu1"))
        self.assertFalse(self.compare("Linux", **kept)[0], "an upgraded package")

    def test_the_notice_a_job_prints_is_the_one_the_store_reads(self):
        step = script(test_bundle.steps("bundle.yml", "payload")[REPORT])
        product = {"slug": "cutline", "name": "Cutline", "version": "9.0.0"}
        for platform, runner in payloads.RUNNERS.items():
            with self.subTest(runner=runner):
                data = payload("cutline", MACHINES[platform])
                packed = self.work / payloads.archive_name("cutline", platform)
                packed.write_bytes(data)
                done = subprocess.run(
                    ["bash", "--noprofile", "--norc", "-eo", "pipefail", "-c", step],
                    env=self.env(runner, ARCHIVE=str(packed)),
                    check=True,
                    capture_output=True,
                    text=True,
                )
                notice = re.fullmatch(r"::notice title=([^:,]+)::(.+)\n", done.stdout)
                assert notice is not None, done.stdout
                public = FakeRun()
                public.ran(f"Cutline 9.0.0 on {IMAGES[platform]}", (notice[1], notice[2]))
                github = archive.GitHub("t", archive.PUBLIC, send=public)
                found = payloads.reported(github, payloads.jobs(github, RUN), product, platform)
                self.assertEqual(found, hashlib.sha256(data).hexdigest())

    def test_an_error_answer_never_takes_the_toolchain_scripts_place(self):
        self.assertNotEqual(self.compare("macOS", GH_FAILS="1")[2], 0)
        self.assertFalse((self.work / "toolchain.sh").exists())


if __name__ == "__main__":
    unittest.main()
