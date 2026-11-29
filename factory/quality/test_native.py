import json
import tempfile
import unittest
from pathlib import Path

import native


class NativeQualityTests(unittest.TestCase):
    products = ["livecut-redux", "tract-form", "pole-field", "future-instrument"]

    def test_new_product_inherits_checks_and_shared_changes_reach_every_consumer(self):
        self.assertEqual(native.affected(self.products, ["products/future-instrument/engine/new.cpp"]), ["future-instrument"])
        self.assertEqual(native.affected(self.products, ["modules/dsp/include/hba/dsp/gain.h"]), self.products)
        self.assertEqual(native.affected(self.products, ["web/src/example.ts"]), [])
        self.assertEqual(native.affected(self.products, [".clang-tidy"]), self.products)

    def test_a_product_built_from_another_products_engine_rebuilds_with_it(self):
        products = ["torus-glide", "lineage", "ligature"]
        self.assertEqual(native.affected(products, ["products/lineage/engine/src/engine.cpp"]), ["lineage", "ligature"])
        self.assertEqual(native.affected(products, ["products/torus-glide/presets/01 Init.json"]),
                         ["torus-glide", "ligature"])
        self.assertEqual(native.affected(products, ["products/lineage/ui/src/editor.cpp"]), ["lineage"])

    def test_editor_probe_and_research_formats_trigger_their_consumers(self):
        self.assertEqual(native.affected(self.products, ["factory/release/standalone-linux.py"]), self.products)
        self.assertEqual(native.plan_checks(self.products, ["research/idea.cpp"])["jobs"], ["format"])

    def test_header_checks_consumers_and_source_change_only_checks_its_translation_unit(self):
        sources = {"products/p/src/a.cpp", "products/p/src/b.cpp", "modules/dsp/tests/Gain.cpp"}
        self.assertEqual(native.lint_inputs("p", sources, ["products/p/src/a.cpp"]), {"products/p/src/a.cpp"})
        self.assertEqual(native.lint_inputs("p", sources, ["products/p/src/a.h"]), sources)
        self.assertEqual(native.lint_inputs("p", sources, ["modules/dsp/include/gain.h"]), sources)
        self.assertEqual(native.lint_inputs("p", sources, ["products/other/src/a.h"]), set())

    def test_docs_only_and_web_changes_do_not_wait_for_an_unselected_plugin(self):
        self.assertEqual(native.plan_checks(self.products, ["README.md"])["jobs"], [])
        self.assertEqual(native.plan_checks(self.products, ["web/src/index.ts"])["jobs"], ["website"])
        # The website's tests read these files from outside web/.
        for path in ("products/cutline/presets/99 New.json", "products/cutline/fills/new.json",
                     "products/pole-field/core/src/factory_cubes_data.cpp"):
            self.assertIn("website", native.plan_checks(self.products, [path])["jobs"], path)
        self.assertEqual(native.plan_checks(self.products, ["factory/release/release.py"])["jobs"],
                         ["website", "factory"])
        self.assertEqual(native.plan_checks(self.products, ["products/pole-field/docs/releases/2.md"])["jobs"], ["factory"])
        plan = native.plan_checks(self.products, ["products/future-instrument/core/new.cpp"])
        self.assertEqual(plan["products"], ["future-instrument"])
        self.assertEqual(plan["macos"], ["future-instrument"])
        self.assertEqual(plan["windows"], ["future-instrument"])
        self.assertEqual(set(plan["jobs"]), {"ubuntu", "format", "realtime", "windows", "macos"})

    def test_version_only_changes_keep_release_checks_and_real_native_changes(self):
        product = "products/tract-form/CMakeLists.txt"
        paths = [product, "products/tract-form/docs/releases/1.1.2.md"]
        self.assertEqual(native.plan_checks(self.products, paths, {product})["jobs"], ["factory"])
        mixed = native.plan_checks(self.products, [*paths, "products/pole-field/engine.cpp"], {product})
        self.assertEqual(mixed["products"], ["pole-field"])
        self.assertIn("factory", mixed["jobs"])

    def test_only_the_numeric_project_version_may_change(self):
        old = b"project(Synth VERSION 1.0.0 LANGUAGES C CXX)\nset(SIZE 8)\n"
        new = old.replace(b"1.0.0", b"1.1.2")
        self.assertTrue(native.only_project_version_changed(old, new))
        for other in (old, b"", new + b"# comment\n", new.replace(b"Synth", b"Synth2"),
                      new.replace(b"C CXX", b"C"), new.replace(b"SIZE 8", b"SIZE 9"),
                      new.replace(b"1.1.2", b"1.1"), new + new):
            self.assertFalse(native.only_project_version_changed(old, other))

    def test_windows_patch_and_test_select_only_their_native_consumers(self):
        products = ["livecut-redux", "cutline", "torus-glide", "pole-field"]
        patch = "cmake/patches/windows/visage.cmake"
        regression = "modules/plugin-host/tests/windows/WindowsGlyphLifetimeTests.cpp"
        plan = native.plan_checks(products, [patch, regression])
        self.assertEqual(set(plan["jobs"]), {"format", "windows", "livecut"})
        self.assertEqual(plan["windows"], products[1:])
        self.assertFalse(plan["windows_editor_only"])
        self.assertTrue(plan["livecut_windows_only"])
        combined = native.plan_checks(products, [patch, "products/livecut-redux/core/audio.cpp"])
        self.assertFalse(combined["livecut_windows_only"])
        self.assertEqual(combined["products"], ["livecut-redux"])
        self.assertIn("realtime", combined["jobs"])

    def test_windows_editor_target_is_selected_without_replacing_product_coverage(self):
        products = list(json.loads((native.ROOT / "studio.json").read_text())["products"])
        directory = "modules/plugin-host/tests/windows/"
        for name in ("WindowsEditorLifetimeTests.cpp", "WindowsGlyphLifetimeTests.cpp", "CMakeLists.txt"):
            with self.subTest(name=name):
                plan = native.plan_checks(products, [directory + name])
                self.assertEqual(set(plan["jobs"]), {"format", "windows"})
                self.assertEqual(plan["windows"], ["torus-glide"])
                self.assertTrue(plan["windows_editor_only"])

        test = directory + "WindowsEditorLifetimeTests.cpp"
        other = native.plan_checks(products, [test, "products/cutline/ui/src/Grid.cpp"])
        self.assertEqual(set(other["windows"]), {"cutline", "torus-glide"})
        self.assertTrue(other["windows_editor_only"])
        adapter = native.plan_checks(products, [test, "products/torus-glide/plugin/src/PluginEditor.cpp"])
        self.assertFalse(adapter["windows_editor_only"])
        shared = native.plan_checks(products, [test, "modules/plugin-host/include/hba/host/plugin_editor.h"])
        self.assertEqual(shared["products"], products)
        self.assertEqual(shared["windows"], [p for p in products if p != "livecut-redux"])
        self.assertIn("livecut", shared["jobs"])
        self.assertFalse(shared["windows_editor_only"])

    def test_modules_and_macos_workflow_changes_trigger_dedicated_jobs(self):
        mod_plan = native.plan_checks(self.products, ["modules/core/include/hba/core/preset_json.h"])
        self.assertIn("modules", mod_plan["jobs"])
        self.assertIn("macos", mod_plan["jobs"])
        self.assertIn("livecut", mod_plan["jobs"])

        mac_plan = native.plan_checks(self.products, [".github/workflows/macos-product.yml"])
        self.assertEqual(mac_plan["jobs"], ["macos"])
        self.assertEqual(mac_plan["macos"], ["tract-form", "pole-field", "future-instrument"])

    def test_showcase_engine_changes_trigger_factory_without_rebuilding_on_ui_only_edits(self):
        products = ["cutline", "livecut-redux", "datum"]
        engine_plan = native.plan_checks(products, ["products/cutline/engine/src/engine.cpp"])
        self.assertIn("factory", engine_plan["jobs"])
        livecut_engine_plan = native.plan_checks(products, ["products/livecut-redux/src/engine/Cutter.cpp"])
        self.assertIn("factory", livecut_engine_plan["jobs"])
        ui_plan = native.plan_checks(products, ["products/cutline/ui/src/Grid.cpp"])
        self.assertNotIn("factory", ui_plan["jobs"])
        datum_plan = native.plan_checks(products, ["products/datum/engine/src/engine.cpp"])
        self.assertNotIn("factory", datum_plan["jobs"])

    def test_unreachable_or_zero_base_falls_back_to_full_build(self):
        self.assertIsNone(native.changed_files(""))
        self.assertIsNone(native.changed_files("0" * 40))
        self.assertIsNone(native.changed_files("deadbeef" * 5))

    def test_editor_index_reads_the_real_commands_for_a_new_catalog_entry(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            product = root / "products" / "new"
            build = product / "build" / "dev"
            build.mkdir(parents=True)
            command = dict(directory=str(build), file=str(product / "engine.cpp"), arguments=["clang++", "-c", "engine.cpp"])
            vendor = dict(command, file=str(product / "libs/JUCE/vendor.cpp"))
            generated = dict(command, file=str(build / "BinaryData.cpp"))
            (build / "compile_commands.json").write_text(json.dumps([command, vendor, generated, command]))
            commands, indexed = native.editor_commands(root, ["new"])
            self.assertEqual(commands, [command])
            self.assertEqual(indexed, ["new"])
            commands_avail, indexed_avail = native.editor_commands(root, ["new", "missing"], skip_missing=True)
            self.assertEqual(commands_avail, [command])
            self.assertEqual(indexed_avail, ["new"])
            with self.assertRaises(FileNotFoundError):
                native.editor_commands(root, ["missing"])
