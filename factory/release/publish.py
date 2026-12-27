"""Rehearse a paid delivery privately or publish one verified product draft, from publish.yml."""

from __future__ import annotations

import base64
import json
import os
import re
import subprocess
import tempfile
from collections.abc import Collection, Mapping, Sequence
from dataclasses import dataclass
from pathlib import Path

import archive
import bundle
import release
import store

RECORDS = ("release.json", "SHA256SUMS")


@dataclass(frozen=True)
class _PaidContext:
    polar: store.Polar
    mapping: dict[str, str]
    targets: list[str]
    private: archive.GitHub | None


@dataclass(frozen=True)
class _Candidate:
    id: object
    source: str
    public: bool


def candidate(github: archive.GitHub, tag: str) -> _Candidate:
    """The tag's one release: a private draft, or already public because the answer to the request that published it
    was lost. A public one is only ever checked, never written."""
    matches = [entry for entry in github.releases() if entry.get("tag_name") == tag]
    if len(matches) != 1 or not isinstance(matches[0].get("draft"), bool):
        raise ValueError(f"Expected exactly one release for {tag}, its private draft")
    entry = matches[0]
    public = entry["draft"] is False
    if public and entry.get("prerelease") is not False:
        raise ValueError(f"{tag} is public as a pre-release, which publish.yml never makes")
    source = entry.get("target_commitish")
    if (
        not isinstance(source, str)
        or not re.fullmatch("[0-9a-f]{40}", source)
        or github.commit(tag) not in ((source,) if public else (None, source))
    ):
        raise ValueError(f"Check {tag} and the draft's target commit before publishing")
    return _Candidate(id=entry["id"], source=source, public=public)


def check_assets(
    github: archive.GitHub,
    tag: str,
    identity: _Candidate,
    digests: Mapping[Path, bytes],
) -> dict[str, dict[str, object]]:
    if candidate(github, tag) != identity:
        raise ValueError(f"{tag} changed during verification")
    assets = github.assets(identity.id)
    if set(assets) != {path.name for path in digests}:
        raise ValueError(f"Unexpected assets on {tag}. Check the draft before publishing")
    for path, digest in digests.items():
        if not archive.same(assets[path.name], path, digest):
            raise ValueError(f"{tag} changed during verification. Check {path.name}")
    return assets


def archived(github: archive.GitHub, tag: str, names: Collection[str]) -> dict[str, dict[str, object]]:
    entry = github.find(tag)
    held = github.assets(entry["id"]) if entry else {}
    if missing := set(names) - held.keys():
        raise RuntimeError(
            f"Private archive for {tag} lacks {', '.join(sorted(missing))}. "
            "Restore the attested originals before retrying publication"
        )
    return held


def verify(
    item: release.ProductItem,
    source: str,
    directory: Path,
    github: archive.GitHub,
    assets: Mapping[str, Mapping[str, object]],
    private: archive.GitHub | None,
) -> tuple[dict[str, release.DownloadRecord], dict[Path, bytes]]:
    """Reconstruct the candidate from its actual bytes, including on a retry after deletion."""
    names = [*RECORDS, *item["assets"].values()]
    missing = set(names) - assets.keys()
    if set(assets) - set(names) or missing.intersection(RECORDS) or (missing and private is None):
        raise ValueError(f"Unexpected or missing assets on {item['tag']}. Check the draft before publishing")
    copies: dict[str, dict[str, object]] = {}
    if missing:
        assert private is not None
        copies = archived(private, item["tag"], names)
    digests: dict[Path, bytes] = {}
    # Verify release.json first. Its attested source must equal the draft target even
    # when the main workflow that attested all five files ran at a later commit.
    workflow = source
    recorded = {}
    for name in names:
        if name in missing:
            assert private is not None
            client, asset = private, copies[name]
        else:
            client, asset = github, assets[name]
        path = directory / name
        digest = client.download(asset, path)
        if not archive.same(asset, path, digest):
            raise ValueError(f"Check the size and SHA-256 of {name} on {client.repository}")
        if name == "release.json":
            recorded = json.loads(path.read_bytes())
            if "workflowSource" in recorded:
                workflow = recorded["workflowSource"]
                if not isinstance(workflow, str) or not re.fullmatch("[a-f0-9]{40}", workflow) or workflow == source:
                    raise ValueError("Invalid workflow source in release.json")
        subprocess.run(
            [
                "gh",
                "attestation",
                "verify",
                str(path),
                "--repo",
                github.repository,
                "--signer-workflow",
                github.repository + "/.github/workflows/release.yml",
                "--source-digest",
                workflow,
                *(["--source-ref", "refs/heads/main"] if workflow != source else []),
            ],
            check=True,
        )
        digests[path] = digest
    if "AAX" in recorded.get("formats", []):
        item = {
            **item,
            "formats": (*release.FORMATS, "AAX"),
            "aaxPayloads": release.aax_payload_digests(recorded.get("aaxPayloads")),
        }
        if "aaxSource" in recorded:
            item["aaxSource"] = release.aax_source_commit(recorded["aaxSource"])
    manifest, sums = release.manifest(item, directory, source)
    if workflow != source:
        manifest["workflowSource"] = workflow
    if recorded != manifest or (directory / "SHA256SUMS").read_bytes() != sums.encode():
        raise ValueError(f"{item['tag']} does not match its attested record. Check the catalogue, commit and packages")
    return manifest["downloads"], digests


def benefit_map(pairs: Sequence[tuple[str, object]]) -> dict[str, str]:
    mapping: dict[str, str] = {}
    for key, value in pairs:
        if key in mapping or not isinstance(value, str) or not re.fullmatch(r"[\w-]+", value):
            raise ValueError("Give each product and edition a distinct benefit ID in POLAR_BENEFITS")
        mapping[key] = value
    if len(set(mapping.values())) != len(mapping):
        raise ValueError("Give each product and edition a distinct benefit ID in POLAR_BENEFITS")
    return mapping


def verify_delivery(
    polar: store.Polar,
    targets: Sequence[str],
    downloads: Mapping[str, release.DownloadRecord],
    *,
    partial: bool = False,
) -> None:
    """Before delivery, refuse a conflicting copy. Afterwards require the whole release on every benefit."""
    for target in targets:
        properties = polar.downloadables(target)
        ids = properties["files"]
        records = polar.files(ids)
        if set(ids) != set(records):
            raise RuntimeError(f"Polar did not return every file on {target}. Check its benefit and retry")
        for platform, row in downloads.items():
            name = row["file"]
            matches = [file_id for file_id in ids if records[file_id].get("name") == name]
            if not matches and partial:
                continue
            if len(matches) != 1 or matches[0] in store.archived_ids(properties):
                raise RuntimeError(f"Check {target}. Expected one active {platform} installer named {name}")
            record = records[matches[0]]
            expected = {
                "checksum_sha256_hex": row["sha256"],
                "checksum_sha256_base64": base64.b64encode(bytes.fromhex(row["sha256"])).decode(),
            }
            present = [key for key in expected if record.get(key) is not None]
            if (
                record.get("service") != "downloadable"
                or record.get("is_uploaded") is not True
                or "flagged_malicious_at" not in record
                or record["flagged_malicious_at"] is not None
                or record.get("size") != row["bytes"]
                or not present
                or any(record[key] != expected[key] for key in present)
            ):
                raise RuntimeError(f"Check {target}. {name} must be uploaded, unflagged and match release.json")


def run(env: Mapping[str, str]) -> bool:
    action, tag = env["ACTION"], env["TAG"]
    parsed = bundle.TAG.fullmatch(tag)
    if not parsed or action not in ("rehearse", "publish"):
        raise ValueError("Choose rehearse or publish and a product tag such as pole-field/v0.1.0")
    slug, version = parsed.groups()
    if problem := release.unreleasable(slug):
        raise ValueError(problem)
    settings = release.PRODUCTS[slug]
    packages = release.assets(settings["name"].replace(" ", "-") + "-" + version)
    item: release.ProductItem = {**settings, "slug": slug, "tag": tag, "version": version, "assets": packages}
    paid_ctx: _PaidContext | None = None
    if item["tier"] == "paid":
        if set(release.store_files(item)) != set(packages.values()):
            raise ValueError(f"Every {slug} platform must be sold through the store")
        server = "sandbox" if action == "rehearse" else "production"
        if env.get("POLAR_SERVER") != server:
            raise ValueError(f"Set POLAR_SERVER to {server} to {action} {slug}")
        polar = store.Polar(env.get("POLAR_ACCESS_TOKEN"), server)
        raw_mapping: object = json.loads(env.get("POLAR_BENEFITS") or "{}", object_pairs_hook=benefit_map)
        if not isinstance(raw_mapping, dict):
            raise ValueError("Set POLAR_BENEFITS to a JSON object")
        mapping: dict[str, str] = {str(k): str(v) for k, v in raw_mapping.items()}
        targets = store.benefits_for(slug, mapping)
        private: archive.GitHub | None = None
        if action == "publish":
            private = archive.GitHub(env.get("INSTALLER_ARCHIVE_TOKEN"))
            repo_info = archive._as_dict(private.call("GET", f"/repos/{private.repository}"), "GitHub repository")
            if repo_info.get("private") is not True:
                raise RuntimeError("The installer archive must be private")
        paid_ctx = _PaidContext(polar=polar, mapping=mapping, targets=targets, private=private)
    elif item["tier"] != "free" or action != "publish":
        raise ValueError("Only free products may publish without the store. Only paid products can rehearse")

    github = archive.GitHub(env.get("GH_TOKEN"), archive.PUBLIC, variable="GH_TOKEN")
    identity = candidate(github, tag)
    assets = github.assets(identity.id)
    if identity.public and action == "rehearse":
        raise ValueError(f"{tag} is public. Only a private draft can be rehearsed")
    if identity.public and paid_ctx is not None and set(assets) != set(RECORDS):
        raise ValueError(f"{tag} is public with files other than its records. Its installers belong in the store")
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        downloads, digests = verify(item, identity.source, root, github, assets, paid_ctx.private if paid_ctx else None)
        if paid_ctx is not None:
            # Once removal has started both copies must already exist. Never recreate a missing proof on retry.
            if set(packages.values()) <= assets.keys():
                verify_delivery(paid_ctx.polar, paid_ctx.targets, downloads, partial=True)
                if paid_ctx.private is not None:
                    archive.keep(
                        digests, paid_ctx.private, f"{tag} installers and record verified at {identity.source}"
                    )
                store.deliver(slug, [root / name for name in packages.values()], paid_ctx.polar, paid_ctx.mapping)
            verify_delivery(paid_ctx.polar, paid_ctx.targets, downloads)
            if action == "rehearse":
                print(f"Verified {tag} in the sandbox. The draft and its installers remain private")
                return False
            assert paid_ctx.private is not None
            copies = archived(paid_ctx.private, tag, [path.name for path in digests])
            for path, digest in digests.items():
                if not archive.same(copies[path.name], path, digest):
                    raise RuntimeError(f"Private archive for {tag} does not match {path.name}")
            current = check_assets(github, tag, identity, {p: d for p, d in digests.items() if p.name in assets})
            for name in packages.values():
                if name in current:
                    github.delete(current[name]["id"])
            digests = {path: digest for path, digest in digests.items() if path.name in RECORDS}

        check_assets(github, tag, identity, digests)
        if identity.public:
            print(f"{tag} was published by an earlier run")
            return release.catalog.is_listed(item)
        result = archive._as_dict(
            github.call(
                "PATCH",
                f"/repos/{github.repository}/releases/{identity.id}",
                {"draft": False, "prerelease": False, "make_latest": "false"},
            ),
            f"GitHub publish {tag}",
        )
        if result.get("draft") is not False:
            raise RuntimeError(f"GitHub did not publish {tag}. Check its draft before retrying")
        print(f"Published {tag}")
        return release.catalog.is_listed(item)


if __name__ == "__main__":
    listed = run(os.environ)
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        print(f"listed={str(listed).lower()}", file=output)
