"""Prepare product-scoped GitHub releases from the native CMake project version."""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from collections.abc import Mapping, Sequence
from pathlib import Path, PureWindowsPath
from typing import Literal, TypedDict

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import catalog

Format = Literal["VST3", "AU", "CLAP", "Standalone", "AAX"]


class PluginSpec(TypedDict):
    key: str
    name: str
    bundle: str
    pluginCode: str
    artifacts: str
    formats: list[str]


class DownloadRecord(TypedDict):
    file: str
    bytes: int
    sha256: str


class _ReleaseManifestOptional(TypedDict, total=False):
    workflowSource: str
    aaxPayloads: dict[str, str]
    aaxSource: str


class ReleaseManifest(_ReleaseManifestOptional):
    product: str
    version: str
    source: str
    tier: str
    stage: catalog.Stage
    plugins: list[str]
    formats: list[str]
    downloads: dict[str, DownloadRecord]


class _StoreItemOptional(TypedDict, total=False):
    stage: str


class StoreItem(_StoreItemOptional):
    slug: str
    tier: str
    assets: dict[str, str]


class _ProductItemOptional(TypedDict, total=False):
    kind: str
    stage: str
    price: int
    firstEdition: int
    companions: dict[str, catalog.CompanionRecord]
    formats: tuple[str, ...]
    aaxPayloads: dict[str, str]
    aaxSource: str


class ProductItem(_ProductItemOptional):
    name: str
    artifacts: str
    bundle: str
    manufacturerCode: str
    pluginCode: str
    license: str
    tier: str
    slug: str
    version: str
    tag: str
    assets: dict[str, str]


class _HistoryEntry(TypedDict):
    name: str
    since: str
    through: str


def _load_installer_history(path: Path) -> dict[str, _HistoryEntry]:
    raw: object = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(raw, dict):
        return {}
    out: dict[str, _HistoryEntry] = {}
    for key, val in raw.items():
        if isinstance(key, str) and isinstance(val, dict):
            name = val.get("name")
            since = val.get("since", "0.0.0")
            through = val.get("through")
            if isinstance(name, str) and isinstance(since, str) and isinstance(through, str):
                out[key] = {"name": name, "since": since, "through": through}
    return out


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
INSTALLER_HISTORY = _load_installer_history(HERE / "installer-history.json")
STUDIO = catalog.studio()
PRODUCTS = STUDIO["products"]
# A paid product's installers for these platforms are sold through the store and never
# published on GitHub; its release record (release.json, SHA256SUMS) stays public.
STORE_PLATFORMS = tuple(STUDIO["store"]["storePlatforms"])
# The All Plugins bundle sells in yearly editions. A paid product belongs to every edition from its
# firstEdition on, so an edition holds the catalogue up to the end of its year and its buyers keep
# getting updates to those products afterwards. EDITION is the one on sale.
EDITION = STUDIO["store"]["bundle"]["edition"]
# The formats a product's installers hold of its plug-in.
FORMATS: tuple[Format, ...] = ("VST3", "AU", "CLAP", "Standalone")
# What a release holds whose release.json lists no formats: it predates CLAP.
UNRECORDED_FORMATS: tuple[Format, ...] = ("VST3", "AU", "Standalone")
# Each platform's installer holds these of a plug-in's formats.
INSTALLER_FORMATS: dict[str, tuple[Format, ...]] = {
    "macos": (*FORMATS, "AAX"),
    "windows": ("VST3", "CLAP", "Standalone", "AAX"),
    "linux": ("VST3", "CLAP", "Standalone"),
}
# What the website says each platform's installer holds (web/lib/faq.ts): all of it but the formats studio.json's
# formatsNotOffered still names, which the site claims only once a release ships them.
PLATFORM_FORMATS = {
    platform: tuple(f for f in formats if f not in STUDIO["formatsNotOffered"])
    for platform, formats in INSTALLER_FORMATS.items()
}


def edition_key(year: int) -> str:
    """An edition's key in POLAR_BENEFITS, and in the website's POLAR_PRODUCT_IDS."""
    return f"edition-{year}"


def edition_products(year: int) -> list[str]:
    """The products the store sells in the edition of `year`, in catalogue order."""
    return [
        slug for slug, settings in PRODUCTS.items() if catalog.is_sold(settings) and settings["firstEdition"] <= year
    ]


def assets(stem: str) -> dict[str, str]:
    """Each platform's package name for a product or bundle file stem such as Tract-Form-2.0.1."""
    return {"macos": stem + ".pkg", "windows": stem + "-windows-x64.exe", "linux": stem + "-ubuntu-26.04-x86_64.tar.gz"}


def instrument(slug: str) -> bool:
    directory = Path(PRODUCTS[slug]["artifacts"]).parent.parent
    cmake = ROOT / "products" / slug / directory / "CMakeLists.txt"
    (value,) = re.findall(r"^\s*IS_SYNTH\s+(TRUE|FALSE)\b", cmake.read_text(encoding="utf-8"), re.MULTILINE)
    return str(value) == "TRUE"


def product(slug: str) -> ProductItem:
    settings = PRODUCTS[slug]
    source = ROOT / "products" / slug
    project = (source / "CMakeLists.txt").read_text()
    (version_match,) = re.finditer(r"(?im)^project\(\w+\s+VERSION\s+(\d+\.\d+\.\d+)\s", project)
    version = str(version_match.group(1))
    stem = settings["name"].replace(" ", "-") + "-" + version
    return {**settings, "slug": slug, "version": version, "tag": f"{slug}/v{version}", "assets": assets(stem)}


def plugins(item: ProductItem) -> list[PluginSpec]:
    """The plug-ins in a product's installers, listed as release.json and the All Plugins bundle's manifest list
    them: the product's one. It has a key (the name of its macOS packages and recall fixture), name, bundle id,
    pluginCode, artifacts (its JUCE output under build/release) and formats: FORMATS, or those a published release
    recorded (from_record)."""
    return [
        {
            "key": item["slug"],
            "name": item["name"],
            "bundle": item["bundle"],
            "pluginCode": item["pluginCode"],
            "artifacts": item["artifacts"],
            "formats": list(item.get("formats", FORMATS)),
        }
    ]


def validation_plugins(item: ProductItem) -> list[PluginSpec]:
    """macOS checks also cover development companions before they have installers."""
    found = plugins(item)
    for target, companion in item.get("companions", {}).items():
        found.append(
            {
                "key": target,
                "name": companion["name"],
                "bundle": companion["bundle"],
                "pluginCode": companion["pluginCode"],
                "artifacts": companion["artifacts"],
                "formats": ["VST3", "AU"],
            }
        )
    return found


def plugin_named(item: ProductItem, name: str) -> PluginSpec:
    """The product's plug-in, checked against the name an installed bundle's file name gives it."""
    if name != item["name"]:
        raise ValueError(f"{name} is not {item['name']}: pass the product's own bundle, {item['name']}.vst3")
    return plugins(item)[0]


def bundle_files(plugin: PluginSpec, platform: str) -> dict[str, str]:
    """Each format the platform's installer holds of a plug-in, and the file JUCE (or, for CLAP,
    clap-juce-extensions) builds for it."""
    suffix = {
        "VST3": ".vst3",
        "AU": ".component",
        "CLAP": ".clap",
        "AAX": ".aaxplugin",
        "Standalone": {"macos": ".app", "windows": ".exe", "linux": ""}[platform],
    }
    return {fmt: plugin["name"] + suffix[fmt] for fmt in plugin["formats"] if fmt in INSTALLER_FORMATS[platform]}


FORMAT_NOUNS = {"AU": "Audio Unit", "VST3": "VST3", "CLAP": "CLAP", "AAX": "AAX"}


def installs(plugin: PluginSpec, platform: str) -> str:
    """What the platform's installer puts in place of a plug-in, in words: the VST3 and CLAP plug-ins and the
    standalone app."""
    files = bundle_files(plugin, platform)
    kinds = [noun for fmt, noun in FORMAT_NOUNS.items() if fmt in files]
    words = kinds[0] if len(kinds) == 1 else ", ".join(kinds[:-1]) + " and " + kinds[-1]
    text = f"the {words} plug-in{'s' if len(kinds) > 1 else ''}"
    return text + (" and the standalone app" if "Standalone" in files else "")


def stage(item: ProductItem, platform: str, build: Path, payload: Path) -> None:
    """Copies every plug-in's built formats for the platform into one directory, laid out as bundle.yml stages a
    product (VST3/, AU/, CLAP/ and Standalone/), for the packagers."""
    if payload.exists():
        shutil.rmtree(payload)
    for plugin in plugins(item):
        for fmt, name in bundle_files(plugin, platform).items():
            if fmt == "AAX":
                continue
            source, target = build / plugin["artifacts"] / fmt / name, payload / fmt / name
            target.parent.mkdir(parents=True, exist_ok=True)
            if source.is_dir():
                shutil.copytree(source, target, symlinks=True)
            else:
                shutil.copy2(source, target)


MAC_COMPONENTS = {"VST3": "vst3", "AU": "au", "CLAP": "clap", "Standalone": "app", "AAX": "aax"}
MAC_FORMAT_CHOICES = (
    ("AU", "au", "Audio Unit (AU)", "Audio Unit plug-in"),
    ("VST3", "vst3", "VST3 Plug-in", "VST3 plug-in"),
    ("CLAP", "clap", "CLAP Plug-in", "CLAP plug-in"),
    ("AAX", "aax", "AAX Plug-in for Pro Tools", "AAX plug-in"),
    ("Standalone", "app", "Standalone App", "standalone app"),
)


def macos_min_version() -> str:
    """Minimum macOS version in major.minor form for Installer's <allowed-os-versions>."""
    minimum = str(STUDIO["platforms"]["macos"]["minimum"])
    return minimum if "." in minimum else f"{minimum}.0"


def mac_packages(slug: str, bundle: str, found: Sequence[PluginSpec]) -> list[tuple[str, str]]:
    """A product's macOS component packages in install order, as (identifier, file): macos-components.sh builds
    them, and the product's own installer and the All Plugins installer both install them."""
    packages = [
        (f"{plugin['bundle']}.{MAC_COMPONENTS[fmt]}", f"{plugin['key']}-{MAC_COMPONENTS[fmt]}.pkg")
        for plugin in found
        for fmt in plugin["formats"]
    ]
    return [*packages, (f"{bundle}.notices", f"{slug}-notices.pkg")]


def mac_format_groups(found: Sequence[PluginSpec]) -> list[tuple[str, str, str, list[str]]]:
    """Visible macOS Installer format choices for `found`, in display order, each as
    (component, title, description_noun, package_identifiers)."""
    groups: list[tuple[str, str, str, list[str]]] = []
    for fmt, component, title, noun in MAC_FORMAT_CHOICES:
        ids = [f"{plugin['bundle']}.{component}" for plugin in found if fmt in plugin["formats"]]
        if ids:
            groups.append((component, title, noun, ids))
    return groups


def mac_distribution(item: ProductItem) -> str:
    """Single-product Installer distribution.xml: enforces the minimum macOS version from studio.json
    and exposes Audio Unit, VST3, CLAP and Standalone as selectable choices under Customize."""
    found = plugins(item)
    root = ET.Element("installer-gui-script", minSpecVersion="2")
    ET.SubElement(
        root, "options", {"customize": "allow", "require-scripts": "false", "hostArchitectures": "x86_64,arm64"}
    )
    volume_check = ET.SubElement(root, "volume-check")
    allowed = ET.SubElement(volume_check, "allowed-os-versions")
    ET.SubElement(allowed, "os-version", min=macos_min_version())
    outline = ET.SubElement(root, "choices-outline")
    groups = mac_format_groups(found)
    for component, _, _, _ in groups:
        ET.SubElement(outline, "line", choice=component)
    ET.SubElement(outline, "line", choice="notices")
    for component, title, noun, ids in groups:
        description = f"{item['name']} {item['version']} {noun}."
        choice = ET.SubElement(
            root,
            "choice",
            {"id": component, "visible": "true", "start_selected": "true", "title": title, "description": description},
        )
        for identifier in ids:
            ET.SubElement(choice, "pkg-ref", id=identifier)
    notices = ET.SubElement(
        root,
        "choice",
        {"id": "notices", "visible": "false", "enabled": "false", "selected": "true", "title": "Notices"},
    )
    ET.SubElement(notices, "pkg-ref", id=f"{item['bundle']}.notices")
    for identifier, file in mac_packages(item["slug"], item["bundle"], found):
        ref = ET.SubElement(root, "pkg-ref", {"id": identifier, "version": item["version"], "onConclusion": "none"})
        ref.text = file
    ET.indent(root)
    return '<?xml version="1.0" encoding="utf-8"?>\n' + ET.tostring(root, encoding="unicode") + "\n"


def sign_list(found: Sequence[PluginSpec], payload: str | Path | PureWindowsPath) -> list[str]:
    """The Windows binaries in a staged payload that Artifact Signing signs before NSIS packs them."""
    root = PureWindowsPath(payload)
    files: list[str] = []
    for plugin in found:
        names = bundle_files(plugin, "windows")
        if "Standalone" in names:
            files.append(str(root / "Standalone" / names["Standalone"]))
        files.append(str(root / "VST3" / names["VST3"] / "Contents" / "x86_64-win" / names["VST3"]))
        if "CLAP" in names:
            files.append(str(root / "CLAP" / names["CLAP"]))
    return files


def nsis_string(text: str) -> str:
    """A double-quoted NSIS string."""
    return '"' + text.replace("$", "$$").replace('"', '$\\"') + '"'


UNINSTALL_KEY = r"Software\Microsoft\Windows\CurrentVersion\Uninstall\HumanBeingAudio-"


def former_slugs(slug: str) -> list[str]:
    return [old["slug"] for old in catalog.former().get(slug, [])]


def drop_former_entries(slug: str, folder: str) -> list[str]:
    """NSIS lines that remove the "Installed apps" entries of a product's former slugs whose uninstaller is the one in
    `folder`, an NSIS path. A release under a former slug that already had today's name was installed there, and its
    entry would outlive the uninstaller. One under an earlier name keeps its own folder, uninstaller and entry."""
    lines: list[str] = []
    for old in former_slugs(slug):
        key = f'"{UNINSTALL_KEY}{old}"'
        lines += [
            f'  ReadRegStr $R0 HKLM {key} "UninstallString"',
            f"  ${{If}} $R0 == '\"{folder}\\Uninstall.exe\"'",
            f"    DeleteRegKey HKLM {key}",
            "  ${EndIf}",
        ]
    return lines


def nsis(slug: str, plugin: PluginSpec, manual_path: str | Path | None) -> str:
    """windows.nsi's generated part: what the welcome page says it installs, the entries its former slugs left, and
    the manual it installs, if the product has one."""
    lines = [
        "; Generated by factory/release/release.py from studio.json. Do not edit.",
        f"!define INSTALLS {nsis_string(installs(plugin, 'windows'))}",
        "!macro DropFormerEntries",
        *drop_former_entries(slug, "$INSTDIR"),
        "!macroend",
    ]
    if "AAX" in plugin["formats"]:
        lines.append("!define HBA_INSTALL_AAX")
    if manual_path:
        lines.append(f"!define MANUAL {nsis_string(str(manual_path))}")
    return "\n".join([*lines, ""])


# Every installer carries the plug-in's manual, so a player has it offline and for the version installed.
# web/scripts/manual.ts writes it in the website's own words (web/lib/manual-document.ts), so the two never
# differ. Node runs that TypeScript as written from 22.18 (23.6 in 23.x).
MANUAL_SCRIPT = ROOT / "web/scripts/manual.ts"


def manual_name(name: str) -> str:
    """The manual's file name in every installer: Tract Form manual.html."""
    return f"{name} manual.html"


def runs_typescript(version: str) -> bool:
    """Whether Node `version` (as `node --version` prints it) runs web/scripts/manual.ts without a build."""
    match = re.match(r"v(\d+)\.(\d+)", version)
    if not match:
        return False
    major, minor = int(match[1]), int(match[2])
    return (major, minor) >= (22, 18) and not (major == 23 and minor < 6)


def has_manual(slug: str) -> bool:
    """Whether the product's installers carry a manual: a released product's do, and an experiment's do not, as the
    website writes no manual for one."""
    return catalog.stage(PRODUCTS[slug]) == catalog.RELEASED


def manual(slug: str, directory: str | Path, version: str, newest: bool = False) -> Path | None:
    """Writes the product's manual for `version` into `directory` and returns its path, or None for a product without
    one (has_manual). `newest` writes it from this checkout for an older `version`, as a copy that says it may
    describe a newer version than it installs."""
    if not has_manual(slug):
        return None
    node = shutil.which("node")
    found = (
        subprocess.run([node, "--version"], check=False, capture_output=True, text=True).stdout.strip() if node else ""
    )
    if node is None or not runs_typescript(found):
        raise SystemExit(
            f"release.py manual needs Node 22.18 or newer on PATH (found {found or 'none'}) to write "
            f"{manual_name(PRODUCTS[slug]['name'])}; a workflow job that packages installers needs "
            "`- uses: actions/setup-node@v7` with `node-version: 26` before it"
        )
    path = Path(directory) / manual_name(installer_name(PRODUCTS[slug]["name"], version))
    subprocess.run([node, str(MANUAL_SCRIPT), slug, version, str(path), *(["--newest"] if newest else [])], check=True)
    return path


def store_files(item: StoreItem) -> list[str]:
    """The installers a product the store sells (catalog.is_sold) sells there instead of on the public release."""
    if item["tier"] not in ("free", "paid"):
        raise ValueError(f"Unknown tier {item['tier']!r} for {item['slug']}")
    return [item["assets"][platform] for platform in STORE_PLATFORMS] if catalog.is_sold(item) else []


def installer_name(name: str, version: str) -> str:
    """A signed installer and its payload keep the name they shipped under."""

    def parts(value: str) -> tuple[int, ...]:
        return tuple(map(int, value.split(".")))

    seen: set[str] = set()
    while prior := INSTALLER_HISTORY.get(name):
        if not parts(prior["since"]) <= parts(version) <= parts(prior["through"]):
            break
        if name in seen:
            raise ValueError(f"Cyclic installer history for {name}")
        seen.add(name)
        name = prior["name"]
    return name


def store_version(slug: str, name: str) -> str | None:
    """The version of this product's store installer, or None for another product or a non-installer."""
    settings = PRODUCTS[slug]
    match = re.search(r"-(\d+\.\d+\.\d+)[.-]", name)
    if not match:
        return None
    version = str(match[1])
    prefix = installer_name(settings["name"], version).replace(" ", "-")
    store_item: StoreItem = {"slug": slug, "tier": settings["tier"], "assets": assets(prefix + "-" + version)}
    if "stage" in settings:
        store_item["stage"] = settings["stage"]
    files = store_files(store_item)
    return version if name in files else None


def is_store_file(slug: str, name: str) -> bool:
    return store_version(slug, name) is not None


AAX_PLATFORMS = ("macos", "windows")


def aax_payload_digests(value: object) -> dict[str, str]:
    if not isinstance(value, dict) or set(value) != set(AAX_PLATFORMS):
        raise ValueError("AAX requires signed payload digests for Mac and Windows")
    if any(not isinstance(digest, str) or not re.fullmatch(r"[a-f0-9]{64}", digest) for digest in value.values()):
        raise ValueError("AAX payload digests must be lowercase SHA-256")
    return dict(value)


def aax_source_commit(value: object) -> str:
    if not isinstance(value, str) or not re.fullmatch(r"[a-f0-9]{40}", value):
        raise ValueError("AAX payload source must be a full source commit SHA")
    return value


def from_record(item: ProductItem, metadata: Mapping[str, object]) -> ProductItem:
    """The product as a published release.json describes it (its version may predate main's)."""
    if metadata.get("product") != item["slug"]:
        raise ValueError(f"release.json is for {metadata.get('product')!r}, not {item['slug']!r}")
    # The formats it records, so the All Plugins bundle packs only what that release built.
    raw_formats = metadata.get("formats")
    if isinstance(raw_formats, list) and raw_formats:
        formats = tuple(str(f) for f in raw_formats)
    else:
        formats = UNRECORDED_FORMATS
    unknown = sorted(set(formats) - {*FORMATS, "AAX"})
    if unknown:
        raise ValueError(f"{item['slug']}'s release.json lists formats {', '.join(unknown)}, which no installer holds")
    if "AAX" in formats:
        item = {**item, "aaxPayloads": aax_payload_digests(metadata.get("aaxPayloads"))}
        if "aaxSource" in metadata:
            item["aaxSource"] = aax_source_commit(metadata["aaxSource"])
    elif "aaxPayloads" in metadata or "aaxSource" in metadata:
        raise ValueError("AAX payload metadata requires AAX in the installer formats")
    version = str(metadata["version"])
    raw_downloads = metadata["downloads"]
    if not isinstance(raw_downloads, Mapping):
        raise ValueError(f"{item['slug']}'s release.json has invalid downloads")
    parsed_assets = {
        str(platform): str(row["file"]) for platform, row in raw_downloads.items() if isinstance(row, Mapping)
    }
    return {
        **item,
        "name": installer_name(item["name"], version),
        "version": version,
        "formats": formats,
        "assets": parsed_assets,
    }


def manifest(item: ProductItem, directory: Path, sha: str) -> tuple[ReleaseManifest, str]:
    if not re.fullmatch(r"[a-f0-9]{40}", sha):
        raise ValueError("Expected a full source commit SHA")
    downloads: dict[str, DownloadRecord] = {}
    sums: list[str] = []
    for os_name, name in item["assets"].items():
        data = (directory / name).read_bytes()
        if not data:
            raise ValueError(f"Empty release package: {name}")
        digest = hashlib.sha256(data).hexdigest()
        downloads[os_name] = {"file": name, "bytes": len(data), "sha256": digest}
        sums.append(f"{digest}  {name}")
    found = plugins(item)
    metadata: ReleaseManifest = {
        "product": item["slug"],
        "version": item["version"],
        "source": sha,
        "tier": item["tier"],
        "stage": catalog.stage(item),
        "plugins": [plugin["key"] for plugin in found],
        "formats": found[0]["formats"],
        "downloads": downloads,
    }
    if "AAX" in metadata["formats"]:
        metadata["aaxPayloads"] = aax_payload_digests(item.get("aaxPayloads"))
        if "aaxSource" in item and item["aaxSource"] != sha:
            metadata["aaxSource"] = aax_source_commit(item["aaxSource"])
    return metadata, "\n".join(sums) + "\n"


def record(item: ProductItem, directory: Path, sha: str, workflow_source: str | None = None) -> None:
    metadata, sums = manifest(item, directory, sha)
    if workflow_source is not None and workflow_source != sha:
        if not re.fullmatch("[a-f0-9]{40}", workflow_source):
            raise ValueError("Expected a full workflow commit SHA")
        metadata["workflowSource"] = workflow_source
    (directory / "release.json").write_text(json.dumps(metadata, indent=2) + "\n")
    (directory / "SHA256SUMS").write_text(sums)


def notes(item: ProductItem, sha: str) -> str:
    source = ROOT / "products" / item["slug"]
    changelog = (source / "docs/releases" / (item["version"] + ".md")).read_text(encoding="utf-8").strip()
    return (
        changelog
        + "\n\n[Source and build instructions]("
        + STUDIO["repository"]
        + f"/tree/{sha}/products/{item['slug']}). Verify downloads with SHA256SUMS or GitHub artifact attestations."
    )


PLATFORM = {"darwin": "macos", "win32": "windows", "linux": "linux"}.get(sys.platform)
STAGES_README = 'factory/release/README.md, "A product\'s stage"'


def unreleasable(slug: str) -> str | None:
    """Why release.yml may not release `slug`, or None when it may."""
    retired = catalog.archive().get(slug)
    if retired:
        return (
            f"{slug} is retired (studio.json's archive): its last release is {retired['finalRelease']}, and its "
            f"identifiers are never reused. To give its installers to everyone, run the Retire workflow "
            f'({STAGES_README}, "Retire a product")'
        )
    if slug not in PRODUCTS:
        return f"{slug} is not in studio.json's products: name one of {', '.join(PRODUCTS)}"
    if not catalog.is_releasable(PRODUCTS[slug]):
        return (
            f"{slug} is in development, which release.yml never releases: to release it, set its stage in "
            f"studio.json to experiment, or remove the stage ({STAGES_README})"
        )
    return None


def payload(slug: str) -> Path:
    """Where `stage` copies the product's plug-ins for its installers."""
    return ROOT / "products" / slug / "build/release/payload"


def main(argv: Sequence[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "command",
        choices=(
            "env",
            "record",
            "notes",
            "store-files",
            "plugins",
            "mac-distribution",
            "stage",
            "sign-list",
            "nsis",
            "manual",
        ),
    )
    parser.add_argument("slug", help="a product in studio.json that release.yml may release")
    parser.add_argument(
        "path",
        nargs="?",
        type=Path,
        help="nsis: the include file to write, with the manual beside it; manual: its directory",
    )
    parser.add_argument(
        "--record", type=Path, help="store-files only: a draft's release.json, whose version names the installers"
    )
    parser.add_argument("--version", help="manual only: the version it names (the product's own by default)")
    args = parser.parse_args(argv)
    if args.record and args.command != "store-files":
        parser.error("--record applies to store-files only")
    if args.version and args.command != "manual":
        parser.error("--version applies to manual only")
    if (args.path is None) == (args.command in ("nsis", "manual")):
        parser.error("nsis and manual, and only they, take the file or directory to write")
    refusal = unreleasable(args.slug)
    if refusal:
        parser.error(refusal)
    # LF on every OS: Windows text mode would end lines in CR LF, and the signing action splits the
    # sign-list's GITHUB_OUTPUT value on LF alone, leaving a CR on every path but the last.
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(newline="\n")
    item = product(args.slug)
    if os.environ.get("HBA_RELEASE_AAX") == "true":
        item["aaxPayloads"] = aax_payload_digests(
            {platform: os.environ.get(f"HBA_AAX_{platform.upper()}_SHA") for platform in AAX_PLATFORMS}
        )
        if source := os.environ.get("HBA_AAX_SOURCE"):
            item["aaxSource"] = aax_source_commit(source)
        item["formats"] = (*FORMATS, "AAX")
    if args.command == "notes":
        print(notes(item, os.environ.get("HBA_RELEASE_SOURCE") or os.environ["GITHUB_SHA"]))
        return
    if args.command == "store-files":
        if args.record:
            item = from_record(item, json.loads(args.record.read_text()))
        print("\n".join(store_files(item)))
        return
    if args.command == "record":
        workflow = os.environ["GITHUB_SHA"]
        record(item, Path("dist"), os.environ.get("HBA_RELEASE_SOURCE") or workflow, workflow)
        return
    if args.command == "plugins":
        for plugin in plugins(item):
            print("\t".join((plugin["key"], plugin["name"], plugin["bundle"], ",".join(plugin["formats"]))))
        return
    if args.command == "mac-distribution":
        print(mac_distribution(item), end="")
        return
    if args.command == "stage":
        if PLATFORM is None:
            parser.error(f"Unsupported platform {sys.platform!r}")
        stage(item, PLATFORM, ROOT / "products" / args.slug / "build/release", payload(args.slug))
        return
    if args.command == "sign-list":
        print("\n".join(sign_list(plugins(item), payload(args.slug))))
        return
    if args.command == "manual":
        manual(args.slug, args.path, args.version or item["version"])
        return
    if args.command == "nsis":
        written = manual(args.slug, args.path.parent, item["version"])
        # NSIS reads an include without a byte order mark in the system code page.
        args.path.write_text(nsis(args.slug, plugins(item)[0], written), encoding="utf-8-sig")
        return
    artifact_dir = ROOT / "products" / args.slug / "build/release" / item["artifacts"]
    values = dict(
        PRODUCT=args.slug,
        NAME=item["name"],
        VERSION=item["version"],
        TAG=item["tag"],
        PUBLISHER=STUDIO["publisher"],
        WEBSITE=STUDIO["website"],
        BUNDLE=item["bundle"],
        ARTIFACTS=artifact_dir,
        PAYLOAD=payload(args.slug),
        **{platform.upper() + "_FILE": name for platform, name in item["assets"].items()},
    )
    with open(os.environ["GITHUB_ENV"], "a", encoding="utf-8") as out:
        for key, value in values.items():
            print(f"{key}={value}", file=out)


if __name__ == "__main__":
    main()
