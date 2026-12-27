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
_PARAMETERS = "docs/parameters.json"
_EMPTY_TREE = "4b825dc642cb6eb9a060e54bf8d69288fbee4904"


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


def _files(root: Path, tags: list[str], *places: str) -> dict[str, dict[str, str]]:
    """The files each release's product folder held at these places ({path in the folder: object id}); none for a
    release without the folder."""
    if not tags:
        return {}
    names = [name for tag in tags for name in (f"{tag}^{{tree}}", f"{tag}:products/{tag.split('/', 1)[0]}")]
    answers = _git(root, "cat-file", "--batch-check", stdin="".join(f"{name}\n" for name in names).encode())
    trees = [None if line.endswith(" missing") else line.split()[0] for line in answers.decode().splitlines()]
    unread = [tag for tag, tree in zip(tags, trees[::2]) if tree is None]
    if unread:
        raise LookupError(f"git cannot read {', '.join(unread)} here")
    folders = dict(zip(tags, trees[1::2]))
    held: dict[str, dict[str, str]] = {folder: {} for folder in folders.values() if folder}
    # git ls-tree lists one tree a process. git diff-tree lists every one it is given, as what each adds to nothing.
    pairs = "".join(f"{_EMPTY_TREE} {folder}\n" for folder in held).encode()
    listed = iter(_git(root, "diff-tree", "--stdin", "-r", "-z", "--", *places, stdin=pairs).decode().split("\0"))
    folder = ""
    for field in listed:
        # Even with -z, the line naming a pair ends in a newline, so it comes joined to the pair's first entry.
        *named, entry = field.split("\n")
        if named:
            folder = named[-1].split()[1]
        if entry:
            held[folder][next(listed)] = entry.split()[3]
    return {tag: held[folder] if folder else {} for tag, folder in folders.items()}


def _read(root: Path, blobs: dict[str, str]) -> dict[str, str]:
    """The text of each blob ({object id: what an error calls it}), in one git process. A blob-less clone (as a sparse
    checkout is) would fetch the blobs it lacks one by one as they are read, so they are fetched first, at once."""
    if not blobs:
        return {}
    wanted = "".join(f"{oid}\n" for oid in blobs).encode()
    for remote in _promisor_remotes(root.resolve()):
        _git(
            root,
            "fetch",
            "-q",
            "--no-tags",
            "--no-write-fetch-head",
            "--filter=blob:none",
            "--stdin",
            remote,
            stdin=wanted,
        )
    out = _git(root, "cat-file", "--batch", stdin=wanted)
    texts: dict[str, str] = {}
    at = 0
    for oid, name in blobs.items():
        end = out.index(b"\n", at)
        if out[at:end].endswith(b" missing"):
            raise LookupError(f"git has no {name} ({oid}) here")
        size = int(out[at:end].split()[-1])
        texts[oid] = out[end + 1 : end + 1 + size].decode("utf-8")
        at = end + 1 + size + 1
    return texts


def shipped(tags: list[str], root: Path = ROOT) -> dict[str, dict]:
    """The names each release shipped, read from its tag. Any number of releases takes the same few git processes, and a
    file several of them hold is read once."""
    files = {
        tag: {path: oid for path, oid in found.items() if path.endswith(".json")}
        for tag, found in _files(root, tags, _PARAMETERS, "presets/").items()
    }
    texts = _read(root, {oid: f"{tag}:{path}" for tag, found in files.items() for path, oid in found.items()})

    @functools.cache
    def choices(oid: str) -> dict[str, list[str]]:
        return {p["id"]: p["choices"] for p in json.loads(texts[oid])["parameters"] if p.get("choices")}

    @functools.cache
    def preset(oid: str) -> dict[str, str]:
        saved = json.loads(texts[oid])
        return {"name": saved["name"], "category": saved.get("category", "")}

    return {
        tag: {
            "tag": tag,
            "choices": choices(found[_PARAMETERS]) if _PARAMETERS in found else {},
            "presets": sorted(
                (preset(oid) for path, oid in found.items() if path != _PARAMETERS),
                key=lambda p: (p["category"], p["name"]),
            ),
        }
        for tag, found in files.items()
    }


def version_hints(text: str) -> dict[str, int]:
    """Each parameter in a parameter reference and its version hint, which the reference leaves out when it is 1."""
    return {p["id"]: p.get("versionHint", 1) for p in json.loads(text)["parameters"]}


def shipped_version_hints(tags: list[str], root: Path = ROOT) -> dict[str, dict[str, int]]:
    """Each parameter each release shipped and its version hint; none for a release from before the reference."""
    references = {tag: found.get(_PARAMETERS) for tag, found in _files(root, tags, _PARAMETERS).items()}
    texts = _read(root, {oid: f"{tag}:{_PARAMETERS}" for tag, oid in references.items() if oid})
    return {tag: version_hints(texts[oid]) if oid else {} for tag, oid in references.items()}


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
    for release in shipped(tags, root).values():
        pinned = fold(pinned, release)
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
