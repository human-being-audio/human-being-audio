"""Prepare product-scoped GitHub releases from the native CMake project version."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
STUDIO = json.loads((ROOT / "studio.json").read_text())
PRODUCTS = STUDIO["products"]
# A paid product's installers for these platforms are sold through the store and never
# published on GitHub; its other assets (Linux, release.json, SHA256SUMS) stay public.
STORE_PLATFORMS = tuple(STUDIO["store"]["storePlatforms"])
# The All Plugins bundle sells in yearly editions. A paid product belongs to every edition from its
# firstEdition on, so an edition holds the catalogue up to the end of its year and its buyers keep
# getting updates to those products afterwards. EDITION is the one on sale.
EDITION = STUDIO["store"]["bundle"]["edition"]


def edition_key(year):
    """An edition's key in POLAR_BENEFITS, and in the website's POLAR_PRODUCT_IDS."""
    return f"edition-{year}"


def edition_products(year):
    """The paid products in the edition of `year`, in catalogue order."""
    return [slug for slug, settings in PRODUCTS.items()
            if settings["tier"] == "paid" and settings["firstEdition"] <= year]


def assets(stem):
    """Each platform's package name for a product or bundle file stem such as Tract-Form-2.0.1."""
    return {"macos": stem + ".pkg", "windows": stem + "-windows-x64.exe",
            "linux": stem + "-ubuntu-26.04-x86_64.tar.gz"}


def product(slug):
    settings = PRODUCTS[slug]
    source = ROOT / "products" / slug
    project = (source / "CMakeLists.txt").read_text()
    version, = re.findall(r"(?im)^project\(\w+\s+VERSION\s+(\d+\.\d+\.\d+)\s", project)
    stem = settings["name"].replace(" ", "-") + "-" + version
    return dict(settings, slug=slug, version=version, tag=f"{slug}/v{version}", assets=assets(stem))


def store_files(item):
    """The installers a paid product sells through the store instead of the public release."""
    if item["tier"] == "free":
        return []
    if item["tier"] != "paid":
        raise ValueError(f"Unknown tier {item['tier']!r} for {item['slug']}")
    return [item["assets"][platform] for platform in STORE_PLATFORMS]


def is_store_file(slug, name):
    """Whether a file name is one of the installers a paid product sells through the store, at any
    version: Tract-Form-2.0.1.pkg is, the product's read-me note or Linux archive is not."""
    settings = PRODUCTS[slug]
    prefix = settings["name"].replace(" ", "-")
    match = re.match(re.escape(prefix) + r"-(\d+\.\d+\.\d+)", name)
    if not match:
        return False
    return name in store_files(dict(settings, slug=slug, assets=assets(prefix + "-" + match[1])))


def from_record(item, metadata):
    """The product as a published release.json describes it (its version may predate main's)."""
    if metadata.get("product") != item["slug"]:
        raise ValueError(f"release.json is for {metadata.get('product')!r}, not {item['slug']!r}")
    return dict(item, version=metadata["version"],
                assets={platform: row["file"] for platform, row in metadata["downloads"].items()})


def record(item, directory, sha):
    if not re.fullmatch(r"[a-f0-9]{40}", sha):
        raise ValueError("Expected a full source commit SHA")
    downloads = {}
    sums = []
    for os_name, name in item["assets"].items():
        data = (directory / name).read_bytes()
        if not data:
            raise ValueError(f"Empty release package: {name}")
        digest = hashlib.sha256(data).hexdigest()
        downloads[os_name] = dict(file=name, bytes=len(data), sha256=digest)
        sums.append(f"{digest}  {name}")
    metadata = dict(product=item["slug"], version=item["version"], source=sha, downloads=downloads)
    (directory / "release.json").write_text(json.dumps(metadata, indent=2) + "\n")
    (directory / "SHA256SUMS").write_text("\n".join(sums) + "\n")


def notes(item, sha):
    source = ROOT / "products" / item["slug"]
    changelog = (source / "docs/releases" / (item["version"] + ".md")).read_text(encoding="utf-8").strip()
    return (changelog + "\n\n[Source and build instructions](" + STUDIO["repository"] +
            f"/tree/{sha}/products/{item['slug']}). Verify downloads with SHA256SUMS or GitHub artifact attestations.")



def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("env", "record", "notes", "store-files"))
    parser.add_argument("slug", choices=PRODUCTS)
    parser.add_argument("--record", type=Path,
                        help="store-files only: a draft's release.json, whose version names the installers")
    args = parser.parse_args(argv)
    if args.record and args.command != "store-files":
        parser.error("--record applies to store-files only")
    item = product(args.slug)
    if args.command == "notes":
        print(notes(item, os.environ["GITHUB_SHA"]))
        return
    if args.command == "store-files":
        if args.record:
            item = from_record(item, json.loads(args.record.read_text()))
        print("\n".join(store_files(item)))
        return
    if args.command == "record":
        record(item, Path("dist"), os.environ["GITHUB_SHA"])
        return
    artifact_dir = ROOT / "products" / args.slug / "build/release" / item["artifacts"]
    values = dict(PRODUCT=args.slug, NAME=item["name"], VERSION=item["version"], TAG=item["tag"],
                  PUBLISHER=STUDIO["publisher"], WEBSITE=STUDIO["website"], BUNDLE=item["bundle"], ARTIFACTS=artifact_dir,
                  **{platform.upper() + "_FILE": name for platform, name in item["assets"].items()})
    with open(os.environ["GITHUB_ENV"], "a", encoding="utf-8") as out:
        for key, value in values.items():
            print(f"{key}={value}", file=out)


if __name__ == "__main__":
    main()
