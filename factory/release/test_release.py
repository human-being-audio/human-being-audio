import io
import json
import os
import re
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path, PurePosixPath
from unittest import mock

import release
import verify_product

# The products release.yml releases: a product in development needs none of what a release reads
# (factory/release/README.md, "A product's stage").
RELEASABLE = [slug for slug, settings in release.PRODUCTS.items() if release.catalog.is_releasable(settings)]
SOLD = [slug for slug, settings in release.PRODUCTS.items() if release.catalog.is_sold(settings)]


class ReleaseRecordTests(unittest.TestCase):
    def test_granular_installers_keep_both_previous_names(self):
        for version, expected in (
            ("1.0.2", "Tessera"),
            ("1.0.3", "Delaunay"),
            ("1.1.1", "Delaunay"),
            ("1.1.2", "HBA-G96"),
        ):
            with self.subTest(version=version):
                self.assertEqual(release.installer_name("HBA-G96", version), expected)

    def test_diptych_installers_keep_the_name_on_each_signed_release(self):
        name = release.product("diptych")["name"]
        self.assertEqual(name, "Diptych")
        for version, expected in (("1.2.0", name), ("1.2.1", "Pairwise"), ("1.2.2", "Pairwise"), ("1.2.3", name)):
            with self.subTest(version=version):
                self.assertEqual(release.installer_name(name, version), expected)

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
    def test_every_product_has_a_known_tier_and_store_products_a_price(self):
        for slug, settings in release.PRODUCTS.items():
            with self.subTest(product=slug):
                self.assertIn(settings["tier"], ("free", "paid"))
                if slug in SOLD:
                    self.assertIn("price", settings, f"Set {slug}'s price in studio.json before selling it")
                    self.assertGreater(settings["price"], 0)

    def test_free_products_publish_everything(self):
        free = [slug for slug in RELEASABLE if release.PRODUCTS[slug]["tier"] == "free"]
        self.assertTrue(free)
        for slug in free:
            self.assertEqual(release.store_files(release.product(slug)), [])

    def test_paid_products_sell_every_installer(self):
        self.assertTrue(SOLD)
        for slug in SOLD:
            item = release.product(slug)
            self.assertEqual(
                release.store_files(item),
                [item["assets"]["macos"], item["assets"]["windows"], item["assets"]["linux"]],
                "A paid product's Linux archive is sold with its macOS and Windows installers: "
                "studio.json's store.storePlatforms lists all three",
            )

    def test_store_files_follow_the_drafts_record_not_mains_version(self):
        slug = SOLD[0]
        metadata = {
            "product": slug,
            "version": "0.0.1",
            "downloads": {
                "macos": {"file": "Old.pkg"},
                "windows": {"file": "Old.exe"},
                "linux": {"file": "Old.tar.gz"},
            },
        }
        item = release.from_record(release.product(slug), metadata)
        self.assertEqual(release.store_files(item), ["Old.pkg", "Old.exe", "Old.tar.gz"])
        with self.assertRaises(ValueError):
            release.from_record(release.product("kick-stencil"), metadata)

    def test_store_files_command_reads_the_drafts_record(self):
        slug = SOLD[0]
        metadata = {
            "product": slug,
            "version": "0.0.1",
            "downloads": {
                "macos": {"file": "Old.pkg"},
                "windows": {"file": "Old.exe"},
                "linux": {"file": "Old.tar.gz"},
            },
        }
        with tempfile.TemporaryDirectory() as tmp:
            record = Path(tmp) / "release.json"
            record.write_text(json.dumps(metadata))
            with redirect_stdout(io.StringIO()) as out:
                release.main(["store-files", slug, "--record", str(record)])
            self.assertEqual(out.getvalue().split(), ["Old.pkg", "Old.exe", "Old.tar.gz"])
            with self.assertRaises(ValueError):
                release.main(["store-files", "kick-stencil", "--record", str(record)])
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                release.main(["notes", slug, "--record", str(record)])

    def test_unknown_tier_is_refused(self):
        item: release.ProductItem = {**release.product("kick-stencil"), "tier": "donationware"}
        with self.assertRaises(ValueError):
            release.store_files(item)


class ProductNotesTests(unittest.TestCase):
    def test_every_installer_has_its_product_notices(self):
        for slug in RELEASABLE:
            with self.subTest(product=slug):
                notice = release.ROOT / "products" / slug / "LICENSE"
                self.assertTrue(notice.read_text(encoding="utf-8").strip())

    def test_notes_bind_current_product_to_exact_source(self):
        sha = "f" * 40
        for slug in RELEASABLE:
            item = release.product(slug)
            text = release.notes(item, sha)
            self.assertIn(item["name"], text)
            self.assertIn(item["version"], text)
            self.assertIn(f"/tree/{sha}/products/{slug}", text)
            self.assertIn("SHA256SUMS", text)


class ReleaseSelectorTests(unittest.TestCase):
    def test_release_dispatch_offers_every_releasable_product_in_order(self):
        workflow = (release.ROOT / ".github/workflows/release.yml").read_text()
        options = re.search(r"^\s+options:\s*\[([^\]]*)\]", workflow, re.M)
        self.assertIsNotNone(options, "release.yml product choice must stay a one-line options list")
        assert options is not None
        self.assertEqual(
            [slug.strip() for slug in options.group(1).split(",")],
            RELEASABLE,
            "release.yml's product options are studio.json's products in order, less those in "
            "development: add or remove the slug there",
        )

    def test_live_downloads_are_checked_only_for_a_product_with_a_plug_in_page(self):
        workflow = (release.ROOT / ".github/workflows/publish.yml").read_text()
        self.assertIn(
            "    if: needs.publish.outputs.listed == 'true'\n",
            workflow.split("  verify-downloads:\n", 1)[1],
            "publish.yml's verify-downloads job runs only when the publish job says the product is listed",
        )
        self.assertIn("  workflow_dispatch:", workflow)
        self.assertIn("  workflow_call:", workflow)
        self.assertIn("ACTION: ${{ inputs.action }}", workflow)
        self.assertIn("python3 factory/release/publish.py", workflow)
        self.assertNotIn("gh release edit", workflow)
        automatic = (release.ROOT / ".github/workflows/release.yml").read_text().split("  publish:\n")[-1]
        self.assertIn("uses: ./.github/workflows/publish.yml", automatic)
        self.assertIn("action: publish", automatic)

    def test_a_product_in_development_or_retired_is_refused_before_anything_is_built(self):
        development = dict(release.PRODUCTS["diptych"], stage="development")
        with mock.patch.dict(release.PRODUCTS, {"diptych": development}):
            reason = release.unreleasable("diptych")
            assert reason is not None
            self.assertRegex(reason, "in development.*set its stage in studio.json")
            with redirect_stderr(io.StringIO()) as err, self.assertRaises(SystemExit):
                release.main(["env", "diptych"])
            self.assertIn("in development", err.getvalue())
        with mock.patch.dict(release.PRODUCTS, {"diptych": dict(development, stage="experiment")}):
            self.assertIsNone(release.unreleasable("diptych"))
        with mock.patch.object(release.catalog, "archive", return_value={"gone": {"finalRelease": "gone/v1.0.0"}}):
            retired_reason = release.unreleasable("gone")
            assert retired_reason is not None
            self.assertRegex(retired_reason, "is retired.*gone/v1.0.0.*Retire")
        missing_reason = release.unreleasable("nothing")
        assert missing_reason is not None
        self.assertRegex(missing_reason, "not in studio.json's products")
        self.assertIsNone(release.unreleasable("tract-form"))


class ProductIdentityTests(unittest.TestCase):
    def test_derived_vst3_class_ids_match_historical_reference_bundles(self):
        expected = {
            "livecut-redux": ("ABCDEF019182FAEB5364726E4C766374", "ABCDEF011234ABCD5364726E4C766374"),
            "tract-form": ("ABCDEF019182FAEB48626D755472666D", "ABCDEF011234ABCD48626D755472666D"),
            "pole-field": ("ABCDEF019182FAEB48626D75506C6664", "ABCDEF011234ABCD48626D75506C6664"),
            "cutline": ("ABCDEF019182FAEB48626D7543746C6E", "ABCDEF011234ABCD48626D7543746C6E"),
            "torus-glide": ("ABCDEF019182FAEB48626D755472676C", "ABCDEF011234ABCD48626D755472676C"),
            "strike-body": ("ABCDEF019182FAEB48626D7553746264", "ABCDEF011234ABCD48626D7553746264"),
            "subprint": ("ABCDEF019182FAEB48626D7553627072", "ABCDEF011234ABCD48626D7553627072"),
            "kick-stencil": ("ABCDEF019182FAEB48626D754B636B73", "ABCDEF011234ABCD48626D754B636B73"),
            "prism-vein": ("ABCDEF019182FAEB48626D755072766E", "ABCDEF011234ABCD48626D755072766E"),
            "hba-2x9": ("ABCDEF019182FAEB48626D7548327839", "ABCDEF011234ABCD48626D7548327839"),
            "resolvent": ("ABCDEF019182FAEB48626D7552736C76", "ABCDEF011234ABCD48626D7552736C76"),
            "backplane": ("ABCDEF019182FAEB48626D75426B706C", "ABCDEF011234ABCD48626D75426B706C"),
            "phase-weld": ("ABCDEF019182FAEB48626D7550687764", "ABCDEF011234ABCD48626D7550687764"),
            "diptych": ("ABCDEF019182FAEB48626D7544707479", "ABCDEF011234ABCD48626D7544707479"),
            "drive-braid": ("ABCDEF019182FAEB48626D7544766272", "ABCDEF011234ABCD48626D7544766272"),
            "skewline": ("ABCDEF019182FAEB48626D75536B6C6E", "ABCDEF011234ABCD48626D75536B6C6E"),
            "lumenverb": ("ABCDEF019182FAEB48626D754C6D6E76", "ABCDEF011234ABCD48626D754C6D6E76"),
            "sendust": ("ABCDEF019182FAEB48626D75536E6474", "ABCDEF011234ABCD48626D75536E6474"),
            "peak-mantle": ("ABCDEF019182FAEB48626D75506B6D74", "ABCDEF011234ABCD48626D75506B6D74"),
            "hitglide": ("ABCDEF019182FAEB48626D754874676C", "ABCDEF011234ABCD48626D754874676C"),
            "hba-g96": ("ABCDEF019182FAEB48626D7548673936", "ABCDEF011234ABCD48626D7548673936"),
            "hba-3x12": ("ABCDEF019182FAEB48626D7548333132", "ABCDEF011234ABCD48626D7548333132"),
            "isotidal": ("ABCDEF019182FAEB48626D7549737464", "ABCDEF011234ABCD48626D7549737464"),
            "nitride": ("ABCDEF019182FAEB48626D754E747264", "ABCDEF011234ABCD48626D754E747264"),
            "orbit-tension": ("ABCDEF019182FAEB48626D754F726274", "ABCDEF011234ABCD48626D754F726274"),
            "kymogram": ("ABCDEF019182FAEB48626D754B796D67", "ABCDEF011234ABCD48626D754B796D67"),
            "kindred": ("ABCDEF019182FAEB48626D754B6E6472", "ABCDEF011234ABCD48626D754B6E6472"),
            "afterbar": ("ABCDEF019182FAEB48626D7541666272", "ABCDEF011234ABCD48626D7541666272"),
            "vitrelith": ("ABCDEF019182FAEB48626D755674726C", "ABCDEF011234ABCD48626D755674726C"),
            "varactor": ("ABCDEF019182FAEB48626D7556726374", "ABCDEF011234ABCD48626D7556726374"),
            "hatflux": ("ABCDEF019182FAEB48626D7548746678", "ABCDEF011234ABCD48626D7548746678"),
            "stage": ("ABCDEF019182FAEB48626D7553746765", "ABCDEF011234ABCD48626D7553746765"),
            "wakefield": ("ABCDEF019182FAEB48626D75576B6664", "ABCDEF011234ABCD48626D75576B6664"),
            "timeslip": ("ABCDEF019182FAEB48626D75546D736C", "ABCDEF011234ABCD48626D75546D736C"),
            "apside": ("ABCDEF019182FAEB48626D7541707364", "ABCDEF011234ABCD48626D7541707364"),
        }
        self.assertEqual(set(expected), set(release.PRODUCTS))
        for slug, pair in expected.items():
            self.assertEqual(verify_product.class_ids(slug), pair)

    def test_an_installed_bundle_is_checked_as_the_plug_in_its_file_name_names(self):
        publisher = release.STUDIO["publisher"]

        def bundle(tmp, slug, name):
            item = release.product(slug)
            path = Path(tmp) / f"{name}.vst3"
            (path / "Contents/Resources").mkdir(parents=True, exist_ok=True)
            processor, controller = verify_product.class_ids(slug)
            (path / "Contents/Resources/moduleinfo.json").write_text(
                json.dumps(
                    {
                        "Name": item["name"],
                        "Version": item["version"],
                        "Factory Info": {"Vendor": publisher, "URL": release.STUDIO["website"]},
                        "Classes": [
                            {
                                "Category": "Audio Module Class",
                                "CID": processor,
                                "Vendor": publisher,
                                "Name": item["name"],
                            },
                            {
                                "Category": "Component Controller Class",
                                "CID": controller,
                                "Vendor": publisher,
                                "Name": item["name"],
                            },
                        ],
                    }
                )
            )
            return path

        with tempfile.TemporaryDirectory() as tmp:
            with redirect_stdout(io.StringIO()):
                verify_product.verify("tract-form", bundle(tmp, "tract-form", "Tract Form"))
            for slug, name in (("pole-field", "Tract Form"), ("tract-form", "Unknown")):
                with self.subTest(slug=slug, name=name), self.assertRaises(ValueError):
                    verify_product.verify("tract-form", bundle(tmp, slug, name))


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
            found[str(relative / f"{call[1]}_artefacts/Release")] = (path, call[1], text[call.end() : end - 1], text)
    return found


class InstallerPluginTests(unittest.TestCase):
    """Every plug-in a product builds is in its installers: each packager installs what release.plugins() lists."""

    def test_macos_validators_cover_every_built_target_including_development_companions(self):
        for slug in release.PRODUCTS:
            item = release.product(slug)
            built = juce_plugins(slug)
            targets = {plugin["artifacts"]: plugin for plugin in release.validation_plugins(item)}
            with self.subTest(product=slug):
                self.assertEqual(set(targets), set(built), f"Check every plug-in built for {slug} on macOS")
                for path, (_, target, args, _) in built.items():
                    companion = item.get("companions", {}).get(target)
                    if companion:
                        self.assertEqual(targets[path]["name"], companion["name"])
                        formats = FORMATS.search(args)
                        assert formats is not None, f"List the formats built for {target}"
                        self.assertEqual(targets[path]["formats"], formats[1].split())

    def test_every_plug_in_target_a_product_builds_is_in_its_installers(self):
        for slug in release.PRODUCTS:
            item = release.product(slug)
            listed = {plugin["artifacts"]: plugin for plugin in release.plugins(item)}
            built = juce_plugins(slug)
            for artifacts, (path, target, arguments, text) in built.items():
                where = path.relative_to(release.ROOT)
                with self.subTest(product=slug, target=target):
                    plugin = listed.get(artifacts)
                    if (
                        plugin is None
                        and target in item.get("companions", {})
                        and release.catalog.stage(item) == release.catalog.DEVELOPMENT
                    ):
                        # Nothing releases a product in development. Releasing it means deciding first how a second
                        # plug-in reaches people: this fails again the day its stage goes.
                        continue
                    if plugin is None:
                        self.fail(
                            f"{where} builds {target}, which no {item['name']} installer holds: a product's "
                            f"installers hold its one plug-in, built from studio.json's products.{slug}. Make "
                            f"{target} a product of its own, or build it as a test target only."
                        )
                    # JUCE builds no CLAP: hba_product's directory wraps each of its plug-ins in one (hba_clap_plugins).
                    self.assertRegex(
                        text,
                        r"(?m)^[ \t]*hba_product\(",
                        f"{where}: {target} is in {item['name']}'s installers as a CLAP too, which only "
                        "the directory that calls hba_product builds (hba_clap_plugins in "
                        "cmake/StudioProduct.cmake): add the plug-in beside the product's own",
                    )
                    for keyword, field in (
                        ("PRODUCT_NAME", "name"),
                        ("BUNDLE_ID", "bundle"),
                        ("PLUGIN_CODE", "pluginCode"),
                    ):
                        self.assertRegex(
                            arguments,
                            rf'\b{keyword}\s+"\$\{{HBA_{field}\}}"',
                            f"{where}: {target} takes its {keyword} from studio.json, ${{HBA_{field}}}, "
                            "the identity its installers and checks expect",
                        )
                    formats = FORMATS.search(arguments)
                    juce = [fmt for fmt in plugin["formats"] if fmt != "CLAP"]
                    self.assertEqual(
                        formats[1].split() if formats else [],
                        juce,
                        f"{where}: {item['name']}'s installers hold {target} as "
                        f"{' '.join(plugin['formats'])}; build exactly FORMATS {' '.join(juce)} "
                        "(hba_clap_plugins makes the CLAP)",
                    )
            for artifacts, plugin in listed.items():
                with self.subTest(product=slug, plugin=plugin["name"]):
                    self.assertIn(
                        artifacts,
                        built,
                        f"studio.json gives {item['name']} the plug-in {plugin['name']}, but "
                        f"nothing under products/{slug} builds {artifacts}. Build it, or "
                        f"correct products.{slug}.artifacts.",
                    )

    def test_plug_in_codes_follow_the_audio_unit_rules_and_no_two_plug_ins_share_an_identity(self):
        everything = []
        for slug in release.PRODUCTS:
            item = release.product(slug)
            found = release.plugins(item)
            everything += [
                dict(
                    plugin,
                    manufacturer=item["manufacturerCode"],
                    packages=release.mac_packages(slug, item["bundle"], found),
                )
                for plugin in found
            ]
        for plugin in everything:
            with self.subTest(plugin=plugin["name"]):
                self.assertRegex(
                    plugin["pluginCode"],
                    r"^[A-Z][a-z0-9]{3}$",
                    f"{plugin['name']}'s pluginCode: an Audio Unit subtype has exactly one upper-case "
                    "letter, and GarageBand needs it first (JUCE's PLUGIN_CODE)",
                )
        for field in ("name", "key", "bundle"):
            values = [plugin[field] for plugin in everything]
            self.assertEqual(len(values), len(set(values)), f"two plug-ins share a {field}")
        codes = [(plugin["manufacturer"], plugin["pluginCode"]) for plugin in everything]
        self.assertEqual(len(codes), len(set(codes)), "two plug-ins share a manufacturer and plug-in code")
        packages = {package for plugin in everything for package in plugin["packages"]}
        for index, what in enumerate(("identifier", "file")):
            values = [package[index] for package in packages]
            self.assertEqual(len(values), len(set(values)), f"two macOS component packages share a {what}")

    def test_a_products_installers_hold_its_one_plug_in_in_every_format(self):
        item = release.product("tract-form")
        found = release.plugins(item)
        self.assertEqual(
            [(plugin["key"], plugin["name"], plugin["formats"]) for plugin in found],
            [("tract-form", "Tract Form", list(release.FORMATS))],
        )
        self.assertEqual(
            [file for _, file in release.mac_packages("tract-form", item["bundle"], found)],
            [
                "tract-form-vst3.pkg",
                "tract-form-au.pkg",
                "tract-form-clap.pkg",
                "tract-form-app.pkg",
                "tract-form-notices.pkg",
            ],
        )
        self.assertEqual(release.plugins(release.product("livecut-redux"))[0]["artifacts"], "Livecut_artefacts/Release")
        self.assertEqual(release.plugin_named(item, "Tract Form"), found[0])
        with self.assertRaisesRegex(ValueError, "pass the product's own bundle, Tract Form.vst3"):
            release.plugin_named(item, "Pole Field")

    def test_a_release_holds_only_the_formats_its_record_lists(self):
        # A release from before CLAP built none, and its record names no formats; release.record names them since.
        item = release.product("tract-form")
        downloads = {"linux": {"file": "Tract-Form-2.1.1.tar.gz"}}
        old = release.from_record(item, dict(product="tract-form", version="2.1.1", downloads=downloads))
        self.assertEqual([plugin["formats"] for plugin in release.plugins(old)], [["VST3", "AU", "Standalone"]])
        self.assertEqual(
            release.installs(release.plugins(old)[0], "windows"), "the VST3 plug-in and the standalone app"
        )
        new = release.from_record(
            item, dict(product="tract-form", version="2.2.0", downloads=downloads, formats=list(release.FORMATS))
        )
        self.assertEqual([plugin["formats"] for plugin in release.plugins(new)], [list(release.FORMATS)])
        with self.assertRaises(ValueError):
            release.from_record(item, dict(product="tract-form", version="2.2.0", downloads=downloads, formats=["AAX"]))
        with tempfile.TemporaryDirectory() as tmp:
            dist = Path(tmp)
            current: release.ProductItem = {**item, "assets": {"linux": "Tract-Form.tar.gz"}}
            (dist / "Tract-Form.tar.gz").write_bytes(b"archive")
            release.record(current, dist, "c" * 40)
            recorded = json.loads((dist / "release.json").read_text())
            self.assertEqual((recorded["plugins"], recorded["formats"]), (["tract-form"], list(release.FORMATS)))
            self.assertEqual(release.plugins(release.from_record(item, recorded)), release.plugins(item))

    def test_installs_names_what_each_platforms_installer_puts_in_place(self):
        own = release.plugins(release.product("tract-form"))[0]
        self.assertEqual(
            release.installs(own, "macos"), "the Audio Unit, VST3 and CLAP plug-ins and the standalone app"
        )
        self.assertEqual(release.installs(own, "windows"), "the VST3 and CLAP plug-ins and the standalone app")
        self.assertEqual(release.installs({**own, "formats": ["VST3"]}, "linux"), "the VST3 plug-in")

    def test_stage_lays_out_the_plug_in_for_each_platforms_installer(self):
        item = release.product("tract-form")
        apps = {"macos": "Tract Form.app", "windows": "Tract Form.exe", "linux": "Tract Form"}
        for platform in ("macos", "windows", "linux"):
            with self.subTest(platform=platform), tempfile.TemporaryDirectory() as tmp:
                build, payload = Path(tmp) / "build", Path(tmp) / "payload"
                for fmt in release.FORMATS:
                    folder = build / item["artifacts"] / fmt
                    for bundle in ("Tract Form.vst3", "Tract Form.component", "Tract Form.app"):
                        (folder / bundle / "Contents").mkdir(parents=True)
                    for file in ("Tract Form.exe", "Tract Form"):
                        (folder / file).write_text(file)
                    # A bundle on macOS, one library file elsewhere.
                    if platform == "macos":
                        (folder / "Tract Form.clap/Contents").mkdir(parents=True)
                    else:
                        (folder / "Tract Form.clap").write_text("clap")
                (payload / "stale").mkdir(parents=True)
                release.stage(item, platform, build, payload)
                staged = sorted(str(path.relative_to(payload)) for path in payload.glob("*/*"))
                expected = ["VST3/Tract Form.vst3", "CLAP/Tract Form.clap", f"Standalone/{apps[platform]}"]
                if platform == "macos":
                    expected.append("AU/Tract Form.component")
                self.assertEqual(staged, sorted(expected))
        with tempfile.TemporaryDirectory() as tmp, self.assertRaises(FileNotFoundError):
            release.stage(item, "linux", Path(tmp) / "build", Path(tmp) / "payload")

    def test_windows_installer_installs_and_removes_the_plug_in_and_any_manual(self):
        plugin = release.plugins(release.product("tract-form"))[0]
        self.assertEqual(
            release.nsis("tract-form", plugin, "C:\\work\\Tract Form manual.html"),
            "; Generated by factory/release/release.py from studio.json. Do not edit.\n"
            '!define INSTALLS "the VST3 and CLAP plug-ins and the standalone app"\n'
            "!macro DropFormerEntries\n!macroend\n"
            '!define MANUAL "C:\\work\\Tract Form manual.html"\n',
        )
        self.assertNotIn("MANUAL", release.nsis("tract-form", plugin, None))
        nsi = (release.HERE / "windows.nsi").read_text(encoding="utf-8-sig")
        self.assertLess(nsi.index('!include "$%PRODUCT_NSH%"'), nsi.index("${INSTALLS}"))
        install, uninstall = nsi.split('Section "Uninstall"')
        self.assertRegex(install, r'!ifdef MANUAL\n\s+File "\$\{MANUAL\}"\n\s+!endif')
        # The CLAP goes into the system CLAP folder and leaves with the product.
        self.assertIn('SetOutPath "$COMMONFILES64\\CLAP"', install)
        self.assertIn(r'File "$%PAYLOAD%\CLAP\${NAME}.clap"', install)
        self.assertIn(r'Delete "$COMMONFILES64\CLAP\${NAME}.clap"', uninstall)
        self.assertEqual(
            release.sign_list([plugin], "D:\\payload"),
            [
                "D:\\payload\\Standalone\\Tract Form.exe",
                "D:\\payload\\VST3\\Tract Form.vst3\\Contents\\x86_64-win\\Tract Form.vst3",
                "D:\\payload\\CLAP\\Tract Form.clap",
            ],
        )

    def test_mac_distribution_requires_macos_minimum_and_offers_selectable_formats(self):
        expected_min = release.macos_min_version()
        self.assertRegex(expected_min, r"^\d+\.\d+$")
        for slug in ("tract-form", "pole-field"):
            item = release.product(slug)
            found = release.plugins(item)
            root = ET.fromstring(release.mac_distribution(item))
            with self.subTest(product=slug):
                self.assertEqual(root.get("minSpecVersion"), "2")
                options_el = root.find("options")
                assert options_el is not None
                self.assertEqual(options_el.get("customize"), "allow")
                os_version = root.find("volume-check/allowed-os-versions/os-version")
                self.assertIsNotNone(os_version)
                assert os_version is not None
                self.assertEqual(os_version.get("min"), expected_min)
                outline_el = root.find("choices-outline")
                assert outline_el is not None
                outline = [line.get("choice") for line in outline_el]
                self.assertEqual(outline, ["au", "vst3", "clap", "app", "notices"])
                choices = {c.get("id"): c for c in root.findall("choice")}
                for fmt_id in ("au", "vst3", "clap", "app"):
                    self.assertEqual(
                        (choices[fmt_id].get("visible"), choices[fmt_id].get("start_selected")), ("true", "true")
                    )
                self.assertEqual(
                    (
                        choices["notices"].get("visible"),
                        choices["notices"].get("enabled"),
                        choices["notices"].get("selected"),
                    ),
                    ("false", "false", "true"),
                )
                self.assertEqual(
                    [ref.get("id") for ref in choices["au"].findall("pkg-ref")],
                    [f"{p['bundle']}.au" for p in found if "AU" in p["formats"]],
                )
                self.assertEqual(
                    [ref.get("id") for ref in choices["vst3"].findall("pkg-ref")],
                    [f"{p['bundle']}.vst3" for p in found if "VST3" in p["formats"]],
                )
                self.assertEqual(
                    [ref.get("id") for ref in choices["clap"].findall("pkg-ref")],
                    [f"{p['bundle']}.clap" for p in found],
                )
                self.assertEqual(
                    [ref.get("id") for ref in choices["app"].findall("pkg-ref")],
                    [f"{p['bundle']}.app" for p in found if "Standalone" in p["formats"]],
                )
                self.assertEqual(
                    [ref.get("id") for ref in choices["notices"].findall("pkg-ref")], [f"{item['bundle']}.notices"]
                )
                refs = {ref.get("id"): (ref.text, ref.get("version")) for ref in root.findall("pkg-ref")}
                expected_refs = {
                    ident: (file, item["version"]) for ident, file in release.mac_packages(slug, item["bundle"], found)
                }
                self.assertEqual(refs, expected_refs)

        with redirect_stdout(io.StringIO()) as out:
            release.main(["mac-distribution", "tract-form"])
        self.assertIn("<allowed-os-versions>", out.getvalue())

        components = (release.HERE / "macos-components.sh").read_text()
        self.assertIn('${scripts[@]+"${scripts[@]}"} "$packages/$PRODUCT-notices.pkg"', components)
        self.assertNotIn('vst3 "" ${scripts[@]+"${scripts[@]}"}', components)

    def test_windows_checks_the_editor_in_its_actual_host(self):
        script = (release.HERE / "windows-test.ps1").read_text()
        self.assertIn(
            "if ($env:PRODUCT -eq 'afterbar')",
            script,
            "Afterbar draws in JUCE's window. Check its accessible controls instead of requiring a Visage HWND.",
        )
        self.assertIn('& "$PSScriptRoot/afterbar-editor.ps1" $standalone.MainWindowHandle', script)
        self.assertIn("python factory/release/verify_windows_editor.py $standalone.MainWindowHandle", script)

    def test_every_packager_and_check_takes_the_plug_ins_from_release_py(self):
        # Each holds or checks the plug-in only as the list gives it, with the formats its release recorded.
        wiring = {
            "factory/release/macos-components.sh": [
                'python3 "$repo/factory/release/release.py" plugins "$PRODUCT"',
                "plugins=$(plugin_list)\n",
            ],
            "factory/release/macos-bundle.sh": [
                'bundle.py" product-plugins "$manifest" "$slug"',
                'PLUGIN_LIST="$work/plugins-$slug"',
            ],
            "factory/release/macos.sh": [
                'python3 "$repo/factory/release/release.py" mac-distribution "$PRODUCT" > "$work/distribution.xml"'
            ],
            "factory/release/notarize.sh": [
                'macos.sh "$PAYLOAD"',
                'plugins=$(python3 factory/release/release.py plugins "$PRODUCT")\n',
            ],
            "factory/release/linux.sh": ['plugins=$(python3 factory/release/release.py plugins "$PRODUCT")\n'],
            "factory/release/linux-bundle.sh": ['bundle.py" plugins "$manifest"'],
            "factory/release/macos-bundle-test.sh": ['bundle.py" plugins "$manifest"'],
            "factory/release/windows-test.ps1": ["python factory/release/release.py plugins $env:PRODUCT"],
            "factory/release/windows-bundle-test.ps1": [
                "$product.plugins",
                "bundle.py product-plugins $Manifest $first.slug",
            ],
            ".github/workflows/release.yml": [
                '"$PY" factory/release/release.py stage "$PRODUCT"',
                '"$PY" factory/release/release.py sign-list "$PRODUCT"',
                "files: ${{ steps.payload.outputs.files }}",
                "python factory/release/release.py nsis $env:PRODUCT",
                'plugins=$(python3 factory/release/release.py plugins "$PRODUCT")\n',
            ],
            ".github/workflows/bundle.yml": [
                "PLUGINS: ${{ toJSON(matrix.product.plugins) }}",
                'bundle.py plugins "$RUNNER_TEMP/bundle.json"',
            ],
        }
        for name, uses in wiring.items():
            text = (release.ROOT / name).read_text(encoding="utf-8-sig")
            for use in uses:
                with self.subTest(file=name, use=use):
                    self.assertIn(
                        use,
                        text,
                        f"{name} must take the product's plug-ins from release.py (plugins, "
                        "mac-distribution, stage, sign-list or nsis) or the bundle manifest, so its "
                        "installers hold every plug-in the product builds",
                    )
        workflow = (release.ROOT / ".github/workflows/release.yml").read_text()
        self.assertEqual(
            workflow.count('plugins=$(python3 factory/release/release.py plugins "$PRODUCT")\n'),
            2,
            "release.yml validates every plug-in on macOS and on Linux",
        )
        self.assertNotIn(
            "$ARTIFACTS",
            "".join(
                (release.HERE / name).read_text(encoding="utf-8-sig")
                for name in ("linux.sh", "windows.nsi", "notarize.sh")
            ),
            "the packagers read the staged payload ($PAYLOAD), which holds every plug-in",
        )


class AuvalTests(unittest.TestCase):
    def test_auval_runs_the_build_and_leaves_the_installed_copy_as_it_was(self):
        tools = {
            "pkill": "#!/bin/sh\nexit 1\n",
            "plutil": "#!/bin/sh\necho code\n",
            # Says which copy is installed while it runs, and fails for the plug-in named Broken.
            "auval": '#!/bin/sh\nfor unit in "$HOME"/Library/Audio/Plug-Ins/Components/*.component; do\n'
            '  echo "$(basename "$unit") $(cat "$unit/Contents/Info.plist")"\ndone\n'
            '[ ! -e "$HOME/Library/Audio/Plug-Ins/Components/Broken.component" ]\n',
        }
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name, script in tools.items():
                (root / "bin").mkdir(exist_ok=True)
                (root / "bin" / name).write_text(script)
                (root / "bin" / name).chmod(0o755)
            components = root / "Library/Audio/Plug-Ins/Components"

            def unit(where, name, text):
                plist = where / f"{name}.component/Contents/Info.plist"
                plist.parent.mkdir(parents=True)
                plist.write_text(text)
                return str(plist.parents[1])

            for name in ("Played", "Broken"):
                unit(components, name, "installed")
            built = [unit(root / "build", name, "built") for name in ("Played", "New", "Broken")]

            def run(*units):
                return subprocess.run(
                    ["bash", str(release.ROOT / "factory/release/auval.sh"), *units],
                    env={**os.environ, "HOME": folder, "PATH": f"{root / 'bin'}:{os.environ['PATH']}"},
                    capture_output=True,
                    text=True,
                    check=False,
                )

            def installed():
                return {p.name: (p / "Contents/Info.plist").read_text() for p in components.iterdir()}

            before = installed()
            self.assertIn("Played.component built", run(built[0]).stdout)
            self.assertNotEqual(run(built[2]).returncode, 0, "a plug-in auval refuses fails the job")
            self.assertEqual(installed(), before)
            unit_missing = run(str(root / "build/Missing.component"))
            self.assertNotEqual(unit_missing.returncode, 0)
            self.assertEqual(installed(), before)
            (components / "Broken.component").rename(root / "Broken.component")
            passed = run(*built[:2])
            self.assertEqual(passed.returncode, 0, passed.stderr)
            self.assertIn("New.component built", passed.stdout)
            self.assertEqual(installed(), {"Played.component": "installed"})


class VerifyProductAndCliTests(unittest.TestCase):
    def test_verify_product_rejects_bad_codes_vendor_and_class_ids(self):
        bad = {**release.product("tract-form"), "pluginCode": "TOO_LONG"}
        with mock.patch.object(verify_product, "product", return_value=bad):
            with self.assertRaisesRegex(ValueError, "Expected 4-character codes"):
                verify_product.class_ids("tract-form")

        item = release.product("tract-form")
        proc_cid, ctrl_cid = verify_product.class_ids("tract-form")
        base_info = {
            "Name": item["name"],
            "Version": item["version"],
            "Factory Info": {"Vendor": release.STUDIO["publisher"], "URL": release.STUDIO["website"]},
            "Classes": [
                {
                    "Category": "Audio Module Class",
                    "CID": proc_cid,
                    "Vendor": release.STUDIO["publisher"],
                    "Name": item["name"],
                },
                {
                    "Category": "Component Controller Class",
                    "CID": ctrl_cid,
                    "Vendor": release.STUDIO["publisher"],
                    "Name": item["name"],
                },
            ],
        }
        with tempfile.TemporaryDirectory() as tmp:
            bundle_dir = Path(tmp) / f"{item['name']}.vst3"
            info_path = bundle_dir / "Contents/Resources/moduleinfo.json"
            info_path.parent.mkdir(parents=True)

            bad_vendor = {**base_info, "Factory Info": {"Vendor": "Wrong", "URL": release.STUDIO["website"]}}
            info_path.write_text(json.dumps(bad_vendor), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "Unexpected VST3 publisher or URL"):
                verify_product.verify("tract-form", bundle_dir)

            bad_cid = {
                **base_info,
                "Classes": [{**base_info["Classes"][0], "CID": "0" * 32}, base_info["Classes"][1]],
            }
            info_path.write_text(json.dumps(bad_cid), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "Unexpected Audio Module Class identity"):
                verify_product.verify("tract-form", bundle_dir)

    def test_release_main_validates_flags_and_dispatches_subcommands(self):
        for argv in (
            ["notes", "tract-form", "--version", "1.0.0"],
            ["notes", "tract-form", "/tmp/extra"],
            ["manual", "tract-form"],
            ["notes", "unknown-product"],
        ):
            with self.subTest(argv=argv), redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                release.main(argv)

        with (
            mock.patch.dict(os.environ, {"GITHUB_SHA": "a" * 40}),
            redirect_stdout(io.StringIO()) as out,
        ):
            release.main(["notes", "tract-form"])
        self.assertIn("Tract Form", out.getvalue())

        with redirect_stdout(io.StringIO()) as out:
            release.main(["plugins", "tract-form"])
        self.assertIn("tract-form\tTract Form\t", out.getvalue())

        with redirect_stdout(io.StringIO()) as out:
            release.main(["mac-distribution", "tract-form"])
        self.assertIn("<installer-gui-script", out.getvalue())

        with redirect_stdout(io.StringIO()) as out:
            release.main(["sign-list", "tract-form"])
        self.assertIn("Tract Form", out.getvalue())

        with tempfile.TemporaryDirectory() as tmp:
            env_file = Path(tmp) / "github_env"
            with mock.patch.dict(os.environ, {"GITHUB_ENV": str(env_file)}):
                release.main(["env", "tract-form"])
            env_text = env_file.read_text(encoding="utf-8")
            self.assertIn("PRODUCT=tract-form\n", env_text)
            self.assertIn("MACOS_FILE=", env_text)

        with (
            mock.patch.object(release, "PLATFORM", None),
            redirect_stderr(io.StringIO()),
            self.assertRaises(SystemExit),
        ):
            release.main(["stage", "tract-form"])


if __name__ == "__main__":
    unittest.main()
