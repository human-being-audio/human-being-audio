"""The All Plugins bundle: one edition's paid products, at their current releases, in one installer
per platform.

    bundle.py latest --releases FILE [--edition YEAR] [--allow-unreleased]
    bundle.py plan --releases FILE --records DIR --version VERSION [--edition YEAR] [--allow-unreleased]
    bundle.py delivered --releases FILE [--edition YEAR]
    bundle.py stale --releases FILE --version VERSION [--delivered-version VERSION] [--delivered MANIFEST]
                    [--taken FILE] [--edition YEAR] [--allow-unreleased]
    bundle.py env|rows|plugins|summary|distribution|install-txt|install-list MANIFEST
    bundle.py field MANIFEST KEY
    bundle.py product-plugins MANIFEST PRODUCT
    bundle.py choices MANIFEST --only PRODUCT...
    bundle.py check-choices MANIFEST SHOWN
    bundle.py nsis MANIFEST OUTPUT
    bundle.py manuals|sign-list MANIFEST PAYLOADS
    bundle.py note MANIFEST TEMPLATE OUTPUT

FILE lists the repository's releases as `gh api` gives them (objects with tag_name, draft and
prerelease, one per line or in one array). `latest` prints each paid product's newest published
release tag. DIR holds those releases' release.json files as <product>.json; `plan` checks them and
prints the bundle manifest (bundle.json) that every other command reads. --edition picks the yearly
edition (studio.json's edition on sale by default): its products are the paid products whose
firstEdition is that year or earlier. `delivered` reads the private installer archive's releases (with
an `assets` list of names) and prints the edition's newest archived bundle: its tag, version and
whether it holds a bundle.json. `stale` says whether that bundle is behind the newest paid releases,
so the nightly run delivers only when one moved on; --taken lists, one a line, the bundle versions
the store holds (store.py bundle-versions), and it prints the version to deliver under: the day's
date, or the day after the newest bundle when that is taken or newer. `manuals` gives each product's payload
the manual its installers pack, when its payload job did not write one from the release's tag. `note` writes
the edition's read-me note with the
bundle's plug-ins and versions. The bundle workflow (.github/workflows/bundle.yml) runs these;
factory/release/README.md describes the whole flow. Standard library only.
"""

from __future__ import annotations

import argparse
import datetime
import io
import json
import os
import plistlib
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from collections.abc import Collection, Iterable, Iterator, Mapping, Sequence
from pathlib import Path, PureWindowsPath
from typing import TypedDict

import release


class ReleaseEntry(TypedDict, total=False):
    tag_name: str
    draft: bool
    prerelease: bool
    assets: Sequence[str] | None


class _BundleProductOptional(TypedDict, total=False):
    aaxPayloads: dict[str, str]
    aaxSource: str


class BundleProduct(_BundleProductOptional):
    slug: str
    name: str
    version: str
    tag: str
    source: str
    bundle: str
    license: str
    plugins: list[release.PluginSpec]


class BundleManifest(TypedDict):
    name: str
    edition: int
    publisher: str
    website: str
    repository: str
    version: str
    folder: str
    files: dict[str, str]
    products: list[BundleProduct]
    unreleased: list[str]


STORE = release.STUDIO["store"]
TAG = re.compile(r"(?P<slug>[a-z0-9][a-z0-9-]*)/v(?P<version>\d+\.\d+\.\d+)")
# The installer archive's release tag prefix for a bundle: all-plugins-<edition>/v<version>.
ARCHIVE_TAG = re.sub(r"\W+", "-", STORE["bundle"]["name"].lower())


def title(edition: int) -> str:
    """The edition's name: All Plugins 2027."""
    return f"{STORE['bundle']['name']} {edition}"


def stem(version: str, edition: int) -> str:
    """The bundle's file stem: Human-Being-Audio-All-Plugins-2027-<version>."""
    return f"{release.STUDIO['publisher']} {title(edition)}".replace(" ", "-") + "-" + version


def is_bundle_file(name: str, edition: int | None = None) -> bool:
    """Whether a file name is one of a bundle's three installers: any edition's, or `edition`'s."""
    prefix = f"{release.STUDIO['publisher']} {STORE['bundle']['name']}".replace(" ", "-")
    match = re.match(re.escape(prefix) + r"-(\d{4})-(\d+\.\d+\.\d+)", name)
    if not match or (edition is not None and int(match[1]) != edition):
        return False
    return name in release.assets(stem(match[2], int(match[1]))).values()


def check_version(version: str) -> None:
    """Three numbers, each a valid Windows file version field (the NSIS VIProductVersion)."""
    match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", version)
    if not match or any(int(part) > 65535 for part in match.groups()):
        raise ValueError(f"Bundle version must be three numbers no greater than 65535, not {version!r}")


def _as_release_entry(raw: object) -> ReleaseEntry:
    if not isinstance(raw, dict):
        raise ValueError(f"Expected a release JSON object, got {type(raw).__name__}")
    entry: ReleaseEntry = {}
    if isinstance(raw.get("tag_name"), str):
        entry["tag_name"] = raw["tag_name"]
    if isinstance(raw.get("draft"), bool):
        entry["draft"] = raw["draft"]
    if isinstance(raw.get("prerelease"), bool):
        entry["prerelease"] = raw["prerelease"]
    raw_assets = raw.get("assets")
    if isinstance(raw_assets, list):
        entry["assets"] = [str(a) for a in raw_assets]
    elif raw_assets is None and "assets" in raw:
        entry["assets"] = None
    return entry


def read_releases(text: str) -> list[ReleaseEntry]:
    text = text.strip()
    if text.startswith("["):
        parsed: object = json.loads(text)
        if not isinstance(parsed, list):
            raise ValueError("Expected a JSON array of releases")
        return [_as_release_entry(item) for item in parsed]
    return [_as_release_entry(json.loads(line)) for line in text.splitlines() if line.strip()]


def _newest(releases: Sequence[ReleaseEntry]) -> dict[str, str]:
    """The newest published release tag under each slug, former slugs too."""
    newest: dict[str, tuple[tuple[int, ...], str]] = {}
    for entry in releases:
        tag_name = entry.get("tag_name") or ""
        match = TAG.fullmatch(tag_name)
        if not match or entry.get("draft") or entry.get("prerelease"):
            continue
        key = tuple(int(part) for part in match["version"].split("."))
        slug = match["slug"]
        if slug not in newest or key > newest[slug][0]:
            newest[slug] = (key, tag_name)
    return {slug: tag for slug, (_, tag) in newest.items()}


def installer_products(edition: int, *, private: bool = False) -> list[str]:
    paid = release.edition_products(edition)
    include_free = edition >= 2027 and (private or release.catalog.paid_listed())
    return [
        slug
        for slug, item in release.PRODUCTS.items()
        if slug in paid
        or (include_free and item["tier"] == "free" and release.catalog.stage(item) == release.catalog.RELEASED)
    ]


def renamed_since_release(releases: Sequence[ReleaseEntry], edition: int = release.EDITION) -> str:
    """Why no bundle can be made while one of the edition's products has published releases under its former slugs
    only, and "" when none has. The bundle builds each release from products/<slug> at its tag, which an old tag
    doesn't hold, and a bundle without the product would take it away from the edition's owners."""
    newest, former = _newest(releases), release.catalog.former()
    waiting = [
        f"{release.PRODUCTS[slug]['name']} ({newest[old['slug']]})"
        for slug in installer_products(edition)
        if slug not in newest
        for old in former.get(slug, [])
        if old["slug"] in newest
    ]
    return (
        f"Renamed since their newest release: {', '.join(waiting)}. Release each under its new slug" if waiting else ""
    )


def latest(
    releases: Sequence[ReleaseEntry], allow_unreleased: bool = False, edition: int = release.EDITION
) -> tuple[dict[str, str], list[str]]:
    """Each of the edition's products' newest published release tag, and its products with none."""
    if renamed := renamed_since_release(releases, edition):
        raise ValueError(renamed)
    newest = _newest(releases)
    products = installer_products(edition)
    chosen = {slug: newest[slug] for slug in products if slug in newest}
    missing = [slug for slug in products if slug not in newest]
    if missing and not allow_unreleased:
        raise ValueError(
            "No published release for "
            + ", ".join(missing)
            + ": release them first, or leave them out with --allow-unreleased"
        )
    if not chosen:
        raise ValueError("No paid product has a published release")
    return chosen, missing


def plan(
    releases: Sequence[ReleaseEntry],
    records: str | Path,
    version: str,
    allow_unreleased: bool = False,
    edition: int = release.EDITION,
) -> BundleManifest:
    """The bundle manifest: each chosen release checked against its own release.json."""
    check_version(version)
    chosen, missing = latest(releases, allow_unreleased, edition)
    return assemble(chosen, missing, records, version, edition)


def draft_plan(records: Path, version: str, source: str) -> BundleManifest:
    check_version(version)
    if not re.fullmatch("[0-9a-f]{40}", source):
        raise ValueError("Expected the full main commit of the private releases")
    repo = release.STUDIO["repository"].removeprefix("https://github.com/")
    chosen = {}
    for slug in installer_products(release.EDITION, private=True):
        tag = release.product(slug)["tag"]
        path = records / f"{slug}.json"
        draft = subprocess.run(
            [
                "gh",
                "release",
                "view",
                tag,
                "--repo",
                repo,
                "--json",
                "isDraft,targetCommitish",
                "--jq",
                ".isDraft, .targetCommitish",
            ],
            check=True,
            capture_output=True,
            text=True,
        )
        if draft.stdout.splitlines() != ["true", source]:
            raise ValueError(f"{tag} is not a private draft at {source}")
        subprocess.run(
            ["gh", "release", "download", tag, "--repo", repo, "-p", "release.json", "-O", str(path)], check=True
        )
        metadata = json.loads(path.read_bytes())
        workflow = metadata.get("workflowSource", source)
        if not isinstance(workflow, str) or not re.fullmatch("[0-9a-f]{40}", workflow):
            raise ValueError(f"Invalid workflow source for {tag}")
        subprocess.run(
            [
                "gh",
                "attestation",
                "verify",
                str(path),
                "--repo",
                repo,
                "--signer-workflow",
                repo + "/.github/workflows/release.yml",
                "--source-ref",
                "refs/heads/main",
                "--source-digest",
                workflow,
            ],
            check=True,
            stdout=subprocess.DEVNULL,
        )
        if metadata.get("source") != source or metadata.get("formats") != [*release.FORMATS, "AAX"]:
            raise ValueError(f"{tag} needs all formats and the approved source")
        chosen[slug] = tag
    return assemble(chosen, [], records, version, release.EDITION)


def assemble(
    chosen: dict[str, str], missing: list[str], records: str | Path, version: str, edition: int
) -> BundleManifest:
    products: list[BundleProduct] = []
    for slug, tag in chosen.items():
        metadata = json.loads((Path(records) / f"{slug}.json").read_text())
        item = release.from_record(release.product(slug), metadata)
        tag_match = TAG.fullmatch(tag)
        if tag_match is None or item["version"] != tag_match["version"]:
            raise ValueError(f"{tag} carries a release.json for version {item['version']}")
        source = metadata.get("source")
        if not isinstance(source, str) or not re.fullmatch(r"[a-f0-9]{40}", source):
            raise ValueError(f"{tag}'s release.json has no full source commit")
        products.append(
            {
                "slug": slug,
                "name": item["name"],
                "version": item["version"],
                "tag": tag,
                "source": source,
                "bundle": item["bundle"],
                "license": item["license"],
                "plugins": release.plugins(item),
                **({"aaxPayloads": item["aaxPayloads"]} if "aaxPayloads" in item else {}),
                **({"aaxSource": item["aaxSource"]} if "aaxSource" in item else {}),
            }
        )
    publisher, name = release.STUDIO["publisher"], title(edition)
    return {
        "name": name,
        "edition": edition,
        "publisher": publisher,
        "website": release.STUDIO["website"],
        "repository": release.STUDIO["repository"],
        "version": version,
        "folder": f"{publisher} {name}",
        "files": release.assets(stem(version, edition)),
        "products": products,
        "unreleased": missing,
    }


def _version_key(version: str) -> tuple[int, ...]:
    return tuple(int(part) for part in version.split("."))


def delivered(archived: Sequence[ReleaseEntry], edition: int = release.EDITION) -> tuple[str, str, bool] | None:
    """The edition's newest bundle in the installer archive, from its releases (each with `assets`, a
    list of names): (tag, version, whether it holds bundle.json), or None when it holds none."""
    found: list[tuple[str, str, ReleaseEntry]] = []
    for entry in archived:
        tag_name = entry.get("tag_name") or ""
        match = re.fullmatch(rf"{re.escape(ARCHIVE_TAG)}-{edition}/v(?P<version>\d+\.\d+\.\d+)", tag_name)
        if match:
            found.append((match["version"], tag_name, entry))
    if not found:
        return None
    version, tag_name, entry = max(found, key=lambda item: _version_key(item[0]))
    return tag_name, version, "bundle.json" in (entry.get("assets") or [])


def free_version(version: str, taken: Iterable[str]) -> str:
    """`version` (the day's date) unless a bundle already holds it or a newer one: then the day after the
    newest. An installer that meets an older version than the one installed would not upgrade it, and
    two bundles under one name would list two different files under one name."""
    newest = max(taken, key=_version_key, default=None)
    if newest is None or _version_key(version) > _version_key(newest):
        return version
    try:
        year, month, day = _version_key(newest)
        after = datetime.date(year, month, day) + datetime.timedelta(days=1)
        return f"{after.year}.{after.month}.{after.day}"
    except ValueError:
        major, minor, patch = _version_key(newest)
        return f"{major}.{minor}.{patch + 1}"


def stale(
    releases: Sequence[ReleaseEntry],
    version: str,
    delivered_version: str | None = None,
    delivered_manifest: BundleManifest | None = None,
    taken: Iterable[str] = (),
    allow_unreleased: bool = False,
    edition: int = release.EDITION,
) -> tuple[bool, str, str]:
    """Whether to build and deliver a bundle now, the version to deliver it under (free_version of
    `version`), and why: only when a product's newest published release is not the one the newest
    delivered bundle holds. `taken` holds the versions of the bundles the store lists: the archive
    keeps a bundle before the store gets it, so an archived bundle the store lacks was never delivered. The
    bundle waits, and the last one stays on sale, while a product has no release under its new slug."""
    if renamed := renamed_since_release(releases, edition):
        return False, version, f"{renamed}: {title(edition)} waits for them."
    chosen, _ = latest(releases, allow_unreleased, edition)
    taken_list = list(taken)
    version = free_version(version, [*taken_list, *([delivered_version] if delivered_version else [])])
    if delivered_manifest is None:
        changed = (
            ["The installer archive holds no record of the newest delivered bundle"]
            if delivered_version or taken_list
            else ["No bundle of this edition is delivered yet"]
        )
    else:
        held = {p["slug"]: p for p in delivered_manifest["products"]}
        changed = []
        for slug, tag in chosen.items():
            tag_match = TAG.fullmatch(tag)
            assert tag_match is not None
            name, now = release.PRODUCTS[slug]["name"], tag_match["version"]
            if slug not in held:
                changed.append(f"{name} {now} is new")
            elif held[slug]["tag"] != tag:
                changed.append(f"{name} {held[slug]['version']} is now {now}")
        retired = release.catalog.archive()
        changed += [
            f"{held[slug]['name']} is retired"
            if slug in retired
            else f"{held[slug]['name']} has no published release now"
            for slug in held
            if slug not in chosen
        ]
        if delivered_version not in taken_list:
            changed.insert(0, f"{title(edition)} {delivered_version} is archived but not in the store")
    newest = f"{title(edition)} {delivered_version}" if delivered_version else title(edition)
    if not changed:
        return False, version, f"{newest} holds every paid product's newest release."
    return True, version, "; ".join(changed) + f": delivering {title(edition)} {version}."


def field(manifest: Mapping[str, object], key: str) -> str:
    value: object = manifest
    for part in key.split("."):
        if not isinstance(value, Mapping):
            raise KeyError(part)
        value = value[part]
    if isinstance(value, (dict, list)):
        raise ValueError(f"{key} is not a single value")
    return str(value)


def rows(manifest: BundleManifest) -> str:
    """One tab-separated line per product for the shell scripts: slug, name, version, bundle id."""
    return "".join(f"{p['slug']}\t{p['name']}\t{p['version']}\t{p['bundle']}\n" for p in manifest["products"])


def plugins(manifest: BundleManifest) -> str:
    """One tab-separated line per plug-in for the shell scripts: slug, product name, version, plug-in key, plug-in
    name and its formats, comma-separated."""
    return "".join(
        f"{p['slug']}\t{p['name']}\t{p['version']}\t{plugin['key']}\t{plugin['name']}\t{','.join(plugin['formats'])}\n"
        for p in manifest["products"]
        for plugin in p["plugins"]
    )


def product_plugins(manifest: BundleManifest, slug: str) -> str:
    """One product's plug-ins as `release.py plugins` lists them (key, name, bundle id, formats), but as its release
    recorded them, which may be fewer than this checkout builds: what macos-components.sh and windows-test.ps1
    package and check for the bundle."""
    found = [p for p in manifest["products"] if p["slug"] == slug]
    if not found:
        raise ValueError(f"{slug} is not in the bundle")
    return "".join(
        f"{plugin['key']}\t{plugin['name']}\t{plugin['bundle']}\t{','.join(plugin['formats'])}\n"
        for plugin in found[0]["plugins"]
    )


def env(manifest: BundleManifest) -> dict[str, str]:
    has_clap = any("CLAP" in plugin["formats"] for p in manifest["products"] for plugin in p["plugins"])
    folders = "system VST3 and CLAP folders" if has_clap else "system VST3 folder"
    return {
        "BUNDLE_NAME": manifest["name"],
        "BUNDLE_VERSION": manifest["version"],
        "BUNDLE_EDITION": str(manifest["edition"]),
        "BUNDLE_PLUGIN_FOLDERS": folders,
        "PUBLISHER": manifest["publisher"],
        "WEBSITE": manifest["website"],
        **{platform.upper() + "_FILE": name for platform, name in manifest["files"].items()},
    }


def summary(manifest: BundleManifest) -> str:
    lines = [
        f"### {manifest['name']} {manifest['version']}",
        "",
        "| Plug-in | Version | Source |",
        "| --- | --- | --- |",
    ]
    lines += [
        f"| {p['name']} | {p['version']} | [`{p['source'][:12]}`]({manifest['repository']}/tree/{p['source']}) |"
        for p in manifest["products"]
    ]
    if manifest["unreleased"]:
        names = ", ".join(release.PRODUCTS[slug]["name"] for slug in manifest["unreleased"])
        lines += ["", f"Left out, with no published release yet: {names}."]
    return "\n".join(lines) + "\n"


def distribution(manifest: BundleManifest) -> str:
    """Installer's distribution.xml: enforces the minimum macOS version and shows one visible,
    preselected checkbox per plug-in with expandable format choices (AU, VST3, CLAP where its release has one,
    Standalone).

    customize="always" opens the Installation Type screen on the list of choices, so the buyer sees
    the checkboxes without first pressing Customize. macos-welcome.py adds the title and welcome."""
    root = ET.Element("installer-gui-script", minSpecVersion="2")
    ET.SubElement(
        root, "options", {"customize": "always", "require-scripts": "false", "hostArchitectures": "x86_64,arm64"}
    )
    volume_check = ET.SubElement(root, "volume-check")
    allowed = ET.SubElement(volume_check, "allowed-os-versions")
    ET.SubElement(allowed, "os-version", min=release.macos_min_version())
    outline = ET.SubElement(root, "choices-outline")
    for p in manifest["products"]:
        parent = ET.SubElement(outline, "line", choice=p["slug"])
        for component, _, _, _ in release.mac_format_groups(p["plugins"]):
            ET.SubElement(parent, "line", choice=f"{p['slug']}-{component}")
    for p in manifest["products"]:
        description = f"{p['name']} {p['version']}: " + release.installs(p["plugins"][0], "macos") + "."
        choice = ET.SubElement(
            root,
            "choice",
            {
                "id": p["slug"],
                "visible": "true",
                "start_selected": "true",
                "title": p["name"],
                "description": description,
            },
        )
        ET.SubElement(choice, "pkg-ref", id=f"{p['bundle']}.notices")
        for component, title, noun, ids in release.mac_format_groups(p["plugins"]):
            fmt_desc = f"{p['name']} {p['version']} {noun}."
            sub = ET.SubElement(
                root,
                "choice",
                {
                    "id": f"{p['slug']}-{component}",
                    "visible": "true",
                    "start_selected": "true",
                    "title": title,
                    "description": fmt_desc,
                },
            )
            for identifier in ids:
                ET.SubElement(sub, "pkg-ref", id=identifier)
    for p in manifest["products"]:
        for identifier, file in release.mac_packages(p["slug"], p["bundle"], p["plugins"]):
            ref = ET.SubElement(root, "pkg-ref", {"id": identifier, "version": p["version"], "onConclusion": "none"})
            ref.text = file
    ET.indent(root)
    return '<?xml version="1.0" encoding="utf-8"?>\n' + ET.tostring(root, encoding="unicode") + "\n"


def _slugs(manifest: BundleManifest) -> list[str]:
    return [p["slug"] for p in manifest["products"]]


def choices(manifest: BundleManifest, only: Collection[str]) -> bytes:
    """An `installer -applyChoiceChangesXML` file that installs only the given plug-ins."""
    unknown = sorted(set(only) - set(_slugs(manifest)))
    if unknown or not only:
        raise ValueError("Choose plug-ins from the bundle, not " + (", ".join(unknown) or "none"))
    return plistlib.dumps(
        [
            {"choiceIdentifier": slug, "choiceAttribute": "selected", "attributeSetting": int(slug in only)}
            for slug in _slugs(manifest)
        ]
    )


def _top_choices(items: Iterable[Mapping[str, object]]) -> Iterator[Mapping[str, object]]:
    for item in items:
        ident = item.get("choiceIdentifier")
        if isinstance(ident, str) and ident.startswith("__ROOT_CHOICE_IDENT"):
            children = item.get("childItems")
            if isinstance(children, list):
                yield from _top_choices(c for c in children if isinstance(c, Mapping))
        else:
            yield item


def check_choices(manifest: BundleManifest, shown: bytes) -> list[str]:
    """Fails unless `installer -showChoicesXML` lists one visible, enabled, preselected choice per
    plug-in in catalogue order, with its visible format choices (AU, VST3, CLAP where its release has one,
    Standalone) nested beneath."""
    parsed: object = plistlib.loads(shown)
    raw_items = [item for item in parsed if isinstance(item, Mapping)] if isinstance(parsed, list) else []
    top = [item for item in _top_choices(raw_items) if item.get("choiceIsVisible")]
    found = [str(item["choiceIdentifier"]) for item in top]
    if found != _slugs(manifest):
        raise ValueError(f"Installer shows {found}, expected {_slugs(manifest)}")
    formats = {
        p["slug"]: [component for component, _, _, _ in release.mac_format_groups(p["plugins"])]
        for p in manifest["products"]
    }
    for item in top:
        ident = str(item["choiceIdentifier"])
        if not item.get("choiceIsEnabled") or item.get("choiceIsSelected") != 1:
            raise ValueError(f"{ident} is not an enabled, preselected choice: {item}")
        raw_children = item.get("childItems")
        children = (
            [child for child in raw_children if isinstance(child, Mapping) and child.get("choiceIsVisible")]
            if isinstance(raw_children, list)
            else []
        )
        child_ids = [str(child["choiceIdentifier"]) for child in children]
        expected_children = [f"{ident}-{fmt}" for fmt in formats[ident]]
        if child_ids != expected_children:
            raise ValueError(f"{ident} shows formats {child_ids}, expected {expected_children}")
        for child in children:
            if not child.get("choiceIsEnabled") or child.get("choiceIsSelected") != 1:
                raise ValueError(f"{child['choiceIdentifier']} is not an enabled, preselected choice: {child}")
    return found


def _section(slug: str) -> str:
    return "SEC_" + slug.upper().replace("-", "_")


def manuals(manifest: BundleManifest, payloads: str | Path) -> list[str]:
    """Gives each product's payload, PAYLOADS/<slug>/, the manual its installers pack beside LICENSE. bundle.yml's
    payload job writes it from the release's own tag when the tag has web/scripts/manual.ts, so it describes the
    bundled version. A release from before then gets this checkout's manual, which says it may describe a newer
    version than the one bundled. Returns the products that got this checkout's."""
    newest: list[str] = []
    for item in manifest["products"]:
        folder = Path(payloads, item["slug"])
        slug = item["slug"]
        staged = folder / "LICENSE"
        current = release.ROOT / "products" / slug / "LICENSE"
        if (
            item["license"] != release.PRODUCTS[slug]["license"]
            or not staged.is_file()
            or staged.read_text(encoding="utf-8") != current.read_text(encoding="utf-8")
        ):
            raise ValueError(
                f"{slug} {item['version']}: the released LICENSE must match the catalogue and bundle. "
                "Publish the product with its current licence before rebuilding All Plugins."
            )
        if not (folder / release.manual_name(item["name"])).is_file():
            release.manual(item["slug"], folder, item["version"], newest=True)
            newest.append(item["slug"])
    return newest


def nsis(manifest: BundleManifest) -> str:
    """windows-bundle.nsi's generated part: one section per plug-in, and the functions that need
    every section's index (command-line choice, the empty-choice check, keeping newer installed
    plug-ins, removal by folder)."""
    q = release.nsis_string
    products = manifest["products"]
    out = ["; Generated by factory/release/bundle.py from the bundle manifest. Do not edit.", ""]
    for p in products:
        out += [
            f"Section {q(p['name'])} {_section(p['slug'])}",
            *(
                f"  !insertmacro InstallAax {q(p['slug'])} {q(plugin['name'])}"
                for plugin in p["plugins"]
                if "AAX" in plugin["formats"]
            ),
            f"  !insertmacro InstallProduct {q(p['slug'])} {q(p['name'])} {q(p['version'])}",
            *(
                f"  !insertmacro InstallClap {q(p['slug'])} {q(plugin['name'])}"
                for plugin in p["plugins"]
                if "CLAP" in plugin["formats"]
            ),
            *release.drop_former_entries(p["slug"], f"$INSTDIR\\{p['name']}"),
            "SectionEnd",
            "",
        ]
    out += [
        "; /PLUGINS=tract-form,cutline installs only those plug-ins (a silent install takes them all).",
        "Function SelectFromCommandLine",
        "  ${GetParameters} $R0",
        "  ClearErrors",
        '  ${GetOptions} $R0 "/PLUGINS=" $R1',
        "  ${IfNot} ${Errors}",
    ]
    for p in products:
        out += [
            f'    ${{StrLoc}} $R2 ",$R1," {q("," + p["slug"] + ",")} ">"',
            '    ${If} $R2 == ""',
            f"      !insertmacro UnselectSection ${{{_section(p['slug'])}}}",
            "    ${EndIf}",
        ]
    out += [
        "  ${EndIf}",
        "FunctionEnd",
        "",
        "; $R9: how many plug-ins are chosen.",
        "Function CountChosen",
        "  StrCpy $R9 0",
    ]
    for p in products:
        out += [f"  ${{If}} ${{SectionIsSelected}} ${{{_section(p['slug'])}}}", "    IntOp $R9 $R9 + 1", "  ${EndIf}"]
    out += [
        "FunctionEnd",
        "",
        "; A plug-in installed in a newer version than the bundle's is kept, never replaced.",
        "Function KeepNewerInstalled",
        "  SetRegView 64",
    ]
    for p in products:
        kept = f"${{{_section(p['slug'])}}}", q(p["name"]), q(p["version"])
        out.append(f"  !insertmacro KeepNewer {kept[0]} {q(p['slug'])} {kept[1]} {kept[2]}")
        out += [
            f"  !insertmacro KeepNewerFormer {kept[0]} {q(old)} {kept[1]} {kept[2]}"
            for old in release.former_slugs(p["slug"])
        ]
    out += [
        "FunctionEnd",
        "",
        "; Each plug-in's folder holds a copy of the one uninstaller, which removes that plug-in.",
        "Function un.RemoveFolder",
        '  ${un.GetFileName} "$INSTDIR" $R0',
    ]
    for index, p in enumerate(products):
        out += [
            f"  ${{{'If' if index == 0 else 'ElseIf'}}} $R0 == {q(p['name'])}",
            *(
                f"    !insertmacro RemoveClap {q(plugin['name'])}"
                for plugin in p["plugins"]
                if "CLAP" in plugin["formats"]
            ),
            *(
                f"    !insertmacro HbaRemoveAax {q(plugin['name'])}"
                for plugin in p["plugins"]
                if "AAX" in plugin["formats"]
            ),
            *release.drop_former_entries(p["slug"], "$INSTDIR"),
            f"    !insertmacro RemoveProduct {q(p['slug'])} {q(p['name'])}",
        ]
    out += [
        "  ${Else}",
        "    SetErrorLevel 2",
        '    Abort "$INSTDIR is not a plug-in folder of this bundle."',
        "  ${EndIf}",
        "FunctionEnd",
        "",
        "!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN",
    ]
    for p in products:
        description = f"{p['name']} {p['version']}: " + release.installs(p["plugins"][0], "windows") + "."
        out.append(f"  !insertmacro MUI_DESCRIPTION_TEXT ${{{_section(p['slug'])}}} {q(description)}")
    out += ["!insertmacro MUI_FUNCTION_DESCRIPTION_END", ""]
    return "\n".join(out)


def sign_list(manifest: BundleManifest, payloads: str | Path) -> list[str]:
    """The Windows payload binaries Artifact Signing signs before NSIS packs them."""
    return [
        file
        for p in manifest["products"]
        for file in release.sign_list(p["plugins"], PureWindowsPath(payloads, p["slug"]))
    ]


def install_txt(manifest: BundleManifest) -> str:
    names = "\n".join(
        f"  {p['name']} {p['version']}  {manifest['repository']}/tree/{p['source']}/products/{p['slug']}"
        for p in manifest["products"]
    )
    if any("CLAP" in plugin["formats"] for p in manifest["products"] for plugin in p["plugins"]):
        holds = "its VST3 plug-in, its CLAP plug-in where its release has one, its standalone app"
        places = "VST3s into ~/.vst3/, CLAPs into ~/.clap/"
    else:
        holds = "its VST3 plug-in, standalone app"
        places = "VST3s into ~/.vst3/"
    first = manifest["products"][0]["name"]
    command = first.lower().replace(" ", "-")
    return f"""{manifest["publisher"]}
{manifest["website"]}

{manifest["name"]} {manifest["version"]} — Ubuntu 26.04 x86_64

Each plug-in has its own directory with {holds}, LICENSE and its manual,
<plug-in> manual.html, which links to its newest copy on {manifest["website"]}.
Close your host and run ./install.sh in this directory. Without sudo, it copies each plug-in's
{places} and app into ~/.local/bin ({first}'s as {command}),
and says what it replaced. Then rescan plug-ins in your host.
To install only some, name them: ./install.sh "{first}"
To uninstall, run ./install.sh --uninstall, naming plug-ins or not: it removes what install.sh installed,
and nothing else.

Included, each with the source and dependency pins it was built from:
{names}
"""


def install_list(manifest: BundleManifest) -> str:
    """install.sh's list: each plug-in's directory, the name it is installed and removed by, and its version."""
    return "".join(f"{p['name']}\t{p['name']}\t{p['version']}\n" for p in manifest["products"])


def note(manifest: BundleManifest, template: str) -> str:
    """The edition's read-me note: its committed text, then the plug-ins and versions the newest
    bundle holds, since the installers' names carry only the bundle's version."""
    lines = [f"  {p['name']} {p['version']}" for p in manifest["products"]]
    return (
        template.rstrip() + f"\n\n\nThe {manifest['name']} installers, {manifest['version']}\n\n"
        f"The installers with {manifest['version']} at the end of their names hold:\n\n"
        + "\n".join(lines)
        + "\n\nA plug-in's own installers listed here may be newer.\n"
    )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    draft = commands.add_parser("draft")
    draft.add_argument("--records", type=Path, required=True)
    draft.add_argument("--version", required=True)
    draft.add_argument("--source", required=True)
    for name in ("latest", "plan", "delivered", "stale"):
        command = commands.add_parser(name)
        command.add_argument("--releases", type=Path, required=True)
        command.add_argument("--edition", type=int, default=release.EDITION)
        if name != "delivered":
            command.add_argument("--allow-unreleased", action="store_true")
        if name == "plan":
            command.add_argument("--records", type=Path, required=True)
        if name in ("plan", "stale"):
            command.add_argument("--version", required=True)
        if name == "stale":
            command.add_argument("--delivered-version", default="")
            command.add_argument("--delivered", type=Path)
            command.add_argument("--taken", type=Path)
    for name in (
        "env",
        "rows",
        "plugins",
        "product-plugins",
        "summary",
        "distribution",
        "install-txt",
        "install-list",
        "field",
        "choices",
        "check-choices",
        "nsis",
        "manuals",
        "sign-list",
        "note",
    ):
        command = commands.add_parser(name)
        command.add_argument("manifest", type=Path)
        if name == "field":
            command.add_argument("key")
        if name == "product-plugins":
            command.add_argument("product")
        if name == "choices":
            command.add_argument("--only", nargs="+", required=True)
        if name in ("check-choices", "nsis"):
            command.add_argument("path", type=Path)
        if name in ("sign-list", "manuals"):
            command.add_argument("payloads")
        if name == "note":
            command.add_argument("template", type=Path)
            command.add_argument("output", type=Path)
    args = parser.parse_args()
    # LF on every OS: Windows text mode would end lines in CR LF, and the signing action splits the
    # sign-list's GITHUB_OUTPUT value on LF alone, leaving a CR on every path but the last.
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(newline="\n")
    try:
        run(args)
    except ValueError as error:
        parser.exit(1, f"bundle.py {args.command}: {error}\n")


def run(args: argparse.Namespace) -> None:
    if args.command == "draft":
        print(json.dumps(draft_plan(args.records, args.version, args.source)))
        return
    if args.command in ("latest", "plan", "delivered", "stale"):
        releases = read_releases(args.releases.read_text())
        if args.command == "delivered":
            found = delivered(releases, args.edition)
            if found:
                tag, version, recorded = found
                print(f"{tag}\t{version}\t{'recorded' if recorded else 'unrecorded'}")
        elif args.command == "stale":
            manifest = json.loads(args.delivered.read_text()) if args.delivered else None
            check_version(args.version)
            taken = args.taken.read_text().split() if args.taken else ()
            due, version, reason = stale(
                releases,
                args.version,
                args.delivered_version or None,
                manifest,
                taken,
                args.allow_unreleased,
                args.edition,
            )
            check_version(version)
            print(f"{str(due).lower()}\t{version}\t{reason}")
        elif args.command == "latest":
            chosen, missing = latest(releases, args.allow_unreleased, args.edition)
            for slug in missing:
                print(f"Leaving out {slug}: it has no published release", file=sys.stderr)
            sys.stdout.write("".join(f"{slug}\t{tag}\n" for slug, tag in chosen.items()))
        else:
            print(json.dumps(plan(releases, args.records, args.version, args.allow_unreleased, args.edition), indent=2))
        return
    manifest = json.loads(args.manifest.read_text())
    if args.command == "env":
        target = os.environ.get("GITHUB_ENV")
        lines = "".join(f"{key}={value}\n" for key, value in env(manifest).items())
        if target:
            with open(target, "a", encoding="utf-8") as out:
                out.write(lines)
        else:
            sys.stdout.write(lines)
    elif args.command == "rows":
        sys.stdout.write(rows(manifest))
    elif args.command == "plugins":
        sys.stdout.write(plugins(manifest))
    elif args.command == "product-plugins":
        sys.stdout.write(product_plugins(manifest, args.product))
    elif args.command == "summary":
        sys.stdout.write(summary(manifest))
    elif args.command == "distribution":
        sys.stdout.write(distribution(manifest))
    elif args.command == "install-txt":
        sys.stdout.write(install_txt(manifest))
    elif args.command == "install-list":
        sys.stdout.write(install_list(manifest))
    elif args.command == "field":
        print(field(manifest, args.key))
    elif args.command == "choices":
        sys.stdout.buffer.write(choices(manifest, args.only))
    elif args.command == "check-choices":
        found = check_choices(manifest, args.path.read_bytes())
        print(f"Installer lists {len(found)} preselected plug-ins: " + ", ".join(found), file=sys.stderr)
    elif args.command == "nsis":
        # NSIS reads an include without a byte order mark in the system code page.
        args.path.write_text(nsis(manifest), encoding="utf-8-sig")
    elif args.command == "manuals":
        for slug in manuals(manifest, args.payloads):
            print(f"{slug}: its release has no manual of its own; packing the newest, which says so", file=sys.stderr)
    elif args.command == "sign-list":
        print("\n".join(sign_list(manifest, args.payloads)))
    elif args.command == "note":
        args.output.write_text(note(manifest, args.template.read_text(encoding="utf-8")), encoding="utf-8")


if __name__ == "__main__":
    main()
