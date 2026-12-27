"""Every name a release shipped still loads: a choice label its presets and sessions saved, a factory preset a session
names, a favourite's "Category/Name". A renamed one maps through products/<slug>/core/include/<ns>/renamed.h, whose
tables the products' own tests prove they read. The names are the fixtures' and, read from git, those of every
release tag newer than a product's fixture. A parameter added since a release also leaves the released ones where an
Audio Unit host lists them."""

from __future__ import annotations

import io
import json
import os
import re
import subprocess
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

import released_names

ROOT = released_names.ROOT
_TABLE = re.compile(r"\b(kRenamed\w+)\s*\{\s*\{(.*?)\}\s*\};", re.S)
_RETIRED = re.compile(r"\bkRetiredParams\s*\{(.*?)\}\s*;", re.S)
_STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')
_PAIR = re.compile(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\}')
_ESCAPE = re.compile(r"\\u([0-9a-fA-F]{4})|\\(.)")
_HOW = (
    "Keep the old name loading: add {old, new} to kRenamedLabels, kRenamedPresets or kRenamedFavourites "
    '("Category/Name") in products/<slug>/core/include/<ns>/renamed.h, read by the product\'s parser, session '
    "and favourites, with a product test that loads the old name. To retire a parameter on purpose, name its key in "
    "kRetiredParams there, with a product test that a preset and a session holding it load every other value"
)


def _unescape(literal: str) -> str:
    return _ESCAPE.sub(lambda m: chr(int(m.group(1), 16)) if m.group(1) else m.group(2), literal)


def renamed_tables(slug: str, root: Path = ROOT) -> dict[str, dict[str, str]]:
    tables: dict[str, dict[str, str]] = {}
    for header in (root / "products" / slug / "core/include").glob("*/renamed.h"):
        for name, body in _TABLE.findall(header.read_text(encoding="utf-8")):
            tables[name] = {_unescape(was): _unescape(now) for was, now in _PAIR.findall(body)}
    return tables


def retired_params(slug: str, root: Path = ROOT) -> list[str]:
    """The keys of the parameters the product took out on purpose."""
    return [
        _unescape(key)
        for header in sorted((root / "products" / slug / "core/include").glob("*/renamed.h"))
        for body in _RETIRED.findall(header.read_text(encoding="utf-8"))
        for key in _STRING.findall(body)
    ]


def misretired(slug: str, root: Path = ROOT, fixtures: Path = released_names.FIXTURES) -> list[str]:
    """What is wrong with the product's kRetiredParams: a key its table still has, or one no release shipped as a
    choice. The second is not judged where neither a fixture nor a release tag is here to read."""
    retired = retired_params(slug, root)
    if not retired:
        return []
    parameters = json.loads((root / "products" / slug / "docs/parameters.json").read_text(encoding="utf-8"))
    present = {p["id"] for p in parameters["parameters"]}
    problems = [
        f"{slug}: kRetiredParams names {key!r}, which the product still has" for key in retired if key in present
    ]
    pinned = released_names.load(slug, fixtures)
    releases = [pinned] if pinned else []
    releases += released_names.shipped(released_names.release_tags(root).get(slug, []), root).values()
    if releases:
        known = {key for release in releases for key in release["choices"]}
        problems += [
            f"{slug}: kRetiredParams names {key!r}, which no release shipped as a choice"
            for key in retired
            if key not in known
        ]
    return problems


def unloadable(slug: str, released: dict, root: Path = ROOT) -> list[str]:
    return unloadable_of_each(slug, [released], root)[0]


def unloadable_of_each(slug: str, releases: list[dict], root: Path = ROOT) -> list[list[str]]:
    """The names of each release that no longer load. The product as it stands is read once for them all."""
    tables = renamed_tables(slug, root)
    retired = retired_params(slug, root)
    params = tables.get("kRenamedParams", {})
    labels = tables.get("kRenamedLabels", {})
    presets = tables.get("kRenamedPresets", {})
    favourites = tables.get("kRenamedFavourites", {})
    product = root / "products" / slug
    parameters = json.loads((product / "docs/parameters.json").read_text(encoding="utf-8"))
    choices = {p["id"]: p.get("choices") for p in parameters["parameters"]}
    bank = [json.loads(path.read_text(encoding="utf-8")) for path in (product / "presets").glob("*.json")]
    names = {preset["name"] for preset in bank}
    keys = {f"{preset.get('category', '')}/{preset['name']}" for preset in bank}
    found: list[list[str]] = []
    for released in releases:
        problems: list[str] = []
        for key, olds in released["choices"].items():
            now = choices.get(params.get(key, key))
            if not now:
                if key not in retired:
                    problems.append(f"{slug}: {key} is no longer a choice")
                continue
            problems += [f"{slug}: {key} label {label!r}" for label in olds if labels.get(label, label) not in now]
        for preset in released["presets"]:
            key = f"{preset['category']}/{preset['name']}"
            if presets.get(preset["name"], preset["name"]) not in names:
                problems.append(f"{slug}: preset {preset['name']!r}")
            if favourites.get(key, key) not in keys:
                problems.append(f"{slug}: favourite {key!r}")
        found.append(problems)
    return found


def unloadable_since_fixtures(root: Path = ROOT, fixtures: Path = released_names.FIXTURES) -> tuple[list[str], int]:
    """The names no longer loading that a release newer than its product's fixture shipped, and how many products
    have release tags here."""
    tags = released_names.release_tags(root)
    newer = {
        slug: released_names.unpinned(released_names.load(slug, fixtures), found)
        for slug, found in tags.items()
        if (root / "products" / slug / "docs/parameters.json").is_file()
    }
    shipped = released_names.shipped([tag for found in newer.values() for tag in found], root)
    problems = [
        f"{problem} (shipped in {tag})"
        for slug, found in newer.items()
        for tag, lost in zip(found, unloadable_of_each(slug, [shipped[tag] for tag in found], root))
        for problem in lost
    ]
    return problems, len(tags)


def misplaced_parameters(root: Path = ROOT) -> tuple[list[str], int]:
    """The parameters whose version hint moves what each product's newest release listed in an Audio Unit host, and how
    many products have release tags here. JUCE lists an Audio Unit's parameters by hint, then by a hash of the ID, so
    one added with a shipped hint lands among the older ones."""
    tags = released_names.release_tags(root)
    references = {slug: root / "products" / slug / "docs/parameters.json" for slug in tags}
    newest_tags = {slug: found[-1] for slug, found in tags.items() if references[slug].is_file()}
    shipped = released_names.shipped_version_hints(list(newest_tags.values()), root)
    problems: list[str] = []
    for slug, tag in newest_tags.items():
        released = shipped[tag]
        if not released:
            continue
        newest = max(released.values())
        for key, hint in released_names.version_hints(references[slug].read_text(encoding="utf-8")).items():
            if key not in released and hint <= newest:
                problems.append(f"{slug}: {key} is new since {tag} and needs versionHint {newest + 1}")
            elif key in released and hint != released[key]:
                problems.append(f"{slug}: {key} shipped in {tag} with versionHint {released[key]}, not {hint}")
    return problems, len(tags)


class ReleasedNames(unittest.TestCase):
    def test_every_name_a_release_shipped_still_loads(self):
        fixtures = sorted(released_names.FIXTURES.glob("*.json"))
        self.assertTrue(fixtures)
        problems = [
            problem
            for fixture in fixtures
            for problem in unloadable(fixture.stem, json.loads(fixture.read_text(encoding="utf-8")))
        ]
        if problems:
            self.fail(f"A name a release shipped no longer loads. {_HOW}:\n" + "\n".join(problems))

    def test_every_name_a_release_newer_than_its_fixture_shipped_still_loads(self):
        try:
            problems, released = unloadable_since_fixtures()
        except (OSError, subprocess.CalledProcessError) as error:
            self.skipTest(f"git is needed to read the release tags: {error}")
        if not released:
            self.skipTest("no release tags here to read: fetch them (git fetch --tags)")
        if problems:
            self.fail(
                f"A name a release shipped no longer loads. {_HOW}. Refreshing the fixtures "
                f"(python3 factory/release/released_names.py) is optional:\n" + "\n".join(problems)
            )

    def test_a_new_parameter_leaves_every_released_one_where_audio_unit_hosts_list_it(self):
        try:
            problems, released = misplaced_parameters()
        except (OSError, subprocess.CalledProcessError) as error:
            self.skipTest(f"git is needed to read the release tags: {error}")
        if not released:
            self.skipTest("no release tags here to read: fetch them (git fetch --tags)")
        if problems:
            self.fail(
                "An Audio Unit host that keeps automation by a parameter's place would play it on another one. Set "
                "versionHint on the parameter's row in products/<slug>/core/include/<ns>/params.h (a ParamSpec without "
                "the field gets `int versionHint = 1;`, as Cutline's has), then regenerate its reference with "
                "python3 factory/manuals/parameters.py <slug>:\n" + "\n".join(problems)
            )

    def test_a_retired_parameter_was_shipped_and_is_gone(self):
        slugs = sorted({header.parents[3].name for header in (ROOT / "products").glob("*/core/include/*/renamed.h")})
        try:
            problems = [problem for slug in slugs for problem in misretired(slug)]
        except (OSError, subprocess.CalledProcessError) as error:
            self.skipTest(f"git is needed to read the release tags: {error}")
        if problems:
            self.fail(
                "kRetiredParams in products/<slug>/core/include/<ns>/renamed.h names only parameters a release shipped "
                "and the product has since taken out. Correct or remove the key:\n" + "\n".join(problems)
            )

    def test_a_refresh_of_every_product_leaves_a_retired_one_out(self):
        refreshed = []
        with (
            mock.patch.object(released_names, "release_tags", return_value={"demo": [], "gone": []}),
            mock.patch.object(released_names.catalog, "archive", return_value={"gone": {}}),
            mock.patch.object(released_names, "refresh", side_effect=lambda slug: refreshed.append(slug) or []),
            redirect_stdout(io.StringIO()),
        ):
            released_names.main([])
        self.assertEqual(refreshed, ["demo"])

    def test_renamed_tables_read_one_line_and_many_line_tables_and_escapes(self):
        self.assertEqual(_unescape(r"Neo-Soul — Warm"), "Neo-Soul — Warm")
        self.assertEqual(_unescape(r"A \"x\""), 'A "x"')
        text = (
            'inline constexpr std::array<Renamed, 1> kRenamedPresets{\n    {{"A \\"x\\"", "B"}}};\n'
            'inline constexpr std::array<Renamed, 2> kRenamedLabels{{\n    {"C", "D"},\n    {"E", "F"},\n}};\n'
        )
        found = {name: dict(_PAIR.findall(body)) for name, body in _TABLE.findall(text)}
        self.assertEqual(found, {"kRenamedPresets": {'A \\"x\\"': "B"}, "kRenamedLabels": {"C": "D", "E": "F"}})


class ReleasesInARepository(unittest.TestCase):
    """A product's releases in a repository of its own: what the check reads, and what a refresh keeps."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name) / "repo"
        self.fixtures = Path(folder.name) / "fixtures"
        self.product = self.root / "products/demo"
        self.env = {
            **os.environ,
            "GIT_CONFIG_GLOBAL": os.devnull,
            "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_AUTHOR_NAME": "t",
            "GIT_AUTHOR_EMAIL": "t@t",
            "GIT_COMMITTER_NAME": "t",
            "GIT_COMMITTER_EMAIL": "t@t",
        }
        try:
            self.git("init", "-q")
        except (OSError, subprocess.CalledProcessError) as error:
            self.skipTest(f"git is needed: {error}")

    def git(self, *args: str) -> None:
        self.root.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", *args], cwd=self.root, env=self.env, check=True, capture_output=True)

    def release(self, tag: str, modes: list[str], presets: list[str], renamed: str = "") -> None:
        """Commits the product as it stands, a "Mode" choice and each preset in the "Leads" category, and tags it."""
        (self.product / "docs").mkdir(parents=True, exist_ok=True)
        (self.product / "presets").mkdir(parents=True, exist_ok=True)
        (self.product / "core/include/dm").mkdir(parents=True, exist_ok=True)
        (self.product / "docs/parameters.json").write_text(
            json.dumps({"parameters": [{"id": "mode", "choices": modes}, {"id": "level"}]}), encoding="utf-8"
        )
        for old in (self.product / "presets").glob("*.json"):
            old.unlink()
        for index, name in enumerate(presets):
            (self.product / "presets" / f"{index:02d} {name}.json").write_text(
                json.dumps({"name": name, "category": "Leads"}, ensure_ascii=False), encoding="utf-8"
            )
        (self.product / "core/include/dm/renamed.h").write_text(renamed, encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "--allow-empty", "-m", tag or "work")
        if tag:
            self.git("tag", tag)

    def check(self) -> tuple[list[str], int]:
        return unloadable_since_fixtures(self.root, self.fixtures)

    def test_a_newer_release_than_the_fixture_is_read_from_its_tag(self):
        self.release("demo/v1.0.0", ["Saw"], ["Keep"])
        self.git("tag", "archive/demo/v9.0.0")
        self.assertEqual(released_names.release_tags(self.root), {"demo": ["demo/v1.0.0"]})
        self.assertEqual(released_names.refresh("demo", self.root, self.fixtures), ["demo/v1.0.0"])
        self.release("demo/v1.1.0", ["Saw"], ["Keep", "Old — Name"])
        self.release("", ["Saw"], ["Keep", "New — Name"])
        problems, released = self.check()
        self.assertEqual(released, 1)
        self.assertEqual(
            problems,
            [
                "demo: preset 'Old — Name' (shipped in demo/v1.1.0)",
                "demo: favourite 'Leads/Old — Name' (shipped in demo/v1.1.0)",
            ],
        )
        self.release(
            "",
            ["Saw"],
            ["Keep", "New — Name"],
            (
                'inline constexpr std::array<Renamed, 1> kRenamedPresets{{{"Old \\u2014 Name", "New \\u2014 Name"}}};\n'
                "inline constexpr std::array<Renamed, 1> kRenamedFavourites{\n"
                '    {{"Leads/Old \\u2014 Name", "Leads/New \\u2014 Name"}}};\n'
            ),
        )
        self.assertEqual(self.check(), ([], 1))

    def test_any_number_of_releases_is_read_in_the_same_few_git_processes(self):
        self.git("commit", "-q", "--allow-empty", "-m", "before the product")
        self.git("tag", "demo/v0.9.0")
        self.release("demo/v1.0.0", ["Saw"], ["Keep"])
        self.release("demo/v1.1.0", ["Saw", "Sine"], ["Keep", "New"])
        self.git("config", "uploadpack.allowFilter", "true")
        self.git("config", "uploadpack.allowAnySHA1InWant", "true")
        blobless = self.root.parent / "blobless"
        self.git("clone", "-q", "--filter=blob:none", "--no-checkout", self.root.as_uri(), str(blobless))
        keep, new = ({"name": name, "category": "Leads"} for name in ("Keep", "New"))
        shipped = {
            "demo/v0.9.0": {"tag": "demo/v0.9.0", "choices": {}, "presets": []},
            "demo/v1.0.0": {"tag": "demo/v1.0.0", "choices": {"mode": ["Saw"]}, "presets": [keep]},
            "demo/v1.1.0": {"tag": "demo/v1.1.0", "choices": {"mode": ["Saw", "Sine"]}, "presets": [keep, new]},
        }
        for root in (self.root, blobless):
            # Without lazy fetches, git fails on a blob the one fetch did not bring instead of fetching it on its own.
            with (
                self.subTest(root=root.name),
                mock.patch.dict(os.environ, {"GIT_NO_LAZY_FETCH": "1"}),
                mock.patch.object(released_names, "_git", wraps=released_names._git) as git,
            ):
                released_names.shipped(["demo/v1.0.0"], root)
                for_one = git.call_count
                self.assertEqual(released_names.shipped(list(shipped), root), shipped)
                self.assertLessEqual(git.call_count - for_one, for_one)
        with self.assertRaisesRegex(LookupError, "demo/v9.9.9"):
            released_names.shipped(["demo/v1.0.0", "demo/v9.9.9"], self.root)

    def test_a_release_under_a_former_slug_is_read_from_the_folder_it_had(self):
        self.release("demo/v1.0.0", ["Saw"], ["Old Name"])
        self.git("mv", "products/demo", "products/present")
        self.product = self.root / "products/present"
        former = self.root / released_names.catalog.FORMER_NAMES
        former.parent.mkdir(parents=True)
        former.write_text(json.dumps({"present": [{"slug": "demo", "name": "Demo"}]}), encoding="utf-8")
        self.release("", ["Saw"], ["New Name"])
        self.assertEqual(released_names.release_tags(self.root), {"present": ["demo/v1.0.0"]})
        problems, _ = self.check()
        self.assertEqual(
            problems,
            [
                "present: preset 'Old Name' (shipped in demo/v1.0.0)",
                "present: favourite 'Leads/Old Name' (shipped in demo/v1.0.0)",
            ],
        )

    def test_a_refresh_keeps_every_name_an_older_release_shipped(self):
        self.release("demo/v1.0.0", ["Saw", "Spice"], ["Old Name"])
        released_names.refresh("demo", self.root, self.fixtures)
        aliases = (
            'kRenamedLabels{{{"Spice", "Pedal"}}};\n'
            'kRenamedPresets{{{"Old Name", "New Name"}}};\n'
            'kRenamedFavourites{{{"Leads/Old Name", "Leads/New Name"}}};\n'
        )
        self.release("demo/v2.0.0", ["Saw", "Pedal"], ["New Name"], aliases)
        self.release("", ["Saw", "Pedal"], ["New Name"], aliases)
        self.assertEqual(released_names.refresh("demo", self.root, self.fixtures), ["demo/v2.0.0"])
        pinned = released_names.load("demo", self.fixtures)
        assert pinned is not None
        self.assertEqual(pinned["tag"], "demo/v2.0.0")
        self.assertEqual(pinned["choices"], {"mode": ["Saw", "Spice", "Pedal"]})
        self.assertEqual(
            pinned["presets"], [{"name": "New Name", "category": "Leads"}, {"name": "Old Name", "category": "Leads"}]
        )
        self.assertEqual(released_names.refresh("demo", self.root, self.fixtures), [])
        self.assertEqual(self.check(), ([], 1))
        self.release("", ["Saw", "Pedal"], ["New Name"])
        problems, _ = self.check()
        self.assertEqual(problems, [])
        self.assertEqual(
            unloadable("demo", pinned, self.root),
            ["demo: mode label 'Spice'", "demo: preset 'Old Name'", "demo: favourite 'Leads/Old Name'"],
        )

    def test_renamed_choice_parameter_resolves_through_target_choices(self):
        self.release("demo/v1.0.0", ["Saw"], ["Keep"])
        (self.product / "docs/parameters.json").write_text(
            json.dumps({"parameters": [{"id": "engine", "choices": ["Saw", "Grain"]}]}), encoding="utf-8"
        )
        self.assertEqual(
            unloadable("demo", {"choices": {"mode": ["Saw"]}, "presets": []}, self.root),
            ["demo: mode is no longer a choice"],
        )
        (self.product / "core/include/dm/renamed.h").write_text(
            'inline constexpr std::array<Renamed, 1> kRenamedParams{{{"mode", "engine"}}};\n', encoding="utf-8"
        )
        self.assertEqual(unloadable("demo", {"choices": {"mode": ["Saw"]}, "presets": []}, self.root), [])

    def test_a_parameter_added_since_the_newest_release_needs_a_higher_version_hint(self):
        def table(**hints: int) -> None:
            rows = [{"id": key} if hint == 1 else {"id": key, "versionHint": hint} for key, hint in hints.items()]
            (self.product / "docs/parameters.json").write_text(json.dumps({"parameters": rows}), encoding="utf-8")

        def tag(name: str) -> None:
            self.git("add", "-A")
            self.git("commit", "-q", "-m", name)
            self.git("tag", name)

        self.release("demo/v1.0.0", ["Saw"], ["Keep"])
        table(mode=1, level=1, width=1)
        needs = "demo: width is new since demo/v1.0.0 and needs versionHint 2"
        self.assertEqual(misplaced_parameters(self.root), ([needs], 1))
        table(mode=1, level=1, width=2)
        self.assertEqual(misplaced_parameters(self.root), ([], 1))
        tag("demo/v1.1.0")
        table(mode=1, level=2, width=2, depth=2)
        self.assertEqual(
            misplaced_parameters(self.root)[0],
            [
                "demo: level shipped in demo/v1.1.0 with versionHint 1, not 2",
                "demo: depth is new since demo/v1.1.0 and needs versionHint 3",
            ],
        )
        table(mode=1, width=2, depth=3)
        self.assertEqual(misplaced_parameters(self.root), ([], 1))

    def retire(self, *keys: str) -> None:
        listed = ", ".join(f'"{key}"' for key in keys)
        (self.product / "core/include/dm/renamed.h").write_text(
            f"inline constexpr std::array<std::string_view, {len(keys)}> kRetiredParams{{{listed}}};\n",
            encoding="utf-8",
        )

    def test_only_a_retired_parameter_may_stop_being_a_choice(self):
        self.release("demo/v1.0.0", ["Saw"], ["Keep"])
        (self.product / "docs/parameters.json").write_text(json.dumps({"parameters": [{"id": "level"}]}))
        lost = ["demo: mode is no longer a choice (shipped in demo/v1.0.0)"]
        self.assertEqual(self.check(), (lost, 1))
        self.assertIn("kRetiredParams", _HOW)
        self.retire("level")
        self.assertEqual(self.check(), (lost, 1))
        self.retire("mode")
        self.assertEqual(self.check(), ([], 1))
        self.assertEqual(misretired("demo", self.root, self.fixtures), [])

    def test_a_parameter_the_product_still_has_cannot_be_retired(self):
        self.release("demo/v1.0.0", ["Saw", "Spice"], ["Keep"])
        (self.product / "docs/parameters.json").write_text(
            json.dumps({"parameters": [{"id": "mode", "choices": ["Saw"]}]})
        )
        self.retire("mode")
        self.assertEqual(
            misretired("demo", self.root, self.fixtures),
            ["demo: kRetiredParams names 'mode', which the product still has"],
        )
        self.assertEqual(self.check(), (["demo: mode label 'Spice' (shipped in demo/v1.0.0)"], 1))

    def test_a_parameter_no_release_shipped_cannot_be_retired(self):
        self.release("demo/v1.0.0", ["Saw"], ["Keep"])
        (self.product / "docs/parameters.json").write_text(json.dumps({"parameters": []}))
        self.retire("mode", "mdoe")
        wrong = ["demo: kRetiredParams names 'mdoe', which no release shipped as a choice"]
        self.assertEqual(misretired("demo", self.root, self.fixtures), wrong)
        released_names.refresh("demo", self.root, self.fixtures)
        self.git("tag", "-d", "demo/v1.0.0")
        self.assertEqual(misretired("demo", self.root, self.fixtures), wrong)


if __name__ == "__main__":
    unittest.main()
