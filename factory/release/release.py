"""Prepare product-scoped GitHub releases from the native CMake project version."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath, PureWindowsPath
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
STUDIO = json.loads((ROOT / "studio.json").read_text())
PRODUCTS = STUDIO["products"]
# A paid product's installers for these platforms are sold through the store and never
# published on GitHub; its release record (release.json, SHA256SUMS) stays public.
STORE_PLATFORMS = tuple(STUDIO["store"]["storePlatforms"])
# The All Plugins bundle sells in yearly editions. A paid product belongs to every edition from its
# firstEdition on, so an edition holds the catalogue up to the end of its year and its buyers keep
# getting updates to those products afterwards. EDITION is the one on sale.
EDITION = STUDIO["store"]["bundle"]["edition"]
# The formats a product's installers hold of its own plug-in, and of each companion: a second plug-in the
# product builds (studio.json's products.<slug>.companions, keyed by its CMake target) that has no app.
FORMATS = ("VST3", "AU", "CLAP", "Standalone")
COMPANION_FORMATS = ("VST3", "AU", "CLAP")
# What a release holds whose release.json lists no formats: it predates CLAP.
UNRECORDED_FORMATS = ("VST3", "AU", "Standalone")
# Each platform's installer holds these of a plug-in's formats.
INSTALLER_FORMATS = {"macos": FORMATS, "windows": ("VST3", "CLAP", "Standalone"),
                     "linux": ("VST3", "CLAP", "Standalone")}
# What the website says each platform's installer holds (web/lib/faq.ts): all of it but the formats studio.json's
# formatsNotOffered still names, which the site claims only once a release ships them.
PLATFORM_FORMATS = {platform: tuple(f for f in formats if f not in STUDIO["formatsNotOffered"])
                    for platform, formats in INSTALLER_FORMATS.items()}


def edition_key(year):
    """An edition's key in POLAR_BENEFITS, and in the website's POLAR_PRODUCT_IDS."""
    return f"edition-{year}"


def edition_products(year):
    """The paid products in the edition of `year`, in catalogue order."""
    return [slug for slug, settings in PRODUCTS.items()
            if settings["tier"] == "paid" and settings["firstEdition"] <= year]


def assets(stem):
    """Each platform's package name for a product or bundle file stem such as Tract-Form-2.0.1."""
    return {"macos": stem + ".pkg", "windows": stem + "-windows-x64.exe",
            "linux": stem + "-ubuntu-26.04-x86_64.tar.gz"}


def product(slug):
    settings = PRODUCTS[slug]
    source = ROOT / "products" / slug
    project = (source / "CMakeLists.txt").read_text()
    version, = re.findall(r"(?im)^project\(\w+\s+VERSION\s+(\d+\.\d+\.\d+)\s", project)
    stem = settings["name"].replace(" ", "-") + "-" + version
    return dict(settings, slug=slug, version=version, tag=f"{slug}/v{version}", assets=assets(stem))


def plugins(item):
    """Every plug-in in a product's installers, its own first. Each has a key (the name of its macOS packages
    and recall fixture), name, bundle id, pluginCode, artifacts (its JUCE output under build/release) and formats:
    FORMATS, or those a published release recorded (from_record), and a companion the same but the app."""
    formats = list(item.get("formats", FORMATS))
    found = [dict(key=item["slug"], name=item["name"], bundle=item["bundle"], pluginCode=item["pluginCode"],
                  artifacts=item["artifacts"], formats=formats)]
    folder = PurePosixPath(item["artifacts"]).parent.parent
    for target, companion in item.get("companions", {}).items():
        suffix = companion["bundle"].removeprefix(item["bundle"] + ".")
        if not re.fullmatch(r"[a-z0-9]+", suffix):
            raise ValueError(f"{companion['name']}'s bundle id must be {item['bundle']}.<lower-case suffix>, "
                             f"not {companion['bundle']}")
        found.append(dict(key=f"{item['slug']}-{suffix}", name=companion["name"], bundle=companion["bundle"],
                          pluginCode=companion["pluginCode"], artifacts=str(folder / f"{target}_artefacts/Release"),
                          formats=[fmt for fmt in formats if fmt in COMPANION_FORMATS]))
    return found


def plugin_named(item, name):
    """The product's plug-in called `name`, as an installed bundle's file name gives it."""
    found = plugins(item)
    for plugin in found:
        if plugin["name"] == name:
            return plugin
    raise ValueError(f"{name} is none of {item['name']}'s plug-ins: " + ", ".join(p["name"] for p in found))


def with_companions(text, found):
    """`text`, then the companions an installer holds beside the product's own plug-in."""
    names = [plugin["name"] for plugin in found[1:]]
    return text + (", with " + " and ".join(names) if names else "")


def bundle_files(plugin, platform):
    """Each format the platform's installer holds of a plug-in, and the file JUCE (or, for CLAP,
    clap-juce-extensions) builds for it."""
    suffix = {"VST3": ".vst3", "AU": ".component", "CLAP": ".clap",
              "Standalone": {"macos": ".app", "windows": ".exe", "linux": ""}[platform]}
    return {fmt: plugin["name"] + suffix[fmt] for fmt in plugin["formats"] if fmt in INSTALLER_FORMATS[platform]}


FORMAT_NOUNS = {"AU": "Audio Unit", "VST3": "VST3", "CLAP": "CLAP"}


def installs(plugin, platform):
    """What the platform's installer puts in place of a plug-in, in words: the VST3 and CLAP plug-ins and the
    standalone app."""
    files = bundle_files(plugin, platform)
    kinds = [noun for fmt, noun in FORMAT_NOUNS.items() if fmt in files]
    words = kinds[0] if len(kinds) == 1 else ", ".join(kinds[:-1]) + " and " + kinds[-1]
    text = f"the {words} plug-in{'s' if len(kinds) > 1 else ''}"
    return text + (" and the standalone app" if "Standalone" in files else "")


def stage(item, platform, build, payload):
    """Copies every plug-in's built formats for the platform into one directory, laid out as bundle.yml stages a
    product (VST3/, AU/, CLAP/ and Standalone/), for the packagers."""
    if payload.exists():
        shutil.rmtree(payload)
    for plugin in plugins(item):
        for fmt, name in bundle_files(plugin, platform).items():
            source, target = build / plugin["artifacts"] / fmt / name, payload / fmt / name
            target.parent.mkdir(parents=True, exist_ok=True)
            if source.is_dir():
                shutil.copytree(source, target, symlinks=True)
            else:
                shutil.copy2(source, target)


MAC_COMPONENTS = {"VST3": "vst3", "AU": "au", "CLAP": "clap", "Standalone": "app"}
MAC_FORMAT_CHOICES = (
    ("AU", "au", "Audio Unit (AU)", "Audio Unit plug-in"),
    ("VST3", "vst3", "VST3 Plug-in", "VST3 plug-in"),
    ("CLAP", "clap", "CLAP Plug-in", "CLAP plug-in"),
    ("Standalone", "app", "Standalone App", "standalone app"),
)


def macos_min_version():
    """Minimum macOS version in major.minor form for Installer's <allowed-os-versions>."""
    minimum = str(STUDIO["platforms"]["macos"]["minimum"])
    return minimum if "." in minimum else f"{minimum}.0"


def mac_packages(slug, bundle, found):
    """A product's macOS component packages in install order, as (identifier, file): macos-components.sh builds
    them, and the product's own installer and the All Plugins installer both install them."""
    packages = [(f"{plugin['bundle']}.{MAC_COMPONENTS[fmt]}", f"{plugin['key']}-{MAC_COMPONENTS[fmt]}.pkg")
                for plugin in found for fmt in plugin["formats"]]
    return packages + [(f"{bundle}.notices", f"{slug}-notices.pkg")]


def mac_format_groups(found):
    """Visible macOS Installer format choices for `found`, in display order, each as
    (component, title, description_noun, package_identifiers)."""
    groups = []
    for fmt, component, title, noun in MAC_FORMAT_CHOICES:
        ids = [f"{plugin['bundle']}.{component}" for plugin in found if fmt in plugin["formats"]]
        if ids:
            groups.append((component, title, noun, ids))
    return groups


def mac_distribution(item):
    """Single-product Installer distribution.xml: enforces the minimum macOS version from studio.json
    and exposes Audio Unit, VST3, CLAP and Standalone as selectable choices under Customize."""
    found = plugins(item)
    root = ET.Element("installer-gui-script", minSpecVersion="2")
    ET.SubElement(root, "options", {"customize": "allow", "require-scripts": "false",
                                    "hostArchitectures": "x86_64,arm64"})
    volume_check = ET.SubElement(root, "volume-check")
    allowed = ET.SubElement(volume_check, "allowed-os-versions")
    ET.SubElement(allowed, "os-version", min=macos_min_version())
    outline = ET.SubElement(root, "choices-outline")
    groups = mac_format_groups(found)
    for component, _, _, _ in groups:
        ET.SubElement(outline, "line", choice=component)
    ET.SubElement(outline, "line", choice="notices")
    for component, title, noun, ids in groups:
        companions_in_format = [p for p in found if component == MAC_COMPONENTS.get("Standalone") or p is found[0]
                                or any(MAC_COMPONENTS[f] == component for f in p["formats"])]
        base = f"{item['name']} {item['version']} {noun}"
        description = (with_companions(base, companions_in_format) if len(ids) > 1 else base) + "."
        choice = ET.SubElement(root, "choice", {
            "id": component, "visible": "true", "start_selected": "true",
            "title": title, "description": description})
        for identifier in ids:
            ET.SubElement(choice, "pkg-ref", id=identifier)
    notices = ET.SubElement(root, "choice", {
        "id": "notices", "visible": "false", "enabled": "false", "selected": "true", "title": "Notices"})
    ET.SubElement(notices, "pkg-ref", id=f"{item['bundle']}.notices")
    for identifier, file in mac_packages(item["slug"], item["bundle"], found):
        ref = ET.SubElement(root, "pkg-ref", {"id": identifier, "version": item["version"], "onConclusion": "none"})
        ref.text = file
    ET.indent(root)
    return '<?xml version="1.0" encoding="utf-8"?>\n' + ET.tostring(root, encoding="unicode") + "\n"


def sign_list(found, payload):
    """The Windows binaries in a staged payload that Artifact Signing signs before NSIS packs them."""
    root = PureWindowsPath(payload)
    files = []
    for plugin in found:
        names = bundle_files(plugin, "windows")
        if "Standalone" in names:
            files.append(str(root / "Standalone" / names["Standalone"]))
        files.append(str(root / "VST3" / names["VST3"] / "Contents" / "x86_64-win" / names["VST3"]))
        if "CLAP" in names:
            files.append(str(root / "CLAP" / names["CLAP"]))
    return files


def nsis_string(text):
    """A double-quoted NSIS string."""
    return '"' + text.replace("$", "$$").replace('"', '$\\"') + '"'


def nsis(found, manual_path):
    """windows.nsi's generated part: what the welcome page says it installs, the manual it installs, and the
    macros that install and remove the product's companions."""
    quoted = [nsis_string(plugin["name"]) for plugin in found[1:]]
    text = with_companions(installs(found[0], "windows"), found).replace("$", "$$")
    return "\n".join(["; Generated by factory/release/release.py from studio.json. Do not edit.",
                      f'!define INSTALLS "{text}"', f"!define MANUAL {nsis_string(str(manual_path))}",
                      "!macro InstallCompanions",
                      *(f"  !insertmacro InstallCompanion {name}" for name in quoted), "!macroend",
                      "!macro RemoveCompanions", *(f"  !insertmacro RemoveCompanion {name}" for name in quoted),
                      "!macroend", ""])


# Every installer carries the plug-in's manual, so a player has it offline and for the version installed.
# web/scripts/manual.ts writes it in the website's own words (web/lib/manual-document.ts), so the two never
# differ. Node runs that TypeScript as written from 22.18 (23.6 in 23.x).
MANUAL_SCRIPT = ROOT / "web/scripts/manual.ts"


def manual_name(name):
    """The manual's file name in every installer: Tract Form manual.html."""
    return f"{name} manual.html"


def runs_typescript(version):
    """Whether Node `version` (as `node --version` prints it) runs web/scripts/manual.ts without a build."""
    match = re.match(r"v(\d+)\.(\d+)", version)
    if not match:
        return False
    major, minor = int(match[1]), int(match[2])
    return (major, minor) >= (22, 18) and not (major == 23 and minor < 6)


def manual(slug, directory, version, newest=False):
    """Writes the product's manual for `version` into `directory` and returns its path. `newest` writes it from this
    checkout for an older `version`, as a copy that says it may describe a newer version than it installs."""
    node = shutil.which("node")
    found = subprocess.run([node, "--version"], capture_output=True, text=True).stdout.strip() if node else ""
    if not runs_typescript(found):
        raise SystemExit(f"release.py manual needs Node 22.18 or newer on PATH (found {found or 'none'}) to write "
                         f"{manual_name(PRODUCTS[slug]['name'])}; a workflow job that packages installers needs "
                         "`- uses: actions/setup-node@v7` with `node-version: 26` before it")
    path = Path(directory) / manual_name(PRODUCTS[slug]["name"])
    subprocess.run([node, str(MANUAL_SCRIPT), slug, version, str(path), *(["--newest"] if newest else [])],
                   check=True)
    return path


def store_files(item):
    """The installers a paid product sells through the store instead of the public release."""
    if item["tier"] == "free":
        return []
    if item["tier"] != "paid":
        raise ValueError(f"Unknown tier {item['tier']!r} for {item['slug']}")
    return [item["assets"][platform] for platform in STORE_PLATFORMS]


def is_store_file(slug, name):
    """Whether a file name is one of the installers a paid product sells through the store, at any
    version: Tract-Form-2.0.1.pkg is, the product's read-me note is not."""
    settings = PRODUCTS[slug]
    prefix = settings["name"].replace(" ", "-")
    match = re.match(re.escape(prefix) + r"-(\d+\.\d+\.\d+)", name)
    if not match:
        return False
    return name in store_files(dict(settings, slug=slug, assets=assets(prefix + "-" + match[1])))


def from_record(item, metadata):
    """The product as a published release.json describes it (its version may predate main's)."""
    if metadata.get("product") != item["slug"]:
        raise ValueError(f"release.json is for {metadata.get('product')!r}, not {item['slug']!r}")
    # A release holds the plug-ins its record lists; a record without the list predates companions.
    keys = {plugin["name"]: plugin["key"] for plugin in plugins(item)}
    shipped = set(metadata.get("plugins") or [item["slug"]])
    companions = {target: companion for target, companion in item.get("companions", {}).items()
                  if keys[companion["name"]] in shipped}
    # And the formats it records, so the All Plugins bundle packs only what that release built.
    formats = tuple(metadata.get("formats") or UNRECORDED_FORMATS)
    unknown = sorted(set(formats) - set(FORMATS))
    if unknown:
        raise ValueError(f"{item['slug']}'s release.json lists formats {', '.join(unknown)}, which no installer holds")
    return dict(item, version=metadata["version"], companions=companions, formats=formats,
                assets={platform: row["file"] for platform, row in metadata["downloads"].items()})


def record(item, directory, sha):
    if not re.fullmatch(r"[a-f0-9]{40}", sha):
        raise ValueError("Expected a full source commit SHA")
    downloads = {}
    sums = []
    for os_name, name in item["assets"].items():
        data = (directory / name).read_bytes()
        if not data:
            raise ValueError(f"Empty release package: {name}")
        digest = hashlib.sha256(data).hexdigest()
        downloads[os_name] = dict(file=name, bytes=len(data), sha256=digest)
        sums.append(f"{digest}  {name}")
    found = plugins(item)
    metadata = dict(product=item["slug"], version=item["version"], source=sha,
                    plugins=[plugin["key"] for plugin in found], formats=found[0]["formats"], downloads=downloads)
    (directory / "release.json").write_text(json.dumps(metadata, indent=2) + "\n")
    (directory / "SHA256SUMS").write_text("\n".join(sums) + "\n")


def notes(item, sha):
    source = ROOT / "products" / item["slug"]
    changelog = (source / "docs/releases" / (item["version"] + ".md")).read_text(encoding="utf-8").strip()
    return (changelog + "\n\n[Source and build instructions](" + STUDIO["repository"] +
            f"/tree/{sha}/products/{item['slug']}). Verify downloads with SHA256SUMS or GitHub artifact attestations.")



PLATFORM = {"darwin": "macos", "win32": "windows", "linux": "linux"}.get(sys.platform)


def payload(slug):
    """Where `stage` copies the product's plug-ins for its installers."""
    return ROOT / "products" / slug / "build/release/payload"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("env", "record", "notes", "store-files", "plugins", "mac-packages",
                                            "mac-distribution", "stage", "sign-list", "nsis", "manual"))
    parser.add_argument("slug", choices=PRODUCTS)
    parser.add_argument("path", nargs="?", type=Path,
                        help="nsis: the include file to write, with the manual beside it; manual: its directory")
    parser.add_argument("--record", type=Path,
                        help="store-files only: a draft's release.json, whose version names the installers")
    parser.add_argument("--version", help="manual only: the version it names (the product's own by default)")
    args = parser.parse_args(argv)
    if args.record and args.command != "store-files":
        parser.error("--record applies to store-files only")
    if args.version and args.command != "manual":
        parser.error("--version applies to manual only")
    if (args.path is None) == (args.command in ("nsis", "manual")):
        parser.error("nsis and manual, and only they, take the file or directory to write")
    # LF on every OS: Windows text mode would end lines in CR LF, and the signing action splits the
    # sign-list's GITHUB_OUTPUT value on LF alone, leaving a CR on every path but the last.
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(newline="\n")
    item = product(args.slug)
    if args.command == "notes":
        print(notes(item, os.environ["GITHUB_SHA"]))
        return
    if args.command == "store-files":
        if args.record:
            item = from_record(item, json.loads(args.record.read_text()))
        print("\n".join(store_files(item)))
        return
    if args.command == "record":
        record(item, Path("dist"), os.environ["GITHUB_SHA"])
        return
    if args.command == "plugins":
        for plugin in plugins(item):
            print("\t".join((plugin["key"], plugin["name"], plugin["bundle"], ",".join(plugin["formats"]))))
        return
    if args.command == "mac-packages":
        print("\n".join(file for _, file in mac_packages(args.slug, item["bundle"], plugins(item))))
        return
    if args.command == "mac-distribution":
        print(mac_distribution(item), end="")
        return
    if args.command == "stage":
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
        args.path.write_text(nsis(plugins(item), written), encoding="utf-8-sig")
        return
    artifact_dir = ROOT / "products" / args.slug / "build/release" / item["artifacts"]
    values = dict(PRODUCT=args.slug, NAME=item["name"], VERSION=item["version"], TAG=item["tag"],
                  PUBLISHER=STUDIO["publisher"], WEBSITE=STUDIO["website"], BUNDLE=item["bundle"], ARTIFACTS=artifact_dir,
                  PAYLOAD=payload(args.slug),
                  **{platform.upper() + "_FILE": name for platform, name in item["assets"].items()})
    with open(os.environ["GITHUB_ENV"], "a", encoding="utf-8") as out:
        for key, value in values.items():
            print(f"{key}={value}", file=out)


if __name__ == "__main__":
    main()
