"""Recheck a complete pair of AAX catalogues on the Mac. Never distribute the private inputs."""

from __future__ import annotations

import argparse
import csv
import hashlib
import tempfile
from pathlib import Path

import aax
import aax_pages
import aax_validator


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require_catalogue(directory: Path) -> None:
    expected = {aax.build_bundle(slug).name for slug in aax.PRODUCTS}
    found = {p.name for p in directory.glob("*.aaxplugin")}
    if found != expected:
        raise ValueError(f"{directory}: check missing or extra bundles {sorted(found ^ expected)}")


def fingerprints(bundle: Path, slug: str, windows: bool) -> tuple[str, str]:
    contents = bundle / "Contents"
    binary = contents / "x64" / bundle.name if windows else contents / "MacOS" / aax.product(slug)["name"]
    return digest(binary), digest(contents / "Resources/HBA.xml")


def qualify(mac: Path, windows: Path, dsh: Path, output: Path) -> None:
    if output.exists() or output.is_symlink():
        raise FileExistsError(output)
    # The Windows build can still be running while the Mac validator owns its local port.
    require_catalogue(mac)
    validated = {}
    for slug in aax.PRODUCTS:
        bundle = mac / aax.build_bundle(slug).name
        aax.check(bundle, slug, False)
        validated[slug] = fingerprints(bundle, slug, False)
        aax_validator.run(dsh, bundle, slug, aax.instrument(slug))
    require_catalogue(mac)
    require_catalogue(windows)
    # A failed validator run must never leave a partial report that looks complete.
    with tempfile.TemporaryDirectory(dir=output.parent) as work:
        report = Path(work) / "checks.tsv"
        with report.open("w", encoding="utf-8", newline="") as file:
            rows = csv.writer(file, delimiter="\t")
            rows.writerow(
                [
                    "Product",
                    "Slug",
                    "Version",
                    "Bundle ID",
                    "Mapped controls",
                    "Registered layouts",
                    "Mac Avid checks passed",
                    "Mac universal",
                    "Windows x64",
                    "Mac binary SHA256",
                    "Windows binary SHA256",
                    "Page table SHA256",
                ]
            )
            for slug in aax.PRODUCTS:
                item = aax.product(slug)
                synth = aax.instrument(slug)
                bundle = aax.build_bundle(slug).name
                apple, win = mac / bundle, windows / bundle
                before = fingerprints(win, slug, True)
                aax.check(win, slug, True)
                aax.check(apple, slug, False)
                if (
                    before != fingerprints(win, slug, True)
                    or validated[slug] != fingerprints(apple, slug, False)
                    or before[1] != validated[slug][1]
                ):
                    raise ValueError(f"{slug}: payload changed or page tables differ")
                rows.writerow(
                    [
                        item["name"],
                        slug,
                        item["version"],
                        item["bundle"],
                        len(aax_pages.controls(slug)),
                        len(aax_pages.layouts(slug, synth)),
                        len(aax_validator.CHECKS),
                        "pass",
                        "pass",
                        validated[slug][0],
                        before[0],
                        before[1],
                    ]
                )
        report.rename(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("mac", "windows", "dsh", "output"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    qualify(args.mac, args.windows, args.dsh, args.output)
