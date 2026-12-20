"""Check AAX builds or prepare private signed payloads and installer components locally."""

from __future__ import annotations

import argparse
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import aax_pages
import aax_validator

from release import PRODUCTS, ROOT, product

MAC_LOCATION = "/Library/Application Support/Avid/Audio/Plug-Ins"


def build_bundle(slug: str) -> Path:
    item = PRODUCTS[slug]
    return ROOT / "products" / slug / "build/aax" / item["artifacts"] / "AAX" / (item["name"] + ".aaxplugin")


def instrument(slug: str) -> bool:
    directory = Path(PRODUCTS[slug]["artifacts"]).parent.parent
    cmake = ROOT / "products" / slug / directory / "CMakeLists.txt"
    return bool(re.search(r"^\s*IS_SYNTH\s+TRUE\b", cmake.read_text(encoding="utf-8"), re.MULTILINE))


def check(bundle: Path, slug: str, windows: bool) -> None:
    item = product(slug)
    contents = bundle / "Contents"
    if bundle.name != build_bundle(slug).name or bundle.is_symlink() or any(p.is_symlink() for p in bundle.rglob("*")):
        raise ValueError(f"{slug}: expected a self-contained {build_bundle(slug).name}")
    pages = contents / "Resources/HBA.xml"
    if pages.read_bytes() != aax_pages.resource(slug, instrument(slug)):
        raise ValueError(f"{slug}: rebuild hba_aax to refresh the page tables")
    if windows:
        binary = contents / "x64" / bundle.name
        listing = subprocess.check_output(["llvm-readobj", "--file-headers", "--coff-exports", binary], text=True)
        if "IMAGE_FILE_MACHINE_AMD64" not in listing:
            raise ValueError(f"{slug}: expected Windows x64")
        check_exports(listing, slug)
        resources = subprocess.check_output(["llvm-readobj", "--coff-resources", binary], text=True)
        check_windows_version(resources, slug)
    else:
        info = plistlib.loads((contents / "Info.plist").read_bytes())
        identity = info["CFBundleIdentifier"], info["CFBundleExecutable"], info["CFBundleShortVersionString"]
        if identity != (item["bundle"], item["name"], item["version"]):
            raise ValueError(f"{slug}: wrong bundle ID, executable or version")
        binary = contents / "MacOS" / item["name"]
        for arch in ("arm64", "x86_64"):
            check_exports(subprocess.check_output(["nm", "-arch", arch, "-gU", binary], text=True), slug)


def check_windows_version(resources: str, slug: str) -> None:
    """Read JUCE's single VERSIONINFO resource without loading the plug-in, including on the signing Mac."""
    blocks = re.findall(r"Type: VERSIONINFO \(ID 16\).*?\n\s*Data \((.*?)\n\s*\)", resources, re.S)
    if len(blocks) != 1:
        raise ValueError(f"{slug}: expected one Windows version resource")
    rows = re.findall(r"(?m)^\s*[0-9A-Fa-f]+: ([0-9A-Fa-f ]+)\|", blocks[0])
    data = bytes.fromhex("".join(rows))
    item = product(slug)
    for key, expected in (
        ("ProductName", item["name"]),
        ("ProductVersion", item["version"]),
        ("FileVersion", item["version"]),
    ):
        marker = (key + "\0").encode("utf-16le")
        start = data.find(marker)
        offset = (start + len(marker) + 3) & ~3
        if data.count(marker) != 1 or not data.startswith((expected + "\0").encode("utf-16le"), offset):
            raise ValueError(f"{slug}: expected Windows {key} {expected}")


def check_exports(listing: str, slug: str) -> None:
    for symbol in ("ACFRegisterPlugin", "ACFStartup"):
        if not re.search(rf"\s_?{symbol}\s*$", listing, re.MULTILINE):
            raise ValueError(f"{slug}: missing AAX export {symbol}")


def verify(bundle: Path, verifier: Path, windows: bool) -> None:
    subprocess.run([verifier, bundle], check=True)
    if not windows:
        subprocess.run(["codesign", "--verify", "--strict", bundle], check=True)


def stage(bundle: Path, slug: str, windows: bool, output: Path, signer: Path, verifier: Path) -> Path:
    """Never sign in place or leave a failed attempt in the payload."""
    target = output / bundle.name
    if target.exists() or target.is_symlink():
        raise FileExistsError(target)
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as work:
        copy = shutil.copytree(bundle, Path(work) / bundle.name)
        subprocess.run([signer, copy], check=True)
        check(copy, slug, windows)
        verify(copy, verifier, windows)
        copy.rename(target)
    return target


def package(bundle: Path, slug: str, windows: bool, output: Path, verifier: Path) -> Path:
    """Private installer component only. No changes to public installer manifests."""
    item = product(slug)
    stem = f"{slug}-{item['version']}-aax"
    target = output / (stem + ("-x64.exe" if windows else ".pkg"))
    if target.exists() or target.is_symlink():
        raise FileExistsError(target)
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as work:
        root = Path(work) / "root"
        copy = shutil.copytree(bundle, root / bundle.name)
        check(copy, slug, windows)
        verify(copy, verifier, windows)
        installer = Path(work) / target.name
        if windows:
            env = dict(os.environ, AAX_NAME=bundle.name, AAX_SOURCE=str(copy), AAX_OUTPUT=str(installer))
            subprocess.run(["makensis", Path(__file__).with_name("aax.nsi")], env=env, check=True)
        else:
            components = Path(work) / "components.plist"
            subprocess.run(["pkgbuild", "--analyze", "--root", root, components], check=True)
            subprocess.run(["plutil", "-replace", "0.BundleIsRelocatable", "-bool", "NO", components], check=True)
            subprocess.run(
                ["plutil", "-replace", "0.BundleOverwriteAction", "-string", "upgrade", components], check=True
            )
            subprocess.run(
                [
                    "pkgbuild",
                    "--root",
                    root,
                    "--component-plist",
                    components,
                    "--install-location",
                    MAC_LOCATION,
                    "--identifier",
                    item["bundle"] + ".aax",
                    "--version",
                    item["version"],
                    installer,
                ],
                check=True,
            )
        installer.rename(target)
    return target


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "stage", "package"))
    parser.add_argument("products", nargs="*", metavar="PRODUCT")
    parser.add_argument("--windows", action="store_true", default=sys.platform == "win32")
    parser.add_argument("--source", type=Path, help="folder of bundles (default: each product's build/aax)")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--signer", type=Path, help="private in-place signing executable")
    parser.add_argument("--verifier", type=Path, help="private signature verification executable")
    parser.add_argument("--dsh", type=Path, help="run Avid's validator locally on macOS")
    args = parser.parse_args()
    if args.dsh and (args.windows or sys.platform != "darwin"):
        parser.error("--dsh requires a Mac bundle on macOS")
    if args.action != "check" and not (args.output and args.verifier):
        parser.error("stage and package require --output and --verifier")
    if args.action == "stage" and not args.signer:
        parser.error("stage requires --signer")
    if args.action == "package" and not args.source:
        parser.error("package requires --source pointing to signed bundles")
    if args.action != "stage" and args.signer:
        parser.error("--signer is only used by stage")
    for tool in (args.signer, args.verifier):
        if tool and not (tool.is_absolute() and tool.is_file() and os.access(tool, os.X_OK)):
            parser.error("supply the absolute path to each local executable")
    if args.signer and args.signer.samefile(args.verifier):
        parser.error("use separate signing and verification executables")
    if set(args.products) - PRODUCTS.keys():
        parser.error("unknown product")
    for slug in args.products or PRODUCTS:
        bundle = build_bundle(slug)
        if args.source:
            bundle = args.source.absolute() / bundle.name
        check(bundle, slug, args.windows)
        if args.dsh:
            aax_validator.run(args.dsh, bundle, slug, instrument(slug))
        if args.action == "stage":
            bundle = stage(bundle, slug, args.windows, args.output.absolute(), args.signer, args.verifier)
        elif args.action == "package":
            bundle = package(bundle, slug, args.windows, args.output.absolute(), args.verifier)
        elif args.verifier:
            verify(bundle, args.verifier, args.windows)
        print(f"PASS {args.action} {slug} {bundle}", flush=True)


if __name__ == "__main__":
    main()
