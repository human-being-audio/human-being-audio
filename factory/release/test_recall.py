"""Every plug-in the installers hold needs a saved VST3 session and independent parameter expectations."""
import json
import unittest
from pathlib import Path

from release import PRODUCTS, plugins, product


class RecallFixtures(unittest.TestCase):
    def test_every_plug_in_has_a_session_and_parameter_expectations(self):
        fixtures = Path(__file__).with_name("fixtures")
        parameters = json.loads((fixtures / "parameters.json").read_text())
        keys = [plugin["key"] for slug in PRODUCTS for plugin in plugins(product(slug))]
        self.assertEqual(set(parameters), set(keys))
        for key in keys:
            with self.subTest(plugin=key):
                self.assertTrue((fixtures / f"{key}.vststate").read_bytes())
                self.assertTrue(parameters[key])
                for value in parameters[key].values():
                    self.assertGreaterEqual(value, 0)
                    self.assertLessEqual(value, 1)

    def test_sessions_from_before_a_change_of_format_still_open(self):
        # Livecut Redux 2.1 and Pole Field 1.2 changed their sessions' parameters; each still opens what the release
        # before saved. A release that changes a product's format adds its predecessor's session to earlier.json.
        fixtures = Path(__file__).with_name("fixtures")
        earlier = json.loads((fixtures / "earlier.json").read_text())
        keys = [plugin["key"] for slug in PRODUCTS for plugin in plugins(product(slug))]
        self.assertLessEqual({"livecut-redux", "pole-field"}, set(earlier))
        self.assertLessEqual(set(earlier), set(keys))
        for key, versions in earlier.items():
            for version, expected in versions.items():
                with self.subTest(plugin=key, version=version):
                    self.assertTrue((fixtures / f"{key}-{version}.vststate").read_bytes())
                    self.assertTrue(expected)
                    for value in expected.values():
                        self.assertGreaterEqual(value, 0)
                        self.assertLessEqual(value, 1)
