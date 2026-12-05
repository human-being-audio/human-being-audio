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
