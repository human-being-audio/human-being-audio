from __future__ import annotations

import contextlib
import io
import json
import os
import plistlib
import re
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest import mock

import bundle
import release
import verify_product

HERE = Path(__file__).resolve().parent
INCLUDED = bundle.installer_products(release.EDITION)

SHA = "c" * 40


def published(slug, version, **flags):
    return {"tag_name": f"{slug}/v{version}", "draft": False, "prerelease": False, **flags}


def record(slug, version, source=SHA, clap=True):
    """A release.json as release.record writes it, or one from before CLAP, which names no formats."""
    found = {
        "product": slug,
        "version": version,
        "source": source,
        "plugins": [plugin["key"] for plugin in release.plugins(release.product(slug))],
        "downloads": {"linux": {"file": f"{slug}-{version}.tar.gz"}},
    }
    return dict(found, formats=list(release.FORMATS)) if clap else found


class Planned(unittest.TestCase):
    """A manifest for every paid product at 9.<index>.0, planned from fake releases and records: every other one
    from before CLAP."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.records = Path(self.tmp.name)
        self.releases = []
        for index, slug in enumerate(INCLUDED):
            version = f"9.{index}.0"
            self.releases.append(published(slug, version))
            (self.records / f"{slug}.json").write_text(json.dumps(record(slug, version, clap=index % 2 == 0)))
        self.manifest = bundle.plan(self.releases, self.records, "2026.12.2")
        self.with_clap = [p["slug"] for p in self.manifest["products"] if "CLAP" in p["plugins"][0]["formats"]]


class LatestTests(unittest.TestCase):
    def test_newest_published_release_wins_by_version_not_by_listing_order(self):
        slug = INCLUDED[0]
        releases = [published(s, "1.0.0") for s in INCLUDED] + [
            published(slug, "1.10.0"),
            published(slug, "1.9.0"),
            published(slug, "2.0.0", draft=True),
            published(slug, "3.0.0", prerelease=True),
            dict(tag_name=f"archive/{slug}/tags/v9.0.0", draft=False, prerelease=False),
            dict(tag_name=f"archive/{slug}/v9.0.0", draft=False, prerelease=False),
            published("not-in-this-edition", "9.0.0"),
        ]
        chosen, missing = bundle.latest(releases)
        self.assertEqual(chosen[slug], f"{slug}/v1.10.0")
        self.assertEqual(list(chosen), INCLUDED)
        self.assertEqual(missing, [])

    def test_a_paid_product_without_a_published_release_stops_the_bundle_unless_allowed(self):
        releases = [published(s, "1.0.0") for s in INCLUDED[1:]] + [published(INCLUDED[0], "1.0.0", draft=True)]
        with self.assertRaisesRegex(ValueError, INCLUDED[0]):
            bundle.latest(releases)
        chosen, missing = bundle.latest(releases, allow_unreleased=True)
        self.assertEqual(missing, [INCLUDED[0]])
        self.assertNotIn(INCLUDED[0], chosen)
        with self.assertRaises(ValueError):
            bundle.latest([], allow_unreleased=True)

    def test_releases_read_as_gh_api_json_lines_or_one_array(self):
        rows = [published(INCLUDED[0], "1.0.0"), published(INCLUDED[1], "2.0.0")]
        lines = "\n".join(json.dumps(row) for row in rows) + "\n"
        self.assertEqual(bundle.read_releases(lines), rows)
        self.assertEqual(bundle.read_releases(json.dumps(rows)), rows)


class PlanTests(Planned):
    def test_manifest_holds_all_installer_products_in_catalogue_order(self):
        self.assertEqual([p["slug"] for p in self.manifest["products"]], INCLUDED)
        self.assertTrue(INCLUDED)
        for index, item in enumerate(self.manifest["products"]):
            settings = release.PRODUCTS[item["slug"]]
            self.assertEqual(item["version"], f"9.{index}.0")
            self.assertEqual(item["tag"], f"{item['slug']}/v9.{index}.0")
            self.assertEqual(
                (item["name"], item["bundle"], item["source"]), (settings["name"], settings["bundle"], SHA)
            )
        self.assertEqual(self.manifest["unreleased"], [])

    def test_files_follow_the_product_naming_with_the_bundle_stem(self):
        year = release.EDITION
        self.assertEqual((self.manifest["name"], self.manifest["edition"]), (f"All Plugins {year}", year))
        self.assertEqual(
            self.manifest["files"],
            {
                "macos": f"Human-Being-Audio-All-Plugins-{year}-2026.12.2.pkg",
                "windows": f"Human-Being-Audio-All-Plugins-{year}-2026.12.2-windows-x64.exe",
                "linux": f"Human-Being-Audio-All-Plugins-{year}-2026.12.2-ubuntu-26.04-x86_64.tar.gz",
            },
        )
        for name in self.manifest["files"].values():
            self.assertTrue(bundle.is_bundle_file(name))
            self.assertTrue(bundle.is_bundle_file(name, year))
            self.assertFalse(bundle.is_bundle_file(name, year + 1))
        product = release.product(INCLUDED[0])
        for name in product["assets"].values():
            self.assertFalse(bundle.is_bundle_file(name))
        self.assertFalse(bundle.is_bundle_file(f"Human-Being-Audio-All-Plugins-{year}-2026.12.2.zip"))
        self.assertFalse(bundle.is_bundle_file("Human-Being-Audio-All-Plugins-2026.12.2.pkg"))

    def test_an_edition_holds_the_products_whose_first_edition_has_come(self):
        year, last = release.EDITION, release.edition_products(release.EDITION)[-1]
        with mock.patch.dict(release.PRODUCTS[last], firstEdition=year + 1):
            self.assertNotIn(last, release.edition_products(year))
            self.assertIn(last, release.edition_products(year + 1))
            manifest = bundle.plan(self.releases, self.records, "2026.12.2")
            self.assertNotIn(last, [p["slug"] for p in manifest["products"]])
            self.assertEqual(manifest["unreleased"], [])
            following = bundle.plan(self.releases, self.records, "2026.12.2", edition=year + 1)
            self.assertEqual([p["slug"] for p in following["products"]], INCLUDED)
            self.assertEqual(following["name"], f"All Plugins {year + 1}")

    def test_record_must_match_its_tag_and_name_a_full_commit(self):
        slug = INCLUDED[0]
        for broken in (record(slug, "9.9.9"), record(slug, "9.0.0", source="abc"), record(INCLUDED[1], "9.0.0")):
            with self.subTest(record=broken):
                (self.records / f"{slug}.json").write_text(json.dumps(broken))
                with self.assertRaises(ValueError):
                    bundle.plan(self.releases, self.records, "2026.12.2")

    def test_version_fits_a_windows_file_version(self):
        for version in ("2026.12", "2026.12.2.1", "v2026.12.2", "2026.12.65536", ""):
            with self.subTest(version=version), self.assertRaises(ValueError):
                bundle.plan(self.releases, self.records, version)

    def test_unreleased_products_are_listed_in_the_summary(self):
        manifest = bundle.plan(self.releases[1:], self.records, "2026.12.2", allow_unreleased=True)
        self.assertEqual(manifest["unreleased"], [INCLUDED[0]])
        self.assertNotIn(INCLUDED[0], [p["slug"] for p in manifest["products"]])
        self.assertIn(release.PRODUCTS[INCLUDED[0]]["name"], bundle.summary(manifest))

    def test_shell_views_of_the_manifest(self):
        lines = bundle.rows(self.manifest).splitlines()
        self.assertEqual(len(lines), len(INCLUDED))
        first = self.manifest["products"][0]
        self.assertEqual(lines[0].split("\t"), [first["slug"], first["name"], first["version"], first["bundle"]])
        self.assertEqual(bundle.field(self.manifest, "files.macos"), self.manifest["files"]["macos"])
        with self.assertRaises(ValueError):
            bundle.field(self.manifest, "products")
        for item in self.manifest["products"]:
            with self.subTest(product=item["slug"]):
                rows = [line.split("\t") for line in bundle.product_plugins(self.manifest, item["slug"]).splitlines()]
                self.assertEqual(
                    rows,
                    [
                        [plugin["key"], plugin["name"], plugin["bundle"], ",".join(plugin["formats"])]
                        for plugin in item["plugins"]
                    ],
                )
        with self.assertRaises(ValueError):
            bundle.product_plugins(self.manifest, "not-in-this-edition")
        env = bundle.env(self.manifest)
        self.assertEqual(env["WINDOWS_FILE"], self.manifest["files"]["windows"])
        self.assertEqual(env["BUNDLE_EDITION"], str(release.EDITION))
        self.assertEqual(env["BUNDLE_PLUGIN_FOLDERS"], "system VST3 and CLAP folders")
        self.assertEqual((env["PUBLISHER"], env["WEBSITE"]), (release.STUDIO["publisher"], release.STUDIO["website"]))
        no_clap: bundle.BundleManifest = {
            **self.manifest,
            "products": [
                {
                    **item,
                    "plugins": [{**pl, "formats": [f for f in pl["formats"] if f != "CLAP"]} for pl in item["plugins"]],
                }
                for item in self.manifest["products"]
            ],
        }
        self.assertEqual(bundle.env(no_clap)["BUNDLE_PLUGIN_FOLDERS"], "system VST3 folder")


class MacInstallerTests(Planned):
    def test_distribution_shows_one_preselected_checkbox_per_plug_in(self):
        root = ET.fromstring(bundle.distribution(self.manifest))
        self.assertEqual(root.get("minSpecVersion"), "2")
        options_el = root.find("options")
        assert options_el is not None
        self.assertEqual(options_el.get("customize"), "always")
        os_version = root.find("volume-check/allowed-os-versions/os-version")
        self.assertIsNotNone(os_version)
        assert os_version is not None
        self.assertEqual(os_version.get("min"), release.macos_min_version())
        outline_el = root.find("choices-outline")
        assert outline_el is not None
        self.assertEqual([line.get("choice") for line in outline_el], INCLUDED)
        choices = {choice.get("id"): choice for choice in root.findall("choice")}
        expected_ids = []
        for item in self.manifest["products"]:
            slug = item["slug"]
            expected_ids.append(slug)
            choice = choices[slug]
            self.assertEqual(
                (choice.get("visible"), choice.get("start_selected"), choice.get("title")),
                ("true", "true", item["name"]),
            )
            description = choice.get("description")
            assert description is not None
            self.assertIn(item["version"], description)
            collected = [ref.get("id") for ref in choice.findall("pkg-ref")]
            for component, _, _, _ in release.mac_format_groups(item["plugins"]):
                sub_id = f"{slug}-{component}"
                expected_ids.append(sub_id)
                sub = choices[sub_id]
                self.assertEqual((sub.get("visible"), sub.get("start_selected")), ("true", "true"))
                collected += [ref.get("id") for ref in sub.findall("pkg-ref")]
            self.assertEqual(
                set(collected),
                {identifier for identifier, _ in release.mac_packages(slug, item["bundle"], item["plugins"])},
            )
        self.assertEqual(list(choices), expected_ids)

    def test_every_component_package_is_referenced_once_with_its_file_and_version(self):
        root = ET.fromstring(bundle.distribution(self.manifest))
        refs = {ref.get("id"): ref for ref in root.findall("pkg-ref")}
        packages = [
            package
            for item in self.manifest["products"]
            for package in release.mac_packages(item["slug"], item["bundle"], item["plugins"])
        ]
        self.assertEqual(len(refs), len(packages))
        for item in self.manifest["products"]:
            for identifier, file in release.mac_packages(item["slug"], item["bundle"], item["plugins"]):
                self.assertEqual((refs[identifier].text, refs[identifier].get("version")), (file, item["version"]))

    def test_component_package_names_match_macos_components_sh(self):
        script = (HERE / "macos-components.sh").read_text()
        self.assertIn('--identifier "$identifier.$component"', script)
        self.assertIn('"$packages/$key-$component.pkg"', script)
        self.assertIn('--identifier "$BUNDLE.notices"', script)
        self.assertIn('"$packages/$PRODUCT-notices.pkg"', script)
        self.assertIn("plugins=$(plugin_list)\n", script)
        self.assertIn('python3 "$repo/factory/release/release.py" plugins "$PRODUCT"', script)
        for component in release.MAC_COMPONENTS.values():
            self.assertRegex(script, rf'(?m)^ +package "[^"]+" "[^"]+" "\$key" "\$identifier" {component} ')

    def test_a_standalone_takes_audio_input_by_its_own_plist(self):
        # The packager signs a standalone with audio-input.entitlements when its Info.plist asks for the microphone,
        # and names no product for it. JUCE writes that key for MICROPHONE_PERMISSION_ENABLED, so every effect (the
        # products that process live input) must set it, and no instrument needs it.
        script = (HERE / "macos-components.sh").read_text()
        self.assertRegex(
            script,
            r"(?m)^        if plutil -extract NSMicrophoneUsageDescription raw -o - "
            r'"\$artefacts/Standalone/\$name\.app/Contents/Info\.plist" >/dev/null 2>&1; then\n'
            r'            entitlements="\$repo/factory/release/audio-input\.entitlements"$',
        )
        products = HERE.parents[1] / "products"
        for slug in release.PRODUCTS:
            cmake = "\n".join(
                path.read_text()
                for path in sorted((products / slug).rglob("CMakeLists.txt"))
                if not {"build", "third_party", "libs"} & set(path.relative_to(products).parts)
            )
            with self.subTest(product=slug):
                effect = re.search(r"\bIS_SYNTH\s+FALSE\b", cmake) is not None
                self.assertIsNotNone(re.search(r"\bIS_SYNTH\s+(TRUE|FALSE)\b", cmake))
                self.assertEqual(re.search(r"\bMICROPHONE_PERMISSION_ENABLED\s+TRUE\b", cmake) is not None, effect)

    def test_choice_changes_select_only_the_chosen_plug_ins(self):
        changes = plistlib.loads(bundle.choices(self.manifest, [INCLUDED[-1]]))
        self.assertEqual([c["choiceIdentifier"] for c in changes], INCLUDED)
        self.assertEqual([c["attributeSetting"] for c in changes], [0] * (len(INCLUDED) - 1) + [1])
        self.assertTrue(all(c["choiceAttribute"] == "selected" for c in changes))
        with self.assertRaises(ValueError):
            bundle.choices(self.manifest, ["not-in-this-edition"])

    def test_installers_real_choice_listing_passes_and_a_hidden_or_unticked_choice_fails(self):
        # fixtures/bundle-choices.plist is `installer -showChoicesXML` for a locally built bundle.
        shown = (HERE / "fixtures/bundle-choices.plist").read_bytes()
        listed = [item["choiceIdentifier"] for item in plistlib.loads(shown)[0]["childItems"]]
        # Built before CLAP, so with each release's formats from then.
        products: list[bundle.BundleProduct] = []
        for slug in listed:
            item = release.product(slug)
            products.append(
                {
                    "slug": slug,
                    "name": item["name"],
                    "version": item["version"],
                    "tag": item["tag"],
                    "source": SHA,
                    "bundle": item["bundle"],
                    "license": item["license"],
                    "plugins": release.plugins({**item, "formats": release.UNRECORDED_FORMATS}),
                }
            )
        manifest: bundle.BundleManifest = {**self.manifest, "products": products}
        self.assertEqual(bundle.check_choices(manifest, shown), listed)
        for change in ({"choiceIsSelected": 0}, {"choiceIsVisible": False}, {"choiceIsEnabled": False}):
            with self.subTest(change=change):
                data = plistlib.loads(shown)
                data[0]["childItems"][1].update(change)
                with self.assertRaises(ValueError):
                    bundle.check_choices(manifest, plistlib.dumps(data))
        with self.assertRaises(ValueError):
            bundle.check_choices({**manifest, "products": manifest["products"][::-1]}, shown)

    def test_welcome_panel_names_the_bundle_and_every_plug_in(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            (directory / "distribution.xml").write_text(bundle.distribution(self.manifest))
            path = directory / "bundle.json"
            path.write_text(json.dumps(self.manifest))
            subprocess.run([sys.executable, str(HERE / "macos-welcome.py"), tmp, "--bundle", str(path)], check=True)
            root = ET.parse(directory / "distribution.xml").getroot()
            self.assertEqual(root.findtext("title"), f"All Plugins {release.EDITION} · {release.STUDIO['publisher']}")
            welcome_el = root.find("welcome")
            assert welcome_el is not None
            self.assertEqual(welcome_el.get("file"), "welcome.html")
            self.assertEqual(
                len(root.findall("choice")),
                sum(1 + len(release.mac_format_groups(item["plugins"])) for item in self.manifest["products"]),
            )
            html = (directory / "resources/welcome.html").read_text()
            self.assertIn(self.manifest["version"], html)
            for item in self.manifest["products"]:
                self.assertIn(f"{item['name']} {item['version']}", html)
            self.assertTrue((directory / "resources/welcome.png").read_bytes())

    def test_product_welcome_panel_is_unchanged(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            (directory / "distribution.xml").write_text(
                '<?xml version="1.0"?><installer-gui-script minSpecVersion="1"/>'
            )
            subprocess.run([sys.executable, str(HERE / "macos-welcome.py"), tmp, INCLUDED[0]], check=True)
            item = release.product(INCLUDED[0])
            html = (directory / "resources/welcome.html").read_text()
            self.assertIn(f"<h2>{item['name']}</h2><p>Version {item['version']} · {item['license']}</p>", html)
            self.assertIn("Install the Audio Unit, VST3 and CLAP plug-ins and the standalone app.", html)
            self.assertEqual(
                ET.parse(directory / "distribution.xml").getroot().findtext("title"),
                f"{item['name']} · {release.STUDIO['publisher']}",
            )


class WindowsInstallerTests(Planned):
    def test_one_section_per_plug_in_installs_through_the_shared_macro(self):
        script = bundle.nsis(self.manifest)
        sections = re.findall(r'(?m)^Section "([^"]+)" (\S+)$', script)
        self.assertEqual([name for name, _ in sections], [p["name"] for p in self.manifest["products"]])
        self.assertEqual(len({section for _, section in sections}), len(INCLUDED))
        for item in self.manifest["products"]:
            self.assertIn(f'!insertmacro InstallProduct "{item["slug"]}" "{item["name"]}" "{item["version"]}"', script)
            self.assertIn(f'!insertmacro RemoveProduct "{item["slug"]}" "{item["name"]}"', script)
            self.assertIn(f'",{item["slug"]},"', script)
            # A CLAP only where the release built one.
            for plugin in item["plugins"]:
                clap = "CLAP" in plugin["formats"]
                self.assertEqual(clap, item["slug"] in self.with_clap)
                for line in (
                    f'!insertmacro InstallClap "{item["slug"]}" "{plugin["name"]}"',
                    f'!insertmacro RemoveClap "{plugin["name"]}"',
                ):
                    self.assertEqual(script.count(line), int(clap), line)
        self.assertTrue(self.with_clap)
        self.assertNotRegex(script, r"(?m)^Section /o")

    def test_every_section_is_counted_offered_on_the_command_line_and_described(self):
        script = bundle.nsis(self.manifest)
        for _, section in re.findall(r'(?m)^Section "([^"]+)" (\S+)$', script):
            for use in (
                f"!insertmacro UnselectSection ${{{section}}}",
                f"${{SectionIsSelected}} ${{{section}}}",
                f"!insertmacro MUI_DESCRIPTION_TEXT ${{{section}}}",
                f"!insertmacro KeepNewer ${{{section}}} ",
            ):
                self.assertEqual(script.count(use), 1, use)
        for block in (
            "Function SelectFromCommandLine",
            "Function CountChosen",
            "Function KeepNewerInstalled",
            "Function un.RemoveFolder",
        ):
            self.assertEqual(script.count(block), 1)
        self.assertEqual(script.count("FunctionEnd"), 4)
        self.assertEqual(script.count("SectionEnd"), len(INCLUDED))

    def test_a_plug_in_installed_in_a_newer_version_is_never_replaced(self):
        # Rerunning an older bundle after a plug-in's own, newer installer must not put the older one back.
        todo = (
            "The Windows All Plugins installer must never replace a newer installed plug-in with an older one: "
            "bundle.py nsis gives every section an `!insertmacro KeepNewer ${SEC_...} slug name version` line in "
            "Function KeepNewerInstalled, which windows-bundle.nsi's .onInit calls after SelectFromCommandLine "
            "and before counting the plug-ins left to install, and its KeepNewer macro compares the installed "
            "DisplayVersion with ${VersionCompare} and unticks and locks (SF_RO) the section when it is newer"
        )
        script = bundle.nsis(self.manifest)
        guard = script[script.index("Function KeepNewerInstalled") :]
        guard = guard[: guard.index("FunctionEnd")]
        self.assertIn("SetRegView 64", guard, todo)
        for item in self.manifest["products"]:
            line = (
                f'!insertmacro KeepNewer ${{{bundle._section(item["slug"])}}} "{item["slug"]}" "{item["name"]}" '
                f'"{item["version"]}"'
            )
            self.assertIn(line, guard, todo)
        nsi = (HERE / "windows-bundle.nsi").read_text(encoding="utf-8-sig")
        macro = nsi[nsi.index("!macro KeepNewer _SECTION _SLUG _NAME _VERSION") :]
        macro = macro[: macro.index("!macroend")]
        self.assertLess(nsi.index("!macro KeepNewer "), nsi.index('!include "$%BUNDLE_SECTIONS%"'), todo)
        self.assertIn('!include "WordFunc.nsh"', nsi, todo)
        for use in (
            r'ReadRegStr $R0 HKLM "${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}" "DisplayVersion"',
            '${VersionCompare} $R0 "${_VERSION}" $R1',
            "${If} $R1 == 1",
            "!insertmacro UnselectSection ${_SECTION}",
            "!insertmacro SetSectionFlag ${_SECTION} ${SF_RO}",
        ):
            self.assertIn(use, macro, todo)
        on_init = nsi[nsi.index("Function .onInit") :]
        on_init = on_init[: on_init.index("FunctionEnd")]
        calls = re.findall(r"(?m)^\s*Call (\S+)", on_init)
        self.assertIn("KeepNewerInstalled", calls, todo)
        keep = calls.index("KeepNewerInstalled")
        self.assertLess(calls.index("SelectFromCommandLine"), keep, todo)
        self.assertEqual(calls[keep + 1 :], ["CountChosen"], todo)
        test = (HERE / "windows-bundle-test.ps1").read_text()
        self.assertIn(
            "Set-ItemProperty -LiteralPath $installed.Key -Name DisplayVersion -Value $newer",
            test,
            "windows-bundle-test.ps1 checks that a rerun leaves a plug-in registered as newer alone",
        )

    def test_a_former_slugs_entry_goes_only_when_it_points_at_this_folder(self):
        # Subprint 2.3.0 was released as `lineage` into Human Being Audio\\Subprint; Shearline went into its own folder.
        slug, name, version = (self.manifest["products"][0][key] for key in ("slug", "name", "version"))
        former = {slug: [{"slug": "old-name", "name": name}]}
        key = f'"{release.UNINSTALL_KEY}old-name"'
        with mock.patch.object(release.catalog, "former", return_value=former):
            script = bundle.nsis(self.manifest)
            product = release.nsis(slug, release.plugins(release.product(slug))[0], None)
        for text, folder in ((script, f"$INSTDIR\\{name}"), (script, "$INSTDIR"), (product, "$INSTDIR")):
            self.assertIn(
                f'  ReadRegStr $R0 HKLM {key} "UninstallString"\n'
                f"  ${{If}} $R0 == '\"{folder}\\Uninstall.exe\"'\n"
                f"    DeleteRegKey HKLM {key}\n"
                "  ${EndIf}\n",
                text,
            )
        self.assertIn(
            f'!insertmacro KeepNewerFormer ${{{bundle._section(slug)}}} "old-name" "{name}" "{version}"', script
        )
        self.assertNotIn("old-name", bundle.nsis(self.manifest))
        nsi = (HERE / "windows.nsi").read_text(encoding="utf-8-sig")
        install, uninstall = nsi.split('Section "Uninstall"')
        for section in (install, uninstall):
            self.assertIn("!insertmacro DropFormerEntries", section)
        bundled = (HERE / "windows-bundle.nsi").read_text(encoding="utf-8-sig")
        guard = bundled[bundled.index("!macro KeepNewerFormer _SECTION _SLUG _NAME _VERSION") :]
        self.assertIn('${If} $R2 == "${_NAME}"', guard[: guard.index("!macroend")])

    def test_strings_are_escaped_for_nsis(self):
        self.assertEqual(release.nsis_string('A "$" B'), '"A $\\"$$$\\" B"')

    def test_nsi_includes_the_generated_sections_and_defines_their_macros(self):
        nsi = (HERE / "windows-bundle.nsi").read_text(encoding="utf-8-sig")
        self.assertIn('!include "$%BUNDLE_SECTIONS%"', nsi)
        self.assertLess(nsi.index("!macro InstallProduct"), nsi.index('!include "$%BUNDLE_SECTIONS%"'))
        self.assertLess(nsi.index("!macro RemoveProduct"), nsi.index('!include "$%BUNDLE_SECTIONS%"'))
        for macro in ("!macro InstallClap _SLUG _NAME", "!macro RemoveClap _NAME"):
            self.assertLess(nsi.index(macro), nsi.index('!include "$%BUNDLE_SECTIONS%"'))
        install_clap = nsi[nsi.index("!macro InstallClap _SLUG _NAME") :]
        self.assertIn(
            r'File "$%PAYLOADS%\${_SLUG}\CLAP\${_NAME}.clap"', install_clap[: install_clap.index("!macroend")]
        )
        self.assertIn("!insertmacro MUI_PAGE_COMPONENTS", nsi)
        self.assertIn('UninstallCaption "$UninstProduct · ${PUBLISHER}"', nsi)
        self.assertIn('${un.GetFileName} "$INSTDIR" $UninstProduct', nsi)
        self.assertIn("$%BUNDLE_PLUGIN_FOLDERS%", nsi)
        self.assertIn('MUI_UNCONFIRMPAGE_TEXT_TOP "Remove $UninstProduct', nsi)
        # The same install places and uninstall entry as each product's own installer.
        product = (HERE / "windows.nsi").read_text(encoding="utf-8-sig")
        self.assertIn(r"Software\Microsoft\Windows\CurrentVersion\Uninstall\HumanBeingAudio-$%PRODUCT%", product)
        self.assertIn(r'"${UNINSTALL_ROOT}\HumanBeingAudio-${_SLUG}"', nsi)
        self.assertIn(r'InstallDir "$PROGRAMFILES64\$%PUBLISHER%\${NAME}"', product)
        self.assertIn(r'InstallDir "$PROGRAMFILES64\${PUBLISHER}"', nsi)
        for key in (
            "URLInfoAbout",
            "DisplayIcon",
            "DisplayName",
            "DisplayVersion",
            "Publisher",
            "UninstallString",
            "QuietUninstallString",
            "NoModify",
            "NoRepair",
        ):
            self.assertIn(f'"{key}"', nsi)

    def test_both_installers_run_silently_and_leave_no_empty_publisher_folder(self):
        for name, publisher in (("windows.nsi", "$%PUBLISHER%"), ("windows-bundle.nsi", "${PUBLISHER}")):
            nsi = (HERE / name).read_text(encoding="utf-8-sig")
            with self.subTest(installer=name):
                # .onInit runs in a silent install (/S) too, which must not wait on a dialog.
                on_init = nsi[nsi.index("Function .onInit") :]
                on_init = on_init[: on_init.index("FunctionEnd")]
                boxes = [line for line in on_init.splitlines() if line.strip().startswith("MessageBox")]
                self.assertTrue(boxes)
                for line in boxes:
                    self.assertIn(" /SD ", line)
                # Removing the last plug-in removes the empty Program Files\Human Being Audio.
                self.assertIn(f'RMDir "$PROGRAMFILES64\\{publisher}"', nsi)

    def test_sections_file_is_written_with_a_byte_order_mark(self):
        path = Path(self.tmp.name) / "sections.nsh"
        manifest = Path(self.tmp.name) / "bundle.json"
        manifest.write_text(json.dumps(self.manifest))
        subprocess.run([sys.executable, str(HERE / "bundle.py"), "nsis", str(manifest), str(path)], check=True)
        self.assertTrue(path.read_bytes().startswith(b"\xef\xbb\xbf"))

    def test_sign_list_names_each_standalone_vst3_and_clap_binary(self):
        files = bundle.sign_list(self.manifest, "D:\\a\\_temp\\payloads")
        self.assertEqual(
            len(files),
            sum(
                1 + len(item["plugins"]) * (2 if item["slug"] in self.with_clap else 1)
                for item in self.manifest["products"]
            ),
        )
        clap = self.manifest["products"][0]
        self.assertIn(clap["slug"], self.with_clap)
        self.assertIn(f"D:\\a\\_temp\\payloads\\{clap['slug']}\\CLAP\\{clap['name']}.clap", files)
        name, slug = self.manifest["products"][0]["name"], INCLUDED[0]
        self.assertEqual(
            files[:2],
            [
                f"D:\\a\\_temp\\payloads\\{slug}\\Standalone\\{name}.exe",
                f"D:\\a\\_temp\\payloads\\{slug}\\VST3\\{name}.vst3\\Contents\\x86_64-win\\{name}.vst3",
            ],
        )

    def test_sign_list_prints_lf_lines_even_where_text_mode_writes_crlf(self):
        manifest = Path(self.tmp.name) / "bundle.json"
        manifest.write_text(json.dumps(self.manifest))
        raw = io.BytesIO()
        windows_stdout = io.TextIOWrapper(raw, encoding="utf-8", newline="\r\n")
        argv = ["bundle.py", "sign-list", str(manifest), "D:\\a\\_temp\\payloads"]
        with mock.patch.object(sys, "argv", argv), mock.patch.object(sys, "stdout", windows_stdout):
            bundle.main()
        windows_stdout.flush()
        printed = raw.getvalue()
        self.assertNotIn(b"\r", printed)
        self.assertEqual(printed.decode().splitlines(), bundle.sign_list(self.manifest, "D:\\a\\_temp\\payloads"))


class CurrentTests(Planned):
    """The nightly run delivers only when the newest delivered bundle is behind a paid release."""

    def delivered(self, *entries):
        return [
            dict(tag_name=f"{bundle.ARCHIVE_TAG}-{edition}/v{version}", draft=False, prerelease=False, assets=assets)
            for edition, version, assets in entries
        ]

    def test_the_newest_archived_bundle_of_the_edition_is_the_delivered_one(self):
        year = release.EDITION
        archived = [
            *self.delivered(
                (year, "2026.12.9", ["bundle.json"]),
                (year, "2026.12.10", ["x.pkg"]),
                (year + 1, "2027.1.1", ["bundle.json"]),
            ),
            published(INCLUDED[0], "9.0.0"),
        ]
        self.assertEqual(bundle.delivered(archived), (f"{bundle.ARCHIVE_TAG}-{year}/v2026.12.10", "2026.12.10", False))
        next_edition = bundle.delivered(archived, year + 1)
        assert next_edition is not None
        self.assertEqual(next_edition[1:], ("2027.1.1", True))
        self.assertIsNone(bundle.delivered([published(INCLUDED[0], "1.0.0")]))
        self.assertTrue(f"{bundle.ARCHIVE_TAG}-{year}/v2026.12.10".startswith("all-plugins-"))

    def test_a_bundle_holding_every_newest_release_stays(self):
        due, _, reason = bundle.stale(self.releases, "2026.12.3", "2026.12.2", self.manifest, ["2026.12.2"])
        self.assertFalse(due)
        self.assertIn("newest release", reason)

    def test_a_newer_release_delivers_a_bundle_and_names_what_changed(self):
        slug, name = INCLUDED[1], release.PRODUCTS[INCLUDED[1]]["name"]
        releases = [*self.releases, published(slug, "9.1.1")]
        due, version, reason = bundle.stale(releases, "2026.12.3", "2026.12.2", self.manifest, ["2026.12.2"])
        self.assertTrue(due)
        self.assertEqual(version, "2026.12.3")
        self.assertIn(f"{name} 9.1.0 is now 9.1.1", reason)
        due, _, reason = bundle.stale(releases[1:], "2026.12.3", "2026.12.2", self.manifest, allow_unreleased=True)
        self.assertTrue(due)
        self.assertIn(f"{release.PRODUCTS[INCLUDED[0]]['name']} has no published release now", reason)

    def test_a_renamed_product_holds_the_bundle_until_its_release_under_the_new_slug(self):
        # Bundle run 51080746498 delivered All Plugins 2027 2026.12.29 without the four paid plug-ins
        # whose slugs had changed since their releases.
        slug, name = INCLUDED[0], release.PRODUCTS[INCLUDED[0]]["name"]
        former = {slug: [{"slug": "old-name", "name": "Old Name"}]}
        before = [published("old-name", "9.0.0"), *self.releases[1:], published(INCLUDED[1], "9.1.1")]
        with mock.patch.object(release.catalog, "former", return_value=former):
            due, _, reason = bundle.stale(
                before, "2026.12.3", "2026.12.2", self.manifest, ["2026.12.2"], allow_unreleased=True
            )
            self.assertFalse(due, reason)
            self.assertIn(f"{name} (old-name/v9.0.0)", reason)
            with self.assertRaisesRegex(ValueError, "old-name/v9.0.0"):
                bundle.latest(before, allow_unreleased=True)
            due, _, reason = bundle.stale(
                [*before, published(slug, "9.0.1")], "2026.12.3", "2026.12.2", self.manifest, ["2026.12.2"]
            )
            self.assertTrue(due)
            self.assertIn(f"{name} 9.0.0 is now 9.0.1", reason)

    def test_a_bundle_archived_but_missing_from_the_store_is_delivered_again(self):
        # The deliver job archives before it uploads, so a failed upload leaves an archive ahead of the store.
        due, _, reason = bundle.stale(self.releases, "2026.12.3", "2026.12.2", self.manifest, ["2026.12.1"])
        self.assertTrue(due)
        self.assertIn("2026.12.2 is archived but not in the store", reason)

    def test_without_a_record_it_delivers(self):
        self.assertEqual(bundle.stale(self.releases, "2026.12.3")[:2], (True, "2026.12.3"))
        self.assertTrue(bundle.stale(self.releases, "2026.12.3", "2026.12.2")[0])
        self.assertEqual(bundle.stale(self.releases, "2026.12.3", taken=["2026.12.3"])[:2], (True, "2026.12.4"))

    def test_a_change_is_delivered_the_same_night_under_the_next_free_version(self):
        # A taken day's version once made the nightly wait for the next date, and a hand-started delivery
        # under a later date made it wait again: a paid release sat out of the bundle for days.
        releases = [*self.releases, published(INCLUDED[0], "9.0.1")]
        for delivered_version, taken, expected in (
            ("2026.12.2", (), "2026.12.3"),
            ("2026.12.1", ["2026.12.2"], "2026.12.3"),
            ("2026.12.3", ["2026.12.3"], "2026.12.4"),
        ):
            with self.subTest(delivered=delivered_version, taken=taken):
                due, version, reason = bundle.stale(releases, "2026.12.2", delivered_version, self.manifest, taken)
                self.assertTrue(due)
                self.assertEqual(version, expected)
                self.assertIn(f"delivering {bundle.title(release.EDITION)} {expected}", reason)

    def test_the_free_version_is_the_days_date_or_the_day_after_the_newest(self):
        for today, taken, expected in (
            ("2026.12.6", [], "2026.12.6"),
            ("2026.12.6", ["2026.12.5"], "2026.12.6"),
            ("2026.12.6", ["2026.12.6"], "2026.12.7"),
            ("2026.12.6", ["2026.12.2", "2026.12.7"], "2026.12.8"),
            ("2026.12.31", ["2026.12.31"], "2027.1.1"),
            ("2027.2.28", ["2027.2.28"], "2027.3.1"),
            ("2026.12.6", ["2026.12.40"], "2026.12.41"),
        ):
            with self.subTest(today=today, taken=taken):
                self.assertEqual(bundle.free_version(today, taken), expected)

    def test_stale_prints_a_tab_separated_verdict_for_the_workflow(self):
        folder = Path(self.tmp.name)
        (folder / "releases.json").write_text(json.dumps(self.releases))
        (folder / "bundle.json").write_text(json.dumps(self.manifest))
        (folder / "taken").write_text("2026.12.1\n2026.12.2\n")
        printed = subprocess.run(
            [
                sys.executable,
                str(HERE / "bundle.py"),
                "stale",
                "--releases",
                str(folder / "releases.json"),
                "--version",
                "2026.12.3",
                "--delivered-version",
                "2026.12.2",
                "--delivered",
                str(folder / "bundle.json"),
                "--taken",
                str(folder / "taken"),
            ],
            check=True,
            capture_output=True,
            text=True,
        ).stdout
        verdict, version, reason = printed.rstrip("\n").split("\t")
        self.assertEqual(verdict, "false")
        self.assertEqual(version, "2026.12.3")
        self.assertIn("newest release", reason)

    def test_the_read_me_note_names_the_bundle_and_every_plug_in_version(self):
        template = (release.ROOT / f"factory/release/notes/edition-{release.EDITION}").glob("*.txt")
        text = next(template).read_text(encoding="utf-8")
        note = bundle.note(self.manifest, text)
        self.assertTrue(note.startswith(text.rstrip()))
        self.assertIn(f"{self.manifest['name']} installers, 2026.12.2", note)
        for item in self.manifest["products"]:
            self.assertIn(f"  {item['name']} {item['version']}\n", note)


class LinuxArchiveTests(Planned):
    def test_install_text_lists_each_plug_in_with_its_source(self):
        text = bundle.install_txt(self.manifest)
        self.assertIn(f"All Plugins {release.EDITION} 2026.12.2", text)
        self.assertIn("run ./install.sh in this directory", text)
        self.assertIn("./install.sh --uninstall", text)
        self.assertIn("~/.vst3/", text)
        self.assertIn("~/.clap/", text)
        self.assertEqual(
            bundle.install_list(self.manifest).splitlines(),
            [f"{p['name']}\t{p['name']}\t{p['version']}" for p in self.manifest["products"]],
        )
        older: bundle.BundleManifest = {
            **self.manifest,
            "products": [p for p in self.manifest["products"] if p["slug"] not in self.with_clap],
        }
        self.assertNotIn("CLAP", bundle.install_txt(older), "a bundle of releases from before CLAP holds none")
        for item in self.manifest["products"]:
            self.assertIn(
                f"{item['name']} {item['version']}  {release.STUDIO['repository']}/tree/{SHA}/products/{item['slug']}",
                text,
            )


class VerifyVersionTests(unittest.TestCase):
    def test_an_expected_version_replaces_the_catalogues(self):
        slug = INCLUDED[0]
        config = release.product(slug)
        processor, controller = verify_product.class_ids(slug)
        publisher = release.STUDIO["publisher"]
        info = {
            "Name": config["name"],
            "Version": "0.0.1",
            "Factory Info": {"Vendor": publisher, "URL": release.STUDIO["website"]},
            "Classes": [
                {"Category": "Audio Module Class", "CID": processor, "Vendor": publisher, "Name": config["name"]},
                {
                    "Category": "Component Controller Class",
                    "CID": controller,
                    "Vendor": publisher,
                    "Name": config["name"],
                },
            ],
        }
        with tempfile.TemporaryDirectory() as tmp:
            plugin = Path(tmp) / f"{config['name']}.vst3"
            (plugin / "Contents/Resources").mkdir(parents=True)
            (plugin / "Contents/Resources/moduleinfo.json").write_text(json.dumps(info))
            with contextlib.redirect_stdout(io.StringIO()):
                verify_product.verify(slug, plugin, "0.0.1")
            with self.assertRaises(ValueError):
                verify_product.verify(slug, plugin, "0.0.2")


def steps(workflow, job):
    """The step blocks of one job, keyed by name (or by `uses` plus position for unnamed ones)."""
    text = (release.ROOT / ".github/workflows" / workflow).read_text()
    body_match = re.search(rf"(?ms)^  {job}:\n(.*?)(?=^  [a-z][\w-]*:\n|\Z)", text)
    assert body_match is not None
    body = body_match[1]
    blocks = re.split(r"(?m)^      - ", re.split(r"(?m)^    steps:(?: &[\w-]+)?\n", body, maxsplit=1)[1])[1:]
    keyed = {}
    for block in blocks:
        name = re.match(r"name: (.+)", block)
        key = (
            name[1] if name else block.splitlines()[0] + f" #{sum(k.startswith(block.splitlines()[0]) for k in keyed)}"
        )
        keyed[key] = block.rstrip().replace("inputs.product", "matrix.product.slug")
    return keyed


class WorkflowTests(unittest.TestCase):
    def test_another_start_keeps_the_waiting_release_or_bundle(self):
        for name, group in (("release.yml", "studio-release-${{ inputs.product }}"), ("bundle.yml", "studio-bundle")):
            with self.subTest(workflow=name):
                text = (release.ROOT / ".github/workflows" / name).read_text()
                block = re.search(r"(?m)^concurrency:\n((?:  .*\n)+)", text)
                assert block is not None, "The whole workflow must queue before its jobs start"
                lines = block[1].splitlines()
                self.assertIn(f"  group: {group}", lines)
                self.assertIn("  queue: max", lines, "Keep waiting runs when a third request arrives")

    def test_bundle_builds_each_product_with_the_release_build_steps(self):
        release_steps, payload_steps = steps("release.yml", "package"), steps("bundle.yml", "payload")
        shared = [key for key in release_steps if key in payload_steps]
        for expected in (
            "Identify the universal macOS compiler cache",
            "Export release environment",
            "Install Linux dependencies",
            "Build Release and run the native tests",
            "Build Release and run the native Windows tests",
        ):
            self.assertIn(expected, shared)
        self.assertEqual(sum(key.startswith("uses: actions/cache@") for key in shared), 4)
        for workflow, job in (("bundle.yml", payload_steps), ("release.yml", release_steps)):
            checkout = next(body for key, body in job.items() if key.startswith("uses: actions/checkout@"))
            with self.subTest(workflow=workflow):
                self.assertIn(
                    "sparse-checkout: |\n            /*\n            !/web/public/\n"
                    "          sparse-checkout-cone-mode: false",
                    checkout,
                    "Leave only web/public out of this checkout: the whole tree takes a macOS runner over a minute "
                    "more, and release.py manual reads the rest of web/",
                )
        # The payload checks out each product's release tag and asks that tag's own script for its Windows toolchain
        # pins, which a tag cut before the script printed them names only in its download file names.
        self.assertIn("id: pins #0", shared)
        # Each tag passed its tests when it was released, so the bundle runs a test that fails once more, and says so.
        tests = "Build Release and run the native tests"
        again = re.search(r'(?ms)^          if ! "\$\{tests\[@\]\}"; then\n.*?^          fi$', payload_steps[tests])
        self.assertIsNotNone(again, "the bundle runs a failed test once more")
        assert again is not None
        self.assertIn("::warning title=bundle tests::", again[0])
        self.assertIn('"${tests[@]}" --rerun-failed', again[0])
        self.assertIn("[[ -s $log ]] || exit 1", again[0], "with no failed test listed, ctest itself failed")
        payload_steps[tests] = "\n".join(
            line
            for line in payload_steps[tests].replace(again[0], '          "${tests[@]}"').splitlines()
            if not line.lstrip().startswith("#")
        )
        # The one other difference: a payload job skips its build when the payload is kept (test_payloads.py).
        kept = "steps.kept.outputs.same != 'true'"
        for key in shared:
            if not key.startswith("uses: actions/checkout@") and key != "id: pins #0":
                built = payload_steps[key].replace(f"\n        if: {kept}\n", "\n").replace(f"if: {kept} && ", "if: ")
                self.assertEqual(built, release_steps[key], key)

    def test_universal_macos_ccache_key_hashes_the_macos_visage_patch(self):
        # The cache never re-saves under a key it matched, so a patch the key ignores would leave
        # the files it touches recompiling on every release build.
        for name in ("release.yml", "bundle.yml"):
            text = (release.ROOT / ".github/workflows" / name).read_text()
            (key,) = re.findall(r"(?m)^\s+key: ccache-universal-release-.*$", text)
            with self.subTest(workflow=name):
                self.assertIn("'cmake/patches/macos/**'", key)

    def test_bundle_runs_on_main_by_dispatch_and_delivers_only_to_the_bundle_benefit(self):
        text = (release.ROOT / ".github/workflows/bundle.yml").read_text()
        trigger_match = re.search(r"(?ms)^on:\n(.*?)^\S", text)
        assert trigger_match is not None
        trigger = trigger_match[1]
        self.assertEqual(re.findall(r"(?m)^  (\w+):", trigger), ["schedule", "workflow_dispatch"])
        self.assertIn('test "$GITHUB_REF" = refs/heads/main', text)
        self.assertIn("store.py deliver-bundle", text)
        self.assertNotRegex(text, r"store\.py deliver [\"$a-z]")
        self.assertNotIn("upload-artifact", text)
        self.assertNotIn("--draft=false", text)
        for job in ("macos", "windows", "deliver"):
            self.assertRegex(text, rf"(?ms)^  {job}:\n(?:(?!^  \w).)*?environment: release")

    def test_a_paid_release_reaches_the_bundle_without_anyone_starting_it(self):
        todo = (
            "A paid release must reach the All Plugins installer by itself: bundle.yml runs on a schedule, its "
            "`current` job compares the newest paid releases with the newest delivered bundle "
            "(delivered-bundle.sh, store.py bundle-versions, bundle.py stale), `plan` runs only when that says "
            "stale, and `deliver` runs on the schedule as well as on -f deliver=true"
        )
        text = (release.ROOT / ".github/workflows/bundle.yml").read_text()
        self.assertRegex(text, r"(?m)^  schedule:\n    - cron: '[^']+'$", todo)
        jobs = {
            match[1]: match[2]
            for match in re.finditer(r"(?ms)^  ([\w-]+):\n(.*?)(?=^  [\w-]+:\n|\Z)", text[text.index("\njobs:\n") :])
        }
        current = jobs["current"]
        self.assertNotRegex(
            current,
            r"(?m)^    if:",
            "A skipped `current` job would skip every build job "
            "downstream of it on a dispatch: let it run, and decide in its steps",
        )
        # Queue watch dispatches the nightly run (nightly=true) when GitHub's timer runs late.
        nightly = "(github.event_name == 'schedule' || inputs.nightly)"
        self.assertIn(f"if: {nightly}", current, todo)
        self.assertIn("if: github.event_name != 'schedule' && !inputs.nightly", current, todo)
        self.assertIn('echo "stale=true" >> "$GITHUB_OUTPUT"', current, todo)
        for use in (
            "bash factory/release/delivered-bundle.sh",
            "python3 factory/release/store.py bundle-versions",
            "python3 factory/release/bundle.py stale",
            'echo "stale=$stale" >> "$GITHUB_OUTPUT"',
        ):
            self.assertIn(use, current, todo)
        self.assertIn("needs: current", jobs["plan"], todo)
        self.assertIn("if: needs.current.outputs.stale == 'true'", jobs["plan"], todo)
        self.assertIn("needs.current.outputs.version", jobs["plan"], todo)
        self.assertIn(f"if: {nightly} || inputs.deliver", jobs["deliver"], todo)
        for name in ("macos", "windows", "linux", "payload", "payload-macos"):
            self.assertNotRegex(jobs[name], r"(?m)^    if:", todo)

    def test_a_bundle_leaves_macos_runners_to_the_merge_queue(self):
        text = (release.ROOT / ".github/workflows/bundle.yml").read_text()
        jobs = dict(re.findall(r"(?ms)^  ([a-z][\w-]*):\n(.*?)(?=^  [a-z#]|\Z)", text.split("\njobs:\n", 1)[1]))
        payload, macos = jobs["payload"], jobs["payload-macos"]
        todo = (
            "The account has five macOS runners and the merge queue builds on them too: build the bundle's macOS "
            "payloads in payload-macos, at most three at once, with the payload job's own steps"
        )
        self.assertIn("        os: [windows-2025-vs2026, ubuntu-26.04]\n", payload, todo)
        self.assertIn("        os: [macos-26]\n", macos, todo)
        self.assertRegex(macos, r"(?m)^      max-parallel: [1-3]$", todo)
        for key in ("env", "steps"):
            self.assertRegex(payload, rf"(?m)^    {key}: &payload-{key}$", todo)
            self.assertRegex(macos, rf"(?m)^    {key}: \*payload-{key}$", todo)
        for key in ("name", "needs", "runs-on", "timeout-minutes", "permissions", "defaults"):
            block = re.compile(rf"(?m)^    {key}:.*\n(?:      .*\n)*")
            ours, theirs = block.search(payload), block.search(macos)
            assert ours is not None and theirs is not None
            self.assertEqual(ours[0], theirs[0], todo)
        for installer, built in (("macos", "payload-macos"), ("windows", "payload"), ("linux", "payload")):
            self.assertIn(f"    needs: [plan, {built}]\n", jobs[installer], f"{installer} packs what {built} staged")

    def test_a_failed_run_keeps_its_staging_draft_for_a_rerun_and_a_later_run_deletes_it(self):
        text = (release.ROOT / ".github/workflows/bundle.yml").read_text()
        sweep = re.search(r"(?ms)^  sweep:\n(.*?)(?=^  [\w-]+:\n)", text)
        self.assertIsNotNone(sweep, "bundle.yml has a sweep job that deletes the staging drafts runs left behind")
        assert sweep is not None
        job = sweep[1]
        self.assertNotRegex(job, r"(?m)^    (?:needs|if):", "the sweep runs on every run, whatever the others do")
        self.assertIn('startswith("bundle-staging/")', job)
        self.assertIn('select(.status == "completed")', job, "a running run's draft is still in use")
        self.assertIn("date -u -d '3 days ago'", job)
        self.assertIn("date -u -d '7 days ago'", job, "a deleted run's draft is swept by its own age")
        self.assertIn("createdAt", job)
        self.assertIn("actions: read", job)
        self.assertIn("contents: write", job)
        # Only delivery deletes the run's own draft: a failed run keeps it, so `gh run rerun --failed` can deliver.
        self.assertEqual(text.count('gh release delete "$STAGING"'), 1)

    def test_each_delivery_lists_the_bundles_plug_in_versions_in_the_editions_note(self):
        todo = (
            "The bundle's installers carry only its version in their names, so bundle.yml's deliver job (and "
            "note.yml for an edition-<year> note) writes the edition's read-me note with bundle.py note and "
            "publishes it with store.py note"
        )
        deliver = steps("bundle.yml", "deliver")
        names = list(deliver)
        step = deliver["List the bundle's plug-ins in the edition's read-me note"]
        self.assertEqual(names[-1], "List the bundle's plug-ins in the edition's read-me note", todo)
        self.assertLess(
            names.index("Deliver to the edition's store benefit"), names.index("Delete the private staging draft")
        )
        for use in (
            "python3 factory/release/bundle.py note",
            'python3 factory/release/store.py note "edition-$BUNDLE_EDITION"',
        ):
            self.assertIn(use, step, todo)
        note = steps("note.yml", "replace")["Replace the benefit's read-me note"]
        for use in (
            "bash factory/release/delivered-bundle.sh",
            "python3 factory/release/bundle.py note",
            "INSTALLER_ARCHIVE_TOKEN: ${{ secrets.INSTALLER_ARCHIVE_TOKEN }}",
        ):
            self.assertIn(use, note, todo)


class BundleCliAndValidationTests(Planned):
    def _good_choices_plist(self):
        return [
            {
                "choiceIdentifier": item["slug"],
                "choiceIsVisible": True,
                "choiceIsEnabled": True,
                "choiceIsSelected": 1,
                "childItems": [
                    {
                        "choiceIdentifier": f"{item['slug']}-{component}",
                        "choiceIsVisible": True,
                        "choiceIsEnabled": True,
                        "choiceIsSelected": 1,
                    }
                    for component, _, _, _ in release.mac_format_groups(item["plugins"])
                ],
            }
            for item in self.manifest["products"]
        ]

    def test_field_and_check_choices_reject_bad_keys_and_installer_choices(self):
        with self.assertRaises(KeyError):
            bundle.field(self.manifest, "files.nonexistent")
        self.assertEqual(bundle.field(self.manifest, "files.macos"), self.manifest["files"]["macos"])

        good_plist = self._good_choices_plist()
        self.assertEqual(
            bundle.check_choices(self.manifest, plistlib.dumps(good_plist)),
            [item["slug"] for item in self.manifest["products"]],
        )

        disabled = [{**good_plist[0], "choiceIsSelected": 0}, *good_plist[1:]]
        with self.assertRaisesRegex(ValueError, "not an enabled, preselected choice"):
            bundle.check_choices(self.manifest, plistlib.dumps(disabled))

        wrong_children = [{**good_plist[0], "childItems": []}, *good_plist[1:]]
        with self.assertRaisesRegex(ValueError, "shows formats"):
            bundle.check_choices(self.manifest, plistlib.dumps(wrong_children))

        disabled_child = [
            {
                **good_plist[0],
                "childItems": [
                    {**good_plist[0]["childItems"][0], "choiceIsSelected": 0},
                    *good_plist[0]["childItems"][1:],
                ],
            },
            *good_plist[1:],
        ]
        with self.assertRaisesRegex(ValueError, "not an enabled, preselected choice"):
            bundle.check_choices(self.manifest, plistlib.dumps(disabled_child))

    def test_bundle_main_dispatches_subcommands_and_exits_on_value_error(self):
        work = Path(self.tmp.name)
        releases_file = work / "releases.json"
        releases_file.write_text(json.dumps(self.releases), encoding="utf-8")
        manifest_file = work / "bundle.json"
        manifest_file.write_text(json.dumps(self.manifest), encoding="utf-8")
        choices_file = work / "choices.plist"
        choices_file.write_bytes(plistlib.dumps(self._good_choices_plist()))

        def invoke(*argv: str, env_overrides: dict[str, str] | None = None) -> tuple[str, str]:
            out, err = io.StringIO(), io.StringIO()
            with (
                mock.patch.object(sys, "argv", ["bundle.py", *argv]),
                mock.patch.dict(os.environ, env_overrides or {}, clear=False),
                contextlib.redirect_stdout(out),
                contextlib.redirect_stderr(err),
            ):
                bundle.main()
            return out.getvalue(), err.getvalue()

        out, _ = invoke("latest", "--releases", str(releases_file))
        self.assertIn(INCLUDED[0], out)
        out, _ = invoke(
            "plan", "--releases", str(releases_file), "--records", str(self.records), "--version", "2026.12.2"
        )
        self.assertEqual(json.loads(out)["version"], "2026.12.2")
        out, _ = invoke("stale", "--releases", str(releases_file), "--version", "2026.12.3")
        self.assertTrue(out.startswith("true\t2026.12.3\t"))
        env_out = work / "github_env"
        invoke("env", str(manifest_file), env_overrides={"GITHUB_ENV": str(env_out)})
        self.assertIn("BUNDLE_VERSION=2026.12.2\n", env_out.read_text(encoding="utf-8"))
        for cmd in ("rows", "plugins", "summary", "distribution", "install-txt", "install-list"):
            out, _ = invoke(cmd, str(manifest_file))
            self.assertTrue(out.strip(), cmd)
        out, _ = invoke("product-plugins", str(manifest_file), INCLUDED[0])
        self.assertIn(INCLUDED[0], out)
        out, _ = invoke("field", str(manifest_file), "version")
        self.assertEqual(out.strip(), "2026.12.2")
        _, err = invoke("check-choices", str(manifest_file), str(choices_file))
        self.assertIn("preselected plug-ins", err)
        nsis_out = work / "bundle.nsh"
        invoke("nsis", str(manifest_file), str(nsis_out))
        self.assertTrue(nsis_out.is_file())
        out, _ = invoke("sign-list", str(manifest_file), str(work))
        self.assertIn("Tract Form.exe", out)
        tpl = work / "note.tpl"
        tpl.write_text("{{PRODUCTS}}\n", encoding="utf-8")
        note_out = work / "note.txt"
        invoke("note", str(manifest_file), str(tpl), str(note_out))
        self.assertTrue(note_out.read_text(encoding="utf-8").strip())

        with (
            mock.patch.object(
                sys, "argv", ["bundle.py", "stale", "--releases", str(releases_file), "--version", "not-a-version"]
            ),
            contextlib.redirect_stderr(io.StringIO()),
            self.assertRaises(SystemExit) as exited,
        ):
            bundle.main()
        self.assertEqual(exited.exception.code, 1)


if __name__ == "__main__":
    unittest.main()
