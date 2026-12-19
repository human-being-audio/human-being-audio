"""Deliver signed installers through the Polar store.

    store.py deliver <product> FILE...
    store.py deliver-bundle [--edition YEAR] FILE...
    store.py bundle-versions [--edition YEAR]
    store.py open-edition YEAR
    store.py note <product|edition-YEAR> FILE [--rename]
    store.py credit EMAIL [--dry-run]
    store.py loyalty OLD NEW --ends YYYY-MM-DD [--percent N] [--dry-run]

With --rename, the new licence note replaces the old brand’s note and its installers are archived
only once every benefit has the new release.

The All Plugins bundle sells in yearly editions, each with its own downloadables benefit; a paid
product belongs to every edition from its firstEdition on. `deliver` uploads each FILE, a paid
product's installer, and adds it to the product's benefit and to every edition that holds the
product, so buyers of the product and of those editions see the new version in their customer
portal. `deliver-bundle` uploads one edition's All Plugins installers (bundle.py; the edition on
sale by default) to that edition's benefit only, and refuses a file name the benefit already lists
with other bytes. `bundle-versions` prints the version of each bundle the edition's benefit lists,
one a line, so the nightly bundle never reuses one. `open-edition` fills a new edition's benefit with
every installer its products' own buyers have: run it once after creating the edition in Polar,
before it goes on sale. `note` replaces a benefit's read-me note with FILE, a .txt named as the
note it replaces, archiving the old note and leaving every installer as it was. A file a target
benefit already lists under the same name and SHA-256 (an earlier run that stopped part way) is not
uploaded again. Every delivery and `open-edition` rewrites the order of each benefit it writes, so
buyers meet the newest installers first, and archives each installer's versions older than the two
newest (arranged()); an archived file stays in Polar, hidden from buyers, and nothing leaves a list.
`credit` makes the code the support page promises a buyer of single plug-ins: what the customer with
EMAIL paid for them and kept, at most the bundle's price, off the edition on sale, once, within
CREDIT_DAYS; it prints the code, or with --dry-run what it would create. `loyalty` keeps the promise
to an edition's owners: one single-use code per owner of edition OLD (a paid or partly refunded
order), N percent (at least LOYALTY_FLOOR) off edition NEW until the end of the day given, skipping an
owner an earlier run gave one; it prints each owner's email and code.
Reads POLAR_ACCESS_TOKEN (scopes files:write, benefits:read, benefits:write; for `credit` and
`loyalty`, customers:read, orders:read, products:read, discounts:read and discounts:write), POLAR_SERVER
("production" or "sandbox") and POLAR_BENEFITS, a JSON object mapping each paid
product slug and each edition-<year> to its benefit id. Standard library only.
"""

from __future__ import annotations

import argparse
import base64
import datetime
import hashlib
import json
import mimetypes
import os
import re
import secrets
import sys
import urllib.error
import urllib.parse
import urllib.request
from collections.abc import Collection, Iterable, Mapping, Sequence
from pathlib import Path
from typing import BinaryIO, Protocol, TypedDict

import bundle
import release


class HttpSender(Protocol):
    def __call__(
        self,
        method: str,
        url: str,
        headers: dict[str, str],
        body: bytes | BinaryIO | None,
    ) -> tuple[int, Mapping[str, str], bytes]: ...


class BenefitProperties(TypedDict):
    files: list[str]
    archived: dict[str, bool]


PreparedUpload = tuple[int, bytes, dict[tuple[int, int, int], str]]
InstallerInfo = tuple[str, tuple[int, ...], str]


def _opt_str(record: Mapping[str, object], key: str) -> str | None:
    value = record.get(key)
    return value if isinstance(value, str) else None


def _opt_int(record: Mapping[str, object], key: str, default: int = 0) -> int:
    value = record.get(key)
    return value if isinstance(value, int) and not isinstance(value, bool) else default


def _opt_dict(record: Mapping[str, object], key: str) -> dict[str, object]:
    value = record.get(key)
    return {str(k): v for k, v in value.items()} if isinstance(value, dict) else {}


def _opt_list(record: Mapping[str, object], key: str) -> list[dict[str, object]]:
    value = record.get(key)
    if not isinstance(value, list):
        return []
    return [item for item in value if isinstance(item, dict)]


# Polar's API version: studio.json's store.polarVersion, which the website's checkout sends too.
POLAR_VERSION = release.STUDIO["store"]["polarVersion"]
# Polar's own uploader sends 10 MB parts in order; S3 wants >= 5 MiB for every part but the last.
PART_BYTES: int = 10_000_000
# Polar's file list answers at most 100 files a page.
FILES_PAGE: int = 100
APIS = {"production": "https://api.polar.sh/v1", "sandbox": "https://sandbox-api.polar.sh/v1"}
# Cloudflare in front of api.polar.sh (not the sandbox) answers urllib's default User-Agent with a 403.
USER_AGENT = "human-being-audio-release"
EDITION_KEY = re.compile(r"edition-(\d{4})")
# A buyer sees each installer's newest version and the one before it, in case the newest misbehaves.
KEEP_VERSIONS = 2
# How long a credit code works, as the support page and the FAQ say (web/lib/store.ts CREDIT_DAYS).
CREDIT_DAYS = 30
# The owner's promise to an edition's owners (web/lib/legal.ts NEXT_EDITION_PROMISE), which binds every
# sale of the 2027 edition: `loyalty` takes no less than LOYALTY_FLOOR percent off.
NEXT_EDITION_PROMISE = "Owners of All Plugins 2027 get All Plugins 2028 for at least 50% off."
LOYALTY_FLOOR = 50
# Polar's list endpoints answer at most 100 items a page.
LIST_PAGE = 100
# An order's buyer kept what it paid for unless it was refunded in full or never paid.
KEPT_STATUSES = ("paid", "partially_refunded")
# The slug of the checkout's unticked email-list checkbox: the site reads it from each order as
# web/lib/email-list.ts's OPT_IN_FIELD (web/tests/store-status.test.ts holds the two equal), and
# store_watch.py expects it on every product the site sells.
OPT_IN_FIELD = "email-updates"
# Letters and digits a buyer can't misread when typing a code.
CODE_CHARACTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
BUNDLE_NAME = re.compile(
    re.escape(f"{release.STUDIO['publisher']} {bundle.STORE['bundle']['name']}".replace(" ", "-"))
    + r"-(\d{4})-(\d+\.\d+\.\d+)"
)


def b64sha256(data: bytes) -> str:
    return base64.b64encode(hashlib.sha256(data).digest()).decode()


def read_part(stream: BinaryIO, start: int, end: int) -> bytes:
    """Bytes start to end (exclusive) of an open file."""
    stream.seek(start)
    chunk = stream.read(end - start)
    if len(chunk) != end - start:
        raise RuntimeError(f"{stream.name} changed while it was being uploaded")
    return chunk


def sha256_file(path: str | Path) -> bytes:
    """A file's SHA-256 digest, read a part at a time."""
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        while chunk := stream.read(PART_BYTES):
            digest.update(chunk)
    return digest.digest()


def parts(size: int, part_bytes: int | None = None) -> list[tuple[int, int, int]]:
    """Polar's part list for a file: 1-based numbers, chunk_end exclusive."""
    part_bytes = part_bytes or PART_BYTES
    if size <= 0:
        raise ValueError("Cannot upload an empty file")
    return [(index + 1, start, min(start + part_bytes, size)) for index, start in enumerate(range(0, size, part_bytes))]


class PolarError(RuntimeError):
    """Polar refused a request: `status` tells an expired token (401) from a missing scope (403)."""

    def __init__(self, message: str, status: int) -> None:
        super().__init__(message)
        self.status = status


def server_name(server: str | None) -> str:
    if server is None or server not in APIS:
        raise ValueError("Set POLAR_SERVER explicitly to production or sandbox")
    return server


class Polar:
    def __init__(self, token: str | None, server: str | None, send: HttpSender | None = None) -> None:
        if not token:
            raise ValueError("POLAR_ACCESS_TOKEN is not set")
        self.api = APIS[server_name(server)]
        self.token = token
        self.send: HttpSender = send or self._urlopen

    @staticmethod
    def _urlopen(
        method: str,
        url: str,
        headers: dict[str, str],
        body: bytes | BinaryIO | None,
        timeout: float = 300,
    ) -> tuple[int, dict[str, str], bytes]:
        request = urllib.request.Request(url, data=body, method=method, headers=headers)
        try:
            with urllib.request.urlopen(request, timeout=timeout) as response:
                return int(response.status), dict(response.headers), bytes(response.read())
        except urllib.error.HTTPError as error:
            # urlopen raises for any status of 400 or more; the caller's messages need the body,
            # which holds Polar's reason (a 422's validation detail, say).
            with error:
                return error.code, dict(error.headers or {}), error.read()

    def call(self, method: str, path: str, payload: Mapping[str, object] | None = None) -> dict[str, object]:
        headers = {
            "Authorization": "Bearer " + self.token,
            "Polar-Version": POLAR_VERSION,
            "Accept": "application/json",
            "User-Agent": USER_AGENT,
        }
        body = None
        if payload is not None:
            headers["Content-Type"] = "application/json"
            body = json.dumps(payload).encode()
        status, _, data = self.send(method, self.api + path, headers, body)
        if not 200 <= status < 300:
            raise PolarError(f"Polar {method} {path} returned {status}: {data[:500]!r}", status)
        parsed: object = json.loads(data or b"{}")
        if not isinstance(parsed, dict):
            raise RuntimeError(f"Polar {method} {path} returned unexpected JSON: {type(parsed).__name__}")
        return {str(k): v for k, v in parsed.items()}

    def upload(self, path: Path, *, prepared: PreparedUpload | None = None) -> str:
        """Upload a file in Polar's parts, holding one part in memory at a time. Polar wants every
        part's SHA-256 before it hands out the parts' URLs, so the file is read once to hash each
        part and the whole file (reusing `prepared` when already hashed), then once to send the parts."""
        if prepared is None:
            size, whole_digest, checksums = hash_for_upload(path)
        else:
            size, whole_digest, checksums = prepared
        mime = mimetypes.guess_type(path.name)[0] or "application/octet-stream"
        created = self.call(
            "POST",
            "/files/",
            {
                "service": "downloadable",
                "name": path.name,
                "mime_type": mime,
                "size": size,
                "checksum_sha256_base64": base64.b64encode(whole_digest).decode(),
                "upload": {
                    "parts": [
                        {"number": n, "chunk_start": start, "chunk_end": end, "checksum_sha256_base64": checksum}
                        for (n, start, end), checksum in checksums.items()
                    ]
                },
            },
        )
        created_id = str(created["id"])
        upload_info = _opt_dict(created, "upload")
        done: list[dict[str, object]] = []
        with path.open("rb") as stream:
            for part in sorted(_opt_list(upload_info, "parts"), key=lambda p: _opt_int(p, "number")):
                number = _opt_int(part, "number")
                start = _opt_int(part, "chunk_start")
                end = _opt_int(part, "chunk_end")
                span = (number, start, end)
                if span not in checksums:
                    raise RuntimeError(
                        f"Polar asked for part {number} of {path.name} as bytes {start}-{end}, "
                        "which is not a part it was given"
                    )
                chunk = read_part(stream, start, end)
                part_headers = {str(k): str(v) for k, v in _opt_dict(part, "headers").items()}
                status, headers, body = self.send("PUT", str(part["url"]), part_headers, chunk)
                etag = next((value for key, value in headers.items() if key.lower() == "etag"), None)
                if not 200 <= status < 300 or not etag:
                    raise RuntimeError(f"Part {number} of {path.name} failed with {status}: {body[:300]!r}")
                done.append({"number": number, "checksum_etag": etag, "checksum_sha256_base64": checksums[span]})
        finished = self.call(
            "POST",
            f"/files/{created_id}/uploaded",
            {"id": upload_info["id"], "path": upload_info["path"], "parts": done},
        )
        if not finished.get("is_uploaded") or finished.get("flagged_malicious_at"):
            raise RuntimeError(f"Polar did not accept {path.name}: {finished!r}")
        return created_id

    def files(self, file_ids: Iterable[str]) -> dict[str, dict[str, object]]:
        """Polar's records of file_ids by id: name, checksums, whether the upload completed."""
        ids = list(dict.fromkeys(file_ids))
        records: dict[str, dict[str, object]] = {}
        for start in range(0, len(ids), FILES_PAGE):
            query = urllib.parse.urlencode(
                [("ids", file_id) for file_id in ids[start : start + FILES_PAGE]] + [("limit", FILES_PAGE)]
            )
            records |= {str(item["id"]): item for item in _opt_list(self.call("GET", "/files/?" + query), "items")}
        return records

    def downloadables(self, benefit_id: str) -> BenefitProperties:
        """A downloadables benefit's properties: its file ids, and which of them are archived."""
        benefit = self.call("GET", f"/benefits/{benefit_id}")
        if benefit.get("id") != benefit_id or benefit.get("is_deleted") is not False:
            raise RuntimeError(f"Polar did not confirm active benefit {benefit_id}")
        if benefit.get("type") != "downloadables":
            raise RuntimeError(f"Benefit {benefit_id} is {benefit.get('type')!r}, not downloadables")
        properties = _opt_dict(benefit, "properties")
        files, archived = properties.get("files"), properties.get("archived")
        if (
            not isinstance(files, list)
            or not all(isinstance(key, str) and key for key in files)
            or not isinstance(archived, dict)
            or not all(isinstance(k, str) and isinstance(flag, bool) for k, flag in archived.items())
        ):
            raise RuntimeError(f"Polar did not confirm files and archive status for benefit {benefit_id}")
        return {
            "files": [k for k in files if isinstance(k, str)],
            "archived": {k: flag for k, flag in archived.items() if isinstance(k, str) and isinstance(flag, bool)},
        }

    def attach(self, benefit_id: str, file_ids: Sequence[str], arrange: bool = True) -> list[str]:
        """Add file_ids to a benefit, keeping its files. With `arrange`, the write also puts the list
        in the order buyers should meet it and archives superseded versions (arranged()); without,
        file_ids go at the end and nothing else changes. Polar replaces the whole list on each write,
        so the workflows that call this share one concurrency queue; reading the list back after the
        write makes sure no other write replaced it before a caller removes its GitHub copies.
        Returns the ids it archived."""
        properties = self.downloadables(benefit_id)
        files = list(properties.get("files") or [])
        files += [file_id for file_id in file_ids if file_id not in files]
        archived = dict(properties.get("archived") or {})
        retired: list[str] = []
        if arrange:
            records = self.files(files)
            files, retired = arranged(files, archived, records, file_ids)
            archived |= dict.fromkeys(retired, True)
            for file_id in retired:
                print(
                    f"Benefit {benefit_id}: archived {(records.get(file_id) or {}).get('name')}, Polar file {file_id}",
                    file=sys.stderr,
                )
        # Never drop a file id: that may withdraw it from past buyers. Archiving hides it instead.
        self.call(
            "PATCH",
            f"/benefits/{benefit_id}",
            {"type": "downloadables", "properties": {"files": files, "archived": archived}},
        )
        listed = self.downloadables(benefit_id).get("files") or []
        missing = [file_id for file_id in file_ids if file_id not in listed]
        if missing:
            raise RuntimeError(
                f"Benefit {benefit_id} does not list {', '.join(missing)} after the update: "
                "another write may have replaced its files"
            )
        if arrange and listed != files:
            print(
                f"::warning::Benefit {benefit_id} lists its files in another order than store.py wrote", file=sys.stderr
            )
        return retired


def installer(name: str) -> InstallerInfo | None:
    """(series, version, platform) of a store installer: series is the paid product's slug, or the
    edition key of an All Plugins bundle, and version a tuple of ints. None for any other file, such
    as a read-me note."""
    if bundle.is_bundle_file(name):
        match = BUNDLE_NAME.match(name)
        if not match:
            return None
        year, version = match.groups()
        series, stem = release.edition_key(int(year)), bundle.stem(version, int(year))
    else:
        for series, product in release.PRODUCTS.items():
            if version := release.store_version(series, name):
                stem = release.installer_name(product["name"], version).replace(" ", "-") + "-" + version
                break
        else:
            return None
    (platform,) = [platform for platform, file in release.assets(stem).items() if file == name]
    return series, tuple(map(int, version.split("."))), platform


def arranged(
    files: Sequence[str],
    archived: Mapping[str, bool],
    records: Mapping[str, Mapping[str, object]],
    new_ids: Collection[str],
) -> tuple[list[str], list[str]]:
    """A benefit's file list as its buyers should meet it, and the files to archive.

    Of each installer series (installer()), the active files of the KEEP_VERSIONS newest active
    versions stay active and older ones are archived; a file in new_ids never is, and a file
    archived already stays so. The active files come first: All Plugins bundles, then the paid
    products' installers, a release's files together in platform order, the newest release first
    (just delivered, then by Polar's upload time); then any other file, such as a read-me note, as
    it was listed; then the archived files, as they were listed."""
    kinds: dict[str, InstallerInfo | None] = {
        file_id: installer(_opt_str(records.get(file_id) or {}, "name") or "") for file_id in files
    }
    active = [file_id for file_id in files if not archived.get(file_id)]
    versions: dict[str, set[tuple[int, ...]]] = {}
    for file_id in active:
        if kind := kinds[file_id]:
            versions.setdefault(kind[0], set()).add(kind[1])
    kept = {series: sorted(found, reverse=True)[:KEEP_VERSIONS] for series, found in versions.items()}
    retired = [
        file_id
        for file_id in active
        if (kind := kinds[file_id]) and file_id not in new_ids and kind[1] not in kept[kind[0]]
    ]
    shown = [file_id for file_id in active if file_id not in retired]
    recency: dict[tuple[str, tuple[int, ...]], tuple[bool, str, tuple[int, ...]]] = {}
    for file_id in shown:
        if kind := kinds[file_id]:
            stamp = (file_id in new_ids, _opt_str(records.get(file_id) or {}, "created_at") or "", kind[1])
            key = (kind[0], kind[1])
            recency[key] = max(recency.get(key, stamp), stamp)
    rank = {key: index for index, key in enumerate(sorted(recency, key=recency.__getitem__, reverse=True))}
    platforms = list(release.assets(""))

    def place(item: tuple[int, str]) -> tuple[int, int, int]:
        position, file_id = item
        if not (kind := kinds[file_id]):
            return 2, position, 0
        return (0 if EDITION_KEY.fullmatch(kind[0]) else 1), rank[(kind[0], kind[1])], platforms.index(kind[2])

    ordered = [file_id for _, file_id in sorted(enumerate(shown), key=place)]
    return ordered + [file_id for file_id in files if file_id not in shown], retired


def editions_for(slug: str, mapping: Mapping[str, str]) -> list[str]:
    """The editions holding a paid product: each from its firstEdition through the one on sale, which
    must all have a benefit, and any later edition already set up in POLAR_BENEFITS."""
    first = release.PRODUCTS[slug]["firstEdition"]
    years = set(range(first, max(first, release.EDITION) + 1))
    years |= {int(match[1]) for key in mapping if (match := EDITION_KEY.fullmatch(key)) and int(match[1]) >= first}
    return [release.edition_key(year) for year in sorted(years)]


def require(mapping: Mapping[str, str], keys: Sequence[str]) -> list[str]:
    missing = [key for key in keys if not mapping.get(key)]
    if missing:
        raise ValueError("POLAR_BENEFITS has no benefit for " + ", ".join(missing))
    return [mapping[key] for key in keys]


def benefits_for(slug: str, mapping: Mapping[str, str]) -> list[str]:
    return require(mapping, [slug, *editions_for(slug, mapping)])


def hash_for_upload(path: Path) -> PreparedUpload:
    """Read `path` once to compute its byte size, whole-file SHA-256 digest and Polar per-part SHA-256s."""
    size = path.stat().st_size
    whole = hashlib.sha256()
    checksums: dict[tuple[int, int, int], str] = {}
    with path.open("rb") as stream:
        for number, start, end in parts(size):
            chunk = read_part(stream, start, end)
            whole.update(chunk)
            checksums[number, start, end] = b64sha256(chunk)
    return size, whole.digest(), checksums


def upload_once(
    files: Iterable[str | Path],
    polar: Polar,
    targets: Sequence[str],
    prepared_by_path: Mapping[Path, PreparedUpload] | None = None,
) -> list[str]:
    """Each file's Polar id: one a target benefit already lists, uploaded and not archived there,
    with the same name and SHA-256, or a new upload. A rerun after a delivery that stopped part way
    (the product's benefit updated, an edition's not) then lists each installer once."""
    listed: list[str] = []
    for benefit_id in targets:
        properties = polar.downloadables(benefit_id)
        archived = properties.get("archived") or {}
        listed += [
            file_id for file_id in properties.get("files") or [] if not archived.get(file_id) and file_id not in listed
        ]
    records = polar.files(listed) if listed else {}
    file_ids: list[str] = []
    for path in map(Path, files):
        prepared = prepared_by_path[path] if prepared_by_path and path in prepared_by_path else hash_for_upload(path)
        digest = prepared[1]
        digests: set[object] = {digest.hex(), base64.b64encode(digest).decode()}
        reused = next(
            (
                file_id
                for file_id in listed
                if (record := records.get(file_id))
                and record.get("name") == path.name
                and record.get("is_uploaded")
                and not record.get("flagged_malicious_at")
                and {record.get("checksum_sha256_hex"), record.get("checksum_sha256_base64")} & digests
            ),
            None,
        )
        if reused:
            print(f"{path.name}: already in the store as Polar file {reused}", file=sys.stderr)
        file_ids.append(reused or polar.upload(path, prepared=prepared))
    return file_ids


def deliver(slug: str, files: Iterable[str | Path], polar: Polar, mapping: Mapping[str, str]) -> list[str]:
    if not release.catalog.is_sold(release.PRODUCTS[slug]):
        if not release.catalog.is_releasable(release.PRODUCTS[slug]):
            raise ValueError(f"{slug} is in development: remove its stage in studio.json when ready to release")
        raise ValueError(
            f"{slug} is not sold in the store (free, or an experiment): its installers are published on GitHub"
        )
    targets = benefits_for(slug, mapping)
    file_ids = upload_once(files, polar, targets)
    for benefit_id in targets:
        polar.attach(benefit_id, file_ids)
    return file_ids


def listed_files(benefit_id: str, polar: Polar) -> dict[str, dict[str, object]]:
    """Polar's record of every file a benefit lists, archived ones included."""
    listed = polar.downloadables(benefit_id).get("files") or []
    return polar.files(listed) if listed else {}


def bundle_versions(polar: Polar, mapping: Mapping[str, str], edition: int = release.EDITION) -> list[str]:
    """The versions of the bundles the edition's benefit lists, archived ones included."""
    (target,) = require(mapping, [release.edition_key(edition)])
    names = [_opt_str(record, "name") or "" for record in listed_files(target, polar).values()]
    found = {
        str(match[1])
        for name in names
        if bundle.is_bundle_file(name, edition) and (match := re.search(r"-(\d+\.\d+\.\d+)", name))
    }
    return sorted(found, key=lambda version: tuple(map(int, version.split("."))))


def deliver_bundle(
    files: Sequence[str | Path], polar: Polar, mapping: Mapping[str, str], edition: int = release.EDITION
) -> list[str]:
    """An edition's All Plugins installers go to that edition's benefit alone: a single product's
    buyers, and other editions' buyers, did not buy them. A buyer tells files apart by name, so a
    name the benefit already lists must hold the same bytes."""
    strays = [Path(path).name for path in files if not bundle.is_bundle_file(Path(path).name, edition)]
    if strays:
        raise ValueError(f"Not {bundle.title(edition)} installers: " + ", ".join(strays))
    (target,) = require(mapping, [release.edition_key(edition)])
    records = listed_files(target, polar).values()
    prepared_by_path: dict[Path, PreparedUpload] = {}
    for path in map(Path, files):
        prepared = hash_for_upload(path)
        prepared_by_path[path] = prepared
        digest = prepared[1]
        digests: set[object] = {digest.hex(), base64.b64encode(digest).decode()}
        if any(
            record.get("name") == path.name
            and not {record.get("checksum_sha256_hex"), record.get("checksum_sha256_base64")} & digests
            for record in records
        ):
            raise ValueError(
                f"{bundle.title(edition)}'s benefit already lists a different {path.name}: "
                "give the rebuilt bundle a version of its own (bundle.yml -f version=...)"
            )
    file_ids = upload_once(files, polar, [target], prepared_by_path=prepared_by_path)
    polar.attach(target, file_ids)
    return file_ids


def open_edition(edition: int, polar: Polar, mapping: Mapping[str, str]) -> list[str]:
    """Give a new edition every installer its products' own buyers can download, so it starts with
    the whole catalogue; later releases reach it through `deliver`. Archived files stay out, and so
    does anything that isn't one of the product's store installers, such as the read-me note each
    product's benefit was started with."""
    products = release.edition_products(edition)
    *sources, target = require(mapping, [*products, release.edition_key(edition)])
    file_ids: list[str] = []
    for slug, benefit_id in zip(products, sources):
        properties = polar.downloadables(benefit_id)
        archived = properties.get("archived") or {}
        listed = [
            file_id
            for file_id in properties.get("files") or []
            if not archived.get(file_id) and file_id not in file_ids
        ]
        records = polar.files(listed) if listed else {}
        file_ids += [
            file_id
            for file_id in listed
            if release.is_store_file(slug, _opt_str(records.get(file_id) or {}, "name") or "")
        ]
    polar.attach(target, file_ids)
    return file_ids


def archived_ids(properties: BenefitProperties) -> set[str]:
    archived = properties.get("archived") or {}
    return {file_id for file_id in properties.get("files") or [] if archived.get(file_id)}


def rename_downloads(key: str, path: Path, polar: Polar, mapping: Mapping[str, str]) -> tuple[str, list[str]]:
    """Retire the previous brand only after the signed replacement is available in every benefit."""
    item = release.product(key)
    name = item["name"]
    prior = release.INSTALLER_HISTORY.get(name)
    suffix = " - source code and licence.txt"
    if not prior or path.name != name + suffix or not release.store_files(item):
        raise ValueError("Use the renamed paid product's current source and licence note")
    old = prior["name"]
    if old == name or release.installer_name(name, item["version"]) != name:
        raise ValueError("Publish the renamed product first")
    single, *editions = benefits_for(key, mapping)
    changes: dict[str, tuple[BenefitProperties, list[str]]] = {}
    for target in [single, *editions]:
        before = polar.downloadables(target)
        active = set(before["files"]) - archived_ids(before)
        records = polar.files(active)
        if records.keys() != active:
            raise ValueError(f"Resolve missing files on {target} before retiring any")
        available = {
            record.get("name")
            for record in records.values()
            if record.get("is_uploaded") and not record.get("flagged_malicious_at")
        }
        if not available.issuperset(release.store_files(item)):
            raise ValueError(f"Deliver all current {name} installers to {target} before retiring any")
        if target == single and not available.intersection({path.name, old + suffix}):
            raise ValueError(f"Check the source and licence note on {target}")
        stale = []
        for file_id in before["files"]:
            if file_id not in active:
                continue
            filename = _opt_str(records[file_id], "name") or ""
            version = release.store_version(key, filename)
            if version and release.installer_name(name, version) == old:
                stale.append(file_id)
            elif target == single and filename in (old + suffix, path.name):
                stale.append(file_id)
        changes[target] = before, stale

    (note_id,) = upload_once([path], polar, [single])
    retired = []
    for target, (before, stale) in changes.items():
        files = list(before["files"])
        if target == single and note_id not in files:
            files.append(note_id)
        stale = [file_id for file_id in stale if file_id != note_id]
        if not stale and files == before["files"]:
            continue
        if polar.downloadables(target) != before:
            raise RuntimeError("The benefit changed during the rename. Check its files before retrying")
        archived = before["archived"] | dict.fromkeys(stale, True)
        polar.call(
            "PATCH",
            f"/benefits/{target}",
            {"type": "downloadables", "properties": {"files": files, "archived": archived}},
        )
        after = polar.downloadables(target)
        if set(after["files"]) != set(files) or archived_ids(after) != archived_ids(before) | set(stale):
            raise RuntimeError(f"Verify {target} before retrying the rename")
        print(f"{target}: {len(files)} files retained, {len(stale)} archived", file=sys.stderr)
        retired.extend(stale)
    return note_id, sorted(set(retired))


def note(key: str, path: str | Path, polar: Polar, mapping: Mapping[str, str]) -> tuple[str, list[str]]:
    """Replace the read-me note of the benefit POLAR_BENEFITS names `key`: add `path` and archive
    its active predecessors, including a product licence note under its previous name.
    Polar hides an archived file from every buyer, so all of them see only the new note. Nothing leaves the list and no other file changes.
    Returns the note's Polar id and the ids it archived."""
    path = Path(path)
    if path.suffix != ".txt":
        raise ValueError(f"{path.name}: a note is a .txt file, so no installer can share its name")
    (benefit_id,) = require(mapping, [key])
    before = polar.downloadables(benefit_id)
    listed, archived = before.get("files") or [], archived_ids(before)
    records = polar.files(listed)
    names = {path.name}
    suffix = " - source code and licence.txt"
    if key in release.PRODUCTS:
        name = release.PRODUCTS[key]["name"]
        prior = release.INSTALLER_HISTORY.get(name)
        # A new slug needs the explicit rename operation across all benefits.
        if prior and path.name == name + suffix and prior["name"].lower().replace(" ", "-") == key:
            names.add(prior["name"] + suffix)
    namesakes = [
        file_id for file_id in listed if file_id not in archived and (records.get(file_id) or {}).get("name") in names
    ]
    if not namesakes:
        raise ValueError(f"Benefit {benefit_id} lists no unarchived {path.name}: name the file as the note it replaces")
    (file_id,) = upload_once([path], polar, [benefit_id])
    polar.attach(benefit_id, [file_id], arrange=False)
    stale = [namesake for namesake in namesakes if namesake != file_id]
    if stale:
        properties = polar.downloadables(benefit_id)
        polar.call(
            "PATCH",
            f"/benefits/{benefit_id}",
            {
                "type": "downloadables",
                "properties": {
                    "files": properties.get("files") or [],
                    "archived": (properties.get("archived") or {}) | dict.fromkeys(stale, True),
                },
            },
        )
    after = polar.downloadables(benefit_id)
    if set(after.get("files") or []) != set(listed) | {file_id} or archived_ids(after) != archived | set(stale):
        raise RuntimeError(
            f"Benefit {benefit_id}'s files are not its earlier files with {path.name} replaced: "
            "another write may have changed them"
        )
    return file_id, stale


def all_items(polar: Polar, path: str, params: Sequence[tuple[str, str | int]]) -> list[dict[str, object]]:
    """Every item of one of Polar's paged lists."""
    page = 1
    items: list[dict[str, object]] = []
    while True:
        answer = polar.call("GET", f"{path}?{urllib.parse.urlencode([*params, ('limit', LIST_PAGE), ('page', page)])}")
        items += _opt_list(answer, "items")
        if page >= (_opt_int(_opt_dict(answer, "pagination"), "max_page", 1) or 1):
            return items
        page += 1


def kept_cents(order: Mapping[str, object]) -> int:
    """What an order's buyer paid, tax included, less what was refunded."""
    if order.get("status") not in KEPT_STATUSES or not order.get("paid"):
        return 0
    return _opt_int(order, "total_amount") - _opt_int(order, "refunded_amount") - _opt_int(order, "refunded_tax_amount")


def credit(
    email: str,
    polar: Polar,
    mapping: Mapping[str, str],
    edition: int = release.EDITION,
    now: datetime.datetime | None = None,
    code: str | None = None,
) -> tuple[dict[str, object], list[tuple[dict[str, object], str, int]]]:
    """The discount that credits what the customer with `email` paid for single plug-ins towards
    `edition`, and the orders it counts as (order, slug, cents). Polar can't limit a discount to one
    customer, so the code is one redemption on the edition's product alone, ending after
    CREDIT_DAYS; whoever holds it can use it, so it goes only to the purchase email."""
    (target_benefit,) = require(mapping, [release.edition_key(edition)])
    singles = {
        mapping[slug]: slug
        for slug, settings in release.PRODUCTS.items()
        if release.catalog.is_sold(settings) and mapping.get(slug)
    }
    editions = {benefit_id for key, benefit_id in mapping.items() if EDITION_KEY.fullmatch(key)}
    target_product = edition_product(polar, mapping, edition)
    customers = all_items(polar, "/customers/", [("email", email)])
    if len(customers) != 1:
        raise ValueError(f"Polar has no customer with the email {email}: credit goes to the address that bought")
    (customer,) = customers
    customer_id = str(customer["id"])
    benefits_of: dict[str, set[str]] = {}
    counted: list[tuple[dict[str, object], str, int]] = []
    for order in all_items(polar, "/orders/", [("customer_id", customer_id)]):
        product_id = _opt_str(order, "product_id")
        if order.get("status") not in KEPT_STATUSES or not product_id:
            continue
        if product_id not in benefits_of:
            product = polar.call("GET", f"/products/{product_id}")
            benefits_of[product_id] = {str(benefit["id"]) for benefit in _opt_list(product, "benefits")}
        granted = benefits_of[product_id]
        # Ownership is the order's state, not its money: a bundle bought entirely with an earlier
        # credit totals zero, and must still stop a second credit from the same singles.
        if target_benefit in granted:
            raise ValueError(f"{email} already owns {bundle.title(edition)} (order {order['id']})")
        if granted & editions:
            continue
        slug = next((singles[benefit_id] for benefit_id in granted if benefit_id in singles), None)
        cents = kept_cents(order)
        if slug is None or cents <= 0:
            continue
        if (_opt_str(order, "currency") or "").upper() != release.STUDIO["store"]["currency"]:
            raise ValueError(
                f"Order {order['id']} was paid in {order.get('currency')}, but a credit code takes "
                f"{release.STUDIO['store']['currency']} off: work this one out by hand"
            )
        counted.append((order, slug, cents))
    if not counted:
        raise ValueError(f"{email} has no paid single plug-in orders to credit")
    cents = min(sum(cents for *_, cents in counted), release.STUDIO["store"]["bundle"]["price"] * 100)
    now = now or datetime.datetime.now(datetime.timezone.utc)
    discount: dict[str, object] = {
        "type": "fixed",
        "duration": "once",
        "name": f"Credit towards {bundle.title(edition)}",
        "code": code or "CREDIT" + "".join(secrets.choice(CODE_CHARACTERS) for _ in range(8)),
        "amounts": {release.STUDIO["store"]["currency"].lower(): cents},
        "products": [target_product["id"]],
        "max_redemptions": 1,
        "ends_at": (now + datetime.timedelta(days=CREDIT_DAYS)).isoformat(),
        "metadata": {"customer_id": customer_id},
    }
    return discount, counted


def issue_credit(
    email: str,
    polar: Polar,
    mapping: Mapping[str, str],
    dry_run: bool = False,
    *,
    edition: int = release.EDITION,
    now: datetime.datetime | None = None,
    code: str | None = None,
) -> str | None:
    """Create the credit code for `email` and return it; with dry_run, print what would be created,
    create nothing and return None."""
    discount, counted = credit(email, polar, mapping, edition=edition, now=now, code=code)
    currency = release.STUDIO["store"]["currency"]
    for order, slug, cents in counted:
        created_at = _opt_str(order, "created_at") or ""
        print(
            f"{created_at[:10]}  {release.PRODUCTS[slug]['name']}: {cents / 100:.2f} {currency} (order {order['id']})",
            file=sys.stderr,
        )
    amounts = _opt_dict(discount, "amounts")
    ends_at = _opt_str(discount, "ends_at") or ""
    print(
        f"{discount['name']}: {_opt_int(amounts, currency.lower()) / 100:.2f} {currency}, one use, until {ends_at[:10]}",
        file=sys.stderr,
    )
    if dry_run:
        print("Dry run: would create this discount\n" + json.dumps(discount, indent=2), file=sys.stderr)
        return None
    created = polar.call("POST", "/discounts/", discount)
    print(f"Polar discount {created.get('id')}", file=sys.stderr)
    return _opt_str(created, "code") or str(discount["code"])


def edition_product(polar: Polar, mapping: Mapping[str, str], edition: int) -> dict[str, object]:
    """The one live Polar product that sells `edition`."""
    (benefit_id,) = require(mapping, [release.edition_key(edition)])
    products = all_items(polar, "/products/", [("benefit_id", benefit_id), ("is_archived", "false")])
    if len(products) != 1:
        raise ValueError(
            f"{bundle.title(edition)}: Polar has {len(products)} live products granting its benefit, not one"
        )
    return products[0]


def edition_owners(
    polar: Polar, mapping: Mapping[str, str], edition: int
) -> dict[str, tuple[str | None, list[dict[str, object]]]]:
    """Each customer who owns `edition`, by customer id: (email, their orders of it). An order counts
    while it is paid or only partly refunded, whatever it totalled, as in credit(); every product that
    ever granted the edition's benefit counts, archived ones included, since an edition's product may
    be archived once the next edition is on sale."""
    (benefit_id,) = require(mapping, [release.edition_key(edition)])
    owners: dict[str, tuple[str | None, list[dict[str, object]]]] = {}
    for product in all_items(polar, "/products/", [("benefit_id", benefit_id)]):
        product_id = str(product["id"])
        # A filter Polar ignored would make every buyer an owner, so each answer is checked too.
        benefits = _opt_list(product, "benefits") or _opt_list(polar.call("GET", f"/products/{product_id}"), "benefits")
        if benefit_id not in {str(benefit["id"]) for benefit in benefits}:
            continue
        for order in all_items(polar, "/orders/", [("product_id", product_id)]):
            customer_obj = _opt_dict(order, "customer")
            customer_id = _opt_str(order, "customer_id") or _opt_str(customer_obj, "id")
            if order.get("status") not in KEPT_STATUSES or not customer_id or order.get("product_id") != product_id:
                continue
            if customer_id not in owners:
                email = _opt_str(customer_obj, "email") or _opt_str(
                    polar.call("GET", f"/customers/{customer_id}"), "email"
                )
                owners[customer_id] = (email, [])
            owners[customer_id][1].append(order)
    return owners


def loyalty_percent(percent: int) -> int:
    """`percent` if the promise allows it: every sale of the 2027 edition promised its owners at
    least LOYALTY_FLOOR percent off the next one."""
    if not LOYALTY_FLOOR <= int(percent) <= 100:
        raise ValueError(
            f'{percent}% off breaks the promise "{NEXT_EDITION_PROMISE}" (web/lib/legal.ts): '
            f"give --percent from {LOYALTY_FLOOR} to 100"
        )
    return int(percent)


def loyalty(
    old: int,
    new: int,
    polar: Polar,
    mapping: Mapping[str, str],
    ends: datetime.date,
    percent: int = LOYALTY_FLOOR,
    now: datetime.datetime | None = None,
    codes: Iterable[str] | None = None,
) -> list[tuple[str | None, str | dict[str, object]]]:
    """For each owner of edition `old`, by email: (email, the discount to create on edition `new`,
    or the code an earlier run made them). Like credit's, each discount names its customer in its
    metadata; Polar can't list discounts by it, so every discount is read and compared."""
    loyalty_percent(percent)
    if new <= old:
        raise ValueError(f"{bundle.title(new)} does not replace {bundle.title(old)}")
    now = now or datetime.datetime.now(datetime.timezone.utc)
    ends_at = datetime.datetime.combine(ends + datetime.timedelta(days=1), datetime.time(), datetime.timezone.utc)
    if ends_at <= now:
        raise ValueError(f"{ends.isoformat()} has passed: give the last day the codes should work")
    product = edition_product(polar, mapping, new)
    owners = edition_owners(polar, mapping, old)
    tag = {"owner_of": release.edition_key(old), "for": release.edition_key(new)}
    issued: dict[str, str] = {}
    for discount in all_items(polar, "/discounts/", []):
        metadata = _opt_dict(discount, "metadata")
        cust_id = _opt_str(metadata, "customer_id")
        if cust_id and all(metadata.get(key) == value for key, value in tag.items()):
            issued.setdefault(cust_id, _opt_str(discount, "code") or "?")
    code_iter = iter(codes or ())
    plan: list[tuple[str | None, str | dict[str, object]]] = []
    for customer_id, (email, _) in sorted(owners.items(), key=lambda item: (item[1][0] or "").lower()):
        if customer_id in issued:
            plan.append((email, issued[customer_id]))
            continue
        plan.append(
            (
                email,
                {
                    "type": "percentage",
                    "duration": "once",
                    "basis_points": percent * 100,
                    "name": f"{bundle.title(old)} owners: {percent}% off {bundle.title(new)}",
                    "code": next(code_iter, None)
                    or f"OWNER{new}" + "".join(secrets.choice(CODE_CHARACTERS) for _ in range(8)),
                    "products": [product["id"]],
                    "max_redemptions": 1,
                    "ends_at": ends_at.isoformat(),
                    "metadata": {"customer_id": customer_id, **tag},
                },
            )
        )
    return plan


def issue_loyalty(
    old: int,
    new: int,
    polar: Polar,
    mapping: Mapping[str, str],
    ends: datetime.date,
    percent: int = LOYALTY_FLOOR,
    dry_run: bool = False,
    *,
    now: datetime.datetime | None = None,
    codes: Iterable[str] | None = None,
) -> list[str]:
    """Create the codes loyalty() plans, printing each owner's email and code to stdout as it goes,
    so a run that stops part way has still shown every code it made; with dry_run, create nothing.
    Returns the codes created."""
    plan = loyalty(old, new, polar, mapping, ends, percent, now=now, codes=codes)
    fresh = sum(isinstance(discount, dict) for _, discount in plan)
    print(
        f"{bundle.title(old)}: {len(plan)} owners, {len(plan) - fresh} with a code already; "
        f"{'would create' if dry_run else 'creating'} {fresh} codes for {percent}% off {bundle.title(new)}, "
        f"one use each, until the end of {ends.isoformat()} UTC",
        file=sys.stderr,
    )
    width = max([len("Email"), *(len(email or "?") for email, _ in plan)])
    print(f"{'Email'.ljust(width)}  Code", flush=True)
    created: list[str] = []
    for email, discount in plan:
        if not isinstance(discount, dict):
            code = f"already has one ({discount})"
        elif dry_run:
            code = "would get one"
        else:
            created.append(_opt_str(polar.call("POST", "/discounts/", discount), "code") or str(discount["code"]))
            code = created[-1]
        print(f"{(email or '?').ljust(width)}  {code}", flush=True)
    return created


def percent_argument(text: str) -> int:
    try:
        return loyalty_percent(int(text))
    except ValueError as error:
        raise argparse.ArgumentTypeError(str(error)) from None


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    product = commands.add_parser("deliver")
    product.add_argument("slug", choices=release.PRODUCTS)
    product.add_argument("files", nargs="+", type=Path)
    bundled = commands.add_parser("deliver-bundle")
    bundled.add_argument("--edition", type=int, default=release.EDITION)
    bundled.add_argument("files", nargs="+", type=Path)
    commands.add_parser("bundle-versions").add_argument("--edition", type=int, default=release.EDITION)
    commands.add_parser("open-edition").add_argument("edition", type=int)
    readme = commands.add_parser("note")
    readme.add_argument("key", help="a paid product's slug or edition-<year>")
    readme.add_argument("file", type=Path)
    readme.add_argument("--rename", action="store_true", help="Archive previous-brand downloads in every benefit")
    credited = commands.add_parser("credit")
    credited.add_argument("email", help="the address the single plug-ins were bought with")
    credited.add_argument("--dry-run", action="store_true", help="print the discount and create nothing")
    loyal = commands.add_parser("loyalty", help="one code per owner of edition OLD, off edition NEW")
    loyal.add_argument("old", type=int, metavar="OLD", help="the edition whose owners get a code")
    loyal.add_argument("new", type=int, metavar="NEW", help="the edition the codes take off")
    loyal.add_argument(
        "--ends",
        required=True,
        type=datetime.date.fromisoformat,
        metavar="YYYY-MM-DD",
        help="the last day (UTC) a code works",
    )
    loyal.add_argument(
        "--percent",
        type=percent_argument,
        default=LOYALTY_FLOOR,
        metavar="N",
        help=f"percent off, at least {LOYALTY_FLOOR} (default)",
    )
    loyal.add_argument("--dry-run", action="store_true", help="print who would get a code and create nothing")
    args = parser.parse_args()
    mapping = json.loads(os.environ.get("POLAR_BENEFITS") or "{}")
    polar = Polar(os.environ.get("POLAR_ACCESS_TOKEN"), os.environ.get("POLAR_SERVER"))
    if args.command == "loyalty":
        issue_loyalty(args.old, args.new, polar, mapping, args.ends, args.percent, args.dry_run)
        return
    if args.command == "credit":
        if code := issue_credit(args.email, polar, mapping, args.dry_run):
            print(code)
        return
    if args.command == "note":
        (benefit_id,) = require(mapping, [args.key])
        before = polar.downloadables(benefit_id)
        replace = rename_downloads if args.rename else note
        file_id, stale = replace(args.key, args.file, polar, mapping)
        after = polar.downloadables(benefit_id)
        for when, properties in (("Before", before), ("After", after)):
            files = properties.get("files") or []
            print(
                f"{when}: benefit {benefit_id} lists {len(files)} files, "
                f"{len(files) - len(archived_ids(properties))} of them active",
                file=sys.stderr,
            )
        records = polar.files([file_id, *stale])
        for listed, state in ([file_id], "active"), (stale, "archived"):
            for record_id in listed:
                print(
                    f"{state}: {records[record_id]['name']}, Polar file {record_id}, "
                    f"{records[record_id].get('size')} bytes",
                    file=sys.stderr,
                )
        return
    if args.command == "bundle-versions":
        print("\n".join(bundle_versions(polar, mapping, args.edition)))
        return
    if args.command == "open-edition":
        file_ids = open_edition(args.edition, polar, mapping)
        print(f"{bundle.title(args.edition)}: {len(file_ids)} installers from its products", file=sys.stderr)
        return
    if args.command == "deliver":
        file_ids = deliver(args.slug, args.files, polar, mapping)
    else:
        file_ids = deliver_bundle(args.files, polar, mapping, args.edition)
    for path, file_id in zip(args.files, file_ids):
        print(f"{path.name}: Polar file {file_id}", file=sys.stderr)


if __name__ == "__main__":
    main()
