"""Keep the plug-ins the All Plugins bundle built, so that the next bundle need not build the same ones again.

    payloads.py restore MANIFEST --draft ID [--summary FILE]
    payloads.py packed MANIFEST PLATFORM ARCHIVES
    payloads.py keep MANIFEST --draft ID --packed JSON --run URL

A payload is one product's unsigned plug-ins on one platform, <product>-<platform>.tar.gz, as bundle.yml's payload
jobs stage it. Nothing kept here is signed or notarized: each bundle signs every payload again, so a new certificate
changes nothing here. The payloads wait in one draft release of the private installer archive, bundle-payloads, whose
index, payloads.json, says what each was built from: the bundle manifest's record of the product, its release tag's
source commit included; the recipe, a hash of the files that build it from that tag; and the toolchain of the runner
that built it (toolchain.sh). Reading or writing them takes INSTALLER_ARCHIVE_TOKEN, a secret of the release
environment, which only main's workflows reach, and never the jobs that run a release's build.

`restore`, before the payload jobs, stages every payload built from this manifest's record and today's recipe whose
bytes have the SHA-256 the index gives, and prints {"<product>-<runner.os>": {"toolchain", "sha256"}} for them. Each
payload job then builds its product unless its own runner has that toolchain and the draft that SHA-256. Whatever goes
wrong leaves a payload out, which has it built.

`packed`, in each installer job, checks that ARCHIVES holds one payload for each product and nothing else, and prints
their SHA-256s. `keep`, once all three installers have passed, keeps the payloads they were packed from, by those
SHA-256s, and drops what they replace. ID is the run's staging draft, which GH_TOKEN reads and writes. Standard
library only.
"""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import sys
import tarfile
import tempfile
from collections.abc import Mapping, Sequence
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import TypedDict

import archive
import bundle
import release
import store

SHELF = "bundle-payloads"
INDEX = "payloads.json"
# bundle.yml's name for each platform, and runner.os on the runners that build it.
RUNNERS = {"macos": "macOS", "windows": "Windows", "linux": "Linux"}
# Everything outside a release's tag that decides how its payload is built, and this file, which decides what matches.
RECIPE = (
    ".github/workflows/bundle.yml",
    "cmake/apt-install.sh",
    "factory/release/toolchain.sh",
    "factory/release/payloads.py",
)
# The file in a payload that holds its toolchain. The packagers copy plug-ins, licence and manual by name, never this.
TOOLCHAIN = "toolchain"
TOOLCHAIN_BYTES = 1000
TRANSFERS = 6


class Entry(TypedDict):
    product: dict[str, object]
    platform: str
    recipe: str
    toolchain: str
    sha256: str
    run: str


def warn(text: str) -> None:
    """An annotation on the run. A workflow command ends at the first line break."""
    print("::warning::" + " ".join(text.split()), file=sys.stderr)


def recipe(root: Path = release.ROOT) -> str:
    digest = hashlib.sha256()
    for name in RECIPE:
        digest.update(f"{name} {store.sha256_file(root / name).hex()}\n".encode())
    return digest.hexdigest()


def archive_name(slug: str, platform: str) -> str:
    return f"{slug}-{platform}.tar.gz"


def kept_name(entry: Entry) -> str:
    """A payload's name on the shelf. Its bytes are in it, so a new build never takes an old one's place."""
    product = entry["product"]
    return f"{product['slug']}-{product['version']}-{entry['platform']}-{entry['sha256'][:16]}.tar.gz"


def _entry(raw: object) -> Entry:
    if not isinstance(raw, dict) or set(raw) != set(Entry.__annotations__):
        raise ValueError(f"{INDEX} holds an entry of another shape: {str(raw)[:200]}")
    product, texts = raw["product"], {key: raw[key] for key in raw if key != "product"}
    if not isinstance(product, dict) or not all(isinstance(value, str) and value for value in texts.values()):
        raise ValueError(f"{INDEX} holds an entry of another shape: {str(raw)[:200]}")
    if raw["platform"] not in RUNNERS:
        raise ValueError(f"{INDEX} names the platform {raw['platform']!r}")
    return {
        "product": product,
        "platform": raw["platform"],
        "recipe": raw["recipe"],
        "toolchain": raw["toolchain"],
        "sha256": raw["sha256"],
        "run": raw["run"],
    }


def _shelf(github: archive.GitHub) -> object | None:
    """The id of the archive's draft for kept payloads: the oldest, should a run ever have made a second."""
    found = [
        entry["id"] for entry in github.releases() if entry.get("tag_name") == SHELF and entry.get("draft") is True
    ]
    return min(found, key=lambda number: int(str(number)), default=None)


def _holds(asset: Mapping[str, object] | None, sha256: str) -> bool:
    return asset is not None and asset.get("state") == "uploaded" and asset.get("digest") == f"sha256:{sha256}"


def _fetch(github: archive.GitHub, asset: Mapping[str, object] | None, sha256: str, path: Path) -> None:
    """Downloads `asset` to `path`, refusing any bytes but those of `sha256`."""
    if asset is None:
        raise ValueError(f"{path.name} is missing")
    got = github.download(asset, path).hex()
    if got != sha256:
        raise ValueError(f"{path.name} has SHA-256 {got}, not the {sha256} recorded for it")


def read_index(github: archive.GitHub, held: Mapping[str, Mapping[str, object]]) -> list[Entry]:
    if INDEX not in held:
        return []
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder, INDEX)
        github.download(held[INDEX], path)
        parsed: object = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(parsed, list):
        raise ValueError(f"{INDEX} is not a list")
    return [_entry(raw) for raw in parsed]


def differs(entry: Entry | None, product: Mapping[str, object], now: str) -> str:
    """Why `entry` can't stand in for a build of `product` with the recipe `now`, and "" when it can."""
    if entry is None:
        return "none kept"
    if entry["product"] != product:
        was, version = entry["product"].get("version"), product["version"]
        return f"{was} kept, now {version}" if was != version else "its release record changed"
    if entry["recipe"] != now:
        return "the bundle's build steps changed"
    return ""


def _kept(entries: Sequence[Entry], slug: object, platform: str) -> Entry | None:
    return next((e for e in entries if e["product"].get("slug") == slug and e["platform"] == platform), None)


def restore(
    manifest: bundle.BundleManifest, shelf: archive.GitHub, public: archive.GitHub, draft: int
) -> tuple[dict[str, dict[str, str]], dict[tuple[str, str], str]]:
    """Stages each kept payload this bundle can use in the public repository's `draft`. Returns what the payload jobs
    compare their runner with, and for the summary what became of each product on each platform."""
    shelf_id = _shelf(shelf)
    held = {} if shelf_id is None else shelf.assets(shelf_id)
    entries, now = read_index(shelf, held), recipe()

    def stage(slug: str, entry: Entry) -> str:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, archive_name(slug, entry["platform"]))
            try:
                _fetch(shelf, held.get(kept_name(entry)), entry["sha256"], path)
                public.upload(draft, path)
            # One payload that can't be staged, for whatever reason, is one to build.
            except Exception as error:
                warn(f"{path.name} is built again: {error}")
                return f"unusable: {error}"
        return ""

    outcome: dict[tuple[str, str], str] = {}
    usable: list[tuple[str, Entry]] = []
    for product in manifest["products"]:
        for platform in RUNNERS:
            entry = _kept(entries, product["slug"], platform)
            why = differs(entry, dict(product), now)
            outcome[product["slug"], platform] = why
            if entry is not None and not why:
                usable.append((product["slug"], entry))
    kept: dict[str, dict[str, str]] = {}
    with ThreadPoolExecutor(TRANSFERS) as pool:
        results = list(pool.map(lambda item: stage(*item), usable))
    staged = public.assets(draft) if usable else {}
    for (slug, entry), result in zip(usable, results):
        why = result
        if not why and not _holds(staged.get(archive_name(slug, entry["platform"])), entry["sha256"]):
            why = "unusable: the staging draft does not hold it as uploaded"
        outcome[slug, entry["platform"]] = why
        if not why:
            runner = RUNNERS[entry["platform"]]
            kept[f"{slug}-{runner}"] = {"toolchain": entry["toolchain"], "sha256": entry["sha256"]}
    return kept, outcome


def summary(manifest: bundle.BundleManifest, outcome: Mapping[tuple[str, str], str]) -> str:
    staged = sum(not why for why in outcome.values())
    told = (
        f"{staged} of {len(outcome)} payloads are staged from earlier bundles. A runner with another toolchain builds."
    )
    lines = [
        "",
        told,
        "",
        "| Plug-in | " + " | ".join(RUNNERS.values()) + " |",
        "| --- |" + " --- |" * len(RUNNERS),
    ]
    for product in manifest["products"]:
        cells = (outcome[product["slug"], platform] for platform in RUNNERS)
        shown = " | ".join(
            "staged" if not why else "builds: " + " ".join(why.replace("|", "/").split())[:120] for why in cells
        )
        lines.append(f"| {product['name']} | {shown} |")
    return "\n".join(lines) + "\n"


def packed(manifest: bundle.BundleManifest, platform: str, folder: Path) -> dict[str, str]:
    """The SHA-256 of each payload an installer job is about to pack, by name."""
    expected = {archive_name(product["slug"], platform) for product in manifest["products"]}
    found = {path.name for path in folder.iterdir()}
    if found != expected:
        raise ValueError(
            f"The {platform} installer packs one payload for each product. Missing: "
            f"{', '.join(sorted(expected - found)) or 'none'}. Unexpected: {', '.join(sorted(found - expected)) or 'none'}"
        )
    return {name: store.sha256_file(folder / name).hex() for name in sorted(expected)}


def toolchain(path: Path, slug: str) -> str:
    """The line toolchain.sh left in payload `path`."""
    with tarfile.open(path, "r:gz") as payload:
        try:
            member = payload.getmember(f"{slug}/{TOOLCHAIN}")
        except KeyError:
            raise ValueError(f"{path.name} does not say which toolchain built it") from None
        source = payload.extractfile(member) if member.isfile() and member.size <= TOOLCHAIN_BYTES else None
        text = source.read().decode("utf-8").strip() if source else ""
    if not text or not text.isprintable():
        raise ValueError(f"{path.name} does not say which toolchain built it")
    return text


def _make_shelf(github: archive.GitHub) -> object:
    """The archive's draft for kept payloads, new. It stays a draft: a published release may be immutable, and would
    sit among the deliveries."""
    body = (
        "Unsigned plug-in payloads the All Plugins bundle built, for the next bundle to pack. bundle.yml replaces them; "
        "nothing here was delivered. Deleting this draft only has the next bundle build everything."
    )
    created = github.call(
        "POST", f"/repos/{github.repository}/releases", {"tag_name": SHELF, "name": SHELF, "body": body, "draft": True}
    )
    return archive._as_dict(created, f"GitHub create draft {SHELF}")["id"]


def keep(
    manifest: bundle.BundleManifest,
    digests: Mapping[str, Mapping[str, str]],
    shelf: archive.GitHub,
    public: archive.GitHub,
    draft: int,
    run: str,
) -> list[Entry]:
    """Keeps the payloads the three installers were packed from, whose SHA-256s are `digests` ({platform: {name:
    SHA-256}}), and drops those they replace. A payload goes up before the index that names it, and an old one goes
    only after, so an index never names a payload that is not there."""
    found, now = _shelf(shelf), recipe()
    shelf_id = _make_shelf(shelf) if found is None else found
    held, staged = shelf.assets(shelf_id), public.assets(draft)
    try:
        before = read_index(shelf, held)
    except ValueError as error:
        warn(f"Starting the kept payloads again: {error}")
        before = []

    def one(item: tuple[bundle.BundleProduct, str]) -> Entry | None:
        product, platform = item
        slug = product["slug"]
        name = archive_name(slug, platform)
        sha256 = digests[platform][name]
        entry = _kept(before, slug, platform)
        if entry and entry["sha256"] == sha256 and not differs(entry, dict(product), now):
            return entry
        fresh: Entry = {
            "product": dict(product),
            "platform": platform,
            "recipe": now,
            "toolchain": "",
            "sha256": sha256,
            "run": run,
        }
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, kept_name(fresh))
            try:
                _fetch(public, staged.get(name), sha256, path)
                fresh["toolchain"] = toolchain(path, slug)
                if not _holds(held.get(path.name), sha256):
                    shelf.upload(shelf_id, path)
            # A payload that can't be kept is built again next time, and must not lose the others.
            except Exception as error:
                warn(f"{name} is not kept: {error}")
                return None
        return fresh

    slugs = {product["slug"] for product in manifest["products"]}
    pairs = [(product, platform) for product in manifest["products"] for platform in RUNNERS]
    with ThreadPoolExecutor(TRANSFERS) as pool:
        chosen = [entry for entry in pool.map(one, pairs) if entry is not None]
    # Another edition's products are not this bundle's to drop, unless the catalogue has let them go.
    chosen += [
        entry
        for entry in before
        if entry["product"].get("slug") not in slugs and entry["product"].get("slug") in release.PRODUCTS
    ]
    held = shelf.assets(shelf_id)
    after = [entry for entry in chosen if _holds(held.get(kept_name(entry)), entry["sha256"])]
    if after != before or INDEX not in held:
        if INDEX in held:
            shelf.delete(held[INDEX]["id"])
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder, INDEX)
            path.write_text(json.dumps(after, indent=1) + "\n", encoding="utf-8")
            shelf.upload(shelf_id, path)
    named = {INDEX, *(kept_name(entry) for entry in after)}
    for name, asset in held.items():
        if name not in named:
            shelf.delete(asset["id"])
    return after


def clients() -> tuple[archive.GitHub, archive.GitHub]:
    """The private installer archive, and the public repository, whose drafts take a writer's token to read."""
    return (
        archive.GitHub(os.environ.get("INSTALLER_ARCHIVE_TOKEN")),
        archive.GitHub(os.environ.get("GH_TOKEN"), archive.PUBLIC, variable="GH_TOKEN"),
    )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("restore", "packed", "keep"):
        command = commands.add_parser(name)
        command.add_argument("manifest", type=Path)
        if name == "packed":
            command.add_argument("platform", choices=RUNNERS)
            command.add_argument("archives", type=Path)
            continue
        command.add_argument("--draft", type=int, required=True)
        if name == "restore":
            command.add_argument("--summary", type=Path)
        else:
            command.add_argument("--packed", required=True)
            command.add_argument("--run", required=True)
    args = parser.parse_args()
    # As in bundle.py: a CR before the LF would end up in the value GITHUB_OUTPUT holds.
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(newline="\n")
    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    if args.command == "packed":
        try:
            print(json.dumps(packed(manifest, args.platform, args.archives)))
        except ValueError as error:
            parser.exit(1, f"payloads.py packed: {error}\n")
        return
    # Kept payloads only save time, so nothing that goes wrong with them may stop a bundle.
    if args.command == "keep":
        try:
            entries = keep(manifest, json.loads(args.packed), *clients(), args.draft, args.run)
            print(f"{len(entries)} payloads kept in {archive.REPOSITORY} {SHELF}")
        except Exception as error:
            warn(f"The payloads of this bundle are not kept: {error}")
        return
    kept: dict[str, dict[str, str]] = {}
    try:
        kept, outcome = restore(manifest, *clients(), args.draft)
        text = summary(manifest, outcome)
    except Exception as error:
        text = f"\nEvery payload is built, as the kept ones can't be read: {' '.join(str(error).split())}\n"
        warn(text)
    if args.summary:
        with args.summary.open("a", encoding="utf-8") as out:
            out.write(text)
    print(json.dumps(kept))


if __name__ == "__main__":
    main()
