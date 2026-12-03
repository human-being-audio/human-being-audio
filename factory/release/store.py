"""Deliver signed installers through the Polar store.

    store.py deliver <product> FILE...
    store.py deliver-bundle FILE...

`deliver` uploads each FILE, a paid product's installer, to Polar and adds it to the downloadables
benefit of the product and of the bundle, so buyers of either see the new version in their customer
portal. `deliver-bundle` uploads the All Plugins installers (bundle.py) and adds them to the bundle's
benefit only. Earlier versions stay listed. Reads POLAR_ACCESS_TOKEN (scopes files:write, benefits:read, benefits:write),
POLAR_SERVER ("production"; anything else is the sandbox) and POLAR_BENEFITS, a JSON object
mapping each paid product slug and "bundle" to its benefit id. Standard library only.
"""
import argparse
import base64
import hashlib
import json
import mimetypes
import os
from pathlib import Path
import sys
import urllib.request

import bundle
import release

POLAR_VERSION = "2026-10"
# Polar's own uploader sends 10 MB parts in order; S3 wants >= 5 MiB for every part but the last.
PART_BYTES = 10_000_000
APIS = {"production": "https://api.polar.sh/v1", "sandbox": "https://sandbox-api.polar.sh/v1"}


def b64sha256(data):
    return base64.b64encode(hashlib.sha256(data).digest()).decode()


def parts(size, part_bytes=None):
    """Polar's part list for a file: 1-based numbers, chunk_end exclusive."""
    part_bytes = part_bytes or PART_BYTES
    if size <= 0:
        raise ValueError("Cannot upload an empty file")
    return [(index + 1, start, min(start + part_bytes, size))
            for index, start in enumerate(range(0, size, part_bytes))]


class Polar:
    def __init__(self, token, server, send=None):
        if not token:
            raise ValueError("POLAR_ACCESS_TOKEN is not set")
        self.api = APIS.get(server, APIS["sandbox"])
        self.token = token
        self.send = send or self._urlopen

    @staticmethod
    def _urlopen(method, url, headers, body):
        request = urllib.request.Request(url, data=body, method=method, headers=headers)
        with urllib.request.urlopen(request, timeout=300) as response:
            return response.status, dict(response.headers), response.read()

    def call(self, method, path, payload=None):
        headers = {"Authorization": "Bearer " + self.token, "Polar-Version": POLAR_VERSION,
                   "Accept": "application/json"}
        body = None
        if payload is not None:
            headers["Content-Type"] = "application/json"
            body = json.dumps(payload).encode()
        status, _, data = self.send(method, self.api + path, headers, body)
        if not 200 <= status < 300:
            raise RuntimeError(f"Polar {method} {path} returned {status}: {data[:500]!r}")
        return json.loads(data or b"null")

    def upload(self, path):
        data = Path(path).read_bytes()
        layout = parts(len(data))
        mime = mimetypes.guess_type(path.name)[0] or "application/octet-stream"
        created = self.call("POST", "/files/", {
            "service": "downloadable", "name": path.name, "mime_type": mime, "size": len(data),
            "checksum_sha256_base64": b64sha256(data),
            "upload": {"parts": [{"number": n, "chunk_start": start, "chunk_end": end,
                                  "checksum_sha256_base64": b64sha256(data[start:end])}
                                 for n, start, end in layout]},
        })
        done = []
        for part in sorted(created["upload"]["parts"], key=lambda p: p["number"]):
            chunk = data[part["chunk_start"]:part["chunk_end"]]
            status, headers, body = self.send("PUT", part["url"], dict(part.get("headers") or {}), chunk)
            etag = next((value for key, value in headers.items() if key.lower() == "etag"), None)
            if not 200 <= status < 300 or not etag:
                raise RuntimeError(f"Part {part['number']} of {path.name} failed with {status}: {body[:300]!r}")
            done.append({"number": part["number"], "checksum_etag": etag,
                         "checksum_sha256_base64": b64sha256(chunk)})
        finished = self.call("POST", f"/files/{created['id']}/uploaded", {
            "id": created["upload"]["id"], "path": created["upload"]["path"], "parts": done})
        if not finished.get("is_uploaded") or finished.get("flagged_malicious_at"):
            raise RuntimeError(f"Polar did not accept {path.name}: {finished!r}")
        return created["id"]

    def attach(self, benefit_id, file_ids):
        benefit = self.call("GET", f"/benefits/{benefit_id}")
        if benefit.get("type") != "downloadables":
            raise RuntimeError(f"Benefit {benefit_id} is {benefit.get('type')!r}, not downloadables")
        properties = benefit.get("properties") or {}
        files = list(properties.get("files") or [])
        files += [file_id for file_id in file_ids if file_id not in files]
        # Earlier versions stay listed: dropping a file id may withdraw it from past buyers.
        self.call("PATCH", f"/benefits/{benefit_id}", {
            "type": "downloadables",
            "properties": {"files": files, "archived": properties.get("archived") or {}}})


def benefits_for(slug, mapping):
    missing = [key for key in (slug, "bundle") if not mapping.get(key)]
    if missing:
        raise ValueError("POLAR_BENEFITS has no benefit for " + ", ".join(missing))
    return [mapping[slug], mapping["bundle"]]


def deliver(slug, files, polar, mapping):
    if release.PRODUCTS[slug]["tier"] != "paid":
        raise ValueError(f"{slug} is free: its installers are published on GitHub")
    targets = benefits_for(slug, mapping)
    file_ids = [polar.upload(Path(path)) for path in files]
    for benefit_id in targets:
        polar.attach(benefit_id, file_ids)
    return file_ids


def deliver_bundle(files, polar, mapping):
    """The All Plugins installers go to the bundle's benefit alone: a single product's buyers
    did not buy them."""
    strays = [Path(path).name for path in files if not bundle.is_bundle_file(Path(path).name)]
    if strays:
        raise ValueError("Not All Plugins installers: " + ", ".join(strays))
    if not mapping.get("bundle"):
        raise ValueError("POLAR_BENEFITS has no benefit for bundle")
    file_ids = [polar.upload(Path(path)) for path in files]
    polar.attach(mapping["bundle"], file_ids)
    return file_ids


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    product = commands.add_parser("deliver")
    product.add_argument("slug", choices=release.PRODUCTS)
    product.add_argument("files", nargs="+", type=Path)
    commands.add_parser("deliver-bundle").add_argument("files", nargs="+", type=Path)
    args = parser.parse_args()
    mapping = json.loads(os.environ.get("POLAR_BENEFITS") or "{}")
    polar = Polar(os.environ.get("POLAR_ACCESS_TOKEN"), os.environ.get("POLAR_SERVER", "sandbox"))
    if args.command == "deliver":
        file_ids = deliver(args.slug, args.files, polar, mapping)
    else:
        file_ids = deliver_bundle(args.files, polar, mapping)
    for path, file_id in zip(args.files, file_ids):
        print(f"{path.name}: Polar file {file_id}", file=sys.stderr)


if __name__ == "__main__":
    main()
