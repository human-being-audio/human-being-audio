"""The studio's catalog, studio.json, as every factory script reads it.

Each product in `products` has code under products/<slug>/ that CI builds and tests. Its optional `stage` says how
far it has gone:

    development   merged, never released: release.py refuses it, and neither the store nor the site shows it
    experiment    released for free on GitHub, and only on the site's unlisted lab page
    (none)        released: on the site with its page, manual and changelog, in the store when its tier is paid

While the website's PAID_PRODUCTS_LISTED (web/lib/listing.ts) is off, a released paid product is on neither the site
nor its store: paid_listed() reads that one switch, and is_listed() says what the site shows.

`archive` holds the retired products: their code is gone, their final release tag holds it, and no product in
`products` may take their slug, name, bundle ID or plug-in codes again. factory/release/README.md ("A product's
stage") walks through each step. Standard library only, Python 3.9.
"""

from __future__ import annotations

import json
import re
from collections.abc import Mapping
from pathlib import Path
from typing import Literal, TypedDict, cast

ROOT = Path(__file__).resolve().parents[1]
RELEASED: Literal["released"] = "released"
DEVELOPMENT: Literal["development"] = "development"
EXPERIMENT: Literal["experiment"] = "experiment"
STAGES: tuple[Literal["development"], Literal["experiment"]] = (DEVELOPMENT, EXPERIMENT)
LISTING = "web/lib/listing.ts"
FORMER_NAMES = "factory/release/former-names.json"
_PAID_LISTED = re.compile(r"^export const PAID_PRODUCTS_LISTED: boolean = (true|false);$", re.M)

Stage = Literal["released", "development", "experiment"]
PlatformKey = Literal["macos", "windows", "linux"]


class _CompanionOptional(TypedDict, total=False):
    artifacts: str


class CompanionRecord(_CompanionOptional):
    name: str
    bundle: str
    pluginCode: str


class _ProductOptional(TypedDict, total=False):
    kind: str
    stage: str
    price: int
    firstEdition: int
    companions: dict[str, CompanionRecord]


class ProductRecord(_ProductOptional):
    name: str
    bundle: str
    manufacturerCode: str
    pluginCode: str
    artifacts: str
    tier: str
    license: str


class _FormerOptional(TypedDict, total=False):
    bundle: str
    pluginCode: str


class FormerRecord(_FormerOptional):
    slug: str
    name: str


class _ArchiveOptional(TypedDict, total=False):
    companions: dict[str, CompanionRecord]


class ArchiveRecord(_ArchiveOptional):
    name: str
    bundle: str
    manufacturerCode: str
    pluginCode: str
    license: str
    finalRelease: str
    retired: str


class StoreBundleConfig(TypedDict):
    name: str
    price: int
    edition: int


class StoreConfig(TypedDict):
    provider: str
    polarVersion: str
    currency: str
    bundle: StoreBundleConfig
    storePlatforms: list[PlatformKey]
    archiveRepository: str


class LinuxDistro(TypedDict):
    name: str
    image: str


class _PlatformOptional(TypedDict, total=False):
    asioProduct: str
    minimum: str
    glibc: str
    glibcxx: str
    runsOn: list[LinuxDistro]
    doesNotRunOn: list[LinuxDistro]
    libraries: dict[str, str]
    optionalLibraries: dict[str, str]


class PlatformConfig(_PlatformOptional):
    name: str
    architectures: list[str]
    formats: list[str]
    graphics: str
    runner: str


class _StudioOptional(TypedDict, total=False):
    formerRepository: str
    archive: dict[str, ArchiveRecord]


class StudioCatalog(_StudioOptional):
    publisher: str
    website: str
    repository: str
    store: StoreConfig
    platforms: dict[PlatformKey, PlatformConfig]
    formatsNotOffered: list[str]
    aaxManufacturerCode: str
    products: dict[str, ProductRecord]


def studio(root: str | Path = ROOT) -> StudioCatalog:
    """studio.json, parsed."""
    raw: object = json.loads((Path(root) / "studio.json").read_text(encoding="utf-8"))
    if not isinstance(raw, dict):
        raise ValueError("studio.json must contain a JSON object")
    return cast(StudioCatalog, raw)


def products(root: str | Path = ROOT) -> dict[str, ProductRecord]:
    """Every product with code in products/, by slug, in catalogue order."""
    return studio(root)["products"]


def stage(item: Mapping[str, object]) -> Stage:
    """A product's stage: development, experiment, or released when it names none."""
    if "stage" not in item:
        return RELEASED
    found = item["stage"]
    if found == DEVELOPMENT:
        return DEVELOPMENT
    if found == EXPERIMENT:
        return EXPERIMENT
    raise ValueError(
        f"{item.get('name')}'s stage is {found!r}: set it to {' or '.join(STAGES)}, or remove it for a released product"
    )


def is_releasable(item: Mapping[str, object]) -> bool:
    """Whether release.yml may release the product: released, or an experiment released for free."""
    return stage(item) != DEVELOPMENT


def is_sold(item: Mapping[str, object]) -> bool:
    """Whether the store sells the product: released, and paid."""
    return stage(item) == RELEASED and item.get("tier") == "paid"


def paid_listed(root: str | Path = ROOT) -> bool:
    """Whether the website lists its paid products, and its store sells them: web/lib/listing.ts's switch."""
    found = list(_PAID_LISTED.finditer((Path(root) / LISTING).read_text(encoding="utf-8")))
    if len(found) != 1:
        raise ValueError(
            f"{LISTING} must say `export const PAID_PRODUCTS_LISTED: boolean = true;` or `= false;` "
            "exactly once, on a line of its own: factory/catalog.py reads it there"
        )
    return str(found[0].group(1)) == "true"


def is_listed(item: Mapping[str, object], root: str | Path = ROOT) -> bool:
    """Whether the website lists the product, with its page, manual and changelog: released, and free unless the site
    lists its paid products (paid_listed)."""
    return stage(item) == RELEASED and (item.get("tier") != "paid" or paid_listed(root))


def former(root: str | Path = ROOT) -> dict[str, list[FormerRecord]]:
    """What each renamed product was called before, by its present slug: every former slug and name, with the bundle
    ID and plug-in code hosts knew it by. The one table of old names: the site's release lookup reads it too
    (web/lib/former-names.ts)."""
    path = Path(root) / FORMER_NAMES
    if not path.is_file():
        return {}
    raw: object = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(raw, dict):
        raise ValueError(f"{FORMER_NAMES} must contain a JSON object")
    return cast("dict[str, list[FormerRecord]]", raw)


def archive(root: str | Path = ROOT) -> dict[str, ArchiveRecord]:
    """The retired products, by slug: their identity and final release, kept as a record."""
    return studio(root).get("archive", {})
