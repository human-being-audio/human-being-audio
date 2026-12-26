"""The public checks need neither Avid binaries nor a signing identity."""

from __future__ import annotations

import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from xml.etree import ElementTree as ET

import aax
import aax_pages
import aax_validator


class Pages(unittest.TestCase):
    def test_all_products_have_distinct_layouts_and_every_control_once_in_each_table(self):
        registered = set()
        for slug, item in aax.PRODUCTS.items():
            with self.subTest(slug=slug):
                synth = aax.instrument(slug)
                root = ET.fromstring(aax_pages.resource(slug, synth))
                layouts = root.findall("./PageTableLayouts/Plugin")
                self.assertTrue(layouts)
                self.assertEqual(any(p.attrib["plugID"].startswith("jy") for p in layouts), not synth)
                for plugin in layouts:
                    key = plugin.attrib["manID"], plugin.attrib["prodID"], plugin.attrib["plugID"]
                    self.assertEqual(key[:2], ("Hbmu", item["pluginCode"]))
                    self.assertNotIn(key, registered)
                    registered.add(key)
                    self.assertEqual(plugin.findtext("Layout"), "Controls")
                tables = root.findall("./PageTableLayouts/PTLayout[@name='Controls']/PageTable")
                self.assertIn(("PgTL", "1"), [(t.attrib["type"], t.attrib["pgsz"]) for t in tables])
                self.assertIn(("PgTL", "8"), [(t.attrib["type"], t.attrib["pgsz"]) for t in tables])
                expected = aax_pages.controls(slug)
                for table in tables:
                    self.assertEqual([v.text for v in table.iter("ID")], expected)
                    for index, page in enumerate(table, start=1):
                        self.assertEqual(page.attrib["num"], str(index))
                        self.assertTrue(0 < len(page) <= int(table.attrib["pgsz"]))

    def test_first_bank_and_bypass(self):
        self.assertEqual(aax_pages.controls("diptych")[:8], [f"macro{i}" for i in range(1, 9)])
        self.assertEqual(aax_pages.controls("afterbar"), ["audition", "MasterBypassID"])
        self.assertEqual(aax_pages.controls("torus-glide").count("MasterBypassID"), 1)
        self.assertEqual(aax_pages.controls("strike-body").count("MasterBypassID"), 1)
        self.assertNotIn("bypass", aax_pages.controls("strike-body"))

    def test_layout_exceptions(self):
        for slug in ("cutline", "kindred"):
            self.assertEqual(aax_pages.layouts(slug, True), ("jcac",))
        for slug in ("kick-stencil", "tract-form"):
            self.assertEqual(len(aax_pages.layouts(slug, True)), 4)


def report(test: str, result: object, count: int = 1) -> bytes:
    body = {"result_status": "E_COMPLETED_PASS", "result": result, "summary": {"total": str(count), "successful": "1"}}
    return f"id: {test}\nresults:\n  - |\n    {json.dumps(body)}\n...\n".encode()


class Validator(unittest.TestCase):
    def test_data_model_and_traversal_require_the_right_effect_and_actual_work(self):
        effect = aax.product("nitride")["bundle"]
        for test in ("test.data_model", "test.parameter_traversal.random.fast"):
            result = {"effect_id": effect, "states_tested": "4.05e+06"}
            aax_validator.check_report(report(test, result), test, "nitride", True)
            with self.assertRaises(ValueError):
                aax_validator.check_report(report(test, dict(result, effect_id="other")), test, "nitride", True)
        test = "test.parameter_traversal.random.fast"
        for states in ("0", "-1", "nan", "inf", "invalid"):
            with self.subTest(states=states), self.assertRaises(ValueError):
                aax_validator.check_report(
                    report(test, {"effect_id": effect, "states_tested": states}), test, "nitride", True
                )

    def test_missing_truncated_or_incomplete_results_fail_even_on_a_zero_exit(self):
        test = "test.load_unload"
        ok = report(test, {})
        aax_validator.check_report(ok, test, "diptych", False)
        for invalid in (b"", ok[:50], ok + ok, report(test, {}, 0), report(test, {}, 2), ok.replace(b"PASS", b"FAIL")):
            with self.assertRaises(ValueError):
                aax_validator.check_report(invalid, test, "diptych", False)

    def test_passing_description_must_have_no_warnings(self):
        test = "test.describe_validation"
        ok = "Test stage completed and PASSED"
        aax_validator.check_report(report(test, {"logs": ok}), test, "diptych", False)
        warning = "WARNING: Algorithm context contains gaps between registered fields."
        for result in ({"logs": [warning, ok]}, {"logs": warning}, {"logs": ok, "result_code_warning": ["-14001"]}):
            with self.subTest(result=result), self.assertRaisesRegex(ValueError, "diptych.*AAX"):
                aax_validator.check_report(report(test, result), test, "diptych", False)

    def test_identity_and_automation(self):
        item = aax.PRODUCTS["kindred"]
        test = "test.page_table.automation_list"
        triad = {
            "manufacture_id": aax_validator.fourcc("Hbmu"),
            "product_id": aax_validator.fourcc(item["pluginCode"]),
            "plugin_id": aax_validator.fourcc("jcac"),
        }
        row = {"effect_id": item["bundle"], "triad_id": triad, "logs": "ok"}
        for result in (row, [row]):
            aax_validator.check_report(report(test, result), test, "kindred", True)
        with self.assertRaises(ValueError):
            aax_validator.check_report(report(test, [row, row]), test, "kindred", True)
        for broken in (
            {"logs": ["WARNING: control missing"]},
            {"logs": ["WARNING: Duplicate parameter names found: [Release]"]},
            {"logs": "No page tables are registered"},
            {"effect_id": "wrong"},
            {"triad_id": {**triad, "plugin_id": "123"}},
        ):
            with self.assertRaises(ValueError):
                aax_validator.check_report(report(test, [{**row, **broken}]), test, "kindred", True)

    def test_requires_both_exports(self):
        aax.check_exports(" T _ACFRegisterPlugin\n T _ACFStartup\n", "diptych")
        with self.assertRaises(ValueError):
            aax.check_exports(" T _ACFRegisterPlugin\n T _ACFStartupOther\n", "diptych")


class Signing(unittest.TestCase):
    def test_only_a_verified_copy_reaches_the_payload(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "Diptych.aaxplugin"
            source.mkdir()
            output = root / "stage"
            signer, verifier = root / "sign", root / "verify"
            with patch.object(aax, "check") as check, patch.object(subprocess, "run") as run:
                failure = subprocess.CalledProcessError(1, "tool")
                for errors in ([failure], [None, failure]):
                    run.side_effect = errors
                    with self.assertRaises(subprocess.CalledProcessError):
                        aax.stage(source, "diptych", True, output, signer, verifier)
                    self.assertEqual(list(output.iterdir()), [])
                run.reset_mock()
                run.side_effect = None
                result = aax.stage(source, "diptych", True, output, signer, verifier)
                copy = check.call_args.args[0]
                self.assertNotEqual(copy, source)
                self.assertEqual([c.args[0] for c in run.call_args_list], [[signer, copy], [verifier, copy]])
                self.assertTrue(result.is_dir())
                self.assertTrue(source.is_dir())
                with self.assertRaises(FileExistsError):
                    aax.stage(source, "diptych", True, output, signer, verifier)

    def test_package_verifies_its_exact_input_before_invoking_installer_tools(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "Diptych.aaxplugin"
            source.mkdir()
            with (
                patch.object(aax, "check"),
                patch.object(aax, "verify", side_effect=ValueError),
                patch.object(subprocess, "run") as run,
            ):
                with self.assertRaises(ValueError):
                    aax.package(source, "diptych", False, root / "out", root / "verify")
                run.assert_not_called()
