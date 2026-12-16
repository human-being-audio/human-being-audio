"""The studio's catalog, studio.json, as every factory script reads it.

Each product in `products` has code under products/<slug>/ that CI builds and tests. Its optional `stage` says how
far it has gone:

    development   merged, never released: release.py refuses it, and neither the store nor the site shows it
    experiment    released for free on GitHub, and only on the site's unlisted lab page
    (none)        released: on the site with its page, manual and changelog, in the store when its tier is paid

`archive` holds the retired products: their code is gone, their final release tag holds it, and no product in
`products` may take their slug, name, bundle ID or plug-in codes again. factory/release/README.md ("A product's
stage") walks through each step. Standard library only, Python 3.9.
"""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RELEASED = "released"
DEVELOPMENT = "development"
EXPERIMENT = "experiment"
STAGES = (DEVELOPMENT, EXPERIMENT)


def studio(root=ROOT):
    """studio.json, parsed."""
    return json.loads((Path(root) / "studio.json").read_text(encoding="utf-8"))


def products(root=ROOT):
    """Every product with code in products/, by slug, in catalogue order."""
    return studio(root)["products"]


def stage(item):
    """A product's stage: development, experiment, or released when it names none."""
    if "stage" not in item:
        return RELEASED
    found = item["stage"]
    if found not in STAGES:
        raise ValueError(
            f"{item.get('name')}'s stage is {found!r}: set it to {' or '.join(STAGES)}, or remove it "
            "for a released product"
        )
    return found


def is_releasable(item):
    """Whether release.yml may release the product: released, or an experiment released for free."""
    return stage(item) != DEVELOPMENT


def is_sold(item):
    """Whether the store sells the product: released, and paid."""
    return stage(item) == RELEASED and item.get("tier") == "paid"


def archive(root=ROOT):
    """The retired products, by slug: their identity and final release, kept as a record."""
    return studio(root).get("archive", {})
