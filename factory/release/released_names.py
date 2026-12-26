"""What each product's releases shipped by name: its parameters' choice labels and its factory presets (name and
category, which a favourite's key joins). A later build loads every one, by its old name through the product's
renamed.h. test_released_names.py checks the names pinned here, and reads from git the names of every release tag
newer than a product's fixture (every tag, for a product without one).

Refreshing is optional. It folds the releases newer than a fixture into it, so the check holds in a clone without
the release tags and reads fewer tags in one with them. A refresh only adds: a name a release shipped stays pinned
for good, and the fixture's tag becomes the newest release folded in.

    python3 factory/release/released_names.py [slug ...]

Tract Form deliberately replaced its bank and engine after v3.0.3. previous/tract-form-v3.json holds the
final old names. The active fixture starts with the 4.1.0 prototype bank and uses v3.0.3 as the last processed
public tag. Every subsequent release is checked against the new bank.

Pole Field no longer opens what its releases before 1.3.0 saved, so it keeps no renames: its fixture holds the names
1.3.0 to 1.3.3 shipped, folded from those tags alone.

Vitrelith renamed three presets when it stopped being Catenary, whose sessions and favourites it cannot open, so its
fixture holds only the names shipped as Vitrelith.

A retired product (studio.json's archive) keeps its tags but no fixture: nothing loads its sessions any more.
"""

from __future__ import annotations

import functools
import json
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import catalog

ROOT = Path(__file__).resolve().parents[2]

FIXTURES = Path(__file__).with_name("fixtures") / "released-names"
_TAG = re.compile(r"([a-z0-9-]+)/v(\d+)\.(\d+)\.(\d+)")


def _git(root: Path, *args: str, stdin: bytes | None = None, check: bool = True) -> bytes:
    return subprocess.run(["git", *args], cwd=root, check=check, capture_output=True, input=stdin).stdout


def version(tag: str) -> tuple[int, int, int]:
    match = _TAG.fullmatch(tag)
    if match is None:
        raise ValueError(f"{tag} is not a release tag, <slug>/vX.Y.Z")
    major, minor, patch = (int(part) for part in match.groups()[1:])
    return major, minor, patch


def release_tags(root: Path = ROOT) -> dict[str, list[str]]:
    """Each released product's tags, <slug>/vX.Y.Z, oldest first, those of a slug it had before included; empty where
    the tags were not fetched."""
    present = {record["slug"]: slug for slug, records in catalog.former(root).items() for record in records}
    tags: dict[str, list[str]] = {}
    for tag in _git(root, "tag", "--list", "*/v*").decode().split():
        if match := _TAG.fullmatch(tag):
            tags.setdefault(present.get(match.group(1), match.group(1)), []).append(tag)
    return {slug: sorted(found, key=version) for slug, found in sorted(tags.items())}


@functools.lru_cache(maxsize=8)
def _promisor_remotes(root: Path) -> tuple[str, ...]:
    remotes: list[str] = []
    for line in _git(root, "config", "--get-regexp", r"^remote\..+\.promisor$", check=False).decode().splitlines():
        key, value = line.rsplit(" ", 1)
        if value == "true":
            remotes.append(key[len("remote.") : -len(".promisor")])
    return tuple(remotes)


def _read(root: Path, blobs: dict[str, str]) -> dict[str, str]:
    """Each path's blob ({path: object id}), in one git process. A blob-less clone (as a sparse checkout is) would
    fetch the blobs it lacks one by one as they are read, so they are fetched first, at once."""
    if not blobs:
        return {}
    for remote in _promisor_remotes(root.resolve()):
        _git(
            root,
            "fetch",
            "-q",
            "--no-tags",
            "--no-write-fetch-head",
            "--filter=blob:none",
            remote,
            *blobs.values(),
        )
    out = _git(root, "cat-file", "--batch", stdin="".join(f"{oid}\n" for oid in blobs.values()).encode())
    files: dict[str, str] = {}
    at = 0
    for path in blobs:
        end = out.index(b"\n", at)
        if out[at:end].endswith(b" missing"):
            raise LookupError(f"git has no {path} ({blobs[path]}) here")
        size = int(out[at:end].split()[-1])
        files[path] = out[end + 1 : end + 1 + size].decode("utf-8")
        at = end + 1 + size + 1
    return files


def shipped(tag: str, root: Path = ROOT) -> dict:
    """The names a release shipped, read from its tag in two git processes (four in a blob-less clone)."""
    slug = tag.split("/", 1)[0]
    parameters_path = f"products/{slug}/docs/parameters.json"
    listed = _git(root, "ls-tree", "-r", "-z", tag, "--", parameters_path, f"products/{slug}/presets/")
    blobs = {
        path: entry.split()[2] for entry, path in (item.split("\t", 1) for item in listed.decode().split("\0") if item)
    }
    files = _read(root, {path: oid for path, oid in blobs.items() if path.endswith(".json")})
    parameters = json.loads(files.pop(parameters_path))["parameters"] if parameters_path in files else []
    presets = [
        {"name": preset["name"], "category": preset.get("category", "")}
        for preset in (json.loads(text) for text in files.values())
    ]
    return {
        "tag": tag,
        "choices": {p["id"]: p["choices"] for p in parameters if p.get("choices")},
        "presets": sorted(presets, key=lambda p: (p["category"], p["name"])),
    }


def version_hints(text: str) -> dict[str, int]:
    """Each parameter in a parameter reference and its version hint, which the reference leaves out when it is 1."""
    return {p["id"]: p.get("versionHint", 1) for p in json.loads(text)["parameters"]}


def shipped_version_hints(tag: str, root: Path = ROOT) -> dict[str, int]:
    """Each parameter a release shipped and its version hint; empty for a release from before the reference."""
    path = f"products/{tag.split('/', 1)[0]}/docs/parameters.json"
    listed = _git(root, "ls-tree", "-z", tag, "--", path).decode().strip("\0")
    return version_hints(_read(root, {path: listed.split()[2]})[path]) if listed else {}


def fold(pinned: dict | None, release: dict) -> dict:
    """The pinned names with a release's added; none is dropped, and the tag is the newer of the two."""
    if pinned is None:
        return release
    choices = {key: list(labels) for key, labels in pinned["choices"].items()}
    for key, labels in release["choices"].items():
        known = choices.setdefault(key, [])
        known += [label for label in labels if label not in known]
    presets = {(p["category"], p["name"]) for p in pinned["presets"] + release["presets"]}
    return {
        "tag": max(pinned["tag"], release["tag"], key=version),
        "choices": choices,
        "presets": [{"name": name, "category": category} for category, name in sorted(presets)],
    }


def load(slug: str, fixtures: Path = FIXTURES) -> dict | None:
    path = fixtures / f"{slug}.json"
    return json.loads(path.read_text(encoding="utf-8")) if path.is_file() else None


def unpinned(pinned: dict | None, tags: list[str]) -> list[str]:
    """The release tags newer than the pinned names (all of them, with none pinned)."""
    return [tag for tag in tags if pinned is None or version(tag) > version(pinned["tag"])]


def refresh(slug: str, root: Path = ROOT, fixtures: Path = FIXTURES) -> list[str]:
    """Folds into the product's fixture each release newer than it; the tags folded in."""
    pinned = load(slug, fixtures)
    tags = unpinned(pinned, release_tags(root).get(slug, []))
    for tag in tags:
        pinned = fold(pinned, shipped(tag, root))
    if tags:
        fixtures.mkdir(parents=True, exist_ok=True)
        (fixtures / f"{slug}.json").write_text(
            json.dumps(pinned, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
        )
    return tags


def main(argv: list[str]) -> int:
    for slug in argv or [slug for slug in release_tags() if slug not in catalog.archive()]:
        tags = refresh(slug)
        print(f"{slug}: {', '.join(tags) if tags else 'up to date'}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
