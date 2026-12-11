from contextlib import redirect_stderr, redirect_stdout
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import tempfile
import unittest
import xml.etree.ElementTree as ET

import release
import verify_product


class ReleaseRecordTests(unittest.TestCase):
    def test_manifest_binds_all_three_archives_to_the_source_commit(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            product = release.product("tract-form")
            for filename in product["assets"].values():
                (directory / filename).write_bytes(filename.encode())
            release.record(product, directory, "a" * 40)
            record = json.loads((directory / "release.json").read_text())
            self.assertEqual(record["source"], "a" * 40)
            self.assertEqual(set(record["downloads"]), {"macos", "windows", "linux"})
            for row in record["downloads"].values():
                self.assertEqual(len(row["sha256"]), 64)
                self.assertEqual(row["bytes"], len(row["file"]))
                self.assertIn(row["file"], (directory / "SHA256SUMS").read_text())

    def test_missing_package_cannot_produce_release_record(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(FileNotFoundError):
                release.record(release.product("livecut-redux"), Path(tmp), "a" * 40)
            self.assertFalse((Path(tmp) / "release.json").exists())

class StoreTierTests(unittest.TestCase):
    def test_every_product_has_a_known_tier_and_paid_products_a_price(self):
        for slug, settings in release.PRODUCTS.items():
            with self.subTest(product=slug):
                self.assertIn(settings["tier"], ("free", "paid"))
                if settings["tier"] == "paid":
                    self.assertGreater(settings["price"], 0)

    def test_free_products_publish_everything(self):
        free = [slug for slug, s in release.PRODUCTS.items() if s["tier"] == "free"]
        self.assertTrue(free)
        for slug in free:
            self.assertEqual(release.store_files(release.product(slug)), [])

    def test_paid_products_sell_every_installer(self):
        paid = [slug for slug, s in release.PRODUCTS.items() if s["tier"] == "paid"]
        self.assertTrue(paid)
        for slug in paid:
            item = release.product(slug)
            self.assertEqual(release.store_files(item), [item["assets"]["macos"], item["assets"]["windows"],
                                                         item["assets"]["linux"]],
                             "A paid product's Linux archive is sold with its macOS and Windows installers: "
                             "studio.json's store.storePlatforms lists all three")

    def test_store_files_follow_the_drafts_record_not_mains_version(self):
        slug = next(s for s, v in release.PRODUCTS.items() if v["tier"] == "paid")
        metadata = {"product": slug, "version": "0.0.1",
                    "downloads": {"macos": {"file": "Old.pkg"}, "windows": {"file": "Old.exe"},
                                  "linux": {"file": "Old.tar.gz"}}}
        item = release.from_record(release.product(slug), metadata)
        self.assertEqual(release.store_files(item), ["Old.pkg", "Old.exe", "Old.tar.gz"])
        with self.assertRaises(ValueError):
            release.from_record(release.product("datum"), metadata)

    def test_publish_workflows_store_files_command_reads_the_drafts_record(self):
        slug = next(s for s, v in release.PRODUCTS.items() if v["tier"] == "paid")
        metadata = {"product": slug, "version": "0.0.1",
                    "downloads": {"macos": {"file": "Old.pkg"}, "windows": {"file": "Old.exe"},
                                  "linux": {"file": "Old.tar.gz"}}}
        workflow = (release.ROOT / ".github/workflows/publish.yml").read_text()
        self.assertIn('release.py store-files "${BASH_REMATCH[1]}" --record dist/release.json', workflow)
        with tempfile.TemporaryDirectory() as tmp:
            record = Path(tmp) / "release.json"
            record.write_text(json.dumps(metadata))
            with redirect_stdout(io.StringIO()) as out:
                release.main(["store-files", slug, "--record", str(record)])
            self.assertEqual(out.getvalue().split(), ["Old.pkg", "Old.exe", "Old.tar.gz"])
            with self.assertRaises(ValueError):
                release.main(["store-files", "datum", "--record", str(record)])
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                release.main(["notes", slug, "--record", str(record)])

    def test_drafts_built_before_the_move_verify_under_the_former_owner_only_as_a_fallback(self):
        # GitHub keeps attestations made before a transfer with the former owner, so publish.yml
        # tries the current repository first, then the former owner pinned to the former
        # repository's release workflow and the draft's source commit.
        here, former = (release.STUDIO[key].removeprefix("https://github.com/")
                        for key in ("repository", "formerRepository"))
        self.assertRegex(former, r"^[\w.-]+/[\w.-]+$")
        self.assertNotEqual(former.split("/")[0], here.split("/")[0])
        workflow = (release.ROOT / ".github/workflows/publish.yml").read_text()
        current = workflow.index('gh attestation verify "dist/$file" --repo "$GITHUB_REPOSITORY"')
        fallback = workflow.index('|| gh attestation verify "dist/$file" --owner "${former%%/*}"')
        self.assertLess(current, fallback)
        self.assertIn("jq -r '.formerRepository | ltrimstr(\"https://github.com/\")' studio.json", workflow)
        self.assertIn('--signer-workflow "$former/.github/workflows/release.yml" --source-digest "$target"',
                      workflow[fallback:])

    def test_unknown_tier_is_refused(self):
        item = dict(release.product("datum"), tier="donationware")
        with self.assertRaises(ValueError):
            release.store_files(item)


class ProductNotesTests(unittest.TestCase):
    def test_every_installer_has_its_product_notices(self):
        for slug in release.PRODUCTS:
            with self.subTest(product=slug):
                notice = release.ROOT / "products" / slug / "LICENSE"
                self.assertTrue(notice.read_text(encoding="utf-8").strip())

    def test_notes_bind_current_product_to_exact_source(self):
        sha = "f" * 40
        for slug in release.PRODUCTS:
            item = release.product(slug)
            text = release.notes(item, sha)
            self.assertIn(item["name"], text)
            self.assertIn(item["version"], text)
            self.assertIn(f"/tree/{sha}/products/{slug}", text)
            self.assertIn("SHA256SUMS", text)


class ReleaseSelectorTests(unittest.TestCase):
    def test_release_dispatch_offers_every_catalogue_product_in_order(self):
        workflow = (release.ROOT / ".github/workflows/release.yml").read_text()
        options = re.search(r"^\s+options:\s*\[([^\]]*)\]", workflow, re.M)
        self.assertIsNotNone(options, "release.yml product choice must stay a one-line options list")
        self.assertEqual([slug.strip() for slug in options.group(1).split(",")], list(release.PRODUCTS))


class ProductIdentityTests(unittest.TestCase):
    def test_derived_vst3_class_ids_match_historical_reference_bundles(self):
        expected = {
            "livecut-redux": ("ABCDEF019182FAEB5364726E4C766374", "ABCDEF011234ABCD5364726E4C766374"),
            "tract-form": ("ABCDEF019182FAEB48626D755472666D", "ABCDEF011234ABCD48626D755472666D"),
            "pole-field": ("ABCDEF019182FAEB48626D75506C6664", "ABCDEF011234ABCD48626D75506C6664"),
            "cutline": ("ABCDEF019182FAEB48626D7543746C6E", "ABCDEF011234ABCD48626D7543746C6E"),
            "torus-glide": ("ABCDEF019182FAEB48626D755472676C", "ABCDEF011234ABCD48626D755472676C"),
            "strike-body": ("ABCDEF019182FAEB48626D7553746264", "ABCDEF011234ABCD48626D7553746264"),
            "lineage": ("ABCDEF019182FAEB48626D754C6E6731", "ABCDEF011234ABCD48626D754C6E6731"),
            "datum": ("ABCDEF019182FAEB48626D7544746D31", "ABCDEF011234ABCD48626D7544746D31"),
            "prism-vein": ("ABCDEF019182FAEB48626D755072766E", "ABCDEF011234ABCD48626D755072766E"),
            "ligature": ("ABCDEF019182FAEB48626D754C677472", "ABCDEF011234ABCD48626D754C677472"),
            "valence": ("ABCDEF019182FAEB48626D75566C6E63", "ABCDEF011234ABCD48626D75566C6E63"),
            "continuum": ("ABCDEF019182FAEB48626D75436E746D", "ABCDEF011234ABCD48626D75436E746D"),
            "bench": ("ABCDEF019182FAEB48626D75426E6368", "ABCDEF011234ABCD48626D75426E6368"),
            "conduit": ("ABCDEF019182FAEB48626D75436E6474", "ABCDEF011234ABCD48626D75436E6474"),
            "diptych": ("ABCDEF019182FAEB48626D7544707479", "ABCDEF011234ABCD48626D7544707479"),
            "aperture": ("ABCDEF019182FAEB48626D7541707274", "ABCDEF011234ABCD48626D7541707274"),
            "remanence": ("ABCDEF019182FAEB48626D75526D6E6E", "ABCDEF011234ABCD48626D75526D6E6E"),
            "crestline": ("ABCDEF019182FAEB48626D7543727374", "ABCDEF011234ABCD48626D7543727374"),
            "recoil": ("ABCDEF019182FAEB48626D755263696C", "ABCDEF011234ABCD48626D755263696C"),
            "tessera": ("ABCDEF019182FAEB48626D7554737261", "ABCDEF011234ABCD48626D7554737261"),
            "halide": ("ABCDEF019182FAEB48626D75486C6465", "ABCDEF011234ABCD48626D75486C6465"),
            "coriolis": ("ABCDEF019182FAEB48626D7543726C73", "ABCDEF011234ABCD48626D7543726C73"),
            "vernier": ("ABCDEF019182FAEB48626D7556726E72", "ABCDEF011234ABCD48626D7556726E72"),
            "catenary": ("ABCDEF019182FAEB48626D7543746E72", "ABCDEF011234ABCD48626D7543746E72"),
        }
        self.assertEqual(set(expected), set(release.PRODUCTS))
        for slug, pair in expected.items():
            self.assertEqual(verify_product.class_ids(slug), pair)
        self.assertEqual(verify_product.class_ids("ligature", "Lglk"),
                         ("ABCDEF019182FAEB48626D754C676C6B", "ABCDEF011234ABCD48626D754C676C6B"))

    def test_an_installed_bundle_is_checked_as_the_plug_in_its_file_name_names(self):
        item = release.product("ligature")
        publisher = release.STUDIO["publisher"]
        with tempfile.TemporaryDirectory() as tmp:
            for plugin in release.plugins(item):
                bundle = Path(tmp) / f"{plugin['name']}.vst3"
                (bundle / "Contents/Resources").mkdir(parents=True)
                processor, controller = verify_product.class_ids("ligature", plugin["pluginCode"])
                (bundle / "Contents/Resources/moduleinfo.json").write_text(json.dumps({
                    "Name": plugin["name"], "Version": item["version"],
                    "Factory Info": {"Vendor": publisher, "URL": release.STUDIO["website"]},
                    "Classes": [{"Category": "Audio Module Class", "CID": processor, "Vendor": publisher, "Name": plugin["name"]},
                                {"Category": "Component Controller Class", "CID": controller, "Vendor": publisher,
                                 "Name": plugin["name"]}]}))
                with redirect_stdout(io.StringIO()):
                    verify_product.verify("ligature", bundle)
            own, link = (Path(tmp) / f"{plugin['name']}.vst3" for plugin in release.plugins(item))
            (own / "Contents/Resources/moduleinfo.json").write_text((link / "Contents/Resources/moduleinfo.json").read_text())
            with self.assertRaises(ValueError):
                verify_product.verify("ligature", own)
            with self.assertRaises(ValueError):
                verify_product.verify("ligature", Path(tmp) / "Unknown.vst3")


# Directories under products/ that hold no CMakeLists.txt of the product's own.
NOT_THE_PRODUCTS = {"build", "third_party", "libs", "node_modules"}
FORMATS = re.compile(r"\bFORMATS((?:\s+(?:VST3|AU|AUv3|Standalone|AAX|LV2|Unity))+)")


def juce_plugins(slug):
    """Each juce_add_plugin under products/<slug>: {artifacts it builds: (CMakeLists.txt, target, arguments, text)}."""
    product = release.ROOT / "products" / slug
    found = {}
    for folder, children, files in os.walk(product):
        children[:] = sorted(child for child in children if child not in NOT_THE_PRODUCTS)
        if "CMakeLists.txt" not in files:
            continue
        path = Path(folder) / "CMakeLists.txt"
        text = path.read_text()
        for call in re.finditer(r"(?m)^[ \t]*juce_add_plugin\((\w+)\s", text):
            depth, end = 1, call.end()
            while depth:
                depth += {"(": 1, ")": -1}.get(text[end], 0)
                end += 1
            relative = PurePosixPath(*Path(folder).relative_to(product).parts)
            found[str(relative / f"{call[1]}_artefacts/Release")] = (path, call[1], text[call.end():end - 1], text)
    return found


class InstallerPluginTests(unittest.TestCase):
    """Every plug-in a product builds is in its installers: each packager installs what release.plugins() lists."""

    def test_every_plug_in_target_a_product_builds_is_in_its_installers(self):
        for slug in release.PRODUCTS:
            item = release.product(slug)
            listed = {plugin["artifacts"]: plugin for plugin in release.plugins(item)}
            built = juce_plugins(slug)
            for artifacts, (path, target, arguments, text) in built.items():
                where = path.relative_to(release.ROOT)
                with self.subTest(product=slug, target=target):
                    plugin = listed.get(artifacts)
                    if plugin is None:
                        self.fail(f"{where} builds {target}, which no {item['name']} installer holds. Add it to "
                                  f"studio.json as products.{slug}.companions.{target} with its name, bundle "
                                  f"({item['bundle']}.<suffix>) and pluginCode, read them with "
                                  f"hba_companion({slug} {target}) before juce_add_plugin({target} ...) and build it "
                                  "with FORMATS VST3 AU. Every packager installs each plug-in release.py plugins lists.")
                    # JUCE builds no CLAP: hba_product's directory wraps each of its plug-ins in one (hba_clap_plugins).
                    self.assertRegex(text, r"(?m)^[ \t]*hba_product\(",
                                     f"{where}: {target} is in {item['name']}'s installers as a CLAP too, which only "
                                     "the directory that calls hba_product builds (hba_clap_plugins in "
                                     "cmake/StudioProduct.cmake): add the plug-in beside the product's own")
                    variable = "HBA_" if plugin["key"] == slug else "HBA_companion_"
                    for keyword, field in (("PRODUCT_NAME", "name"), ("BUNDLE_ID", "bundle"), ("PLUGIN_CODE", "pluginCode")):
                        self.assertRegex(arguments, rf'\b{keyword}\s+"\$\{{{variable}{field}\}}"',
                                         f"{where}: {target} takes its {keyword} from studio.json, ${{{variable}{field}}}, "
                                         "the identity its installers and checks expect")
                    formats = FORMATS.search(arguments)
                    juce = [fmt for fmt in plugin["formats"] if fmt != "CLAP"]
                    self.assertEqual(formats[1].split() if formats else [], juce,
                                     f"{where}: {item['name']}'s installers hold {target} as "
                                     f"{' '.join(plugin['formats'])}; build exactly FORMATS {' '.join(juce)} "
                                     "(hba_clap_plugins makes the CLAP)")
                    if variable == "HBA_companion_":
                        self.assertIn(f"hba_companion({slug} {target})", text[:text.index(f"juce_add_plugin({target}")],
                                      f"{where}: call hba_companion({slug} {target}) before juce_add_plugin({target} ...)")
            for artifacts, plugin in listed.items():
                with self.subTest(product=slug, plugin=plugin["name"]):
                    self.assertIn(artifacts, built, f"studio.json gives {item['name']} the plug-in {plugin['name']}, but "
                                                    f"nothing under products/{slug} builds {artifacts}. Build it, or "
                                                    f"remove it from products.{slug}.companions.")

    def test_plug_in_codes_follow_the_audio_unit_rules_and_no_two_plug_ins_share_an_identity(self):
        everything = []
        for slug in release.PRODUCTS:
            item = release.product(slug)
            found = release.plugins(item)
            everything += [dict(plugin, manufacturer=item["manufacturerCode"],
                                packages=release.mac_packages(slug, item["bundle"], found)) for plugin in found]
        for plugin in everything:
            with self.subTest(plugin=plugin["name"]):
                self.assertRegex(plugin["pluginCode"], r"^[A-Z][a-z0-9]{3}$",
                                 f"{plugin['name']}'s pluginCode: an Audio Unit subtype has exactly one upper-case "
                                 "letter, and GarageBand needs it first (JUCE's PLUGIN_CODE)")
        for field in ("name", "key", "bundle"):
            values = [plugin[field] for plugin in everything]
            self.assertEqual(len(values), len(set(values)), f"two plug-ins share a {field}")
        codes = [(plugin["manufacturer"], plugin["pluginCode"]) for plugin in everything]
        self.assertEqual(len(codes), len(set(codes)), "two plug-ins share a manufacturer and plug-in code")
        packages = {package for plugin in everything for package in plugin["packages"]}
        for index, what in enumerate(("identifier", "file")):
            values = [package[index] for package in packages]
            self.assertEqual(len(values), len(set(values)), f"two macOS component packages share a {what}")

    def test_a_companion_has_its_products_bundle_id_and_no_app(self):
        item = release.product("ligature")
        own, link = release.plugins(item)
        self.assertEqual((own["key"], own["formats"]), ("ligature", ["VST3", "AU", "CLAP", "Standalone"]))
        self.assertEqual((link["key"], link["name"], link["formats"], link["artifacts"]),
                         ("ligature-link", "Ligature Link", ["VST3", "AU", "CLAP"], "plugin/LigatureLink_artefacts/Release"))
        self.assertEqual([file for _, file in release.mac_packages("ligature", item["bundle"], [own, link])],
                         ["ligature-vst3.pkg", "ligature-au.pkg", "ligature-clap.pkg", "ligature-app.pkg",
                          "ligature-link-vst3.pkg", "ligature-link-au.pkg", "ligature-link-clap.pkg",
                          "ligature-notices.pkg"])
        for bundle in ("com.humanbeingmusic.link", "com.humanbeingmusic.ligature.Link", "com.humanbeingmusic.ligature"):
            broken = dict(item, companions={"LigatureLink": dict(item["companions"]["LigatureLink"], bundle=bundle)})
            with self.subTest(bundle=bundle), self.assertRaises(ValueError):
                release.plugins(broken)
        self.assertEqual(release.plugins(release.product("livecut-redux"))[0]["artifacts"], "Livecut_artefacts/Release")

    def test_a_release_holds_only_the_plug_ins_its_record_lists(self):
        # The bundle rebuilds a release from its own source: one made before Link shipped built no Link to hold.
        item = release.product("ligature")
        downloads = {"linux": {"file": "Ligature-2.1.1.tar.gz"}}
        old = release.from_record(item, dict(product="ligature", version="2.1.1", downloads=downloads))
        self.assertEqual([plugin["key"] for plugin in release.plugins(old)], ["ligature"])
        new = release.from_record(item, dict(product="ligature", version="2.1.2", downloads=downloads,
                                             plugins=["ligature", "ligature-link"]))
        self.assertEqual([plugin["key"] for plugin in release.plugins(new)], ["ligature", "ligature-link"])

    def test_a_release_holds_only_the_formats_its_record_lists(self):
        # A release from before CLAP built none, and its record names no formats; release.record names them since.
        item = release.product("ligature")
        downloads = {"linux": {"file": "Ligature-2.1.1.tar.gz"}}
        keys = ["ligature", "ligature-link"]
        old = release.from_record(item, dict(product="ligature", version="2.1.1", downloads=downloads, plugins=keys))
        self.assertEqual([plugin["formats"] for plugin in release.plugins(old)],
                         [["VST3", "AU", "Standalone"], ["VST3", "AU"]])
        self.assertEqual(release.installs(release.plugins(old)[0], "windows"), "the VST3 plug-in and the standalone app")
        new = release.from_record(item, dict(product="ligature", version="2.2.0", downloads=downloads, plugins=keys,
                                             formats=list(release.FORMATS)))
        self.assertEqual([plugin["formats"] for plugin in release.plugins(new)],
                         [["VST3", "AU", "CLAP", "Standalone"], ["VST3", "AU", "CLAP"]])
        with self.assertRaises(ValueError):
            release.from_record(item, dict(product="ligature", version="2.2.0", downloads=downloads, formats=["AAX"]))
        with tempfile.TemporaryDirectory() as tmp:
            dist = Path(tmp)
            current = dict(item, assets={"linux": "Ligature.tar.gz"})
            (dist / "Ligature.tar.gz").write_bytes(b"archive")
            release.record(current, dist, "c" * 40)
            recorded = json.loads((dist / "release.json").read_text())
            self.assertEqual(recorded["formats"], list(release.FORMATS))
            self.assertEqual(release.plugins(release.from_record(item, recorded)), release.plugins(item))

    def test_installs_names_what_each_platforms_installer_puts_in_place(self):
        own = release.plugins(release.product("ligature"))[0]
        self.assertEqual(release.installs(own, "macos"), "the Audio Unit, VST3 and CLAP plug-ins and the standalone app")
        self.assertEqual(release.installs(own, "windows"), "the VST3 and CLAP plug-ins and the standalone app")
        self.assertEqual(release.installs(dict(own, formats=["VST3"]), "linux"), "the VST3 plug-in")

    def test_stage_lays_out_every_plug_in_for_each_platforms_installer(self):
        item = release.product("ligature")
        names = {"macos": ("Ligature.app", "Ligature"), "windows": ("Ligature.exe",), "linux": ("Ligature",)}
        for platform in ("macos", "windows", "linux"):
            with self.subTest(platform=platform), tempfile.TemporaryDirectory() as tmp:
                build, payload = Path(tmp) / "build", Path(tmp) / "payload"
                for plugin in release.plugins(item):
                    for fmt in release.FORMATS:
                        folder = build / plugin["artifacts"] / fmt
                        (folder / f"{plugin['name']}.vst3/Contents").mkdir(parents=True)
                        (folder / f"{plugin['name']}.component/Contents").mkdir(parents=True)
                        (folder / f"{plugin['name']}.app/Contents").mkdir(parents=True)
                        for file in (f"{plugin['name']}.exe", plugin["name"]):
                            (folder / file).write_text(file)
                        # A bundle on macOS, one library file elsewhere.
                        if platform == "macos":
                            (folder / f"{plugin['name']}.clap/Contents").mkdir(parents=True)
                        else:
                            (folder / f"{plugin['name']}.clap").write_text("clap")
                (payload / "stale").mkdir(parents=True)
                release.stage(item, platform, build, payload)
                staged = sorted(str(path.relative_to(payload)) for path in payload.glob("*/*"))
                expected = ["VST3/Ligature Link.vst3", "VST3/Ligature.vst3", "CLAP/Ligature Link.clap",
                            "CLAP/Ligature.clap", f"Standalone/{names[platform][0]}"]
                if platform == "macos":
                    expected += ["AU/Ligature Link.component", "AU/Ligature.component"]
                self.assertEqual(staged, sorted(expected))
        with tempfile.TemporaryDirectory() as tmp, self.assertRaises(FileNotFoundError):
            release.stage(item, "linux", Path(tmp) / "build", Path(tmp) / "payload")

    def test_windows_installer_installs_and_removes_each_companion(self):
        ligature = release.nsis(release.plugins(release.product("ligature")), "Ligature manual.html")
        self.assertIn('!define INSTALLS "the VST3 and CLAP plug-ins and the standalone app, with Ligature Link"',
                      ligature)
        install = ligature[ligature.index("!macro InstallCompanions"):ligature.index("!macro RemoveCompanions")]
        self.assertIn('!insertmacro InstallCompanion "Ligature Link"', install)
        self.assertIn('!insertmacro RemoveCompanion "Ligature Link"', ligature[ligature.index("!macro RemoveCompanions"):])
        self.assertNotIn("Companion ", release.nsis(release.plugins(release.product("tract-form")),
                                                    "Tract Form manual.html").replace("Companions", ""))
        nsi = (release.HERE / "windows.nsi").read_text(encoding="utf-8-sig")
        self.assertLess(nsi.index("!macro InstallCompanion _NAME"), nsi.index('!include "$%PLUGIN_COMPANIONS%"'))
        self.assertLess(nsi.index('!include "$%PLUGIN_COMPANIONS%"'), nsi.index("${INSTALLS}"))
        install, uninstall = nsi.split('Section "Uninstall"')
        self.assertIn("!insertmacro InstallCompanions", install)
        self.assertIn("!insertmacro RemoveCompanions", uninstall)
        # The CLAPs go into the system CLAP folder, the product's own and each companion's, and leave with them.
        companion = nsi[nsi.index("!macro InstallCompanion _NAME"):nsi.index('!include "$%PLUGIN_COMPANIONS%"')]
        for text in (install, companion):
            self.assertIn('SetOutPath "$COMMONFILES64\\CLAP"', text)
        self.assertIn(r'File "$%PAYLOAD%\CLAP\${NAME}.clap"', install)
        self.assertIn(r'File "$%PAYLOAD%\CLAP\${_NAME}.clap"', companion)
        self.assertIn(r'Delete "$COMMONFILES64\CLAP\${NAME}.clap"', uninstall)
        self.assertIn(r'Delete "$COMMONFILES64\CLAP\${_NAME}.clap"', companion)
        files = release.sign_list(release.plugins(release.product("ligature")), "D:\\payload")
        self.assertEqual(files, ["D:\\payload\\Standalone\\Ligature.exe",
                                 "D:\\payload\\VST3\\Ligature.vst3\\Contents\\x86_64-win\\Ligature.vst3",
                                 "D:\\payload\\CLAP\\Ligature.clap",
                                 "D:\\payload\\VST3\\Ligature Link.vst3\\Contents\\x86_64-win\\Ligature Link.vst3",
                                 "D:\\payload\\CLAP\\Ligature Link.clap"])

    def test_mac_distribution_requires_macos_minimum_and_offers_selectable_formats(self):
        expected_min = release.macos_min_version()
        self.assertRegex(expected_min, r"^\d+\.\d+$")
        for slug in ("tract-form", "ligature"):
            item = release.product(slug)
            found = release.plugins(item)
            root = ET.fromstring(release.mac_distribution(item))
            with self.subTest(product=slug):
                self.assertEqual(root.get("minSpecVersion"), "2")
                self.assertEqual(root.find("options").get("customize"), "allow")
                os_version = root.find("volume-check/allowed-os-versions/os-version")
                self.assertIsNotNone(os_version)
                self.assertEqual(os_version.get("min"), expected_min)
                outline = [line.get("choice") for line in root.find("choices-outline")]
                self.assertEqual(outline, ["au", "vst3", "clap", "app", "notices"])
                choices = {c.get("id"): c for c in root.findall("choice")}
                for fmt_id in ("au", "vst3", "clap", "app"):
                    self.assertEqual((choices[fmt_id].get("visible"), choices[fmt_id].get("start_selected")),
                                     ("true", "true"))
                self.assertEqual((choices["notices"].get("visible"), choices["notices"].get("enabled"),
                                  choices["notices"].get("selected")), ("false", "false", "true"))
                self.assertEqual([ref.get("id") for ref in choices["au"].findall("pkg-ref")],
                                 [f"{p['bundle']}.au" for p in found if "AU" in p["formats"]])
                self.assertEqual([ref.get("id") for ref in choices["vst3"].findall("pkg-ref")],
                                 [f"{p['bundle']}.vst3" for p in found if "VST3" in p["formats"]])
                self.assertEqual([ref.get("id") for ref in choices["clap"].findall("pkg-ref")],
                                 [f"{p['bundle']}.clap" for p in found])
                self.assertEqual([ref.get("id") for ref in choices["app"].findall("pkg-ref")],
                                 [f"{p['bundle']}.app" for p in found if "Standalone" in p["formats"]])
                self.assertEqual([ref.get("id") for ref in choices["notices"].findall("pkg-ref")],
                                 [f"{item['bundle']}.notices"])
                refs = {ref.get("id"): (ref.text, ref.get("version")) for ref in root.findall("pkg-ref")}
                expected_refs = {ident: (file, item["version"])
                                 for ident, file in release.mac_packages(slug, item["bundle"], found)}
                self.assertEqual(refs, expected_refs)

        with redirect_stdout(io.StringIO()) as out:
            release.main(["mac-distribution", "tract-form"])
        self.assertIn("<allowed-os-versions>", out.getvalue())

        components = (release.HERE / "macos-components.sh").read_text()
        self.assertIn('${scripts[@]+"${scripts[@]}"} "$packages/$PRODUCT-notices.pkg"', components)
        self.assertNotIn('vst3 "" ${scripts[@]+"${scripts[@]}"}', components)

    def test_every_packager_and_check_takes_the_plug_ins_from_release_py(self):
        # Each holds or checks every plug-in only by reading the list; naming $NAME's bundle alone would leave out the
        # companions.
        wiring = {
            "factory/release/macos-components.sh": ['python3 "$repo/factory/release/release.py" plugins "$PRODUCT"',
                                                    "done 3< <(plugin_list)"],
            "factory/release/macos-bundle.sh": ['bundle.py" product-plugins "$manifest" "$slug"',
                                                'PLUGIN_LIST="$work/plugins-$slug"'],
            "factory/release/macos.sh": ['python3 "$repo/factory/release/release.py" mac-distribution "$PRODUCT" > "$work/distribution.xml"'],
            "factory/release/notarize.sh": ['macos.sh "$PAYLOAD"', 'done 3< <(python3 factory/release/release.py plugins "$PRODUCT")'],
            "factory/release/linux.sh": ['done 3< <(python3 factory/release/release.py plugins "$PRODUCT")'],
            "factory/release/linux-bundle.sh": ['bundle.py" plugins "$manifest"'],
            "factory/release/macos-bundle-test.sh": ['bundle.py" plugins "$manifest"'],
            "factory/release/windows-test.ps1": ["python factory/release/release.py plugins $env:PRODUCT"],
            "factory/release/windows-bundle-test.ps1": ["$product.plugins",
                                                        "bundle.py product-plugins $Manifest $first.slug"],
            ".github/workflows/release.yml": [
                '"$PY" factory/release/release.py stage "$PRODUCT"', '"$PY" factory/release/release.py sign-list "$PRODUCT"',
                "files: ${{ steps.payload.outputs.files }}", "python factory/release/release.py nsis $env:PRODUCT",
                'done 3< <(python3 factory/release/release.py plugins "$PRODUCT")'],
            ".github/workflows/bundle.yml": ["PLUGINS: ${{ toJSON(matrix.product.plugins) }}",
                                             'bundle.py plugins "$RUNNER_TEMP/bundle.json"'],
        }
        for name, uses in wiring.items():
            text = (release.ROOT / name).read_text(encoding="utf-8-sig")
            for use in uses:
                with self.subTest(file=name, use=use):
                    self.assertIn(use, text, f"{name} must take the product's plug-ins from release.py (plugins, "
                                             "mac-distribution, stage, sign-list or nsis) or the bundle manifest, so its "
                                             "installers hold every plug-in the product builds")
        workflow = (release.ROOT / ".github/workflows/release.yml").read_text()
        self.assertEqual(workflow.count('done 3< <(python3 factory/release/release.py plugins "$PRODUCT")'), 2,
                         "release.yml validates every plug-in on macOS and on Linux")
        self.assertNotIn("$ARTIFACTS", "".join((release.HERE / name).read_text(encoding="utf-8-sig")
                                               for name in ("linux.sh", "windows.nsi", "notarize.sh")),
                         "the packagers read the staged payload ($PAYLOAD), which holds every plug-in")


if __name__ == "__main__":
    unittest.main()
