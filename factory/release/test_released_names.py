"""Every name a release shipped still loads: a choice label its presets and sessions saved, a factory preset a session
names, a favourite's "Category/Name". A renamed one maps through products/<slug>/core/include/<ns>/renamed.h, whose
tables the products' own tests prove they read."""
from __future__ import annotations

import json
import re
import subprocess
import unittest

import released_names

ROOT = released_names.ROOT
_TABLE = re.compile(r"\b(kRenamed\w+)\s*\{\s*\{(.*?)\}\s*\};", re.S)
_PAIR = re.compile(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\}')
_ESCAPE = re.compile(r"\\u([0-9a-fA-F]{4})|\\(.)")


def _unescape(literal: str) -> str:
    return _ESCAPE.sub(lambda m: chr(int(m.group(1), 16)) if m.group(1) else m.group(2), literal)


def renamed_tables(slug: str) -> dict[str, dict[str, str]]:
    tables: dict[str, dict[str, str]] = {}
    for header in (ROOT / "products" / slug / "core/include").glob("*/renamed.h"):
        for name, body in _TABLE.findall(header.read_text(encoding="utf-8")):
            tables[name] = {_unescape(was): _unescape(now) for was, now in _PAIR.findall(body)}
    return tables


def unloadable(slug: str, released: dict) -> list[str]:
    tables = renamed_tables(slug)
    labels = tables.get("kRenamedLabels", {})
    presets = tables.get("kRenamedPresets", {})
    favourites = tables.get("kRenamedFavourites", {})
    parameters = json.loads((ROOT / "products" / slug / "docs/parameters.json").read_text(encoding="utf-8"))
    choices = {p["id"]: p.get("choices") for p in parameters["parameters"]}
    bank = [json.loads(path.read_text(encoding="utf-8")) for path in (ROOT / "products" / slug / "presets").glob("*.json")]
    names = {preset["name"] for preset in bank}
    keys = {f"{preset.get('category', '')}/{preset['name']}" for preset in bank}
    problems: list[str] = []
    for key, olds in released["choices"].items():
        now = choices.get(key)
        if not now:
            problems.append(f"{slug}: {key} is no longer a choice")
            continue
        problems += [f"{slug}: {key} label {label!r}" for label in olds if labels.get(label, label) not in now]
    for preset in released["presets"]:
        key = f"{preset['category']}/{preset['name']}"
        if presets.get(preset["name"], preset["name"]) not in names:
            problems.append(f"{slug}: preset {preset['name']!r}")
        if favourites.get(key, key) not in keys:
            problems.append(f"{slug}: favourite {key!r}")
    return problems


class ReleasedNames(unittest.TestCase):
    def test_every_name_a_release_shipped_still_loads(self):
        fixtures = sorted(released_names.FIXTURES.glob("*.json"))
        self.assertTrue(fixtures)
        problems = [problem for fixture in fixtures
                    for problem in unloadable(fixture.stem, json.loads(fixture.read_text(encoding="utf-8")))]
        if problems:
            self.fail("A name a release shipped no longer loads. Keep the old name loading: add {old, new} to "
                      "kRenamedLabels, kRenamedPresets or kRenamedFavourites (\"Category/Name\") in "
                      "products/<slug>/core/include/<ns>/renamed.h, read by the product's parser, session and "
                      "favourites, with a product test that loads the old name:\n" + "\n".join(problems))

    def test_each_fixture_is_its_products_latest_release(self):
        stale, released = [], 0
        for product in sorted((ROOT / "products").iterdir()):
            try:
                tag = released_names.latest_tag(product.name)
            except (OSError, subprocess.CalledProcessError):
                self.skipTest("git and the release tags are needed")
            released += tag is not None
            fixture = released_names.FIXTURES / f"{product.name}.json"
            if tag and (not fixture.is_file() or json.loads(fixture.read_text(encoding="utf-8"))["tag"] != tag):
                stale.append(f"{product.name} ({tag})")
        if not released:
            self.skipTest("no release tags here: fetch them (git fetch --tags)")
        if stale:
            self.fail("A release is newer than the names it pins. Run python3 factory/release/released_names.py "
                      + " ".join(s.split(" ")[0] for s in stale) + ":\n" + "\n".join(stale))

    def test_renamed_tables_read_one_line_and_many_line_tables_and_escapes(self):
        self.assertEqual(_unescape(r"Neo-Soul \u2014 Warm"), "Neo-Soul — Warm")
        self.assertEqual(_unescape(r'A \"x\"'), 'A "x"')
        text = ('inline constexpr std::array<Renamed, 1> kRenamedPresets{\n    {{"A \\"x\\"", "B"}}};\n'
                'inline constexpr std::array<Renamed, 2> kRenamedLabels{{\n    {"C", "D"},\n    {"E", "F"},\n}};\n')
        found = {name: dict(_PAIR.findall(body)) for name, body in _TABLE.findall(text)}
        self.assertEqual(found, {"kRenamedPresets": {'A \\"x\\"': "B"}, "kRenamedLabels": {"C": "D", "E": "F"}})


if __name__ == "__main__":
    unittest.main()
