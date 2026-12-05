"""The All Plugins bundle: one edition's paid products, at their current releases, in one installer
per platform.

    bundle.py latest --releases FILE [--edition YEAR] [--allow-unreleased]
    bundle.py plan --releases FILE --records DIR --version VERSION [--edition YEAR] [--allow-unreleased]
    bundle.py env|rows|plugins|summary|distribution|install-txt MANIFEST
    bundle.py field MANIFEST KEY
    bundle.py choices MANIFEST --only PRODUCT...
    bundle.py check-choices MANIFEST SHOWN
    bundle.py nsis MANIFEST OUTPUT
    bundle.py sign-list MANIFEST PAYLOADS

FILE lists the repository's releases as `gh api` gives them (objects with tag_name, draft and
prerelease, one per line or in one array). `latest` prints each paid product's newest published
release tag. DIR holds those releases' release.json files as <product>.json; `plan` checks them and
prints the bundle manifest (bundle.json) that every other command reads. --edition picks the yearly
edition (studio.json's edition on sale by default): its products are the paid products whose
firstEdition is that year or earlier. The bundle workflow
(.github/workflows/bundle.yml) runs these; factory/release/README.md describes the whole flow.
Standard library only.
"""
import argparse
import json
import os
from pathlib import Path, PureWindowsPath
import plistlib
import re
import sys
import xml.etree.ElementTree as ET

import release

STORE = release.STUDIO["store"]
TAG = re.compile(r"(?P<slug>[a-z0-9][a-z0-9-]*)/v(?P<version>\d+\.\d+\.\d+)")


def title(edition):
    """The edition's name: All Plugins 2027."""
    return f"{STORE['bundle']['name']} {edition}"


def stem(version, edition):
    """The bundle's file stem: Human-Being-Audio-All-Plugins-2027-<version>."""
    return f"{release.STUDIO['publisher']} {title(edition)}".replace(" ", "-") + "-" + version


def is_bundle_file(name, edition=None):
    """Whether a file name is one of a bundle's three installers: any edition's, or `edition`'s."""
    prefix = f"{release.STUDIO['publisher']} {STORE['bundle']['name']}".replace(" ", "-")
    match = re.match(re.escape(prefix) + r"-(\d{4})-(\d+\.\d+\.\d+)", name)
    if not match or (edition is not None and int(match[1]) != edition):
        return False
    return name in release.assets(stem(match[2], int(match[1]))).values()


def check_version(version):
    """Three numbers, each a valid Windows file version field (the NSIS VIProductVersion)."""
    match = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", version)
    if not match or any(int(part) > 65535 for part in match.groups()):
        raise ValueError(f"Bundle version must be three numbers no greater than 65535, not {version!r}")


def read_releases(text):
    text = text.strip()
    if text.startswith("["):
        return json.loads(text)
    return [json.loads(line) for line in text.splitlines() if line.strip()]


def latest(releases, allow_unreleased=False, edition=release.EDITION):
    """Each of the edition's products' newest published release tag, and its products with none."""
    newest = {}
    for entry in releases:
        match = TAG.fullmatch(entry.get("tag_name") or "")
        if not match or entry.get("draft") or entry.get("prerelease"):
            continue
        key = tuple(int(part) for part in match["version"].split("."))
        if key > newest.get(match["slug"], ((), None))[0]:
            newest[match["slug"]] = (key, entry["tag_name"])
    products = release.edition_products(edition)
    chosen = {slug: newest[slug][1] for slug in products if slug in newest}
    missing = [slug for slug in products if slug not in newest]
    if missing and not allow_unreleased:
        raise ValueError("No published release for " + ", ".join(missing) +
                         ": release them first, or leave them out with --allow-unreleased")
    if not chosen:
        raise ValueError("No paid product has a published release")
    return chosen, missing


def plan(releases, records, version, allow_unreleased=False, edition=release.EDITION):
    """The bundle manifest: each chosen release checked against its own release.json."""
    check_version(version)
    chosen, missing = latest(releases, allow_unreleased, edition)
    products = []
    for slug, tag in chosen.items():
        metadata = json.loads((Path(records) / f"{slug}.json").read_text())
        item = release.from_record(release.product(slug), metadata)
        if item["version"] != TAG.fullmatch(tag)["version"]:
            raise ValueError(f"{tag} carries a release.json for version {item['version']}")
        if not re.fullmatch(r"[a-f0-9]{40}", metadata.get("source") or ""):
            raise ValueError(f"{tag}'s release.json has no full source commit")
        products.append(dict(slug=slug, name=item["name"], version=item["version"], tag=tag,
                             source=metadata["source"], bundle=item["bundle"], license=item["license"],
                             plugins=release.plugins(item)))
    publisher, name = release.STUDIO["publisher"], title(edition)
    return dict(name=name, edition=edition, publisher=publisher, website=release.STUDIO["website"],
                repository=release.STUDIO["repository"], version=version, folder=f"{publisher} {name}",
                files=release.assets(stem(version, edition)), products=products, unreleased=missing)


def field(manifest, key):
    value = manifest
    for part in key.split("."):
        value = value[part]
    if isinstance(value, (dict, list)):
        raise ValueError(f"{key} is not a single value")
    return str(value)


def rows(manifest):
    """One tab-separated line per product for the shell scripts: slug, name, version, bundle id."""
    return "".join(f"{p['slug']}\t{p['name']}\t{p['version']}\t{p['bundle']}\n" for p in manifest["products"])


def plugins(manifest):
    """One tab-separated line per plug-in, each product's own first, for the shell scripts: slug, product name,
    version, plug-in key, plug-in name and its formats, comma-separated."""
    return "".join(f"{p['slug']}\t{p['name']}\t{p['version']}\t{plugin['key']}\t{plugin['name']}\t"
                   f"{','.join(plugin['formats'])}\n" for p in manifest["products"] for plugin in p["plugins"])


def env(manifest):
    return dict(BUNDLE_NAME=manifest["name"], BUNDLE_VERSION=manifest["version"],
                BUNDLE_EDITION=str(manifest["edition"]), PUBLISHER=manifest["publisher"], WEBSITE=manifest["website"],
                **{platform.upper() + "_FILE": name for platform, name in manifest["files"].items()})


def summary(manifest):
    lines = [f"### {manifest['name']} {manifest['version']}", "", "| Plug-in | Version | Source |", "| --- | --- | --- |"]
    lines += [f"| {p['name']} | {p['version']} | [`{p['source'][:12]}`]({manifest['repository']}/tree/{p['source']}) |"
              for p in manifest["products"]]
    if manifest["unreleased"]:
        names = ", ".join(release.PRODUCTS[slug]["name"] for slug in manifest["unreleased"])
        lines += ["", f"Left out, with no published release yet: {names}."]
    return "\n".join(lines) + "\n"


def distribution(manifest):
    """Installer's distribution.xml: one visible, preselected checkbox per plug-in.

    customize="always" opens the Installation Type screen on the list of choices, so the buyer sees
    the checkboxes without first pressing Customize. macos-welcome.py adds the title and welcome."""
    root = ET.Element("installer-gui-script", minSpecVersion="1")
    ET.SubElement(root, "options", {"customize": "always", "require-scripts": "false",
                                    "hostArchitectures": "x86_64,arm64"})
    outline = ET.SubElement(root, "choices-outline")
    for p in manifest["products"]:
        ET.SubElement(outline, "line", choice=p["slug"])
    for p in manifest["products"]:
        description = release.with_companions(f"{p['name']} {p['version']}: the VST3 and Audio Unit plug-ins and "
                                              "the standalone app", p["plugins"]) + "."
        choice = ET.SubElement(root, "choice", {
            "id": p["slug"], "visible": "true", "start_selected": "true", "title": p["name"],
            "description": description})
        for identifier, _ in release.mac_packages(p["slug"], p["bundle"], p["plugins"]):
            ET.SubElement(choice, "pkg-ref", id=identifier)
    for p in manifest["products"]:
        for identifier, file in release.mac_packages(p["slug"], p["bundle"], p["plugins"]):
            ref = ET.SubElement(root, "pkg-ref", {"id": identifier, "version": p["version"], "onConclusion": "none"})
            ref.text = file
    ET.indent(root)
    return '<?xml version="1.0" encoding="utf-8"?>\n' + ET.tostring(root, encoding="unicode") + "\n"


def _slugs(manifest):
    return [p["slug"] for p in manifest["products"]]


def choices(manifest, only):
    """An `installer -applyChoiceChangesXML` file that installs only the given plug-ins."""
    unknown = sorted(set(only) - set(_slugs(manifest)))
    if unknown or not only:
        raise ValueError("Choose plug-ins from the bundle, not " + (", ".join(unknown) or "none"))
    return plistlib.dumps([{"choiceIdentifier": slug, "choiceAttribute": "selected",
                            "attributeSetting": int(slug in only)} for slug in _slugs(manifest)])


def _flatten(items):
    for item in items:
        # Installer wraps the outline in a root choice that draws no checkbox.
        if not item.get("choiceIdentifier", "").startswith("__ROOT_CHOICE_IDENT"):
            yield item
        yield from _flatten(item.get("childItems") or [])


def check_choices(manifest, shown):
    """Fails unless `installer -showChoicesXML` lists exactly one visible, enabled, selected
    choice per plug-in, in catalogue order: what the Installation Type screen shows."""
    visible = [item for item in _flatten(plistlib.loads(shown)) if item.get("choiceIsVisible")]
    found = [item["choiceIdentifier"] for item in visible]
    if found != _slugs(manifest):
        raise ValueError(f"Installer shows {found}, expected {_slugs(manifest)}")
    for item in visible:
        if not item.get("choiceIsEnabled") or item.get("choiceIsSelected") != 1:
            raise ValueError(f"{item['choiceIdentifier']} is not an enabled, preselected choice: {item}")
    return found


def _nsis(text):
    """A double-quoted NSIS string."""
    return '"' + text.replace("$", "$$").replace('"', '$\\"') + '"'


def _section(slug):
    return "SEC_" + slug.upper().replace("-", "_")


def nsis(manifest):
    """windows-bundle.nsi's generated part: one section per plug-in, and the functions that need
    every section's index (command-line choice, the empty-choice check, removal by folder)."""
    products = manifest["products"]
    out = ["; Generated by factory/release/bundle.py from the bundle manifest. Do not edit.", ""]
    for p in products:
        out += [f"Section {_nsis(p['name'])} {_section(p['slug'])}",
                f"  !insertmacro InstallProduct {_nsis(p['slug'])} {_nsis(p['name'])} {_nsis(p['version'])}",
                *(f"  !insertmacro InstallCompanion {_nsis(p['slug'])} {_nsis(plugin['name'])}"
                  for plugin in p["plugins"][1:]),
                "SectionEnd", ""]
    out += ["; /PLUGINS=tract-form,cutline installs only those plug-ins (a silent install takes them all).",
            "Function SelectFromCommandLine", "  ${GetParameters} $R0", "  ClearErrors",
            '  ${GetOptions} $R0 "/PLUGINS=" $R1', "  ${IfNot} ${Errors}"]
    for p in products:
        out += [f'    ${{StrLoc}} $R2 ",$R1," {_nsis("," + p["slug"] + ",")} ">"', '    ${If} $R2 == ""',
                f"      !insertmacro UnselectSection ${{{_section(p['slug'])}}}", "    ${EndIf}"]
    out += ["  ${EndIf}", "FunctionEnd", "", "; $R9: how many plug-ins are chosen.", "Function CountChosen",
            "  StrCpy $R9 0"]
    for p in products:
        out += [f"  ${{If}} ${{SectionIsSelected}} ${{{_section(p['slug'])}}}", "    IntOp $R9 $R9 + 1", "  ${EndIf}"]
    out += ["FunctionEnd", "", "; Each plug-in's folder holds a copy of the one uninstaller, which removes that plug-in.",
            "Function un.RemoveFolder", '  ${un.GetFileName} "$INSTDIR" $R0']
    for index, p in enumerate(products):
        out += [f"  ${{{'If' if index == 0 else 'ElseIf'}}} $R0 == {_nsis(p['name'])}",
                *(f"    !insertmacro RemoveCompanion {_nsis(plugin['name'])}" for plugin in p["plugins"][1:]),
                f"    !insertmacro RemoveProduct {_nsis(p['slug'])} {_nsis(p['name'])}"]
    out += ["  ${Else}", "    SetErrorLevel 2", '    Abort "$INSTDIR is not a plug-in folder of this bundle."',
            "  ${EndIf}", "FunctionEnd", "", "!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN"]
    for p in products:
        description = release.with_companions(f"{p['name']} {p['version']}: the VST3 plug-in and the standalone app",
                                              p["plugins"]) + "."
        out.append(f"  !insertmacro MUI_DESCRIPTION_TEXT ${{{_section(p['slug'])}}} {_nsis(description)}")
    out += ["!insertmacro MUI_FUNCTION_DESCRIPTION_END", ""]
    return "\n".join(out)


def sign_list(manifest, payloads):
    """The Windows payload binaries Artifact Signing signs before NSIS packs them."""
    return [file for p in manifest["products"] for file in release.sign_list(p["plugins"], PureWindowsPath(payloads, p["slug"]))]


def install_txt(manifest):
    names = "\n".join(f"  {release.with_companions(p['name'] + ' ' + p['version'], p['plugins'])}  "
                      f"{manifest['repository']}/tree/{p['source']}/products/{p['slug']}" for p in manifest["products"])
    return f"""{manifest['publisher']}
{manifest['website']}

{manifest['name']} {manifest['version']} — Ubuntu 26.04 x86_64

Each plug-in has its own directory with its VST3 plug-in, standalone app, LICENSE and README.md.
Close your host. Copy the .vst3 directories in VST3/ of each plug-in you want into ~/.vst3/
and rescan VST3 plugins in your host. Run Standalone/<plug-in> to use a plug-in's app.
To uninstall a plug-in, remove its copied bundles and its directory.

Included, each with the source and dependency pins it was built from:
{names}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("latest", "plan"):
        command = commands.add_parser(name)
        command.add_argument("--releases", type=Path, required=True)
        command.add_argument("--edition", type=int, default=release.EDITION)
        command.add_argument("--allow-unreleased", action="store_true")
        if name == "plan":
            command.add_argument("--records", type=Path, required=True)
            command.add_argument("--version", required=True)
    for name in ("env", "rows", "plugins", "summary", "distribution", "install-txt", "field", "choices", "check-choices",
                 "nsis", "sign-list"):
        command = commands.add_parser(name)
        command.add_argument("manifest", type=Path)
        if name == "field":
            command.add_argument("key")
        if name == "choices":
            command.add_argument("--only", nargs="+", required=True)
        if name in ("check-choices", "nsis"):
            command.add_argument("path", type=Path)
        if name == "sign-list":
            command.add_argument("payloads")
    args = parser.parse_args()
    # LF on every OS: Windows text mode would end lines in CR LF, and the signing action splits the
    # sign-list's GITHUB_OUTPUT value on LF alone, leaving a CR on every path but the last.
    sys.stdout.reconfigure(newline="\n")
    try:
        run(args)
    except ValueError as error:
        parser.exit(1, f"bundle.py {args.command}: {error}\n")


def run(args):
    if args.command in ("latest", "plan"):
        releases = read_releases(args.releases.read_text())
        if args.command == "latest":
            chosen, missing = latest(releases, args.allow_unreleased, args.edition)
            for slug in missing:
                print(f"Leaving out {slug}: it has no published release", file=sys.stderr)
            sys.stdout.write("".join(f"{slug}\t{tag}\n" for slug, tag in chosen.items()))
        else:
            print(json.dumps(plan(releases, args.records, args.version, args.allow_unreleased, args.edition),
                             indent=2))
        return
    manifest = json.loads(args.manifest.read_text())
    if args.command == "env":
        target = os.environ.get("GITHUB_ENV")
        lines = "".join(f"{key}={value}\n" for key, value in env(manifest).items())
        if target:
            with open(target, "a", encoding="utf-8") as out:
                out.write(lines)
        else:
            sys.stdout.write(lines)
    elif args.command == "rows":
        sys.stdout.write(rows(manifest))
    elif args.command == "plugins":
        sys.stdout.write(plugins(manifest))
    elif args.command == "summary":
        sys.stdout.write(summary(manifest))
    elif args.command == "distribution":
        sys.stdout.write(distribution(manifest))
    elif args.command == "install-txt":
        sys.stdout.write(install_txt(manifest))
    elif args.command == "field":
        print(field(manifest, args.key))
    elif args.command == "choices":
        sys.stdout.buffer.write(choices(manifest, args.only))
    elif args.command == "check-choices":
        found = check_choices(manifest, args.path.read_bytes())
        print(f"Installer lists {len(found)} preselected plug-ins: " + ", ".join(found), file=sys.stderr)
    elif args.command == "nsis":
        # NSIS reads an include without a byte order mark in the system code page.
        args.path.write_text(nsis(manifest), encoding="utf-8-sig")
    elif args.command == "sign-list":
        print("\n".join(sign_list(manifest, args.payloads)))


if __name__ == "__main__":
    main()
