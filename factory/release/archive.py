"""Keep a private copy of every installer delivered to the Polar store.

    archive.py keep [--notes TEXT] FILE...
    archive.py fetch --customer ID DIR

A paid release's installers leave GitHub once the store has them, and a rebuild gives new
signatures and checksums, so the store would otherwise hold the only copy of the attested bytes.
`keep` copies FILE... into the private repository studio.json names as store.archiveRepository,
in one release per tag: <product>/v<version>, as on GitHub, or all-plugins-<edition>/v<version> for
an All Plugins bundle. The tag comes from the installers' names; the other files (SHA256SUMS,
release.json, bundle.json) go with them. --notes describes a release `keep` creates. A file the
release already holds under the same name and SHA-256 (an earlier run that stopped part way) is
not uploaded again; a different file under that name is refused, never replaced. Reads
INSTALLER_ARCHIVE_TOKEN: a token with Contents read and write on that repository alone.

`fetch` downloads every active installer that the benefits in POLAR_BENEFITS list, through a
customer session of the Polar customer ID: Polar's API gives an organization no download link for
its own files, only a customer their downloads, and Polar omits files marked archived from the
customer portal (so files archived in every benefit listing them are skipped when absent from the
customer's downloads). Each file must match Polar's SHA-256 and lands in
DIR/<tag>/<name>, with a SHA256SUMS once every installer of the tag is there. It prints one
`<tag>\\t<folder>` line per tag, reports each installer it could not copy (flagged by Polar's
malware scan, not among the customer's downloads, a failed download or a second file of one name)
and then exits 1. Reads POLAR_ACCESS_TOKEN (scopes benefits:read, files:read,
customer_sessions:write), POLAR_SERVER and POLAR_BENEFITS as store.py does. archive-backfill.yml
runs it. Standard library only.
"""
import argparse
import base64
import copy
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import sys
import urllib.parse
import urllib.request

import bundle
import release
import store

REPOSITORY = release.STUDIO["store"]["archiveRepository"].removeprefix("https://github.com/")
API = "https://api.github.com"
UPLOADS = "https://uploads.github.com"
ASSETS_PAGE = 100
# GitHub's limit for one release asset.
MAX_BYTES = 2 * 1024 ** 3
BUNDLE_TAG = bundle.ARCHIVE_TAG


def tag(name):
    """The archive release an installer belongs in, or None for any other file."""
    for slug, settings in release.PRODUCTS.items():
        if settings["tier"] == "paid" and release.is_store_file(slug, name):
            return f"{slug}/v" + re.search(r"-(\d+\.\d+\.\d+)", name)[1]
    if bundle.is_bundle_file(name):
        edition, version = re.search(r"-(\d{4})-(\d+\.\d+\.\d+)", name).groups()
        return f"{BUNDLE_TAG}-{edition}/v{version}"
    return None


def installers(name):
    """The installers that belong in archive release `name`, in platform order."""
    prefix, version = name.rsplit("/v", 1)
    if prefix.startswith(BUNDLE_TAG + "-"):
        return list(release.assets(bundle.stem(version, int(prefix.removeprefix(BUNDLE_TAG + "-")))).values())
    settings = release.PRODUCTS[prefix]
    stem = settings["name"].replace(" ", "-") + "-" + version
    return release.store_files(dict(settings, slug=prefix, assets=release.assets(stem)))


def release_tag(paths):
    tags = {found for path in paths if (found := tag(Path(path).name))}
    if len(tags) != 1:
        raise ValueError("Expected the installers of one release, not "
                         + (", ".join(sorted(tags)) or "no installer at all"))
    return tags.pop()


class GitHub:
    def __init__(self, token, repository=REPOSITORY, send=None):
        if not token:
            raise ValueError("INSTALLER_ARCHIVE_TOKEN is not set")
        self.token = token
        self.repository = repository
        self.send = send or store.Polar._urlopen

    def call(self, method, url, payload=None, headers=None, body=None, missing_ok=False):
        headers = {"Authorization": "Bearer " + self.token, "Accept": "application/vnd.github+json",
                   "X-GitHub-Api-Version": "2022-11-28", "User-Agent": store.USER_AGENT, **(headers or {})}
        if payload is not None:
            headers["Content-Type"] = "application/json"
            body = json.dumps(payload).encode()
        status, _, data = self.send(method, url if url.startswith("https://") else API + url, headers, body)
        if missing_ok and status == 404:
            return None
        if not 200 <= status < 300:
            raise RuntimeError(f"GitHub {method} {url} returned {status}: {data[:500]!r}")
        return json.loads(data or b"null")

    def release(self, name, notes):
        """The archive's release for tag `name`, created with `notes` if it has none yet."""
        path = f"/repos/{self.repository}/releases"
        found = self.call("GET", f"{path}/tags/{urllib.parse.quote(name, safe='/')}", missing_ok=True)
        return found or self.call("POST", path, {"tag_name": name, "name": name, "body": notes,
                                                 "draft": False, "prerelease": False, "make_latest": "false"})

    def assets(self, release_id):
        found, page = [], 1
        while True:
            batch = self.call("GET", f"/repos/{self.repository}/releases/{release_id}/assets"
                                     f"?per_page={ASSETS_PAGE}&page={page}")
            found += batch
            if len(batch) < ASSETS_PAGE:
                return {asset["name"]: asset for asset in found}
            page += 1

    def upload(self, release_id, path):
        size = path.stat().st_size
        with path.open("rb") as stream:
            return self.call("POST", f"{UPLOADS}/repos/{self.repository}/releases/{release_id}/assets"
                                     f"?name={urllib.parse.quote(path.name)}",
                             headers={"Content-Type": "application/octet-stream", "Content-Length": str(size)},
                             body=stream)

    def delete(self, asset_id):
        self.call("DELETE", f"/repos/{self.repository}/releases/assets/{asset_id}")


def same(asset, path, digest):
    return (asset.get("state") == "uploaded" and asset.get("size") == path.stat().st_size
            and asset.get("digest") == "sha256:" + digest.hex())


def keep(paths, github, notes=""):
    """Copy `paths` into the archive's release for their tag; return the tag. Every file must end up
    there byte for byte, as GitHub's SHA-256 of each asset confirms."""
    paths = [Path(path) for path in paths]
    name = release_tag(paths)
    if len({path.name for path in paths}) != len(paths):
        raise ValueError("Two files share a name: " + ", ".join(str(path) for path in paths))
    for path in paths:
        if not 0 < path.stat().st_size < MAX_BYTES:
            raise ValueError(f"{path.name} is empty or too large for a release asset (2 GiB)")
    record = github.release(name, notes)
    held = github.assets(record["id"])
    digests = {path: store.sha256_file(path) for path in paths}
    # GitHub's upload API leaves a "starter" asset behind when an upload fails part way.
    stale = [asset for path in paths if (asset := held.get(path.name)) and asset.get("state") != "uploaded"]
    for path in paths:
        asset = held.get(path.name)
        if asset and asset not in stale and not same(asset, path, digests[path]):
            raise RuntimeError(
                f"{REPOSITORY} {name} already holds a different {path.name} ({asset.get('digest')}, "
                f"{asset.get('size')} bytes), and an archived file is never replaced: the store may have it. "
                "To finish a delivery that stopped, re-run its failed jobs, which send the same bytes; "
                "give a rebuilt bundle a new version")
    for asset in stale:
        github.delete(asset["id"])
    for path in paths:
        if (asset := held.get(path.name)) and asset not in stale:
            print(f"{path.name}: already archived in {name}", file=sys.stderr)
        else:
            github.upload(record["id"], path)
    held = github.assets(record["id"])
    for path in paths:
        if not (asset := held.get(path.name)) or not same(asset, path, digests[path]):
            raise RuntimeError(f"{REPOSITORY} {name} does not hold {path.name} as uploaded: {asset!r}")
        print(f"{path.name}: archived in {REPOSITORY} {name}, {asset['digest']}", file=sys.stderr)
    return name


def open_url(request):
    return urllib.request.urlopen(request, timeout=300)


def download(link, destination):
    """Stream one of Polar's signed download links to `destination`; return the SHA-256 digest."""
    digest = hashlib.sha256()
    request = urllib.request.Request(link["url"], headers={"User-Agent": store.USER_AGENT,
                                                           **(link.get("headers") or {})})
    with open_url(request) as response, destination.open("wb") as out:
        while chunk := response.read(store.PART_BYTES):
            digest.update(chunk)
            out.write(chunk)
    return digest.digest()


def offered(customer):
    """Each file the customer can download, by Polar file id: its signed download link."""
    links, page = {}, 1
    while True:
        answer = customer.call("GET", f"/customer-portal/downloadables/?limit={store.FILES_PAGE}&page={page}")
        links |= {item["file"]["id"]: item["file"]["download"] for item in answer.get("items") or []}
        if page >= ((answer.get("pagination") or {}).get("max_page") or 1):
            return links
        page += 1


def fetch(customer_id, directory, polar, mapping):
    """Download every installer the benefits in `mapping` list into directory/<tag>/<name>, as the
    customer `customer_id` can. Files marked archived in every benefit listing them are omitted by
    Polar from the customer portal and skipped when absent from the customer's downloads. Returns
    the folders by tag and a line for each installer missed."""
    listed, active = [], set()
    for benefit_id in dict.fromkeys(mapping.values()):
        properties = polar.downloadables(benefit_id)
        archived = store.archived_ids(properties)
        for file_id in properties.get("files") or []:
            if file_id not in listed:
                listed.append(file_id)
            if file_id not in archived:
                active.add(file_id)
    records = polar.files(listed) if listed else {}
    problems = [f"Polar has no record of file {file_id}, which a benefit lists"
                for file_id in listed if file_id in active and file_id not in records]
    wanted = sorted(((record.get("name") or "", record.get("created_at") or "", file_id)
                     for file_id, record in records.items() if tag(record.get("name") or "")))
    session = polar.call("POST", "/customer-sessions/", {"customer_id": customer_id})
    customer = copy.copy(polar)
    customer.token = session["token"]
    links = offered(customer)
    folders, digests = {}, {}
    skipped_archived = 0
    for name, _, file_id in wanted:
        record, label = records[file_id], f"{name} (Polar file {file_id})"
        folder = Path(directory) / tag(name)
        if file_id not in active and file_id not in links:
            skipped_archived += 1
            print(f"{label}: archived in Polar (omitted from customer portal); skipped", file=sys.stderr)
            continue
        if record.get("flagged_malicious_at"):
            problems.append(f"{label} is flagged by Polar's malware scan: no one can download it")
            continue
        if file_id not in links:
            problems.append(f"{label} is not among customer {customer_id}'s downloads: "
                            "grant them the benefit that lists it")
            continue
        if (folder / name).exists():
            problems.append(f"{label} shares its name with an earlier store file, which was kept")
            continue
        folder.mkdir(parents=True, exist_ok=True)
        try:
            digest = download(links[file_id], folder / name)
        except (OSError, http.client.HTTPException) as error:
            (folder / name).unlink(missing_ok=True)
            problems.append(f"{label} could not be downloaded: {error}")
            continue
        if not ({digest.hex(), base64.b64encode(digest).decode()}
                & {record.get("checksum_sha256_hex"), record.get("checksum_sha256_base64")}):
            (folder / name).unlink()
            problems.append(f"{label} downloaded with SHA-256 {digest.hex()}, not the checksum Polar records")
            continue
        folders[tag(name)] = folder
        digests[name] = digest.hex()
    if skipped_archived:
        print(f"Skipped {skipped_archived} archived Polar file(s) omitted from customer portal", file=sys.stderr)
    for name, folder in folders.items():
        # Written only when every installer came back, so a later run that completes a release
        # never meets an archived SHA256SUMS listing fewer files.
        if sorted(path.name for path in folder.iterdir()) == sorted(installers(name)):
            (folder / "SHA256SUMS").write_text("".join(f"{digests[file]}  {file}\n" for file in installers(name)))
    return folders, problems


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    keeping = commands.add_parser("keep")
    keeping.add_argument("--notes", default="")
    keeping.add_argument("files", nargs="+", type=Path)
    fetching = commands.add_parser("fetch")
    fetching.add_argument("--customer", required=True)
    fetching.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.command == "keep":
        keep(args.files, GitHub(os.environ.get("INSTALLER_ARCHIVE_TOKEN")), args.notes)
        return
    polar = store.Polar(os.environ.get("POLAR_ACCESS_TOKEN"), os.environ.get("POLAR_SERVER", "sandbox"))
    folders, problems = fetch(args.customer, args.directory, polar, json.loads(os.environ.get("POLAR_BENEFITS") or "{}"))
    for name, folder in sorted(folders.items()):
        print(f"{name}\t{folder}")
    for problem in problems:
        print("::error::" + problem, file=sys.stderr)
    if problems:
        sys.exit(1)


if __name__ == "__main__":
    main()
