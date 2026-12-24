"""Move verified AAX bundles from the signing machines into hosted packaging."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import stat
import subprocess
import tempfile
import zipfile
from pathlib import Path, PurePosixPath

import aax

import release

ARCHIVE_REPO = "human-being-audio/installer-archive"
RECORD = "aax.json"


def digest(path: Path) -> str:
    result = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


def identity(slug: str, version: str, source: str, platform: str) -> dict[str, str]:
    if slug not in release.PRODUCTS or not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise ValueError("Expected a current product slug and numeric release version")
    if not re.fullmatch(r"[a-f0-9]{40}", source) or platform not in release.AAX_PLATFORMS:
        raise ValueError("Expected a full source SHA and a Mac or Windows payload")
    return {"product": slug, "version": version, "source": source, "platform": platform}


def archive_tag(record: dict[str, str]) -> str:
    return f"aax/{record['product']}/v{record['version']}-{record['source']}"


def archive_name(platform: str) -> str:
    return f"aax-{platform}.zip"


def seal(
    candidate: Path, record: dict[str, str], output: Path, signer: Path, verifier: Path, attestation: Path | None = None
) -> None:
    repository = release.STUDIO["repository"].removeprefix("https://github.com/")
    candidate_sha = digest(candidate)
    command = [
        "gh",
        "attestation",
        "verify",
        candidate,
        "--repo",
        repository,
        "--signer-workflow",
        f"{repository}/.github/workflows/aax-candidate.yml",
        "--source-digest",
        record["source"],
    ]
    if attestation is not None:
        command.extend(("--bundle", attestation))
    subprocess.run(command, check=True)
    windows = record["platform"] == "windows"
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        bundle = unpack(candidate, record, candidate_sha, root / "unsigned")
        aax.check(bundle, record["product"], windows)
        signed = aax.stage(bundle, record["product"], windows, root / "signed", signer, verifier)
        write_bundle(signed, record, output)


def verify_source(signed: str, packaging: str) -> None:
    """Allow an existing signed payload to follow changes to packaging tools alone."""
    for source in (signed, packaging):
        release.aax_source_commit(source)
    packaging_files = (
        ".github/workflows/release.yml",
        "factory/release/README.md",
        "factory/release/aax_payload.py",
        "factory/release/bundle.py",
        "factory/release/publish.py",
        "factory/release/release.py",
        "factory/release/test_aax_payload.py",
    )
    subprocess.run(["git", "merge-base", "--is-ancestor", signed, packaging], cwd=release.ROOT, check=True)
    subprocess.run(
        [
            "git",
            "diff",
            "--exit-code",
            "--stat",
            signed,
            packaging,
            "--",
            ".",
            *[f":(exclude,literal){path}" for path in packaging_files],
        ],
        cwd=release.ROOT,
        check=True,
    )


def write_bundle(bundle: Path, record: dict[str, str], output: Path) -> None:
    files = sorted(path for path in bundle.rglob("*") if path.is_file())
    with output.open("xb") as destination, zipfile.ZipFile(destination, "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr(RECORD, json.dumps(record, sort_keys=True))
        for path in files:
            archive.write(path, path.relative_to(bundle.parent).as_posix())


def unpack(archive_path: Path, record: dict[str, str], sha: str, folder: Path) -> Path:
    if not re.fullmatch(r"[a-f0-9]{64}", sha) or digest(archive_path) != sha:
        raise ValueError(f"{archive_path.name}: signed AAX archive digest changed")
    name = release.PRODUCTS[record["product"]]["name"] + ".aaxplugin"
    target = folder / name
    if target.exists() or target.is_symlink():
        raise FileExistsError(target)
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder) as temporary, zipfile.ZipFile(archive_path) as archive:
        root = Path(temporary)
        members = archive.infolist()
        if len({member.filename.casefold() for member in members}) != len(members) or not members:
            raise ValueError("AAX archive contains duplicate entries or is empty")
        if json.loads(archive.read(RECORD)) != record:
            raise ValueError("AAX archive does not match the product, platform, version and source")
        for member in members:
            if member.filename == RECORD:
                continue
            path = PurePosixPath(member.filename)
            mode = member.external_attr >> 16
            contents = len(path.parts) >= 3 and path.parts[:2] == (name, "Contents")
            windows_icon = record["platform"] == "windows" and path.parts in (
                (name, "Plugin.ico"),
                (name, "desktop.ini"),
            )
            if (
                not (contents or windows_icon)
                or path.as_posix() != member.filename
                or ".." in path.parts
                or "\\" in member.filename
                or ":" in member.filename
                or stat.S_IFMT(mode) not in (0, stat.S_IFREG)
            ):
                raise ValueError(f"Unexpected AAX archive entry: {member.filename}")
            extracted = root.joinpath(*path.parts)
            extracted.parent.mkdir(parents=True, exist_ok=True)
            extracted.write_bytes(archive.read(member))
            extracted.chmod(0o755 if mode & 0o111 else 0o644)
        staged = root / name
        if not staged.is_dir():
            raise ValueError("AAX archive has no bundle")
        staged.rename(target)
    return target


def fetch(record: dict[str, str], sha: str, folder: Path) -> Path:
    with tempfile.TemporaryDirectory() as temporary:
        archive = Path(temporary) / archive_name(record["platform"])
        subprocess.run(
            [
                "gh",
                "release",
                "download",
                archive_tag(record),
                "--repo",
                ARCHIVE_REPO,
                "--pattern",
                archive.name,
                "--output",
                archive,
            ],
            check=True,
        )
        return unpack(archive, record, sha, folder)


def compare(staged: Path, installed: Path) -> None:
    def snapshot(root: Path) -> dict[Path, str]:
        if root.is_symlink() or not root.is_dir():
            raise ValueError(f"Expected a bundle directory at {root}")
        entries = sorted(root.rglob("*"))
        if any(path.is_symlink() for path in entries):
            raise ValueError(f"AAX bundle contains a link: {root}")
        return {path.relative_to(root): digest(path) for path in entries if path.is_file()}

    source = snapshot(staged)
    if not source or source != snapshot(installed):
        raise ValueError(f"{installed}: installed AAX bundle differs from the signed release payload")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    seal_args = commands.add_parser("seal")
    seal_args.add_argument("slug")
    seal_args.add_argument("platform", choices=release.AAX_PLATFORMS)
    seal_args.add_argument("candidate", type=Path)
    seal_args.add_argument("signer", type=Path)
    seal_args.add_argument("verifier", type=Path)
    seal_args.add_argument("output", type=Path)
    seal_args.add_argument("--attestation", type=Path, help="a GitHub attestation bundle downloaded for this ZIP")
    candidate_args = commands.add_parser("candidate")
    candidate_args.add_argument("slug")
    candidate_args.add_argument("platform", choices=release.AAX_PLATFORMS)
    candidate_args.add_argument("output", type=Path)
    fetch_args = commands.add_parser("fetch")
    fetch_args.add_argument("slug")
    fetch_args.add_argument("version")
    fetch_args.add_argument("source")
    fetch_args.add_argument("platform", choices=release.AAX_PLATFORMS)
    fetch_args.add_argument("sha")
    fetch_args.add_argument("folder", type=Path)
    bundle_args = commands.add_parser("bundle")
    bundle_args.add_argument("manifest", type=Path)
    bundle_args.add_argument("platform", choices=release.AAX_PLATFORMS)
    bundle_args.add_argument("payloads", type=Path)
    source_args = commands.add_parser("verify-source")
    source_args.add_argument("signed")
    source_args.add_argument("packaging")
    compare_args = commands.add_parser("compare")
    compare_args.add_argument("staged", type=Path)
    compare_args.add_argument("installed", type=Path)
    args = parser.parse_args()

    if args.action in ("seal", "candidate"):
        source = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=release.ROOT, text=True).strip()
        record = identity(args.slug, release.product(args.slug)["version"], source, args.platform)
        if args.action == "seal":
            signer, verifier = (path.resolve(strict=True) for path in (args.signer, args.verifier))
            if signer.samefile(verifier):
                raise ValueError("Use separate signing and verification executables")
            seal(args.candidate, record, args.output, signer, verifier, args.attestation)
        else:
            bundle = aax.build_bundle(args.slug)
            aax.check(bundle, args.slug, args.platform == "windows")
            write_bundle(bundle, record, args.output)
        print(archive_tag(record), args.output.name, digest(args.output))
    elif args.action == "fetch":
        fetch(identity(args.slug, args.version, args.source, args.platform), args.sha, args.folder)
    elif args.action == "bundle":
        for product in json.loads(args.manifest.read_text(encoding="utf-8"))["products"]:
            if any("AAX" in plugin["formats"] for plugin in product["plugins"]):
                shas = release.aax_payload_digests(product.get("aaxPayloads"))
                record = identity(
                    product["slug"], product["version"], product.get("aaxSource", product["source"]), args.platform
                )
                fetch(record, shas[args.platform], args.payloads / product["slug"] / "AAX")
    elif args.action == "verify-source":
        verify_source(args.signed, args.packaging)
    else:
        compare(args.staged, args.installed)


if __name__ == "__main__":
    main()
