"""Rehearse a paid delivery privately or publish one verified product draft, from publish.yml."""

import base64
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

import archive
import bundle
import release
import store

RECORDS = ("release.json", "SHA256SUMS")


def draft(github, tag):
    matches = [entry for entry in github.releases() if entry["tag_name"] == tag]
    if len(matches) != 1 or matches[0]["draft"] is not True:
        raise ValueError(f"Expected exactly one private draft for {tag}")
    entry = matches[0]
    source = entry["target_commitish"]
    if not re.fullmatch("[0-9a-f]{40}", source) or github.commit(tag) not in (None, source):
        raise ValueError(f"Check {tag} and the draft's target commit before publishing")
    return entry["id"], source


def check_assets(github, tag, identity, digests):
    if draft(github, tag) != identity:
        raise ValueError(f"{tag} changed during verification")
    assets = github.assets(identity[0])
    if set(assets) != {path.name for path in digests}:
        raise ValueError(f"Unexpected assets on {tag}. Check the draft before publishing")
    for path, digest in digests.items():
        if not archive.same(assets[path.name], path, digest):
            raise ValueError(f"{tag} changed during verification. Check {path.name}")
    return assets


def archived(github, tag, names):
    entry = github.find(tag)
    held = github.assets(entry["id"]) if entry else {}
    if missing := set(names) - held.keys():
        raise RuntimeError(
            f"Private archive for {tag} lacks {', '.join(sorted(missing))}. "
            "Restore the attested originals before retrying publication"
        )
    return held


def verify(item, source, directory, github, assets, private):
    """Reconstruct the candidate from its actual bytes, including on a retry after deletion."""
    names = [*RECORDS, *item["assets"].values()]
    missing = set(names) - assets.keys()
    if set(assets) - set(names) or missing.intersection(RECORDS) or (missing and private is None):
        raise ValueError(f"Unexpected or missing assets on {item['tag']}. Check the draft before publishing")
    copies = archived(private, item["tag"], names) if missing else {}
    digests = {}
    for name in names:
        client, asset = (private, copies[name]) if name in missing else (github, assets[name])
        path = directory / name
        digest = client.download(asset, path)
        if not archive.same(asset, path, digest):
            raise ValueError(f"Check the size and SHA-256 of {name} on {client.repository}")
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
                source,
            ],
            check=True,
        )
        digests[path] = digest
    manifest, sums = release.manifest(item, directory, source)
    if (
        json.loads((directory / "release.json").read_bytes()) != manifest
        or (directory / "SHA256SUMS").read_bytes() != sums.encode()
    ):
        raise ValueError(f"{item['tag']} does not match its attested record. Check the catalogue, commit and packages")
    return manifest["downloads"], digests


def benefit_map(pairs):
    mapping = dict(pairs)
    if (
        len(mapping) != len(pairs)
        or any(not isinstance(value, str) or not re.fullmatch(r"[\w-]+", value) for value in mapping.values())
        or len(set(mapping.values())) != len(mapping)
    ):
        raise ValueError("Give each product and edition a distinct benefit ID in POLAR_BENEFITS")
    return mapping


def verify_delivery(polar, targets, downloads, *, partial=False):
    """Before delivery, refuse a conflicting copy. Afterwards require the whole release on every benefit."""
    for target in targets:
        properties = polar.downloadables(target)
        ids = properties["files"]
        records = polar.files(ids)
        if set(ids) != set(records):
            raise RuntimeError(f"Polar did not return every file on {target}. Check its benefit and retry")
        for platform, row in downloads.items():
            name = row["file"]
            matches = [file_id for file_id in ids if records[file_id]["name"] == name]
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


def run(env):
    action, tag = env["ACTION"], env["TAG"]
    parsed = bundle.TAG.fullmatch(tag)
    if not parsed or action not in ("rehearse", "publish"):
        raise ValueError("Choose rehearse or publish and a product tag such as pole-field/v0.1.0")
    slug, version = parsed.groups()
    if problem := release.unreleasable(slug):
        raise ValueError(problem)
    settings = release.PRODUCTS[slug]
    packages = release.assets(settings["name"].replace(" ", "-") + "-" + version)
    item = dict(settings, slug=slug, tag=tag, version=version, assets=packages)
    paid = item["tier"] == "paid"
    private = None
    if paid:
        if set(release.store_files(item)) != set(packages.values()):
            raise ValueError(f"Every {slug} platform must be sold through the store")
        server = "sandbox" if action == "rehearse" else "production"
        if env.get("POLAR_SERVER") != server:
            raise ValueError(f"Set POLAR_SERVER to {server} to {action} {slug}")
        polar = store.Polar(env.get("POLAR_ACCESS_TOKEN"), server)
        mapping = json.loads(env.get("POLAR_BENEFITS") or "{}", object_pairs_hook=benefit_map)
        if not isinstance(mapping, dict):
            raise ValueError("Set POLAR_BENEFITS to a JSON object")
        targets = store.benefits_for(slug, mapping)
        if action == "publish":
            private = archive.GitHub(env.get("INSTALLER_ARCHIVE_TOKEN"))
            if private.call("GET", f"/repos/{private.repository}").get("private") is not True:
                raise RuntimeError("The installer archive must be private")
    elif item["tier"] != "free" or action != "publish":
        raise ValueError("Only free products may publish without the store. Only paid products can rehearse")

    github = archive.GitHub(env.get("GH_TOKEN"), archive.PUBLIC, variable="GH_TOKEN")
    identity = draft(github, tag)
    assets = github.assets(identity[0])
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        downloads, digests = verify(item, identity[1], root, github, assets, private)
        if paid:
            # Once removal has started both copies must already exist. Never recreate a missing proof on retry.
            if set(packages.values()) <= assets.keys():
                verify_delivery(polar, targets, downloads, partial=True)
                if private:
                    archive.keep(digests, private, f"{tag} installers and record verified at {identity[1]}")
                store.deliver(slug, [root / name for name in packages.values()], polar, mapping)
            verify_delivery(polar, targets, downloads)
            if action == "rehearse":
                print(f"Verified {tag} in the sandbox. The draft and its installers remain private")
                return False
            copies = archived(private, tag, [path.name for path in digests])
            for path, digest in digests.items():
                if not archive.same(copies[path.name], path, digest):
                    raise RuntimeError(f"Private archive for {tag} does not match {path.name}")
            current = check_assets(github, tag, identity, {p: d for p, d in digests.items() if p.name in assets})
            for name in packages.values():
                if name in current:
                    github.delete(current[name]["id"])
            digests = {path: digest for path, digest in digests.items() if path.name in RECORDS}

        check_assets(github, tag, identity, digests)
        result = github.call(
            "PATCH",
            f"/repos/{github.repository}/releases/{identity[0]}",
            {"draft": False, "prerelease": False, "make_latest": "false"},
        )
        if result["draft"] is not False:
            raise RuntimeError(f"GitHub did not publish {tag}. Check its draft before retrying")
        print(f"Published {tag}")
        return release.catalog.stage(item) == release.catalog.RELEASED


if __name__ == "__main__":
    listed = run(os.environ)
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        print(f"listed={str(listed).lower()}", file=output)
