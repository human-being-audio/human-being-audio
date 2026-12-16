"""Keep a private copy of every installer delivered to the Polar store, and give a retired product's back.

    archive.py keep [--notes TEXT] FILE...
    archive.py fetch --customer ID DIR
    archive.py free TAG DIR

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
runs it.

`free` gives away the installers of TAG, <product>/v<version>, a release of a retired product (studio.json's
archive), as a new release of the public repository: archive/<product>/v<version>, tagged on main and not set as
the latest release. TAG's own release cannot take them back: it is immutable once published, as every release here
is. Its SHA256SUMS and release.json go on the new release with the installers, each installer taken from TAG's
release where it is still there and from the private archive otherwise, and each checked against that SHA256SUMS as
downloaded into DIR/ and as GitHub records it once uploaded. The new release is a draft until every file is on it;
a run that stopped resumes the draft, and a published one is reported, not touched. It prints a Markdown summary.
Reads INSTALLER_ARCHIVE_TOKEN, and GH_TOKEN with Contents write on the public repository. retire.yml runs it.
Standard library only.
"""

from __future__ import annotations

import argparse
import base64
import copy
import hashlib
import http.client
import io
import json
import os
import re
import sys
import urllib.parse
import urllib.request
from collections.abc import Iterable, Mapping, Sequence
from pathlib import Path
from typing import BinaryIO

import bundle
import release
import released_names
import store

REPOSITORY = release.STUDIO["store"]["archiveRepository"].removeprefix("https://github.com/")
PUBLIC = release.STUDIO["repository"].removeprefix("https://github.com/")
FORMER = release.STUDIO["formerRepository"].removeprefix("https://github.com/")
RETIRE = 'factory/release/README.md, "Retire a product"'
# A retired product's free installers are a release of their own: the original's is immutable. No product
# release tag, <product>/vX.Y.Z, can match one, as a product's slug holds no slash.
FREE_PREFIX = "archive/"
API = "https://api.github.com"
UPLOADS = "https://uploads.github.com"
ASSETS_PAGE = 100
# GitHub's limit for one release asset.
MAX_BYTES = 2 * 1024**3
BUNDLE_TAG = bundle.ARCHIVE_TAG


def retired_installers(slug: str, version: str) -> list[str]:
    """The installers the store held of a retired product's release. Its tier left studio.json with it, so they
    are told by name alone: only a product the store sold has any there to match."""
    stem = release.catalog.archive()[slug]["name"].replace(" ", "-") + "-" + version
    return [release.assets(stem)[platform] for platform in release.STORE_PLATFORMS]


def tag(name: str) -> str | None:
    """The archive release an installer belongs in, or None for any other file."""
    version = re.search(r"-(\d+\.\d+\.\d+)", name)
    for slug in release.PRODUCTS:
        if version and release.is_store_file(slug, name):
            return f"{slug}/v{version[1]}"
    for slug in release.catalog.archive():
        if version and name in retired_installers(slug, version[1]):
            return f"{slug}/v{version[1]}"
    if bundle.is_bundle_file(name):
        bundle_match = re.search(r"-(\d{4})-(\d+\.\d+\.\d+)", name)
        if bundle_match:
            edition, bundle_ver = bundle_match.groups()
            return f"{BUNDLE_TAG}-{edition}/v{bundle_ver}"
    return None


def installers(name: str) -> list[str]:
    """The installers that belong in archive release `name`, in platform order."""
    prefix, version = name.rsplit("/v", 1)
    if prefix.startswith(BUNDLE_TAG + "-"):
        return list(release.assets(bundle.stem(version, int(prefix.removeprefix(BUNDLE_TAG + "-")))).values())
    if prefix in release.catalog.archive():
        return retired_installers(prefix, version)
    settings = release.PRODUCTS[prefix]
    stem = settings["name"].replace(" ", "-") + "-" + version
    store_item: release.StoreItem = {"slug": prefix, "tier": settings["tier"], "assets": release.assets(stem)}
    if "stage" in settings:
        store_item["stage"] = settings["stage"]
    return release.store_files(store_item)


def release_tag(paths: Iterable[str | Path]) -> str:
    tags = {found for path in paths if (found := tag(Path(path).name))}
    if len(tags) != 1:
        raise ValueError(
            "Expected the installers of one release, not " + (", ".join(sorted(tags)) or "no installer at all")
        )
    return tags.pop()


def _as_dict(value: object, context: str) -> dict[str, object]:
    if not isinstance(value, dict):
        raise RuntimeError(f"{context} returned unexpected JSON: {type(value).__name__}")
    return {str(k): v for k, v in value.items()}


def _as_dict_list(value: object, context: str) -> list[dict[str, object]]:
    if not isinstance(value, list):
        raise RuntimeError(f"{context} returned unexpected JSON: {type(value).__name__}")
    return [{str(k): v for k, v in item.items()} for item in value if isinstance(item, dict)]


class GitHub:
    def __init__(
        self,
        token: str | None,
        repository: str = REPOSITORY,
        send: store.HttpSender | None = None,
        variable: str = "INSTALLER_ARCHIVE_TOKEN",
    ) -> None:
        if not token:
            raise ValueError(f"{variable} is not set: it is the token for {repository}")
        self.token = token
        self.repository = repository
        self.send: store.HttpSender = send or store.Polar._urlopen

    def call(
        self,
        method: str,
        url: str,
        payload: Mapping[str, object] | None = None,
        headers: Mapping[str, str] | None = None,
        body: bytes | BinaryIO | None = None,
        missing_ok: bool = False,
    ) -> object:
        request_headers = {
            "Authorization": "Bearer " + self.token,
            "Accept": "application/vnd.github+json",
            "X-GitHub-Api-Version": "2022-11-28",
            "User-Agent": store.USER_AGENT,
            **(headers or {}),
        }
        if payload is not None:
            request_headers["Content-Type"] = "application/json"
            body = json.dumps(payload).encode()
        status, _, data = self.send(method, url if url.startswith("https://") else API + url, request_headers, body)
        if missing_ok and status == 404:
            return None
        if not 200 <= status < 300:
            raise RuntimeError(f"GitHub {method} {url} returned {status}: {data[:500]!r}")
        return json.loads(data or b"null")

    def find(self, name: str) -> dict[str, object] | None:
        """The repository's release for tag `name`, or None."""
        found = self.call(
            "GET", f"/repos/{self.repository}/releases/tags/{urllib.parse.quote(name, safe='/')}", missing_ok=True
        )
        return None if found is None else _as_dict(found, f"GitHub release {name}")

    def release(self, name: str, notes: str) -> dict[str, object]:
        """The archive's release for tag `name`, created with `notes` if it has none yet."""
        existing = self.find(name)
        if existing is not None:
            return existing
        return _as_dict(
            self.call(
                "POST",
                f"/repos/{self.repository}/releases",
                {
                    "tag_name": name,
                    "name": name,
                    "body": notes,
                    "draft": False,
                    "prerelease": False,
                    "make_latest": "false",
                },
            ),
            f"GitHub create release {name}",
        )

    def releases(self) -> list[dict[str, object]]:
        """Every release of the repository, drafts included (which a tag's lookup never finds)."""
        found: list[dict[str, object]] = []
        page = 1
        while True:
            batch = _as_dict_list(
                self.call("GET", f"/repos/{self.repository}/releases?per_page={ASSETS_PAGE}&page={page}"),
                "GitHub releases",
            )
            found += batch
            if len(batch) < ASSETS_PAGE:
                return found
            page += 1

    def commit(self, name: str) -> str | None:
        """The commit tag `name` points at, or None when there is no such tag."""
        ref_raw = self.call(
            "GET", f"/repos/{self.repository}/git/ref/tags/{urllib.parse.quote(name, safe='/')}", missing_ok=True
        )
        if ref_raw is None:
            return None
        ref = _as_dict(ref_raw, f"GitHub ref {name}")
        target = _as_dict(ref["object"], f"GitHub ref target {name}")
        if target.get("type") == "tag":
            tag_obj = _as_dict(
                self.call("GET", f"/repos/{self.repository}/git/tags/{target['sha']}"), f"GitHub tag {name}"
            )
            target = _as_dict(tag_obj["object"], f"GitHub tag target {name}")
        return str(target["sha"])

    def assets(self, release_id: object) -> dict[str, dict[str, object]]:
        found: list[dict[str, object]] = []
        page = 1
        while True:
            batch = _as_dict_list(
                self.call(
                    "GET", f"/repos/{self.repository}/releases/{release_id}/assets?per_page={ASSETS_PAGE}&page={page}"
                ),
                "GitHub assets",
            )
            found += batch
            if len(batch) < ASSETS_PAGE:
                return {str(asset["name"]): asset for asset in found}
            page += 1

    def upload(self, release_id: object, path: Path) -> object:
        size = path.stat().st_size
        with path.open("rb") as stream:
            return self.call(
                "POST",
                f"{UPLOADS}/repos/{self.repository}/releases/{release_id}/assets?name={urllib.parse.quote(path.name)}",
                headers={"Content-Type": "application/octet-stream", "Content-Length": str(size)},
                body=stream,
            )

    def delete(self, asset_id: object) -> None:
        self.call("DELETE", f"/repos/{self.repository}/releases/assets/{asset_id}")

    def download(self, asset: Mapping[str, object], destination: Path) -> bytes:
        """Streams a release asset to `destination`; returns its SHA-256 digest. The token goes to GitHub alone,
        never on to the signed address GitHub sends the download to."""
        request = urllib.request.Request(
            f"{API}/repos/{self.repository}/releases/assets/{asset['id']}",
            headers={"Accept": "application/octet-stream", "User-Agent": store.USER_AGENT},
        )
        request.add_unredirected_header("Authorization", "Bearer " + self.token)
        return stream(request, destination)


def same(asset: Mapping[str, object], path: Path, digest: bytes) -> bool:
    return (
        asset.get("state") == "uploaded"
        and asset.get("size") == path.stat().st_size
        and asset.get("digest") == "sha256:" + digest.hex()
    )


def fill(
    github: GitHub,
    release_id: object,
    label: str,
    digests: Mapping[Path, bytes],
    remedy: str,
) -> dict[str, str]:
    """Puts each file of `digests` ({path: SHA-256}) on release `release_id`, which `label` names, and confirms
    GitHub holds it byte for byte. A file the release holds under the same name and SHA-256 (an earlier run that
    stopped part way) is not uploaded again, a half-uploaded one is replaced, and a different one is refused,
    before anything is uploaded, with `remedy`. Returns what happened to each file, by name."""
    held = github.assets(release_id)
    # GitHub's upload API leaves a "starter" asset behind when an upload fails part way.
    stale = [asset for path in digests if (asset := held.get(path.name)) and asset.get("state") != "uploaded"]
    for path, digest in digests.items():
        asset = held.get(path.name)
        if asset and asset not in stale and not same(asset, path, digest):
            raise RuntimeError(
                f"{label} already holds a different {path.name} ({asset.get('digest')}, "
                f"{asset.get('size')} bytes), and {remedy}"
            )
    for asset in stale:
        github.delete(asset["id"])
    done: dict[str, str] = {}
    for path in digests:
        if (asset := held.get(path.name)) and asset not in stale:
            done[path.name] = "already in"
        else:
            github.upload(release_id, path)
            done[path.name] = "uploaded to"
    held = github.assets(release_id)
    for path, digest in digests.items():
        if not (asset := held.get(path.name)) or not same(asset, path, digest):
            raise RuntimeError(f"{label} does not hold {path.name} as uploaded: {asset!r}")
    return done


def keep(paths: Iterable[str | Path], github: GitHub, notes: str = "") -> str:
    """Copy `paths` into the archive's release for their tag; return the tag. Every file must end up
    there byte for byte, as GitHub's SHA-256 of each asset confirms."""
    path_list = [Path(path) for path in paths]
    name = release_tag(path_list)
    if len({path.name for path in path_list}) != len(path_list):
        raise ValueError("Two files share a name: " + ", ".join(str(path) for path in path_list))
    for path in path_list:
        if not 0 < path.stat().st_size < MAX_BYTES:
            raise ValueError(f"{path.name} is empty or too large for a release asset (2 GiB)")
    record = github.release(name, notes)
    digests = {path: store.sha256_file(path) for path in path_list}
    held = fill(
        github,
        record["id"],
        f"{REPOSITORY} {name}",
        digests,
        "an archived file is never replaced: the store may have it. To finish a delivery that stopped, "
        "re-run its failed jobs, which send the same bytes; give a rebuilt bundle a new version",
    )
    for path in path_list:
        print(f"{path.name}: {held[path.name]} {REPOSITORY} {name}, sha256:{digests[path].hex()}", file=sys.stderr)
    return name


def open_url(request: urllib.request.Request) -> io.BufferedIOBase:
    response = urllib.request.urlopen(request, timeout=300)
    if not isinstance(response, io.BufferedIOBase):
        raise TypeError(f"Expected a readable binary stream from urlopen, got {type(response).__name__}")
    return response


def stream(request: urllib.request.Request, destination: Path) -> bytes:
    """Streams `request`'s answer to `destination`; returns its SHA-256 digest."""
    digest = hashlib.sha256()
    with open_url(request) as response, destination.open("wb") as out:
        while chunk := response.read(store.PART_BYTES):
            digest.update(chunk)
            out.write(chunk)
    return digest.digest()


def download(link: Mapping[str, object], destination: Path) -> bytes:
    """Stream one of Polar's signed download links to `destination`; return the SHA-256 digest."""
    raw_headers = link.get("headers")
    extra_headers = {str(k): str(v) for k, v in raw_headers.items()} if isinstance(raw_headers, Mapping) else {}
    return stream(
        urllib.request.Request(str(link["url"]), headers={"User-Agent": store.USER_AGENT, **extra_headers}),
        destination,
    )


def offered(customer: store.Polar) -> dict[str, dict[str, object]]:
    """Each file the customer can download, by Polar file id: its signed download link."""
    links: dict[str, dict[str, object]] = {}
    page = 1
    while True:
        answer = customer.call("GET", f"/customer-portal/downloadables/?limit={store.FILES_PAGE}&page={page}")
        for item in store._opt_list(answer, "items"):
            file_obj = store._opt_dict(item, "file")
            links[str(file_obj["id"])] = store._opt_dict(file_obj, "download")
        if page >= (store._opt_int(store._opt_dict(answer, "pagination"), "max_page", 1) or 1):
            return links
        page += 1


def fetch(
    customer_id: str, directory: str | Path, polar: store.Polar, mapping: Mapping[str, str]
) -> tuple[dict[str, Path], list[str]]:
    """Download every installer the benefits in `mapping` list into directory/<tag>/<name>, as the
    customer `customer_id` can. Files marked archived in every benefit listing them are omitted by
    Polar from the customer portal and skipped when absent from the customer's downloads. Returns
    the folders by tag and a line for each installer missed."""
    listed: list[str] = []
    active: set[str] = set()
    for benefit_id in dict.fromkeys(mapping.values()):
        properties = polar.downloadables(benefit_id)
        archived = store.archived_ids(properties)
        for file_id in properties.get("files") or []:
            if file_id not in listed:
                listed.append(file_id)
            if file_id not in archived:
                active.add(file_id)
    records = polar.files(listed) if listed else {}
    problems = [
        f"Polar has no record of file {file_id}, which a benefit lists"
        for file_id in listed
        if file_id in active and file_id not in records
    ]
    wanted = sorted(
        (
            (store._opt_str(record, "name") or "", store._opt_str(record, "created_at") or "", file_id)
            for file_id, record in records.items()
            if tag(store._opt_str(record, "name") or "")
        )
    )
    session = polar.call("POST", "/customer-sessions/", {"customer_id": customer_id})
    customer = copy.copy(polar)
    customer.token = str(session["token"])
    links = offered(customer)
    folders: dict[str, Path] = {}
    digests: dict[str, str] = {}
    skipped_archived = 0
    for name, _, file_id in wanted:
        record, label = records[file_id], f"{name} (Polar file {file_id})"
        item_tag = tag(name)
        assert item_tag is not None
        folder = Path(directory) / item_tag
        if file_id not in active and file_id not in links:
            skipped_archived += 1
            print(f"{label}: archived in Polar (omitted from customer portal); skipped", file=sys.stderr)
            continue
        if record.get("flagged_malicious_at"):
            problems.append(f"{label} is flagged by Polar's malware scan: no one can download it")
            continue
        if file_id not in links:
            problems.append(
                f"{label} is not among customer {customer_id}'s downloads: grant them the benefit that lists it"
            )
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
        if not (
            {digest.hex(), base64.b64encode(digest).decode()}
            & {record.get("checksum_sha256_hex"), record.get("checksum_sha256_base64")}
        ):
            (folder / name).unlink()
            problems.append(f"{label} downloaded with SHA-256 {digest.hex()}, not the checksum Polar records")
            continue
        folders[item_tag] = folder
        digests[name] = digest.hex()
    if skipped_archived:
        print(f"Skipped {skipped_archived} archived Polar file(s) omitted from customer portal", file=sys.stderr)
    for name, folder in folders.items():
        # Written only when every installer came back, so a later run that completes a release
        # never meets an archived SHA256SUMS listing fewer files.
        if sorted(path.name for path in folder.iterdir()) == sorted(installers(name)):
            (folder / "SHA256SUMS").write_text("".join(f"{digests[file]}  {file}\n" for file in installers(name)))
    return folders, problems


def sums(text: str) -> dict[str, str]:
    """SHA256SUMS's digests by file name."""
    return {name.lstrip("*"): digest for digest, name in (line.split(None, 1) for line in text.splitlines() if line)}


def free(name: str, archived: GitHub, public: GitHub, directory: str | Path) -> tuple[str, bool, list[tuple[str, str]]]:
    """Publishes the installers of `name`, a release of a retired product, as release archive/<name> of the public
    repository (see the module's notes). Returns that tag, whether this run published it, and a row per file:
    (name, what happened)."""
    match = bundle.TAG.fullmatch(name)
    retired = release.catalog.archive().get(match["slug"]) if match else None
    if match is None or retired is None:
        raise ValueError(
            f"{name} is not a release of a product in studio.json's archive: retire the product "
            f"there first, in the pull request that deletes its code ({RETIRE})"
        )
    if released_names.version(name) > released_names.version(retired["finalRelease"]):
        raise ValueError(
            f"{name} is newer than {retired['finalRelease']}, studio.json's finalRelease for "
            f"{match['slug']}: name one of its releases, or correct finalRelease"
        )
    target = FREE_PREFIX + name
    if published := public.find(target):
        return target, False, [(file, "published earlier") for file in sorted(public.assets(published["id"]))]
    original, commit = public.find(name), public.commit(name)
    if original is None or commit is None:
        raise ValueError(f"{PUBLIC} has no published release {name}: name one of {match['slug']}'s releases")
    folder = Path(directory) / target
    folder.mkdir(parents=True, exist_ok=True)
    listed = public.assets(original["id"])
    digests: dict[Path, bytes] = {}
    for record in ("SHA256SUMS", "release.json"):
        if record not in listed:
            raise RuntimeError(
                f"{PUBLIC} {name} has no {record}, so nothing can show its installers are the ones "
                "it released: nothing was published"
            )
        digests[folder / record] = public.download(listed[record], folder / record)
    if json.loads((folder / "release.json").read_text(encoding="utf-8")).get("source") != commit:
        raise RuntimeError(
            f"{name}'s release.json names another source than its tag's commit {commit}: nothing "
            "was published; find out which is right before giving it away"
        )
    stored = archived.find(name)
    kept = archived.assets(stored["id"]) if stored else {}
    problems: list[str] = []
    for file, expected in sums((folder / "SHA256SUMS").read_text(encoding="utf-8")).items():
        source = (public, listed[file]) if file in listed else (archived, kept[file]) if file in kept else None
        if source is None:
            problems.append(
                f"Neither {PUBLIC} nor {REPOSITORY} holds {name}'s {file}: copy it into the archive "
                "from the store first (archive-backfill.yml)"
            )
            continue
        github, asset = source
        digests[folder / file] = github.download(asset, folder / file)
        if digests[folder / file].hex() != expected:
            problems.append(
                f"The {file} {github.repository} holds for {name} is not the one its SHA256SUMS lists: "
                "find the attested copy"
            )
    if problems:
        raise RuntimeError("Nothing was published:\n" + "\n".join(problems))
    drafts = [entry for entry in public.releases() if entry.get("tag_name") == target]
    if len(drafts) > 1:
        raise RuntimeError(f"{PUBLIC} has {len(drafts)} draft releases of {target}: delete them and run Retire again")
    title = f"{retired['name']} {name.rsplit('/v', 1)[1]}"
    # No target_commitish, so the tag goes on main: a workflow's token may tag no commit whose workflow files
    # differ from main's, and those of a retired product's release always do.
    draft = (
        drafts[0]
        if drafts
        else _as_dict(
            public.call(
                "POST",
                f"/repos/{public.repository}/releases",
                {
                    "tag_name": target,
                    "name": title + " (archived)",
                    "draft": True,
                    "prerelease": False,
                    "body": free_notes(retired, name, title),
                },
            ),
            f"GitHub create draft {target}",
        )
    )
    done = fill(
        public,
        draft["id"],
        f"{PUBLIC} {target}",
        digests,
        "a draft's files are never replaced: delete the draft and run Retire again",
    )
    public.call(
        "PATCH",
        f"/repos/{public.repository}/releases/{draft['id']}",
        {"draft": False, "prerelease": False, "make_latest": "false"},
    )
    return (
        target,
        True,
        [
            (file, "published" if result == "uploaded to" else "published, from an earlier run")
            for file, result in sorted(done.items())
        ],
    )


def free_notes(retired: release.catalog.ArchiveRecord, name: str, title: str) -> str:
    """The free release's notes, in plain words."""
    final = retired["finalRelease"].rsplit("/v", 1)[1]
    return (
        f"{retired['name']} is retired: {final} is its final version, and it gets no more updates or support.\n\n"
        f"These are the {title} installers, free for anyone to download and use.\n\n"
        f"- Release notes: {release.STUDIO['repository']}/releases/tag/{name}\n"
        f"- Source: {release.STUDIO['repository']}/tree/{name}\n"
    )


def summary(target: str, published: bool, rows: Sequence[tuple[str, str]]) -> str:
    """free's result as Markdown, with how anyone can check the files."""
    files = [file for file, _ in rows if file not in ("SHA256SUMS", "release.json")]
    lines = [
        (
            f"{target} {'is published' if published else 'was published earlier'}: "
            f"{release.STUDIO['repository']}/releases/tag/{target}"
        ),
        "",
        "| File | Result |",
        "| --- | --- |",
        *(f"| {file} | {result} |" for file, result in rows),
        "",
        (
            "Each installer keeps the build attestation it was released with, which is by file digest, so it "
            "verifies as downloaded from here:"
        ),
        "",
        "```",
        *(
            f"gh attestation verify {file} --repo {PUBLIC} --signer-workflow {PUBLIC}/.github/workflows/release.yml"
            for file in files
        ),
        f"gh release verify {target} --repo {PUBLIC}",
        "```",
        "",
        (
            f"An installer built before the repository moved from {FORMER} verifies with "
            f"`--owner {FORMER.split('/')[0]} --signer-workflow {FORMER}/.github/workflows/release.yml` instead."
        ),
    ]
    return "\n".join(lines)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    keeping = commands.add_parser("keep")
    keeping.add_argument("--notes", default="")
    keeping.add_argument("files", nargs="+", type=Path)
    fetching = commands.add_parser("fetch")
    fetching.add_argument("--customer", required=True)
    fetching.add_argument("directory", type=Path)
    freeing = commands.add_parser("free")
    freeing.add_argument("tag")
    freeing.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.command == "keep":
        keep(args.files, GitHub(os.environ.get("INSTALLER_ARCHIVE_TOKEN")), args.notes)
        return
    if args.command == "free":
        print(
            summary(
                *free(
                    args.tag,
                    GitHub(os.environ.get("INSTALLER_ARCHIVE_TOKEN")),
                    GitHub(os.environ.get("GH_TOKEN"), PUBLIC, variable="GH_TOKEN"),
                    args.directory,
                )
            )
        )
        return
    polar = store.Polar(os.environ.get("POLAR_ACCESS_TOKEN"), os.environ.get("POLAR_SERVER"))
    folders, problems = fetch(
        args.customer, args.directory, polar, json.loads(os.environ.get("POLAR_BENEFITS") or "{}")
    )
    for name, folder in sorted(folders.items()):
        print(f"{name}\t{folder}")
    for problem in problems:
        print("::error::" + problem, file=sys.stderr)
    if problems:
        sys.exit(1)


if __name__ == "__main__":
    main()
